#include <agent_memory/infrastructure/mdbx/MdbxCompactGenerationInternal.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <mdbx_containers/common.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace agent_memory;
using namespace agent_memory::mdbx_detail;
using mdbxc::TransactionMode;

constexpr char table_name[] = "search_compact_experimental_lifecycle_test";
constexpr auto addresses = std::array<CompactBlockAddress, 4>{{
    {CompactBlockFamily::Route, 0}, {CompactBlockFamily::Membership, 0},
    {CompactBlockFamily::CanonicalBinding, 0}, {CompactBlockFamily::DocumentCode, 0}}};
constexpr std::size_t test_budget = 4096;
const std::vector<CompactBlockAddress> request{addresses.back()};
const CompactBlockLayout layout{{0x42}, {1, 1, 1, 1}};

void expect(bool success, const char* message) {
    if(!success) throw std::runtime_error(message);
}

template<class Fn> void rejects(std::string_view diagnostic, Fn&& fn) {
    try { fn(); }
    catch(const std::exception& error) {
        if(std::string_view(error.what()).find(diagnostic) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected compact generation refusal");
}

struct Sandbox final {
    const std::filesystem::path path = std::filesystem::current_path() /
        ("compact-generation-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Sandbox() { expect(std::filesystem::create_directory(path), "test directory already exists"); }
    ~Sandbox() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
};

void stage(const MdbxCompactGeneration& store, const mdbxc::Transaction& write, std::uint64_t generation,
           std::uint8_t marker, std::size_t count = addresses.size()) {
    store.begin(write, generation, layout);
    for(std::size_t i = 0; i < count; ++i) {
        const ByteBuffer payload{marker, static_cast<std::uint8_t>(i)};
        store.put(write, generation, addresses[i], {payload.data(), payload.size()});
    }
}

std::optional<CompactBlockRead> active(const MdbxCompactGeneration& store, const mdbxc::Transaction& read) {
    auto remaining = test_budget;
    return store.read_active(read, layout.profile, request, remaining);
}

void check_active(const MdbxCompactGeneration& store, const mdbxc::Transaction& read,
                  std::uint64_t generation, std::uint8_t marker) {
    const auto selected = active(store, read);
    expect(selected && selected->generation == generation && selected->blocks == std::vector<ByteBuffer>{{marker, 3}},
           "reader observed unexpected generation or payload");
}

void mutate(const mdbxc::Transaction& write, std::uint8_t generation, std::uint8_t ordinal) {
    MDBX_dbi dbi{};
    expect(mdbx_dbi_open(write.handle(), table_name, MDBX_DB_ACCEDE, &dbi) == MDBX_SUCCESS, "test DBI not found");
    std::array<std::uint8_t, 14> raw_key{1, 0, 0, 0, 0, 0, 0, 0, generation, 4, 0, 0, 0, ordinal};
    std::array<std::uint8_t, 2> raw_value{0xEE, 3};
    const MDBX_val key{raw_key.data(), raw_key.size()};
    MDBX_val value{raw_value.data(), raw_value.size()};
    expect(mdbx_put(write.handle(), dbi, &key, &value, MDBX_UPSERT) == MDBX_SUCCESS, "test mutation failed");
}
} // namespace

int main() try {
    Sandbox sandbox;
    const auto db = (sandbox.path / "compact.mdbx").string();
    {
        const auto context = MdbxStorageContext::open(db, false, 4);
        MdbxCompactGeneration store(context, table_name);
        {
            auto read = context->connection()->transaction(TransactionMode::READ_ONLY);
            expect(!active(store, read), "read created a generation");
        }
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            stage(store, write, 1, 17, addresses.size() - 1);
            write.commit();
        }
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            auto remaining = test_budget;
            rejects("incomplete compact generation", [&] { store.seal_and_activate(write, 1, std::nullopt, remaining); });
        }
        {
            auto read = context->connection()->transaction(TransactionMode::READ_ONLY);
            expect(!active(store, read), "interrupted build advanced the selector");
        }
    }
    {
        const auto context = MdbxStorageContext::open(db, false, 4);
        MdbxCompactGeneration store(context, table_name);
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            const ByteBuffer payload{17, 3};
            store.put(write, 1, addresses.back(), {payload.data(), payload.size()});
            auto remaining = test_budget;
            store.seal_and_activate(write, 1, std::nullopt, remaining);
            expect(remaining == test_budget - 52 - 8, "activation did not account for all rows");
            write.commit();
        }
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            const ByteBuffer payload{17};
            rejects("immutable", [&] { store.put(write, 1, addresses.back(), {payload.data(), payload.size()}); });
        }
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            stage(store, write, 2, 18);
            auto remaining = test_budget;
            store.seal_and_activate(write, 2, 1, remaining);
            rejects("active read-only transaction", [&] { (void)active(store, write); });
            // Deliberately abort after staging the new seal and selector.
        }
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            stage(store, write, 3, 19);
            mutate(write, 3, 1);
            auto remaining = test_budget;
            rejects("extra compact block", [&] { store.seal_and_activate(write, 3, 1, remaining); });
        }
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            stage(store, write, 3, 19);
            write.commit();
        }
        {
            auto pinned = context->connection()->transaction(TransactionMode::READ_ONLY);
            check_active(store, pinned, 1, 17);
            std::size_t reader_budget = 40 + 52 + 4 * 32 + 4;
            auto opened = store.open_active(pinned, layout.profile, reader_budget);
            expect(opened && opened->generation() == 1 && reader_budget == 4,
                   "open must charge the selector and seal once");
            const auto route = opened->read_blocks(pinned, {addresses.front()}, reader_budget);
            expect(route == std::vector<ByteBuffer>{{17, 0}} && reader_budget == 2,
                   "route read recharged metadata or selected wrong bytes");
            std::async(std::launch::async, [&] {
                auto write = context->connection()->transaction(TransactionMode::WRITABLE);
                stage(store, write, 2, 18);
                auto remaining = test_budget;
                store.seal_and_activate(write, 2, 1, remaining);
                expect(remaining == test_budget - 40 - 52 - 8, "replacement did not account for the selector");
                write.commit();
            }).get();
            const auto code = opened->read_blocks(pinned, request, reader_budget);
            expect(code == std::vector<ByteBuffer>{{17, 3}} && reader_budget == 0,
                   "staged reads used another snapshot or recharged metadata");
            pinned.commit();
            rejects("active read-only transaction", [&] { (void)opened->read_blocks(pinned, request, reader_budget); });
            auto current = context->connection()->transaction(TransactionMode::READ_ONLY);
            rejects("original read transaction", [&] { (void)opened->read_blocks(current, request, reader_budget); });
            check_active(store, current, 2, 18);
        }
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            auto remaining = test_budget;
            rejects("selector changed", [&] { store.seal_and_activate(write, 3, 1, remaining); });
            write.commit();
        }
    }
    {
        const auto context = MdbxStorageContext::open(db, false, 4);
        MdbxCompactGeneration store(context, table_name);
        {
            auto read = context->connection()->transaction(TransactionMode::READ_ONLY);
            check_active(store, read, 2, 18);
            auto remaining = test_budget;
            CompactDigest wrong_profile{};
            rejects("incompatible", [&] { (void)store.read_active(read, wrong_profile, request, remaining); });
            const std::vector<CompactBlockAddress> repeated{addresses.back(), addresses.back()};
            remaining = 40 + 52 + 4 * 32 + 4;
            expect(store.read_active(read, layout.profile, repeated, remaining)->blocks.size() == 2 && remaining == 0,
                   "exact aggregate budget did not admit two reads");
            remaining = 40 + 52 + 4 * 32 + 3;
            rejects("byte budget exceeded", [&] { (void)store.read_active(read, layout.profile, repeated, remaining); });
            read.commit();
            rejects("active read-only transaction", [&] { (void)active(store, read); });
        }
        {
            const auto elsewhere = MdbxStorageContext::open((sandbox.path / "elsewhere.mdbx").string(), false, 4);
            auto read = elsewhere->connection()->transaction(TransactionMode::READ_ONLY);
            rejects("different environment", [&] { (void)active(store, read); });
        }
        {
            auto write = context->connection()->transaction(TransactionMode::WRITABLE);
            mutate(write, 2, 0);
            write.commit();
        }
        {
            auto read = context->connection()->transaction(TransactionMode::READ_ONLY);
            rejects("block does not match seal", [&] { (void)active(store, read); });
        }
    }
    std::cout << "experimental compact generation lifecycle PASS\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
