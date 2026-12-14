#include <agent_memory/infrastructure/mdbx/MdbxPersistentR4Internal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <mdbx_containers/common.hpp>

#include <array>
#include <filesystem>
#include <iostream>
#include <limits>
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

void expect(bool success, const char* message) {
    if(!success) throw std::runtime_error(message);
}

CompactInt8Descriptor descriptor() { return {ScopeId{"native-r4-reopen"}, "fixture-model", "fixture-384", {}, 4}; }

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
    for(std::size_t i = 0; i < ids.size(); ++i) {
        const auto address = static_cast<std::uint16_t>(i / 2);
        auto& row = input.emplace_back(NonlearnedR4Document{KnowledgeUnitId{ids[i]}, {},
            {address, static_cast<std::uint16_t>(address + 5), static_cast<std::uint16_t>(address + 11)}});
        row.coordinates[i / 2] = 1;
    }
    const auto built = build_nonlearned_r4("persisted-process-fixture", input);
    auto profile = descriptor();
    profile.routing_identity = compact_r4_routing_identity(built.route);
    auto write = context->connection()->transaction(TransactionMode::WRITABLE);
    auto remaining = test_budget;
    publish_compact_r4(store, write, 1, std::nullopt, profile, built, bindings(), remaining);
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

void query(const std::shared_ptr<MdbxStorageContext>& context, const MdbxCompactGeneration& store, std::string_view hash) {
    auto profile = descriptor();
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
    expect((mode == "build" && argc == 3) || (mode == "query" && argc == 4), "invalid process fixture arguments");
    const auto context = MdbxStorageContext::open((std::filesystem::path{argv[2]} / "r4.mdbx").string(), false, 4);
    const MdbxCompactGeneration store(context, "search_compact_experimental_r4_reopen");
    if(mode == "build") materialize(context, store);
    else query(context, store, argv[3]);
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
