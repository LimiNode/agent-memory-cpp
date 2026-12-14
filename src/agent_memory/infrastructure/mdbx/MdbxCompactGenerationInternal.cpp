#include "MdbxCompactGenerationInternal.hpp"

#include "MdbxStorageContext.hpp"
#include <agent_memory/domain/Sha256.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace agent_memory::mdbx_detail {
namespace {

constexpr std::size_t digest_size = CompactDigest{}.size();
constexpr std::size_t descriptor_size = 4 + digest_size + 4 * sizeof(std::uint32_t);
constexpr std::size_t max_blocks = 4096;
constexpr std::size_t max_block_bytes = 256 * 1024;
constexpr std::uint8_t seal_family = 5;
constexpr char selector_key[] = "\0";
constexpr std::string_view experimental_prefix = "search_compact_experimental_";

void checked(int result, const char* operation) {
    if(result != MDBX_SUCCESS) throw std::runtime_error(std::string(operation) + ": " + mdbx_strerror(result));
}

MDBX_val val(ByteView v) { return {const_cast<std::uint8_t*>(v.data), v.size}; }
ByteView view(const ByteBuffer& v) { return {v.data(), v.size()}; }
ByteView view(std::string_view v) { return {reinterpret_cast<const std::uint8_t*>(v.data()), v.size()}; }

void append_uint(ByteBuffer& out, std::uint64_t number, unsigned width) {
    for(unsigned i = width; i > 0; --i) out.push_back(static_cast<std::uint8_t>(number >> ((i - 1) * 8)));
}

std::uint64_t read_uint(const std::uint8_t* bytes, unsigned width) {
    std::uint64_t result = 0;
    for(unsigned i = 0; i < width; ++i) result = (result << 8) | bytes[i];
    return result;
}

ByteBuffer block_key(std::uint64_t generation, std::uint8_t family, std::uint32_t ordinal = 0) {
    ByteBuffer key{1};
    append_uint(key, generation, 8);
    key.push_back(family);
    append_uint(key, ordinal, 4);
    return key;
}

std::size_t block_count(const CompactBlockLayout& layout) {
    std::size_t total = 0;
    for(auto count : layout.block_counts) {
        if(count == 0 || count > max_blocks - total)
            throw std::runtime_error("invalid compact generation family count");
        total += count;
    }
    return total;
}

ByteBuffer encode_layout(const CompactBlockLayout& layout) {
    static_cast<void>(block_count(layout));
    ByteBuffer out{'A', 'M', 'C', '1'};
    out.insert(out.end(), layout.profile.begin(), layout.profile.end());
    for(auto count : layout.block_counts) append_uint(out, count, 4);
    return out;
}

CompactBlockLayout decode_layout(ByteView value) {
    constexpr std::array<std::uint8_t, 4> magic{'A', 'M', 'C', '1'};
    if(value.size < descriptor_size || !std::equal(magic.begin(), magic.end(), value.data))
        throw std::runtime_error("invalid compact generation descriptor");
    CompactBlockLayout layout{};
    std::copy_n(value.data + magic.size(), digest_size, layout.profile.begin());
    for(std::size_t i = 0; i < layout.block_counts.size(); ++i)
        layout.block_counts[i] = static_cast<std::uint32_t>(read_uint(value.data + 4 + digest_size + 4 * i, 4));
    static_cast<void>(block_count(layout));
    return layout;
}

std::size_t block_index(const CompactBlockLayout& layout, CompactBlockAddress address) {
    const auto family = static_cast<std::size_t>(address.family);
    if(family == 0 || family > layout.block_counts.size() || address.ordinal >= layout.block_counts[family - 1])
        throw std::runtime_error("invalid compact block address");
    std::size_t index = address.ordinal;
    for(std::size_t i = 0; i + 1 < family; ++i) index += layout.block_counts[i];
    return index;
}

std::optional<MDBX_dbi> table(const MdbxStorageContext& context, const std::string& name,
                              const mdbxc::Transaction& txn, bool create = false) {
    auto* handle = txn.handle();
    if(!handle || mdbx_txn_env(handle) != context.connection()->env_handle())
        throw std::invalid_argument("compact transaction belongs to a different environment");
    MDBX_dbi dbi{};
    int rc = mdbx_dbi_open(handle, name.c_str(), create ? MDBX_CREATE : MDBX_DB_ACCEDE, &dbi);
    if(!create && rc == MDBX_NOTFOUND) return std::nullopt;
    checked(rc, "open compact generation DBI");
    unsigned flags = 0;
    checked(mdbx_dbi_flags(handle, dbi, &flags), "check compact generation DBI");
    if(flags != 0) throw std::runtime_error("compact generation DBI requires bytewise unique keys");
    return dbi;
}

std::optional<ByteView> lookup(const mdbxc::Transaction& txn, MDBX_dbi dbi, ByteView key) {
    const auto k = val(key);
    MDBX_val value{};
    const int rc = mdbx_get(txn.handle(), dbi, &k, &value);
    if(rc == MDBX_NOTFOUND) return std::nullopt;
    checked(rc, "read compact record");
    return ByteView{static_cast<const std::uint8_t*>(value.iov_base), value.iov_len};
}

std::uint64_t selector_generation(ByteView selector) {
    if(selector.size != 8 + digest_size) throw std::runtime_error("invalid compact selector");
    const auto generation = read_uint(selector.data, 8);
    if(!generation) throw std::runtime_error("invalid selected compact generation");
    return generation;
}

ByteView charge(ByteView value, std::size_t maximum, std::size_t& bytes_remaining) {
    if(!value.size || value.size > maximum)
        throw std::runtime_error("missing or oversized compact record");
    if(value.size > bytes_remaining) throw CompactByteBudgetExceeded{};
    bytes_remaining -= value.size;
    return value;
}

ByteView required(const mdbxc::Transaction& txn, MDBX_dbi dbi, ByteView key,
                  std::size_t maximum, std::size_t& bytes_remaining) {
    return charge(lookup(txn, dbi, key).value_or(ByteView{}), maximum, bytes_remaining);
}

void write_record(const mdbxc::Transaction& txn, MDBX_dbi dbi, ByteView key, ByteView value,
                  MDBX_put_flags_t flags = MDBX_NOOVERWRITE) {
    const auto k = val(key);
    auto v = val(value);
    checked(mdbx_put(txn.handle(), dbi, &k, &v, flags), "write compact record");
}

CompactDigest bound_digest(ByteView key, ByteView payload) {
    Sha256Accumulator hash;
    hash.update({reinterpret_cast<const char*>(key.data), key.size});
    hash.update({reinterpret_cast<const char*>(payload.data), payload.size});
    return hash.finish();
}

MDBX_dbi open_existing(const MdbxStorageContext& context, const std::string& name,
                       const mdbxc::Transaction& write) {
    auto dbi = table(context, name, write);
    if(!dbi) throw std::runtime_error("missing compact generation DBI");
    return *dbi;
}

void require_unsealed(const mdbxc::Transaction& txn, MDBX_dbi dbi, std::uint64_t generation) {
    if(lookup(txn, dbi, view(block_key(generation, seal_family))))
        throw std::runtime_error("sealed compact generation is immutable");
}

} // namespace

