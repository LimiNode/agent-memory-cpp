#include <agent_memory/infrastructure/mdbx/MdbxPersistentR4Internal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <mdbx_containers/common.hpp>

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string_view>

namespace {
using namespace agent_memory;
using namespace agent_memory::index_detail;
using namespace agent_memory::mdbx_detail;
using mdbxc::TransactionMode;

constexpr std::array<std::uint64_t, 4> ids{3001, 1002, 2003, 1004};
constexpr std::size_t test_budget = 256U * 1024U;
constexpr char hex[] = "0123456789abcdef";
const CompactDigest transform{9};

detail::Thq4IntervalAdc make_codec(float mid = 0) {
    return detail::Thq4IntervalAdc(std::vector<detail::Thq4IntervalAdc::Thresholds>(compact_int8_dimensions,
                                                                                {-0.25F, mid, 0.25F}));
}

void expect(bool success, const char* message) {
    if(!success) throw std::runtime_error(message);
}

CompactInt8Descriptor descriptor(const detail::Thq4IntervalAdc& codec) {
    return {ScopeId{"native-r4-reopen"}, "fixture-model", "fixture-384", {}, 4,
            CompactThqProfile{transform, codec.profile_id(transform)}};
}

std::vector<CompactCanonicalBinding> bindings() {
    std::vector<CompactCanonicalBinding> result;
    for(std::size_t i = 0; i < ids.size(); ++i) {
        result.push_back({KnowledgeUnitId{ids[i]}, {1, 1, 1, "original-fixture"},
            {ResourceId{"source-" + std::to_string(i)}, 1, {ResourceBodyDigestAlgorithm::Sha256, {static_cast<std::uint8_t>(i + 1)}}}});
    }
    return result;
}

void materialize(const std::shared_ptr<MdbxStorageContext>& context, const MdbxCompactGeneration& store) {
    std::vector<NonlearnedR4Document> input;
    std::vector<std::array<float, compact_int8_dimensions>> transformed;
    for(std::size_t i = 0; i < ids.size(); ++i) {
        const auto address = static_cast<std::uint16_t>(i / 2);
        auto& row = input.emplace_back(NonlearnedR4Document{KnowledgeUnitId{ids[i]}, {},
            {address, static_cast<std::uint16_t>(address + 5), static_cast<std::uint16_t>(address + 11)}});
        row.coordinates[i / 2] = 1;
        transformed.push_back(row.coordinates);
    }
    const auto built = build_nonlearned_r4("persisted-process-fixture", input);
    const auto codec = make_codec();
    auto profile = descriptor(codec);
    profile.routing_identity = compact_r4_routing_identity(built.route);
    auto write = context->connection()->transaction(TransactionMode::WRITABLE);
    auto remaining = test_budget;
    const CompactR4ThqBuild thq{codec, transformed};
    publish_compact_r4(store, write, 1, std::nullopt, profile, built, bindings(), remaining, &thq);
    write.commit();
    for(const auto byte : profile.routing_identity) std::cout << hex[byte >> 4] << hex[byte & 15];
    std::cout << '\n';
}

CompactDigest parse_hash(std::string_view chars) {
    const std::string_view digits{hex};
    CompactDigest output{};
    expect(chars.size() == output.size() * 2, "bad builder receipt length");
    for(std::size_t i = 0; i < output.size(); ++i) {
        const auto a = digits.find(chars[2 * i]), b = digits.find(chars[2 * i + 1]);
        expect(a != digits.npos && b != digits.npos, "bad builder receipt hex");
        output[i] = static_cast<std::uint8_t>((a << 4) + b);
    }
    return output;
}

static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
constexpr std::uint32_t real_count = 256;
constexpr std::size_t real_budget = 2U * 1024U * 1024U;

ByteBuffer file_bytes(const std::filesystem::path& path, std::size_t count) {
    std::ifstream input(path, std::ios::binary);
    ByteBuffer bytes(count);
    expect(input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(count)).good() &&
           input.peek() == std::char_traits<char>::eof(), "unexpected compact fixture file extent");
    return bytes;
}

std::uint64_t number_at(const ByteBuffer& bytes, std::size_t offset, std::size_t width) {
    std::uint64_t value = 0;
    for(std::size_t i = 0; i < width; ++i) value |= std::uint64_t{bytes.at(offset + i)} << (8 * i);
    return value;
}

