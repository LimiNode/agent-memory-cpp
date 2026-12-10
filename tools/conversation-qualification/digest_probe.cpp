#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
#include <cpuid.h>
#endif

namespace am = agent_memory;
namespace cd = am::detail::conversation_durable;
namespace {
am::ByteView view(const am::ByteBuffer& bytes) { return {bytes.data(), bytes.size()}; }
am::ByteView view(const MDBX_val& bytes) { return {static_cast<const std::uint8_t*>(bytes.iov_base), bytes.iov_len}; }
void checked(int code) { if(code != MDBX_SUCCESS) throw std::runtime_error(mdbx_strerror(code)); }
bool sha_instructions() {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    int maximum[4]{}; __cpuidex(maximum, 0, 0);
    if(maximum[0] < 7) return false;
    int features[4]{}; __cpuidex(features, 7, 0);
    return (static_cast<unsigned>(features[1]) & (1U << 29)) != 0;
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
    unsigned a = 0, b = 0, c = 0, d = 0;
    return __get_cpuid_count(7, 0, &a, &b, &c, &d) && (b & (1U << 29));
#else
    return false;
#endif
}
struct PhysicalRow final { am::ByteBuffer key, value; };
std::vector<PhysicalRow> rows(MDBX_txn* txn, MDBX_dbi dbi) {
    MDBX_cursor* cursor = nullptr;
    checked(mdbx_cursor_open(txn, dbi, &cursor));
    struct Close final { MDBX_cursor* cursor; ~Close() { mdbx_cursor_close(cursor); } } close{cursor};
    MDBX_val key{}, value{};
    std::vector<PhysicalRow> result;
    std::size_t total = 0;
    auto code = mdbx_cursor_get(cursor, &key, &value, MDBX_FIRST);
    while(code == MDBX_SUCCESS && result.size() < 128) {
        if(key.iov_len + value.iov_len > 1024U * 1024U - total) break;
        total += key.iov_len + value.iov_len;
        const auto k = view(key), v = view(value);
        result.push_back({am::ByteBuffer(k.data, k.data + k.size), am::ByteBuffer(v.data, v.data + v.size)});
        code = mdbx_cursor_get(cursor, &key, &value, MDBX_NEXT);
    }
    if(code != MDBX_SUCCESS && code != MDBX_NOTFOUND) checked(code);
    if(result.empty()) throw std::runtime_error("empty digest fixture");
    return result;
}
volatile std::uint64_t sink = 0;
template<typename Function>
double elapsed(Function function) {
    const auto start = std::chrono::steady_clock::now();
    for(unsigned repeat = 0; repeat < 100; ++repeat) function();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
} // namespace

int main(int argc, char** argv) {
    try {
        if(argc != 2) throw std::runtime_error("usage: conversation-digest-probe VERIFIED_DB");
        mdbxc::Config config;
        config.pathname = argv[1]; config.no_subdir = true; config.relative_to_exe = false;
        config.max_dbs = 96; config.size_upper = 256U * 1024U * 1024U; config.growth_step = 1024U * 1024U;
        auto context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        MDBX_dbi meta{}, events{}, sources{};
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_meta_v1", MDBX_DB_ACCEDE, &meta));
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_events_v1", MDBX_DB_ACCEDE, &events));
        checked(mdbx_dbi_open(txn.handle(), "agent_memory_conversation_sources_v1", MDBX_DB_ACCEDE, &sources));
        auto key = cd::encode_profile_key();
        MDBX_val k{key.data(), key.size()}, raw{};
        checked(mdbx_get(txn.handle(), meta, &k, &raw));
        const auto profile = cd::decode_profile_value(view(raw));
        const auto event_rows = rows(txn.handle(), events);
        const auto source_rows = rows(txn.handle(), sources);
        std::vector<am::ByteBuffer> logical_keys;
        for(const auto& row : source_rows) logical_keys.push_back(cd::decode_source_row(cd::unwrap_value(profile,
            cd::TableKind::Sources, view(row.key), view(row.value))).key);
        const auto prefix = cd::value_digest_prefix(profile, cd::TableKind::Events);
        const auto full_ms = elapsed([&] {
            for(const auto& row : event_rows) sink += cd::unwrap_value(profile, cd::TableKind::Events,
                view(row.key), view(row.value)).size;
        });
        const auto prefix_ms = elapsed([&] {
            for(const auto& row : event_rows) sink += cd::unwrap_value(profile, cd::TableKind::Events,
                view(row.key), view(row.value), cd::kMaxPhysicalBytes, nullptr, &prefix).size;
        });
        std::size_t source_bytes = 0;
        for(const auto& logical : logical_keys) source_bytes += logical.size();
        const auto source_ms = elapsed([&] {
            for(const auto& logical : logical_keys) sink += cd::source_digest(view(logical))[0];
        });
        std::cout << "{\"event_rows\":" << event_rows.size() << ",\"source_rows\":" << logical_keys.size()
            << ",\"repeats\":100,\"source_bytes_per_repeat\":" << source_bytes
            << ",\"value_unwrap_full_ms\":" << full_ms << ",\"value_unwrap_prefix_ms\":" << prefix_ms
            << ",\"source_digest_ms\":" << source_ms << ",\"native_cpuid_sha\":" << sha_instructions()
            << ",\"sink\":" << sink << "}\n";
    } catch(const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