MdbxCompactGeneration::MdbxCompactGeneration(std::shared_ptr<MdbxStorageContext> context, std::string name)
    : m_context(std::move(context)), m_name(std::move(name)) {
    if(!m_context || m_name.size() <= experimental_prefix.size() || m_name.size() > 96 ||
       m_name.compare(0, experimental_prefix.size(), experimental_prefix) != 0 ||
       m_name.find('\0') != std::string::npos)
        throw std::invalid_argument("invalid experimental compact DBI");
}

bool MdbxCompactGeneration::matches_index(const MdbxStorageContext& context, const std::string& name) const noexcept {
    return m_context.get() == &context && m_name == name;
}

void MdbxCompactGeneration::begin(const mdbxc::Transaction& write, std::uint64_t generation,
                                 const CompactBlockLayout& layout) const {
    if(!generation) throw std::invalid_argument("invalid compact generation ID");
    const auto descriptor = encode_layout(layout);
    const auto dbi = *table(*m_context, m_name, write, true);
    write_record(write, dbi, view(block_key(generation, 0)), view(descriptor));
}

void MdbxCompactGeneration::put(const mdbxc::Transaction& write, std::uint64_t generation,
                               CompactBlockAddress address, ByteView payload) const {
    if(!payload.data || !payload.size || payload.size > max_block_bytes)
        throw std::invalid_argument("invalid compact block size");
    const auto dbi = open_existing(*m_context, m_name, write);
    require_unsealed(write, dbi, generation);
    std::size_t descriptor_budget = descriptor_size;
    const auto descriptor = required(write, dbi, view(block_key(generation, 0)), descriptor_size, descriptor_budget);
    static_cast<void>(block_index(decode_layout(descriptor), address));
    const auto key = block_key(generation, static_cast<std::uint8_t>(address.family), address.ordinal);
    write_record(write, dbi, view(key), payload);
}