float fp32_at(const ByteBuffer& bytes, std::size_t index) {
    const auto bits = static_cast<std::uint32_t>(number_at(bytes, index * 4, 4));
    float result = 0;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

detail::Thq4IntervalAdc real_codec(const std::filesystem::path& source) {
    const auto raw = file_bytes(source / "thresholds.f32le", compact_int8_dimensions * 3 * 4);
    std::vector<detail::Thq4IntervalAdc::Thresholds> thresholds;
    for(std::size_t d = 0; d < compact_int8_dimensions; ++d)
        thresholds.push_back({fp32_at(raw, d * 3), fp32_at(raw, d * 3 + 1), fp32_at(raw, d * 3 + 2)});
    return detail::Thq4IntervalAdc(std::move(thresholds));
}

CompactInt8Descriptor real_descriptor(const detail::Thq4IntervalAdc& codec) {
    const auto model_transform = parse_hash("0831ce12e665f0f9f336b6b09a581865b5b5c13a994e95024ff6249799c8d0c6");
    const auto bound = codec.profile_id(model_transform);
    expect(bound == parse_hash("81fa57270caac8269a3907e2573d04c78efec1c98424c0d1877bc289303c6a26"),
           "cohort model/threshold identity differs");
    return {ScopeId{"external-embedding-cohort"}, "multilingual-e5-small@614241f6", "nonlearned-RP-sign5-256-v1", {},
            real_count, CompactThqProfile{model_transform, bound}};
}

std::vector<CompactCanonicalBinding> fixture_bindings(const std::filesystem::path& source) {
    // Fixture-only identities from the separately frozen source-row mapping;
    // no Original/CAS publication or authority is derived from vector bytes.
    const auto rows = file_bytes(source / "document-unit-ids.u64le", real_count * 8);
    std::vector<CompactCanonicalBinding> result;
    for(std::size_t i = 0; i < real_count; ++i) {
        const auto id = number_at(rows, i * 8, 8);
        result.push_back({KnowledgeUnitId{id}, {1, 1, 1, "external-fixture-only"},
            {ResourceId{"external-row-" + std::to_string(id)}, 1, {ResourceBodyDigestAlgorithm::Sha256, {1}}}});
    }
    return result;
}

void real_build(const std::shared_ptr<MdbxStorageContext>& context, const MdbxCompactGeneration& store,
                const std::filesystem::path& source) {
    const auto codec = real_codec(source);
    const auto bindings = fixture_bindings(source);
    const auto raw = file_bytes(source / "document-vectors.offline.f32le", real_count * compact_int8_dimensions * 4);
    const auto addresses = file_bytes(source / "nonlearned-addresses.u16le", real_count * 6);
    const auto independent_codes = file_bytes(source / "built-int8.expected.i8", real_count * compact_int8_dimensions);
    const auto independent_thq = file_bytes(source / "supplied-thq.u8", real_count * compact_int8_dimensions / 4);
    std::vector<NonlearnedR4Document> documents(real_count);
    std::vector<std::array<float, compact_int8_dimensions>> coordinates;
    for(std::size_t i = 0; i < real_count; ++i) {
        auto& doc = documents[i];
        doc.unit = bindings[i].unit;
        for(std::size_t d = 0; d < compact_int8_dimensions; ++d) doc.coordinates[d] = fp32_at(raw, i * compact_int8_dimensions + d);
        for(std::size_t s = 0; s < doc.addresses.size(); ++s)
            doc.addresses[s] = static_cast<std::uint16_t>(number_at(addresses, i * 6 + s * 2, 2));
        coordinates.push_back(doc.coordinates);
        const auto thq_bytes = codec.encode({doc.coordinates.begin(), doc.coordinates.end()});
        expect(std::equal(thq_bytes.begin(), thq_bytes.end(), independent_thq.begin() + i * (compact_int8_dimensions / 4)),
               "builder THQ bytes differ from supplied cohort oracle");
    }
    const auto built = build_nonlearned_r4("external-cohort-rp-sign5", documents);
    expect(built.document_codes == independent_codes, "builder INT8 bytes differ from cohort oracle");
    auto profile = real_descriptor(codec);
    profile.routing_identity = compact_r4_routing_identity(built.route);
    auto write = context->connection()->transaction(TransactionMode::WRITABLE);
    auto remaining = real_budget;
    const CompactR4ThqBuild thq{codec, coordinates};
    publish_compact_r4(store, write, 1, std::nullopt, profile, built, bindings, remaining, &thq);
    write.commit();
    for(const auto byte : profile.routing_identity) std::cout << hex[byte >> 4] << hex[byte & 15];
    std::cout << '\n';
}

void real_query(const std::shared_ptr<MdbxStorageContext>& context, const MdbxCompactGeneration& store,
                const std::filesystem::path& source, std::string_view hash) {
    const auto codec = real_codec(source);
    auto profile = real_descriptor(codec);
    profile.routing_identity = parse_hash(hash);
    CompactCanonicalPopulation expected;
    std::set<KnowledgeUnitId> eligible;
    for(const auto& row : fixture_bindings(source)) {
        expected.emplace(row.unit, row);
        eligible.insert(row.unit);
    }
    const auto raw = file_bytes(source / "queries.f32le", 2 * compact_int8_dimensions * 4);
    auto read = context->connection()->transaction(TransactionMode::READ_ONLY);
    // The full address scan is small and held fixed across arms. Keep the
    // same work ceilings for all lists and admit whole-list overshoot.
    std::array<std::size_t, 3> occupied{};
    const auto addrs = file_bytes(source / "nonlearned-addresses.u16le", real_count * 6);
    for(std::size_t s = 0; s < occupied.size(); ++s) {
        std::set<std::uint64_t> seen;
        for(std::size_t i = 0; i < real_count; ++i) seen.insert(number_at(addrs, i * 6 + s * 2, 2));
        occupied[s] = seen.size();
    }
    const R4ReferenceLimits limits{*std::min_element(occupied.begin(), occupied.end()), 64, 160, 96, 1536, 768, 256};
    std::cout << "query,shortlist,elapsed_us,record_bytes,posting_visits,score_thq_bytes,score_int8_bytes,leader_ids\n";
    for(std::size_t i = 0; i < 2; ++i) {
        Embedding vector{std::vector<float>(compact_int8_dimensions)};
        for(std::size_t d = 0; d < compact_int8_dimensions; ++d) vector.values[d] = fp32_at(raw, i * compact_int8_dimensions + d);
        std::vector<SharedInt8Score> direct;
        for(const auto shortlist : {0, 16, 32, 64, 256}) {
            const CompactR4ThqQuery arm{codec, vector.values, static_cast<std::size_t>(shortlist), real_budget};
            auto remaining = real_budget;
            const auto start = std::chrono::steady_clock::now();
            const auto result = query_compact_r4(store, read, profile, expected, eligible, vector, limits, 10,
                                                 remaining, real_budget, shortlist ? &arm : nullptr);
            const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
            expect(result.route_status == R4ReferenceStatus::TargetReached && result.provisional_hits.size() == 10,
                   "real cohort did not produce bounded target and top ten");
            if(shortlist == 0) direct = result.provisional_hits;
            if(shortlist == 256) {
                for(std::size_t k = 0; k < direct.size(); ++k)
                    expect(result.provisional_hits[k].unit == direct[k].unit && result.provisional_hits[k].score == direct[k].score,
                           "keep-all cohort cascade did not match direct INT8");
            }
            const auto visited = std::accumulate(result.route_work.begin(), result.route_work.end(), std::size_t{0},
                [](std::size_t acc, const auto& work) { return acc + work.posting_entries; });
            std::cout << i << ',' << shortlist << ',' << elapsed << ',' << real_budget - remaining << ',' << visited << ','
                      << result.scored_thq_bytes << ',' << result.scored_int8_bytes << ',';
            for(const auto& hit : result.provisional_hits) std::cout << hit.unit.value() << ' ';
            std::cout << '\n';
        }
    }
}

void query(const std::shared_ptr<MdbxStorageContext>& context, const MdbxCompactGeneration& store, std::string_view hash) {
    const auto codec = make_codec();
    auto profile = descriptor(codec);
    profile.routing_identity = parse_hash(hash);
    // Independent canonical fixture, not extracted from the persisted index.
    CompactCanonicalPopulation expected;
    for(const auto& binding : bindings()) expected.emplace(binding.unit, binding);
    const std::set<KnowledgeUnitId> eligible{KnowledgeUnitId{ids[0]}, KnowledgeUnitId{ids[2]}, KnowledgeUnitId{ids[3]}};
    auto read = context->connection()->transaction(TransactionMode::READ_ONLY);
    Embedding vector{std::vector<float>(compact_int8_dimensions)};
    auto remaining = test_budget;
    const R4ReferenceLimits limits{1, 2, 0, 6, 6, 2, 2};
    std::array<PersistentR4Result, 2> results;
    for(std::size_t axis = 0; axis < 2; ++axis) {
        if(axis) vector.values[axis - 1] = 0;
        vector.values[axis] = 1;
        remaining = test_budget;
        results[axis] = query_compact_r4(store, read, profile, expected, eligible, vector, limits, 1, remaining, 768);
        std::size_t visits = 0;
        for(const auto& work : results[axis].route_work) visits += work.posting_entries;
        expect(results[axis].route_status == R4ReferenceStatus::TargetReached && visits == 2,
               "reader did not open only the necessary posting");
        for(const auto shortlist : {std::size_t{1}, std::size_t{2}}) {
            const CompactR4ThqQuery thq{codec, vector.values, shortlist, 192};
            remaining = test_budget;
            const auto cascade = query_compact_r4(store, read, profile, expected, eligible, vector, limits, 1,
                                                  remaining, shortlist * compact_int8_dimensions, &thq);
            expect(cascade.route_status == results[axis].route_status && cascade.provisional_hits.size() == 1 &&
                   cascade.provisional_hits[0].unit == results[axis].provisional_hits[0].unit &&
                   cascade.provisional_hits[0].score == results[axis].provisional_hits[0].score,
                   "matched compact cascade changed result at shortlist cutoff");
        }
    }
    {
        remaining = test_budget;
        const CompactR4ThqQuery thq{codec, vector.values, 1, 191};
        const auto refused = query_compact_r4(store, read, profile, expected, eligible, vector, limits, 1, remaining, 768, &thq);
        expect(refused.route_status == R4ReferenceStatus::BudgetExceeded && refused.provisional_hits.empty(),
               "THQ budget allowed partial prefilter output");
        const auto changed_codec = make_codec(0.125F);
        const CompactR4ThqQuery mismatched{changed_codec, vector.values, 1, 192};
        remaining = test_budget;
        bool rejected = false;
        try { (void)query_compact_r4(store, read, profile, expected, eligible, vector, limits, 1, remaining, 768, &mismatched); }
        catch(const std::invalid_argument&) { rejected = true; }
        expect(rejected && remaining == test_budget, "wrong THQ thresholds were not refused before MDBX work");
    }
    remaining = test_budget;
    const auto too_few_coordinates = query_compact_r4(store, read, profile, expected, eligible,
                                                       vector, limits, 1, remaining, 767);
    expect(too_few_coordinates.route_status == R4ReferenceStatus::BudgetExceeded &&
           too_few_coordinates.provisional_hits.empty(), "partial result escaped scorer budget refusal");
    for(const float rescale : {std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::max()}) {
        vector.values[1] = rescale;
        remaining = test_budget;
        const auto scaled = query_compact_r4(store, read, profile, expected, eligible, vector, limits, 1, remaining, 768);
        expect(scaled.provisional_hits.size() == 1 && scaled.provisional_hits[0].unit == KnowledgeUnitId{ids[3]} &&
               scaled.provisional_hits[0].score == 1, "query scale changed the compact cosine route");
    }
    const auto exact_storage_bytes = test_budget - remaining;
    remaining = exact_storage_bytes - 1;
    const auto storage_refusal = query_compact_r4(store, read, profile, expected, eligible,
                                                  vector, limits, 1, remaining, 768);
    expect(storage_refusal.route_status == R4ReferenceStatus::BudgetExceeded &&
           storage_refusal.provisional_hits.empty(), "partial result escaped storage budget refusal");
    read.commit();
    // Verify owning results after T0, including an independently enumerated tie.
    expect(results[0].provisional_hits.size() == 1 && results[0].provisional_hits[0].unit == KnowledgeUnitId{ids[0]} &&
           results[0].provisional_hits[0].score == 1, "denied leader escaped or wrong first query winner");
    expect(results[1].provisional_hits.size() == 1 && results[1].provisional_hits[0].unit == KnowledgeUnitId{ids[3]} &&
           results[1].provisional_hits[0].score == 1, "wrong second query or canonical tie winner");
}
} // namespace

int main(int argc, char** argv) try {
    const std::string_view mode = argc > 1 ? argv[1] : "";
    expect((mode == "build" && argc == 3) || (mode == "query" && argc == 4) ||
           (mode == "build-real" && argc == 4) || (mode == "query-real" && argc == 5), "invalid process fixture arguments");
    const auto context = MdbxStorageContext::open((std::filesystem::path{argv[2]} / "r4.mdbx").string(), false, 4);
    const MdbxCompactGeneration store(context, "search_compact_experimental_r4_reopen");
    if(mode == "build") materialize(context, store);
    else if(mode == "query") query(context, store, argv[3]);
    else if(mode == "build-real") real_build(context, store, argv[3]);
    else real_query(context, store, argv[3], argv[4]);
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
