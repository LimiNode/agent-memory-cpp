#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <agent_memory/domain/Sha256.hpp>
#include <mdbx_containers/common.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void checked(int code) { if(code != MDBX_SUCCESS) throw std::runtime_error(mdbx_strerror(code)); }
void number(agent_memory::Sha256Accumulator& hash, std::uint64_t value) {
    std::array<char, 8> bytes{};
    for(unsigned i = 0; i < bytes.size(); ++i) bytes[7 - i] = static_cast<char>(value >> (8 * i));
    hash.update({bytes.data(), bytes.size()});
}
void blob(agent_memory::Sha256Accumulator& hash, const MDBX_val& value) {
    number(hash, value.iov_len);
    if(value.iov_len) hash.update({static_cast<const char*>(value.iov_base), value.iov_len});
}
struct Cursor final {
    MDBX_cursor* value = nullptr;
    Cursor(MDBX_txn* txn, MDBX_dbi table) { checked(mdbx_cursor_open(txn, table, &value)); }
    ~Cursor() { mdbx_cursor_close(value); }
};
}
int main(int argc, char** argv) {
    try {
        if(argc != 2) throw std::runtime_error("usage: canonical-fingerprint DB");
        if(!std::filesystem::is_regular_file(argv[1])) throw std::runtime_error("existing database required");
        mdbxc::Config config;
        config.pathname = argv[1]; config.no_subdir = true; config.relative_to_exe = false;
        config.max_dbs = 96; config.size_upper = 256ULL * 1024 * 1024; config.growth_step = 1024 * 1024;
        config.sync_durable = true; config.writemap_mode = false;
        auto context = agent_memory::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        agent_memory::Sha256Accumulator hash;
        std::uint64_t rows = 0, raw_bytes = 0, live_bytes = 0;
        for(const auto* name : {"agent_memory_conversation_meta_v1", "agent_memory_conversation_events_v1",
            "agent_memory_conversation_sources_v1"}) {
            const std::string table_name{name}; number(hash, table_name.size()); hash.update(table_name);
            MDBX_dbi table{}; checked(mdbx_dbi_open(txn.handle(), name, MDBX_DB_DEFAULTS, &table));
            MDBX_stat stat{}; checked(mdbx_dbi_stat(txn.handle(), table, &stat, sizeof(stat)));
            live_bytes += (stat.ms_branch_pages + stat.ms_leaf_pages + stat.ms_overflow_pages) * stat.ms_psize;
            Cursor cursor(txn.handle(), table); MDBX_val k{}, value{};
            auto code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_FIRST);
            while(code == MDBX_SUCCESS) {
                blob(hash, k); blob(hash, value); ++rows; raw_bytes += k.iov_len + value.iov_len;
                code = mdbx_cursor_get(cursor.value, &k, &value, MDBX_NEXT);
            }
            if(code != MDBX_NOTFOUND) checked(code);
        }
        static constexpr char digits[] = "0123456789abcdef";
        std::cout << "{\"canonical_rows\":" << rows << ",\"canonical_raw_bytes\":" << raw_bytes
            << ",\"canonical_live_page_bytes\":" << live_bytes << ",\"fingerprint_sha256\":\"";
        for(const auto byte : hash.finish()) std::cout << digits[byte >> 4] << digits[byte & 15];
        std::cout << "\"}\n";
    } catch(const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
