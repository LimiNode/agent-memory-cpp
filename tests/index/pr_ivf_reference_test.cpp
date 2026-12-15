#include <agent_memory/index/PrIvfReferenceInternal.hpp>

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {

namespace ivf = agent_memory::index_detail;
using agent_memory::KnowledgeUnitId;
using agent_memory::ByteBuffer;
using agent_memory::ByteView;
using agent_memory::Embedding;
using agent_memory::ResourceId;
using agent_memory::ScopeId;
using agent_memory::sha256;

ByteView view(const ByteBuffer& bytes) { return {bytes.data(), bytes.size()}; }

ivf::PrIvfDigest digest_bytes(const ByteBuffer& bytes) {
    return sha256({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
}

void check(bool valid, const char* message) {
    if(!valid) throw std::runtime_error(message);
}

template<class Fn>
void refuse(const char* diagnostic, const Fn& fn) {
    try {
        fn();
    } catch(const std::invalid_argument& error) {
        check(std::string_view(error.what()).find(diagnostic) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error(std::string("did not reject: ") + diagnostic);
}

ivf::PrIvfRow row(std::uint64_t id, std::vector<float> original) {
    return {{KnowledgeUnitId{id}, {7, 11, 13, "derivation-fingerprint"},
             ResourceId{"resource:" + std::to_string(id)}, 3, sha256(std::to_string(id))},
            Embedding{std::move(original)}};
}

ivf::PrIvfDataset fixture() {
    return {{"generation-1", ScopeId{"scope"}, "model", "recipe", 2},
        {row(10, {3, 4}), row(9, {0.5F, 0}), row(2, {100, 0}),
         row(50, {-3, 0}), row(100, {0, 0})},
        {{{{1, 0}}, {0, 3}}, {{{0, 1}}, {1, 2, 0, 4}}, {{{-1, 0}}, {}}}};
}

bool same_binding(const ivf::PrIvfBinding& x, const ivf::PrIvfBinding& y) {
    return x.unit == y.unit && x.resource == y.resource && x.resource_generation == y.resource_generation &&
        x.source_sha256 == y.source_sha256 &&
        x.projection.unit_revision_at_build == y.projection.unit_revision_at_build &&
        x.projection.projection_revision == y.projection.projection_revision &&
        x.projection.derivation_generation == y.projection.derivation_generation &&
        x.projection.derivation_fingerprint == y.projection.derivation_fingerprint;
}

ivf::PrIvfIsCurrent observe(const ivf::PrIvfDataset& truth) {
    return [&truth](const ivf::PrIvfDescriptor& descriptor, const ivf::PrIvfBinding& binding) {
        return descriptor.scope == truth.descriptor.scope &&
            std::any_of(truth.rows.begin(), truth.rows.end(), [&](const auto& candidate) {
                return same_binding(candidate.binding, binding);
            });
    };
}

// Two-dimensional exhaustive reference independent of cells and postings.
// Normalize each side before taking the dot, using the platform hypot.
std::vector<std::pair<std::uint64_t, long double>> oracle(
    const ivf::PrIvfDataset& data, const std::vector<float>& query
) {
    std::vector<std::pair<std::uint64_t, long double>> scores;
    for(const auto& item : data.rows) {
        const long double x = query.at(0), y = query.at(1);
        const long double a = item.original.values.at(0), b = item.original.values.at(1);
        const auto nq = std::hypot(x, y), nr = std::hypot(a, b);
        const auto score = nq == 0 || nr == 0 ? 0.0L : (x / nq) * (a / nr) + (y / nq) * (b / nr);
        scores.emplace_back(item.binding.unit.value(), score);
    }
    std::sort(scores.begin(), scores.end(), [](const auto& a, const auto& b) {
        if(a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });
    return scores;
}

class FixtureFile final {
public:
    FixtureFile() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        m_dir = std::filesystem::temp_directory_path() / ("agent_memory_pr_ivf_" + std::to_string(stamp));
        check(std::filesystem::create_directory(m_dir), "cannot create isolated fixture directory");
    }
    ~FixtureFile() {
        std::error_code error;
        std::filesystem::remove(m_dir / "generation.bin", error);
        std::filesystem::remove(m_dir, error);
    }
    void write(ByteView bytes) const {
        std::ofstream out(m_dir / "generation.bin", std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data), static_cast<std::streamsize>(bytes.size));
        out.close();
        check(out.good(), "fixture write failed");
    }
    ByteBuffer read(std::size_t limit) const {
        const auto path = m_dir / "generation.bin";
        const auto size = std::filesystem::file_size(path);
        check(size <= limit, "fixture read budget exceeded");
        ByteBuffer bytes(static_cast<std::size_t>(size));
        std::ifstream in(path, std::ios::binary);
        in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
        check(in.good() && in.peek() == std::char_traits<char>::eof(), "fixture read failed");
        return bytes;
    }
private:
    std::filesystem::path m_dir;
};

void check_cancellation() {
    using Status = ivf::PrIvfReadStatus;
    const auto huge = std::numeric_limits<float>::max();
    // The uncompensated sum H^2 +/- 1 - H^2 collapses to zero. Exact
    // original cosine of either signed row is +/-1 / (2*H^2 + 1).
    const ivf::PrIvfDataset data{{"cancellation", ScopeId{"scope"}, "model", "recipe", 3},
        {row(2, {huge, -1, -huge}), row(9, {huge, 1, -huge}), row(10, {huge, 0, -huge})},
        {{{{huge, -1, -huge}}, {0}}, {{{huge, 1, -huge}}, {1, 2}}}};
    const auto bytes = ivf::freeze_pr_ivf_reference(data);
    const auto claim = observe(data);
    const auto generation = ivf::PrIvfReferenceGeneration::reopen(
        view(bytes), bytes.size(), digest_bytes(bytes), data.descriptor, claim);
    const Embedding query{{huge, 1, huge}};
    const auto full = generation.search(query, 2, 3, {2, 3, 3}, claim);
    const auto h = static_cast<long double>(huge);
    const auto exact = 1.0L / (2.0L * h * h + 1.0L);
    check(full.status == Status::ExhaustiveInGeneration && full.hits.size() == 3 &&
          full.hits[0].binding.unit.value() == 9 &&
          std::abs(full.hits[0].score / exact - 1.0L) < 1e-14L &&
          full.hits[1].binding.unit.value() == 10 && full.hits[1].score == 0.0 &&
          full.hits[2].binding.unit.value() == 2 &&
          std::abs(full.hits[2].score / exact + 1.0L) < 1e-14L,
          "compensated rerank lost signed cancellation residuals");
    const auto one = generation.search(query, 1, 1, {2, 2, 2}, claim);
    check(one.status == Status::Approximate && one.hits.size() == 1 && one.hits[0].binding.unit.value() == 9,
          "centroid scoring lost the cancellation residual before probe selection");
}

void check_frozen_training_fixture() {
    using Status = ivf::PrIvfReadStatus;
    // Frozen once by independently normalizing two training groups, summing
    // unit rows and then normalizing each centroid. The fifth indexed row
    // (ordinal 2) and all three search queries are held out of training.
    const ivf::PrIvfDataset data{{"offline-centroid-fit-v1", ScopeId{"scope"}, "fixture-2d", "spherical-means-v1", 2},
        {row(10, {1, 0}), row(9, {2, 1}), row(2, {9, 10}), row(50, {0, 1}), row(100, {1, 3})},
        {{{{0.9732490181922913F, 0.22975291311740875F}}, {0, 1}},
         {{{0.16018223762512207F, 0.9870874285697937F}}, {2, 3, 4}}}};
    const auto claim = observe(data);
    const auto input = ivf::freeze_pr_ivf_reference(data);
    const auto expected = digest_bytes(input);
    FixtureFile disk;
    disk.write(view(input));
    const auto copy = disk.read(input.size());
    const auto generation = ivf::PrIvfReferenceGeneration::reopen(
        view(copy), input.size(), expected, data.descriptor, claim);
    const std::array<Embedding, 3> queries{Embedding{{4, 1}}, Embedding{{1, 4}}, Embedding{{10, 9}}};
    const std::array<std::uint64_t, 3> approx_winners{9, 100, 9};
    const std::array<std::size_t, 3> visits{2, 3, 2};
    for(std::size_t i = 0; i < queries.size(); ++i) {
        const auto expected_rank = oracle(data, queries[i].values);
        const auto full = generation.search(queries[i], 2, 5, {2, 5, 5}, claim);
        const auto partial = generation.search(queries[i], 1, 1, {2, 5, 5}, claim);
        check(full.status == Status::ExhaustiveInGeneration && full.hits.size() == expected_rank.size(),
              "frozen fitted generation failed exhaustive control");
        for(std::size_t j = 0; j < full.hits.size(); ++j) {
            check(full.hits[j].binding.unit.value() == expected_rank[j].first &&
                  std::abs(full.hits[j].score - expected_rank[j].second) < 1e-14L,
                  "frozen fitted generation disagrees with exhaustive cosine oracle");
        }
        check(partial.status == Status::Approximate && partial.hits.size() == 1 &&
              partial.hits[0].binding.unit.value() == approx_winners[i] && partial.postings_visited == visits[i] &&
              (partial.hits[0].binding.unit.value() == expected_rank[0].first) == (i != 2),
              "one-probe control lost routing or hid its intended recall miss");
    }
}

void run() {
    using Status = ivf::PrIvfReadStatus;
    const auto data = fixture();
    const auto claim = observe(data);
    const auto payload = ivf::freeze_pr_ivf_reference(data);
    const auto digest = digest_bytes(payload);
    const ivf::PrIvfDigest v1_wire_digest{
        0xf6, 0x4f, 0x69, 0xdc, 0x27, 0xe2, 0xf4, 0x01, 0xda, 0x81, 0x18, 0xb6, 0x7a, 0x6b, 0x4b, 0x7a,
        0x29, 0x4e, 0xf6, 0x73, 0x53, 0x5d, 0x58, 0x3e, 0xc3, 0xeb, 0x78, 0x6d, 0x9a, 0x19, 0xdf, 0xd5};
    check(payload.size() == 778 && digest == v1_wire_digest, "binary transport changed v1 wire bytes");
    check(payload == ivf::freeze_pr_ivf_reference(data), "unstable frozen bytes");
    auto active = [&] {
        FixtureFile file;
        file.write(view(payload));
        const auto read = file.read(payload.size());
        return ivf::PrIvfReferenceGeneration::reopen(view(read), read.size(), digest, data.descriptor, claim);
    }();
    const ivf::PrIvfWorkLimits exact{3, 6, 5};
    for(const auto& query : std::vector<std::vector<float>>{{1, 0}, {0, 1}, {-1, 0}, {1, 1}, {0, 0}, {2, -3}}) {
        const auto expected = oracle(data, query);
        for(const auto k : {1U, 2U, 5U, 6U}) {
            const auto result = active.search(Embedding{query}, 3, k, exact, claim);
            check(result.status == Status::ExhaustiveInGeneration && result.centroids_scored == 3 &&
                  result.postings_visited == 6 && result.candidates_scored == 5,
                  "full probe did not charge duplicates or deduplicate scoring");
            check(result.hits.size() == std::min<std::size_t>(k, expected.size()), "bad retained count");
            for(std::size_t i = 0; i < result.hits.size(); ++i) {
                const auto& hit = result.hits[i];
                check(hit.binding.unit.value() == expected[i].first &&
                      std::abs(hit.score - expected[i].second) < 1e-14L &&
                      claim(data.descriptor, hit.binding), "full-probe oracle or source binding differs");
                if(expected[i].second == 0) check(!std::signbit(hit.score), "expected positive zero");
            }
        }
    }
    const auto missed_leader = active.search({{1, 0}}, 1, 1, exact, claim);
    check(missed_leader.status == Status::Approximate && missed_leader.hits.size() == 1 &&
          missed_leader.hits.front().binding.unit.value() == 10 && oracle(data, {1, 0})[0].first == 2,
          "limited probe lost the independently known missed leader");
    const auto centroid_tie = active.search({{1, 1}}, 1, 1, exact, claim);
    check(centroid_tie.status == Status::Approximate && centroid_tie.hits.size() == 1 &&
          centroid_tie.hits.front().binding.unit.value() == 10, "centroid tie did not choose smaller cell ID");
    const auto empty_probe = active.search({{-1, 0}}, 1, 1, exact, claim);
    check(empty_probe.status == Status::Approximate && empty_probe.hits.empty() &&
          empty_probe.postings_visited == 0, "empty selected cell was not an approximate empty");
    auto expanded = data;
    expanded.rows.push_back(row(1, {1, 0}));
    const auto generation_only = active.search({{1, 0}}, 3, 1, exact, observe(expanded));
    check(generation_only.status == Status::ExhaustiveInGeneration && generation_only.hits.size() == 1 &&
          generation_only.hits[0].binding.unit.value() == 2 && oracle(expanded, {1, 0})[0].first == 1,
          "full probing was confused with coverage of an expanded canonical population");

    const ivf::PrIvfIsCurrent no_metadata_read = [](const auto&, const auto&) -> bool {
        throw std::runtime_error("budget refusal reached canonical row checks");
    };
    for(const auto& limits : {ivf::PrIvfWorkLimits{2, 6, 5}, ivf::PrIvfWorkLimits{3, 5, 5},
                              ivf::PrIvfWorkLimits{3, 6, 4}}) {
        const auto result = active.search({{1, 0}}, 3, 1, limits, no_metadata_read);
        check(result.status == Status::BudgetExceeded && result.hits.empty() && result.candidates_scored == 0 &&
              result.centroids_scored <= limits.centroids && result.postings_visited <= limits.postings,
              "work cap leaked a partial hit or charged more than the cap");
    }
    refuse("nonfinite", [&] {
        static_cast<void>(active.search({{1, std::numeric_limits<float>::infinity()}}, 3, 1, exact, claim));
    });

    auto stale = data;
    // Validate even a nonwinning row that would not survive top-1.
    stale.rows[3].binding.projection.derivation_generation++;
    const auto stale_result = active.search({{1, 0}}, 3, 1, exact, observe(stale));
    check(stale_result.status == Status::StaleBinding && stale_result.candidates_scored == 0 &&
          stale_result.hits.empty(), "same-ID wrong projection was not refused");
    auto replaced_source = data;
    replaced_source.rows[0].binding.source_sha256 = sha256("changed same-generation bytes");
    refuse("stale", [&] {
        active = ivf::PrIvfReferenceGeneration::reopen(
            view(payload), payload.size(), digest, data.descriptor, observe(replaced_source));
    });
    check(active.search({{1, 0}}, 3, 1, exact, claim).hits.size() == 1,
          "failed replacement displaced the prior selectable generation");

    auto changed = payload;
    changed.back() ^= 1;
    refuse("digest", [&] {
        static_cast<void>(ivf::PrIvfReferenceGeneration::reopen(
            view(changed), changed.size(), digest, data.descriptor, claim));
    });
    changed.resize(payload.size() - 4);
    refuse("truncated", [&] {
        static_cast<void>(ivf::PrIvfReferenceGeneration::reopen(
            view(changed), changed.size(), digest_bytes(changed), data.descriptor, claim));
    });
    changed = payload;
    changed[0] ^= 1;
    refuse("profile", [&] {
        static_cast<void>(ivf::PrIvfReferenceGeneration::reopen(
            view(changed), changed.size(), digest_bytes(changed), data.descriptor, claim));
    });
    refuse("byte budget", [&] {
        static_cast<void>(ivf::PrIvfReferenceGeneration::reopen(
            view(payload), payload.size() - 1, digest, data.descriptor, claim));
    });
    refuse("nonempty binary payload", [&] {
        static_cast<void>(ivf::PrIvfReferenceGeneration::reopen(
            {nullptr, payload.size()}, payload.size(), digest, data.descriptor, claim));
    });
    auto different_space = data.descriptor;
    different_space.model = "not-the-declared-model";
    refuse("descriptor", [&] {
        static_cast<void>(ivf::PrIvfReferenceGeneration::reopen(
            view(payload), payload.size(), digest, different_space, claim));
    });

    auto malformed = data;
    malformed.cells[0].ordinals.push_back(9999);
    refuse("posting", [&] { static_cast<void>(ivf::freeze_pr_ivf_reference(malformed)); });
    malformed = data;
    malformed.cells[0].ordinals.push_back(0);
    refuse("duplicate PR-IVF posting", [&] { static_cast<void>(ivf::freeze_pr_ivf_reference(malformed)); });
    malformed = data;
    malformed.cells[1].ordinals.erase(malformed.cells[1].ordinals.begin());
    refuse("cover", [&] { static_cast<void>(ivf::freeze_pr_ivf_reference(malformed)); });
    malformed = data;
    malformed.rows[0].binding.projection.derivation_fingerprint.clear();
    refuse("revision binding", [&] { static_cast<void>(ivf::freeze_pr_ivf_reference(malformed)); });

    auto next = data;
    next.descriptor.generation = "generation-2";
    next.cells[0].ordinals = {0, 3, 2};
    const auto next_payload = ivf::freeze_pr_ivf_reference(next);
    auto pinned = active;
    active = ivf::PrIvfReferenceGeneration::reopen(
        view(next_payload), next_payload.size(), digest_bytes(next_payload), next.descriptor, observe(next));
    check(pinned.search({{1, 0}}, 1, 1, exact, claim).hits.front().binding.unit.value() == 10 &&
          active.search({{1, 0}}, 1, 1, exact, observe(next)).hits.front().binding.unit.value() == 2,
          "replacement and pinned generations did not remain independent");
    check_cancellation();
    check_frozen_training_fixture();
}

} // namespace

int main() {
    try {
        run();
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
