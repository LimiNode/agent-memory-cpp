#include "MdbxCompactInt8Internal.hpp"

#include <agent_memory/domain/Sha256.hpp>

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>
#include <string_view>

namespace agent_memory::mdbx_detail {
namespace {

constexpr std::size_t max_field = 256;
constexpr std::string_view identity = "am-compact-int8-384-original-k1-k16-max-cosine-v1";

[[noreturn]] void reject(const char* diagnostic) { throw std::invalid_argument(diagnostic); }

ByteView view(const ByteBuffer& bytes) { return {bytes.data(), bytes.size()}; }

void number(ByteBuffer& out, std::uint64_t value, unsigned width) {
    for(unsigned i = width; i > 0; --i) out.push_back(static_cast<std::uint8_t>(value >> ((i - 1) * 8)));
}

void field(ByteBuffer& out, std::string_view str) {
    if(str.empty() || str.size() > max_field) reject("invalid compact identity field length");
    number(out, str.size(), 2);
    out.insert(out.end(), str.begin(), str.end());
}

class BindingReader final {
public:
    explicit BindingReader(ByteView bytes) : m_bytes(bytes) {
        if(!bytes.data) reject("missing compact binding payload");
    }
    const std::uint8_t* take(std::size_t count) {
        if(count > m_bytes.size - m_offset) reject("truncated compact typed block");
        const auto* start = m_bytes.data + m_offset;
        m_offset += count;
        return start;
    }
    std::uint64_t number(unsigned width) {
        const auto* start = take(width);
        std::uint64_t value = 0;
        for(unsigned i = 0; i < width; ++i) value = (value << 8) | start[i];
        return value;
    }
    std::string field() {
        const auto count = number(2);
        if(!count || count > max_field) reject("invalid compact identity field length");
        return {reinterpret_cast<const char*>(take(static_cast<std::size_t>(count))), static_cast<std::size_t>(count)};
    }
    void finish() const { if(m_offset != m_bytes.size) reject("extra compact typed bytes"); }
private:
    ByteView m_bytes;
    std::size_t m_offset = 0;
};

void check_binding(const CompactCanonicalBinding& row) {
    if(row.unit.empty() || !is_valid_projection_version(row.projection) || row.source.resource_id.empty() ||
       row.source.generation == 0 || !is_valid_resource_body_digest(row.source.body_digest))
        reject("invalid compact canonical binding");
}

bool same_binding(const CompactCanonicalBinding& a, const CompactCanonicalBinding& b) {
    return a.unit == b.unit && a.projection.unit_revision_at_build == b.projection.unit_revision_at_build &&
           a.projection.projection_revision == b.projection.projection_revision &&
           a.projection.derivation_generation == b.projection.derivation_generation &&
           a.projection.derivation_fingerprint == b.projection.derivation_fingerprint &&
           a.source.resource_id == b.source.resource_id && a.source.generation == b.source.generation &&
           a.source.body_digest.algorithm == b.source.body_digest.algorithm && a.source.body_digest.bytes == b.source.body_digest.bytes;
}

std::uint32_t block_rows(const CompactInt8Descriptor& descriptor, std::uint32_t block) {
    if(block >= compact_int8_block_count(descriptor)) reject("compact block ordinal outside profile");
    return std::min(compact_int8_rows_per_block, descriptor.documents - block * compact_int8_rows_per_block);
}

void check_membership_ordinal(std::uint32_t value, std::uint32_t previous, bool first, std::uint32_t documents) {
    if(value >= documents || (!first && value <= previous)) reject("unsorted, duplicate, or out-of-range compact member");
}

} // namespace

std::uint32_t compact_int8_block_count(const CompactInt8Descriptor& descriptor) {
    if(descriptor.documents == 0 || descriptor.documents > compact_int8_max_rows)
        reject("invalid compact document count");
    return (descriptor.documents + compact_int8_rows_per_block - 1) / compact_int8_rows_per_block;
}

ByteBuffer encode_compact_int8_descriptor(const CompactInt8Descriptor& descriptor) {
    static_cast<void>(compact_int8_block_count(descriptor));
    if(descriptor.routing_identity == CompactDigest{}) reject("missing compact routing identity");
    ByteBuffer out;
    field(out, identity);
    field(out, descriptor.scope.value());
    field(out, descriptor.model);
    field(out, descriptor.recipe);
    out.insert(out.end(), descriptor.routing_identity.begin(), descriptor.routing_identity.end());
    number(out, descriptor.documents, 4);
    number(out, compact_int8_dimensions, 4);
    number(out, compact_int8_rows_per_block, 4);
    if(descriptor.thq) {
        if(descriptor.thq->transform == CompactDigest{} || descriptor.thq->threshold_and_transform == CompactDigest{})
            reject("missing compact THQ profile identity");
        field(out, "thq4-interval-adc-side-blocks-v1");
        out.insert(out.end(), descriptor.thq->transform.begin(), descriptor.thq->transform.end());
        out.insert(out.end(), descriptor.thq->threshold_and_transform.begin(), descriptor.thq->threshold_and_transform.end());
    }
    return out;
}

CompactDigest compact_int8_profile(const CompactInt8Descriptor& descriptor) {
    const auto bytes = encode_compact_int8_descriptor(descriptor);
    return sha256({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
}

ByteBuffer encode_compact_bindings(const CompactInt8Descriptor& descriptor, std::uint32_t block,
                                   const std::vector<CompactCanonicalBinding>& rows) {
    if(rows.size() != block_rows(descriptor, block)) reject("wrong compact binding row count");
    ByteBuffer out;
    auto ordinal = block * compact_int8_rows_per_block;
    for(const auto& row : rows) {
        check_binding(row);
        number(out, ordinal++, 4);
        number(out, row.unit.value(), 8);
        number(out, row.projection.unit_revision_at_build, 8);
        number(out, row.projection.projection_revision, 8);
        number(out, row.projection.derivation_generation, 8);
        field(out, row.projection.derivation_fingerprint);
        field(out, row.source.resource_id.value());
        number(out, row.source.generation, 8);
        out.insert(out.end(), row.source.body_digest.bytes.begin(), row.source.body_digest.bytes.end());
    }
    return out;
}

std::vector<CompactCanonicalBinding> read_compact_int8_population(
    const MdbxCompactGeneration::ActiveRead& opened, const mdbxc::Transaction& read,
    const CompactInt8Descriptor& descriptor, const CompactCanonicalPopulation& expected,
    std::size_t& bytes_remaining) {
    const auto blocks = compact_int8_block_count(descriptor);
    const auto& layout = opened.layout();
    if(layout.profile != compact_int8_profile(descriptor) ||
       layout.block_counts[2] != blocks || layout.block_counts[3] != blocks * (descriptor.thq ? 2 : 1))
        reject("incompatible compact INT8 profile or block geometry");
    if(expected.size() != descriptor.documents) reject("incomplete independent compact population");
    const auto descriptor_rows = opened.read_blocks(read, {{CompactBlockFamily::Route, 0}}, bytes_remaining);
    if(descriptor_rows[0] != encode_compact_int8_descriptor(descriptor)) reject("incompatible compact INT8 descriptor");

    std::set<KnowledgeUnitId> seen;
    std::vector<CompactCanonicalBinding> result;
    result.reserve(descriptor.documents);
    for(std::uint32_t block = 0; block < blocks; ++block) {
        const auto rows = opened.read_blocks(read, {{CompactBlockFamily::CanonicalBinding, block}}, bytes_remaining);
        BindingReader reader(view(rows[0]));
        for(std::uint32_t offset = 0; offset < block_rows(descriptor, block); ++offset) {
            if(reader.number(4) != result.size()) reject("duplicate or misplaced compact binding ordinal");
            CompactCanonicalBinding row{};
            row.unit = KnowledgeUnitId{reader.number(8)};
            row.projection = {reader.number(8), reader.number(8), reader.number(8), reader.field()};
            row.source.resource_id = ResourceId{reader.field()};
            row.source.generation = reader.number(8);
            const auto* digest = reader.take(row.source.body_digest.bytes.size());
            std::copy_n(digest, row.source.body_digest.bytes.size(), row.source.body_digest.bytes.begin());
            check_binding(row);
            const auto match = expected.find(row.unit);
            if(!seen.insert(row.unit).second || match == expected.end() || !same_binding(row, match->second))
                reject("compact binding does not match the independent canonical population");
            result.push_back(std::move(row));
        }
        reader.finish();
    }
    return result;
}

ByteBuffer encode_compact_memberships(const std::vector<std::uint32_t>& ordinals, std::uint32_t documents) {
    if(documents == 0 || documents > compact_int8_max_rows || ordinals.empty() || ordinals.size() > documents)
        reject("invalid compact membership geometry");
    ByteBuffer out;
    out.reserve(4 * ordinals.size());
    std::uint32_t previous = 0;
    for(const auto value : ordinals) {
        check_membership_ordinal(value, previous, out.empty(), documents);
        number(out, value, 4);
        previous = value;
    }
    return out;
}

std::vector<std::uint32_t> decode_compact_memberships(ByteView data, std::uint32_t documents) {
    if(documents == 0 || documents > compact_int8_max_rows || !data.size || data.size % 4 || data.size / 4 > documents)
        reject("invalid compact membership geometry");
    BindingReader reader(data);
    std::vector<std::uint32_t> result;
    result.reserve(data.size / 4);
    for(std::size_t i = 0; i < data.size / 4; ++i) {
        const auto value = static_cast<std::uint32_t>(reader.number(4));
        check_membership_ordinal(value, result.empty() ? 0 : result.back(), result.empty(), documents);
        result.push_back(value);
    }
    return result;
}

ByteView compact_int8_code_row(const CompactInt8Descriptor& descriptor, std::uint32_t block,
                               ByteView codes, std::uint32_t ordinal) {
    const auto rows = block_rows(descriptor, block);
    if(!codes.data || codes.size != rows * compact_int8_dimensions ||
       ordinal / compact_int8_rows_per_block != block || ordinal >= descriptor.documents)
        reject("invalid compact INT8 row geometry");
    const auto* row = codes.data + (ordinal % compact_int8_rows_per_block) * compact_int8_dimensions;
    if(std::all_of(row, row + compact_int8_dimensions, [](auto v) { return v == 0; }) ||
       std::find(row, row + compact_int8_dimensions, 128) != row + compact_int8_dimensions)
        reject("invalid symmetric INT8 code");
    return {row, compact_int8_dimensions};
}

} // namespace agent_memory::mdbx_detail
