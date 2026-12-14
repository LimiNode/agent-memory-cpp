#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxPersistentR4Internal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <agent_memory/storage/FileRawBlobStore.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>

namespace {
using namespace agent_memory;
using namespace agent_memory::index_detail;
using namespace agent_memory::mdbx_detail;
using mdbxc::TransactionMode;
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t rows = 2048;
constexpr std::size_t dimensions = compact_int8_dimensions;
constexpr std::size_t source_width = 10;
constexpr std::size_t budget = 2U * 1024U * 1024U;
constexpr std::array<std::uint32_t, 2> layouts{compact_int8_rows_per_block, 1};

void expect(bool condition, const char* message) {
    if(!condition) throw std::runtime_error(message);
}

template<class Fn> void reject(std::string_view diagnostic, Fn&& fn) {
    try { fn(); }
    catch(const std::exception& error) {
        if(std::string_view{error.what()}.find(diagnostic) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected Compact row-select refusal");
}

struct Sandbox final {
    const std::filesystem::path parent = std::filesystem::canonical(std::filesystem::current_path());
    const std::filesystem::path path = parent /
        ("compact-row-select-" + std::to_string(Clock::now().time_since_epoch().count()));
    Sandbox() { expect(std::filesystem::create_directory(path), "scratch directory already exists"); }
    ~Sandbox() {
        std::error_code error;
        const auto resolved = std::filesystem::canonical(path, error);
        if(!error && resolved.parent_path() == parent && resolved == path)
            std::filesystem::remove_all(resolved, error);
    }
};

ByteView view(const ByteBuffer& bytes) { return {bytes.data(), bytes.size()}; }
ByteView view(std::string_view text) { return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}; }

ByteBuffer encode_codes(std::string_view source) {
    expect(source.size() == rows * source_width, "wrong source bytes in INT8 control");
    ByteBuffer out;
    out.reserve(rows * dimensions);
    for(std::size_t i = 0; i < rows; ++i) {
        const auto digest = sha256(source.substr(i * source_width, source_width));
        for(std::size_t d = 0; d < dimensions; ++d)
            out.push_back(static_cast<std::uint8_t>(static_cast<int>((digest[d % 32] + d + i) % 255) - 127));
    }
    return out;
}

struct Fixture final {
    std::string source;
    std::vector<std::uint32_t> trace;
    std::vector<std::uint32_t> unique;
    ByteBuffer membership;
    CompactDigest source_digest;
    Embedding query{std::vector<float>(dimensions)};

    Fixture() {
        for(std::uint32_t i = 0; i < rows; ++i) source += "row " + std::to_string(10000 + i) + '\n';
        source_digest = sha256(source);
        for(std::uint32_t i = 0; i < 16; ++i) {
            const auto ordinal = ((7 * i) % 32) * 64 + (11 * i) % 64;
            trace.push_back(ordinal);
            if(i % 4 == 0) trace.push_back(ordinal);
            if(i % 4 == 1) trace.push_back(ordinal ^ 1U);
        }
        std::set<std::uint32_t> ordered;
        for(auto ordinal : trace) {
            if(ordered.insert(ordinal).second) unique.push_back(ordinal);
        }
        membership = encode_compact_memberships({ordered.begin(), ordered.end()}, rows);
        for(std::size_t d = 0; d < dimensions; ++d)
            query.values[d] = static_cast<float>(static_cast<int>(d % 13) - 6);
    }
};

std::string layout_tag(std::uint32_t width) {
    return "row-select-int8-384-v1/" + std::to_string(rows) + '/' +
        (width < 10 ? "0" : "") + std::to_string(width);
}

CompactDigest profile(const Fixture& fixture, std::uint32_t width) {
    Sha256Accumulator hash;
    hash.update(layout_tag(width));
    hash.update({reinterpret_cast<const char*>(fixture.source_digest.data()), fixture.source_digest.size()});
    return hash.finish();
}

CompactGenerationIdentity publish(const MdbxCompactGeneration& store, MdbxStorageContext& context,
                                  const Fixture& fixture, std::uint32_t width, const ByteBuffer& codes,
                                  std::uint64_t id, std::optional<std::uint64_t> expected) {
    const auto tag = layout_tag(width);
    auto write = context.connection()->transaction(TransactionMode::WRITABLE);
    const auto identity = profile(fixture, width);
    store.begin(write, id, {identity, {1, 1, 1, rows / width}});
    store.put(write, id, {CompactBlockFamily::Route, 0}, view(tag));
    store.put(write, id, {CompactBlockFamily::Membership, 0}, view(fixture.membership));
    store.put(write, id, {CompactBlockFamily::CanonicalBinding, 0},
        {fixture.source_digest.data(), fixture.source_digest.size()});
    for(std::uint32_t block = 0; block < rows / width; ++block)
        store.put(write, id, {CompactBlockFamily::DocumentCode, block},
            {codes.data() + block * width * dimensions, width * dimensions});
    auto remaining = budget;
    store.seal_and_activate(write, id, expected, remaining);
    write.commit();
    const auto read = context.connection()->transaction(TransactionMode::READ_ONLY);
    remaining = budget;
    const auto active = store.open_active(read, identity, remaining);
    expect(active && active->generation() == id, "new fixture selector did not activate");
    return {active->generation(), active->seal_digest()};
}

struct ReadCost final {
    std::size_t code_records, selector_and_seal, common_bytes, code_bytes;
    double read_us;
};

ReadCost measure(const MdbxCompactGeneration& store, MdbxStorageContext& context, const Fixture& fixture,
                 std::uint32_t width, const CompactGenerationIdentity& pin, const ByteBuffer& reference,
                 const std::vector<SharedInt8Score>& expected, std::size_t available = budget) {
    std::vector<CompactBlockAddress> addresses;
    std::map<std::uint32_t, std::size_t> block_index;
    for(auto ordinal : fixture.unique) {
        if(block_index.emplace(ordinal / width, addresses.size()).second)
            addresses.push_back({CompactBlockFamily::DocumentCode, ordinal / width});
    }
    const std::vector<CompactBlockAddress> common_plan{{CompactBlockFamily::Route, 0},
        {CompactBlockFamily::Membership, 0}, {CompactBlockFamily::CanonicalBinding, 0}};
    const auto identity = profile(fixture, width);
    auto remaining = available;
    const auto read = context.connection()->transaction(TransactionMode::READ_ONLY);
    const auto start = Clock::now();
    const auto active = store.open_active(read, identity, remaining);
    if(!active || active->generation() != pin.id || active->seal_digest() != pin.seal)
        throw CompactGenerationMismatch{};
    const auto after_open = remaining;
    const auto common = active->read_blocks(read, common_plan, remaining);
    const auto after_common = remaining;
    const auto codes = active->read_blocks(read, addresses, remaining);
    const auto read_us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    const auto tag = layout_tag(width);
    expect(common[0] == ByteBuffer(tag.begin(), tag.end()) && common[1] == fixture.membership &&
        common[2] == ByteBuffer(fixture.source_digest.begin(), fixture.source_digest.end()),
        "authenticated route/membership/source fixture differs from expected");

    std::vector<SharedInt8Row> candidates;
    for(auto ordinal : fixture.unique) {
        const auto& block = codes.at(block_index.at(ordinal / width));
        expect(block.size() == width * dimensions, "wrong code record extent");
        const auto* row = block.data() + (ordinal % width) * dimensions;
        expect(std::equal(row, row + dimensions, reference.data() + ordinal * dimensions),
               "authenticated row differs from independently encoded verified source");
        candidates.push_back({KnowledgeUnitId{ordinal + 1U}, {row, dimensions}});
    }
    const auto ranked = rank_shared_int8(fixture.query, candidates, candidates.size(), candidates.size() * dimensions);
    expect(ranked && ranked->size() == expected.size() &&
        std::equal(ranked->begin(), ranked->end(), expected.begin(), [](const auto& a, const auto& b) {
            return a.unit == b.unit && a.score == b.score;
        }), "row-select ranking differs from in-memory reference");
    return {addresses.size(), available - after_open, after_open - after_common, after_common - remaining, read_us};
}
} // namespace

int main() try {
    const Sandbox sandbox;
    const Fixture fixture;
    const auto db = (sandbox.path / "row-select.mdbx").string();
    const auto cas_root = sandbox.path / "cas";
    const auto saved = FileRawBlobStore(cas_root).put(fixture.source);
    expect(saved.status == RawBlobStatus::Ok && saved.metadata, "source fixture CAS write failed");
    std::array<CompactGenerationIdentity, layouts.size()> pins;
    {
        const auto context = MdbxStorageContext::open(db, false, 4);
        const auto codes = encode_codes(fixture.source);
        for(std::size_t i = 0; i < layouts.size(); ++i) {
            MdbxCompactGeneration store(context, "search_compact_experimental_row_select_" + std::to_string(i));
            pins[i] = publish(store, *context, fixture, layouts[i], codes, 1, std::nullopt);
        }
    }
    const auto verified = FileRawBlobStore(cas_root).read_range_bounded(saved.metadata->artifact_id,
        0, fixture.source.size(), fixture.source.size());
    expect(verified.status == RawBlobStatus::Ok && sha256(verified.bytes) == fixture.source_digest,
           "reader did not independently verify the reopened raw source");
    const auto expected_codes = encode_codes(verified.bytes);
    std::vector<SharedInt8Row> reference;
    for(auto ordinal : fixture.unique)
        reference.push_back({KnowledgeUnitId{ordinal + 1U}, {expected_codes.data() + ordinal * dimensions, dimensions}});
    const auto ranked = rank_shared_int8(fixture.query, reference, reference.size(), reference.size() * dimensions);
    expect(ranked && ranked->size() == fixture.unique.size(), "reference rank is incomplete");

    const auto context = MdbxStorageContext::open(db, false, 4);
    for(std::size_t i = 0; i < layouts.size(); ++i) {
        const MdbxCompactGeneration store(context, "search_compact_experimental_row_select_" + std::to_string(i));
        const auto width = layouts[i];
        const auto cost = measure(store, *context, fixture, width, pins[i], expected_codes, *ranked);
        expect(cost.selector_and_seal == 40 + 52 + 32 * (3 + rows / width) &&
            cost.code_records == (width == 1 ? 20 : 16) && cost.code_bytes == cost.code_records * width * dimensions,
            "read accounting or deduplication changed");
        const auto total = cost.selector_and_seal + cost.common_bytes + cost.code_bytes;
        reject("byte budget", [&] { (void)measure(store, *context, fixture, width, pins[i], expected_codes, *ranked, total - 1); });
        std::array<double, 31> samples{};
        for(auto& sample : samples)
            sample = measure(store, *context, fixture, width, pins[i], expected_codes, *ranked).read_us;
        std::sort(samples.begin(), samples.end());
        std::cout << "rows_per_record=" << width << " trace_visits=" << fixture.trace.size()
                  << " unique_rows=" << fixture.unique.size() << " code_lookups=" << cost.code_records
                  << " all_record_lookups=" << cost.code_records + 5 << " selector_and_seal_B=" << cost.selector_and_seal
                  << " common_B=" << cost.common_bytes << " code_B=" << cost.code_bytes << " total_B=" << total
                  << " warm_median_us=" << samples[samples.size() / 2] << '\n';
        if(width == 1) {
            const auto replacement = publish(store, *context, fixture, width, expected_codes, 2, 1);
            (void)measure(store, *context, fixture, width, replacement, expected_codes, *ranked);
            reject("not approved", [&] { (void)measure(store, *context, fixture, width, pins[i], expected_codes, *ranked); });
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            store.begin(write, 3, {profile(fixture, width), {1, 1, 1, 4093}});
            reject("family count", [&] { store.begin(write, 4, {profile(fixture, width), {1, 1, 1, 4094}}); });
            reject("family count", [&] { store.begin(write, 5, {profile(fixture, width), {1, 1, 1, 1000000}}); });
        }
    }
    std::cout << "verified rows/ranks, budget and stale-generation controls: PASS\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
