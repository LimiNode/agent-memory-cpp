#include <agent_memory/infrastructure/mdbx/MdbxCompactInt8Internal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <mdbx_containers/common.hpp>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace agent_memory;
using namespace agent_memory::mdbx_detail;
using mdbxc::TransactionMode;

constexpr std::size_t test_budget = 1U << 20;
constexpr char table_name[] = "search_compact_experimental_int8_test";

void expect(bool success, const char* message) {
    if(!success) throw std::runtime_error(message);
}

template<class Fn> void rejects(std::string_view diagnostic, Fn&& fn) {
    try { fn(); }
    catch(const std::invalid_argument& error) {
        if(std::string_view(error.what()).find(diagnostic) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected compact semantic refusal");
}

struct Sandbox final {
    const std::filesystem::path path = std::filesystem::current_path() /
        ("compact-int8-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Sandbox() { expect(std::filesystem::create_directory(path), "test directory already exists"); }
    ~Sandbox() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
};

ByteView view(const ByteBuffer& bytes) { return {bytes.data(), bytes.size()}; }

void publish(const std::shared_ptr<MdbxStorageContext>& context, const CompactInt8Descriptor& descriptor,
             std::uint64_t id, const ByteBuffer& binding_rows, const ByteBuffer& memberships, const ByteBuffer& codes,
             const ByteBuffer& typed_descriptor) {
    auto write = context->connection()->transaction(TransactionMode::WRITABLE);
    auto remaining = test_budget;
    MdbxCompactGeneration store(context, table_name);
    store.begin(write, id, {compact_int8_profile(descriptor), {1, 1, 1, 1}});
    store.put(write, id, {CompactBlockFamily::Route, 0}, view(typed_descriptor));
    store.put(write, id, {CompactBlockFamily::Membership, 0}, view(memberships));
    store.put(write, id, {CompactBlockFamily::CanonicalBinding, 0}, view(binding_rows));
    store.put(write, id, {CompactBlockFamily::DocumentCode, 0}, view(codes));
    store.seal_and_activate(write, id, id == 1 ? std::nullopt : std::optional<std::uint64_t>{id - 1}, remaining);
    write.commit();
}

} // namespace

int main() try {
    Sandbox sandbox;
    const auto path = (sandbox.path / "compact-int8.mdbx").string();
    const CompactInt8Descriptor descriptor{ScopeId{"scope"}, "fixture-model", "fixture-recipe", {5}, 2};
    const CompactCanonicalBinding first{KnowledgeUnitId{0x100000010}, {7, 3, 2, "fingerprint-a"},
                                        {ResourceId{"source-a"}, 4, {ResourceBodyDigestAlgorithm::Sha256, {7}}}};
    const CompactCanonicalBinding second{KnowledgeUnitId{1}, {8, 1, 2, "fingerprint-b"},
                                         {ResourceId{"source-b"}, 9, {ResourceBodyDigestAlgorithm::Sha256, {8}}}};
    const CompactCanonicalPopulation independent{{first.unit, first}, {second.unit, second}};
    const auto encoded = encode_compact_int8_descriptor(descriptor);
    const auto rows = encode_compact_bindings(descriptor, 0, {first, second});
    const auto memberships = encode_compact_memberships({0, 1}, descriptor.documents);
    expect(memberships == ByteBuffer({0, 0, 0, 0, 0, 0, 0, 1}), "membership wire bytes differ");
    ByteBuffer codes(2 * compact_int8_dimensions, 0);
    codes[0] = 127;
    codes[compact_int8_dimensions + 1] = 129;
    {
        const auto context = MdbxStorageContext::open(path, false, 4);
        publish(context, descriptor, 1, rows, memberships, codes, encoded);
    }
    const auto context = MdbxStorageContext::open(path, false, 4);
    const MdbxCompactGeneration store(context, table_name);
    {
        auto read = context->connection()->transaction(TransactionMode::READ_ONLY);
        auto remaining = test_budget;
        const auto opened = store.open_active(read, compact_int8_profile(descriptor), remaining);
        expect(opened.has_value(), "valid typed fixture did not reopen");
        const auto population = read_compact_int8_population(*opened, read, descriptor, independent, remaining);
        expect(population[0].unit == first.unit && population[1].unit == second.unit, "binding ordinals changed");
        const auto member_block = opened->read_blocks(read, {{CompactBlockFamily::Membership, 0}}, remaining);
        expect(decode_compact_memberships(view(member_block[0]), 2) == std::vector<std::uint32_t>{0, 1},
               "membership did not reopen in numeric order");
        const auto code_block = opened->read_blocks(read, {{CompactBlockFamily::DocumentCode, 0}}, remaining);
        const auto row = compact_int8_code_row(descriptor, 0, view(code_block[0]), 1);
        expect(row.size == compact_int8_dimensions && row.data[1] == 129, "wrong packed code row or stride");
        rejects("incomplete independent", [&] {
            (void)read_compact_int8_population(*opened, read, descriptor, {{first.unit, first}}, remaining);
        });
    }
    auto altered_binding = second;
    ++altered_binding.source.generation;
    auto duplicate_ordinal = rows;
    const auto second_ordinal_offset = 4U + 8U + 3U * 8U + 2U + 13U + 2U + 8U + 8U + 32U;
    expect(duplicate_ordinal.at(second_ordinal_offset + 3) == 1, "fixture did not select second ordinal byte");
    duplicate_ordinal[second_ordinal_offset + 3] = 0;
    auto wrong_descriptor = encoded;
    wrong_descriptor[3] ^= 1;
    for(std::uint64_t id : {2, 3, 4, 5}) {
        const auto mutant = id == 2 ? duplicate_ordinal :
            id == 3 ? encode_compact_bindings(descriptor, 0, {first, altered_binding}) : rows;
        auto shifted_codes = codes;
        if(id == 5) shifted_codes.pop_back();
        publish(context, descriptor, id, mutant, memberships, shifted_codes, id == 4 ? wrong_descriptor : encoded);
        auto read = context->connection()->transaction(TransactionMode::READ_ONLY);
        auto remaining = test_budget;
        const auto opened = store.open_active(read, compact_int8_profile(descriptor), remaining);
        expect(opened && opened->generation() == id, "physical seal unexpectedly refused the semantic mutant");
        if(id == 5) {
            const auto code_block = opened->read_blocks(read, {{CompactBlockFamily::DocumentCode, 0}}, remaining);
            rejects("row geometry", [&] { (void)compact_int8_code_row(descriptor, 0, view(code_block[0]), 1); });
        } else {
            const auto diagnostic = id == 2 ? "misplaced compact binding ordinal" :
                id == 3 ? "does not match the independent canonical population" : "incompatible compact INT8 descriptor";
            rejects(diagnostic, [&] {
                (void)read_compact_int8_population(*opened, read, descriptor, independent, remaining);
            });
        }
    }
    auto duplicate_membership = memberships;
    duplicate_membership.back() = 0;
    rejects("duplicate", [&] { (void)decode_compact_memberships(view(duplicate_membership), 2); });
    std::cout << "experimental compact INT8 typed profile PASS\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