void MdbxCompactGeneration::seal_and_activate(const mdbxc::Transaction& write, std::uint64_t generation,
                                             std::optional<std::uint64_t> expected_active,
                                             std::size_t& bytes_remaining) const {
    const auto dbi = open_existing(*m_context, m_name, write);
    const auto selector_address = view(std::string_view(selector_key, 1));
    const auto active = lookup(write, dbi, selector_address);
    const auto observed = active ? std::optional<std::uint64_t>{selector_generation(
        charge(*active, 8 + digest_size, bytes_remaining))} : std::nullopt;
    if(observed != expected_active) throw std::runtime_error("compact activation selector changed");
    require_unsealed(write, dbi, generation);
    const auto descriptor = required(write, dbi, view(block_key(generation, 0)), descriptor_size, bytes_remaining);
    const auto layout = decode_layout(descriptor);
    ByteBuffer seal(descriptor.data, descriptor.data + descriptor.size);
    seal.reserve(descriptor_size + block_count(layout) * digest_size);
    MDBX_cursor* opened = nullptr;
    checked(mdbx_cursor_open(write.handle(), dbi, &opened), "open compact block cursor");
    const std::unique_ptr<MDBX_cursor, decltype(&mdbx_cursor_close)> cursor(opened, &mdbx_cursor_close);
    const auto descriptor_key = block_key(generation, 0);
    auto physical_key = val({descriptor_key.data(), 9});
    MDBX_val physical_value{};
    checked(mdbx_cursor_get(cursor.get(), &physical_key, &physical_value, MDBX_SET_RANGE), "seek compact descriptor");
    if(physical_key.iov_len != descriptor_key.size() ||
       !std::equal(descriptor_key.begin(), descriptor_key.end(),
                   static_cast<const std::uint8_t*>(physical_key.iov_base)))
        throw std::runtime_error("unexpected record before compact descriptor");
    for(std::size_t i = 0; i < layout.block_counts.size(); ++i) {
        for(std::uint32_t ordinal = 0; ordinal < layout.block_counts[i]; ++ordinal) {
            const auto key = block_key(generation, static_cast<std::uint8_t>(i + 1), ordinal);
            const auto rc = mdbx_cursor_get(cursor.get(), &physical_key, &physical_value, MDBX_NEXT);
            if(rc == MDBX_NOTFOUND) throw std::runtime_error("incomplete compact generation");
            checked(rc, "advance compact block cursor");
            if(physical_key.iov_len != key.size() ||
               !std::equal(key.begin(), key.end(), static_cast<const std::uint8_t*>(physical_key.iov_base)))
                throw std::runtime_error("unexpected or missing compact block");
            const auto payload = charge({static_cast<const std::uint8_t*>(physical_value.iov_base),
                                         physical_value.iov_len}, max_block_bytes, bytes_remaining);
            const auto digest = bound_digest(view(key), payload);
            seal.insert(seal.end(), digest.begin(), digest.end());
        }
    }
    const auto next = mdbx_cursor_get(cursor.get(), &physical_key, &physical_value, MDBX_NEXT);
    if(next != MDBX_NOTFOUND) {
        checked(next, "check compact generation boundary");
        if(physical_key.iov_len >= 9 &&
           std::equal(descriptor_key.begin(), descriptor_key.begin() + 9,
                      static_cast<const std::uint8_t*>(physical_key.iov_base)))
            throw std::runtime_error("extra compact block");
    }
    const auto key = block_key(generation, seal_family);
    const auto digest = bound_digest(view(key), view(seal));
    ByteBuffer selector;
    append_uint(selector, generation, 8);
    selector.insert(selector.end(), digest.begin(), digest.end());
    write_record(write, dbi, view(key), view(seal));
    write_record(write, dbi, selector_address, view(selector), MDBX_UPSERT);
}

