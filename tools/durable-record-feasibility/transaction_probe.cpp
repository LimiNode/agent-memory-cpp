#include <agent_memory/domain/ByteView.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <mdbx_containers/common.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using agent_memory::ByteBuffer;
using agent_memory::ByteView;

constexpr std::array names{"dr_fixture_meta", "dr_fixture_records", "dr_fixture_receipts"};
constexpr std::array<std::uint8_t, 4> payload{0x00, 0xfd, 0x80, 0x00};
constexpr std::string_view membership = "workflow#1,attempt#1,workflow#2";

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checked(int rc) {
    if (rc != MDBX_SUCCESS) throw std::runtime_error(mdbx_strerror(rc));
}

ByteView ascii(std::string_view value) {
    return {reinterpret_cast<const std::uint8_t*>(value.data()), value.size()};
}

MDBX_val raw(ByteView bytes) {
    MDBX_val value{};
    value.iov_base = const_cast<std::uint8_t*>(bytes.data);
    value.iov_len = bytes.size;
    return value;
}

std::optional<ByteBuffer> get(MDBX_txn* tx, MDBX_dbi db, std::string_view id) {
    auto key = raw(ascii(id));
    MDBX_val value{};
    const int rc = mdbx_get(tx, db, &key, &value);
    if (rc == MDBX_NOTFOUND) return std::nullopt;
    checked(rc);
    if (!value.iov_len) return ByteBuffer{};
    const auto* start = static_cast<const std::uint8_t*>(value.iov_base);
    return ByteBuffer(start, start + value.iov_len);
}

bool matches(const std::optional<ByteBuffer>& found, ByteView expected) {
    return found && *found == ByteBuffer(expected.data, expected.data + expected.size);
}

void put(MDBX_txn* tx, MDBX_dbi db, std::string_view id, ByteView bytes,
         MDBX_put_flags_t flags = MDBX_NOOVERWRITE) {
    auto key = raw(ascii(id));
    auto value = raw(bytes);
    checked(mdbx_put(tx, db, &key, &value, flags));
}

int run(std::string_view mode, const std::filesystem::path& directory, std::string_view batch) {
    const bool init = mode == "init";
    const bool inspect = mode == "inspect";
    require(init || inspect || mode == "before-commit" || mode == "lost-ack" ||
            mode == "append" || mode == "stale-authority", "unknown probe mode");
    require(batch == "a" || batch == "b", "invalid fixture batch");
    const auto dbfile = directory / "fixture.mdbx";
    std::ifstream marker(directory / "record-feasibility.marker");
    std::string label;
    require(static_cast<bool>(std::getline(marker, label)) &&
            label == "agent-memory synthetic record transaction fixture",
            "probe accepts only its isolated fixture directory");
    require(init != std::filesystem::exists(dbfile), "unexpected fixture database state");

    auto context = agent_memory::MdbxStorageContext::open(dbfile.string(), false, 8);
    auto tx = context->connection()->transaction(
        inspect ? mdbxc::TransactionMode::READ_ONLY : mdbxc::TransactionMode::WRITABLE);
    auto* handle = tx.handle();
    std::array<MDBX_dbi, 3> tables{};
    for (std::size_t i = 0; i < names.size(); ++i)
        checked(mdbx_dbi_open(handle, names[i], init ? MDBX_CREATE : MDBX_DB_DEFAULTS, &tables[i]));
    const auto [meta, records, receipts] = tables;
    if (init) {
        put(handle, meta, "marker", ascii("probe-not-a-profile"));
        put(handle, meta, "authority", ascii("1"));
        put(handle, meta, "workflow", ascii("0"));
        put(handle, meta, "attempt", ascii("0"));
        tx.commit();
        return 0;
    }

    require(matches(get(handle, meta, "marker"), ascii("probe-not-a-profile")), "wrong marker");
    const ByteView body{payload.data(), payload.size()};
    if (inspect) {
        const auto a = get(handle, receipts, "a");
        const auto b = get(handle, receipts, "b");
        require(!(a && b), "two batches committed at the same expected heads");
        const bool committed = a || b;
        require(matches(get(handle, meta, "authority"), ascii("1")) &&
                matches(get(handle, meta, "workflow"), ascii(committed ? "2" : "0")) &&
                matches(get(handle, meta, "attempt"), ascii(committed ? "1" : "0")),
                "partial or unexpected head publication");
        for (auto id : {"workflow#1", "attempt#1", "workflow#2"}) {
            const auto v = get(handle, records, id);
            require(committed ? matches(v, body) : !v, "partial or changed record publication");
        }
        require(!committed || matches(a ? a : b, ascii(membership)), "changed batch membership");
        tx.commit();
        std::cout << (a ? "a" : b ? "b" : "empty") << '\n';
        return 0;
    }
    if (get(handle, receipts, batch) ||
        !matches(get(handle, meta, "authority"), ascii(mode == "stale-authority" ? "0" : "1")) ||
        !matches(get(handle, meta, "workflow"), ascii("0")) ||
        !matches(get(handle, meta, "attempt"), ascii("0"))) {
        tx.rollback();
        std::cout << "conflict\n";
        return 0;
    }

    put(handle, records, "workflow#1", body);
    if (mode == "before-commit") std::_Exit(41);
    put(handle, records, "attempt#1", body);
    put(handle, records, "workflow#2", body);
    put(handle, meta, "workflow", ascii("2"), MDBX_UPSERT);
    put(handle, meta, "attempt", ascii("1"), MDBX_UPSERT);
    put(handle, receipts, batch, ascii(membership));
    tx.commit();
    if (mode == "lost-ack") std::_Exit(42);
    std::cout << "committed\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) try {
    require(argc == 4, "usage: probe MODE FIXTURE_DIR BATCH");
    return run(argv[1], argv[2], argv[3]);
} catch (const std::exception& error) {
    std::cerr << "record transaction probe: " << error.what() << '\n';
    return 1;
}