namespace {
MDBX_txn* require_read(const mdbxc::Transaction& read) {
    const auto handle = read.handle();
    const auto flags = handle ? mdbx_txn_flags(handle) : MDBX_TXN_INVALID;
    if(flags == MDBX_TXN_INVALID || (flags & MDBX_TXN_BLOCKED) != 0 || (flags & MDBX_TXN_RDONLY) == 0 ||
       mdbx_txn_id(handle) == 0)
        throw std::invalid_argument("compact read requires an active read-only transaction");
    return handle;
}
} // namespace

std::optional<MdbxCompactGeneration::ActiveRead> MdbxCompactGeneration::open_active(
    const mdbxc::Transaction& read, const CompactDigest& expected_profile, std::size_t& bytes_remaining) const {
    const auto handle = require_read(read);
    const auto dbi = table(*m_context, m_name, read);
    if(!dbi) return std::nullopt;
    const auto selector_key_view = view(std::string_view(selector_key, 1));
    const auto selected = lookup(read, *dbi, selector_key_view);
    if(!selected) return std::nullopt;
    const auto selector = charge(*selected, 8 + digest_size, bytes_remaining);
    const auto generation = selector_generation(selector);
    const auto key = block_key(generation, seal_family);
    const auto seal = required(read, *dbi, view(key), descriptor_size + max_blocks * digest_size, bytes_remaining);
    const auto digest = bound_digest(view(key), seal);
    if(!std::equal(digest.begin(), digest.end(), selector.data + 8))
        throw std::runtime_error("compact seal does not match selector");
    const auto layout = decode_layout(seal);
    if(layout.profile != expected_profile || seal.size != descriptor_size + block_count(layout) * digest_size)
        throw std::runtime_error("incompatible compact generation");
    return ActiveRead{m_context, handle, mdbx_txn_id(handle), *dbi, generation, layout, digest, seal};
}

MdbxCompactGeneration::ActiveRead::ActiveRead(std::shared_ptr<MdbxStorageContext> context, const void* handle,
                                             std::uint64_t snapshot, std::uint32_t dbi, std::uint64_t generation,
                                             const CompactBlockLayout& layout, const CompactDigest& seal_digest,
                                             ByteView seal)
    : m_context(std::move(context)), m_handle(handle), m_snapshot(snapshot), m_dbi(dbi), m_generation(generation),
      m_layout(layout), m_seal_digest(seal_digest), m_seal(seal.data, seal.data + seal.size) {}

std::vector<ByteBuffer> MdbxCompactGeneration::ActiveRead::read_blocks(
    const mdbxc::Transaction& read, const std::vector<CompactBlockAddress>& addresses,
    std::size_t& bytes_remaining) const {
    const auto handle = require_read(read);
    if(!m_context || handle != m_handle || mdbx_txn_env(handle) != m_context->connection()->env_handle() ||
       mdbx_txn_id(handle) != m_snapshot)
        throw std::invalid_argument("compact reader requires its original read transaction");
    if(addresses.size() > max_blocks) throw std::invalid_argument("too many compact block addresses");
    std::vector<ByteBuffer> result;
    result.reserve(addresses.size());
    for(const auto address : addresses) {
        const auto index = block_index(m_layout, address);
        const auto address_key = block_key(m_generation, static_cast<std::uint8_t>(address.family), address.ordinal);
        const auto payload = required(read, m_dbi, view(address_key), max_block_bytes, bytes_remaining);
        const auto block_digest = bound_digest(view(address_key), payload);
        if(!std::equal(block_digest.begin(), block_digest.end(), m_seal.data() + descriptor_size + index * digest_size))
            throw std::runtime_error("compact block does not match seal");
        result.emplace_back(payload.data, payload.data + payload.size);
    }
    return result;
}

std::optional<CompactBlockRead> MdbxCompactGeneration::read_active(
    const mdbxc::Transaction& read, const CompactDigest& expected_profile,
    const std::vector<CompactBlockAddress>& addresses, std::size_t& bytes_remaining) const {
    if(addresses.size() > max_blocks) throw std::invalid_argument("too many compact block addresses");
    const auto opened = open_active(read, expected_profile, bytes_remaining);
    if(!opened) return std::nullopt;
    return CompactBlockRead{opened->generation(), opened->read_blocks(read, addresses, bytes_remaining)};
}

} // namespace agent_memory::mdbx_detail
