#include "MdbxExactIndexGenerationStoreInternal.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include "MdbxKnowledgeUnitStore.hpp"
#include "MdbxProjectionStore.hpp"
#include "MdbxResourceManifestStorage.hpp"
#include <agent_memory/domain/Sha256.hpp>
#include <agent_memory/retrieval/ProjectionAwareLexicalRetriever.hpp>
#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

namespace agent_memory {
namespace {
using Failure = IndexGenerationFailure;
constexpr std::size_t max_binding_bytes = 65536;
constexpr std::size_t max_generation_rows = 1024;
constexpr std::size_t max_generation_id_bytes = 128;
constexpr std::size_t max_space_text_bytes = 256;
constexpr std::size_t max_profile_text_bytes = 64;
// V1 fixed-width counters and fingerprint fields bound every mapped value.
constexpr std::size_t max_descriptor_bytes = 10 * 8 + 3 * max_space_text_bytes + 3 * max_profile_text_bytes;
constexpr std::size_t progress_bytes = 2 * 8;
constexpr std::size_t completion_bytes = 2 * 8 + 2 * (8 + 32);
[[noreturn]] void fail(Failure code, const char* message) { throw IndexGenerationError(code, message); }

template<class Value> Value require_generation_value(std::optional<Value> value) {
    if(!value) fail(Failure::Incomplete, "missing generation row");
    return std::move(*value);
}

// Captured native values are only consumed within this read transaction.
// Successful reads charge the same aggregate budget, including the selector.
class BoundedGenerationRead final {
public:
    BoundedGenerationRead(MDBX_txn* transaction, const std::string& dbi_name, std::size_t limit)
        : m_transaction(transaction), m_limit(limit) {
        mdbxc::check_mdbx(mdbx_dbi_open(m_transaction, dbi_name.c_str(), MDBX_DB_DEFAULTS, &m_dbi),
                          "open exact index generation read table");
    }

    std::optional<std::string_view> operator()(const std::string& key, std::size_t max_value_bytes) {
        mdbxc::SerializeScratch scratch;
        const auto persisted_key = mdbxc::serialize_key(key, scratch);
        MDBX_val value{};
        const auto status = mdbx_get(m_transaction, m_dbi, &persisted_key, &value);
        if(status == MDBX_NOTFOUND) return std::nullopt;
        mdbxc::check_mdbx(status, "read exact index generation value");
        if(value.iov_len > m_limit - m_charged) {
            throw MdbxExactDotReadBudgetExceeded("exact dot capture exceeds its generation byte budget");
        }
        if(value.iov_len == 0 || value.iov_len > max_value_bytes) {
            fail(Failure::Corrupt, "invalid persisted exact generation value size");
        }
        m_charged += value.iov_len;
        return std::string_view{static_cast<const char*>(value.iov_base), value.iov_len};
    }

    [[nodiscard]] std::size_t charged() const noexcept { return m_charged; }
private:
    MDBX_txn* m_transaction;
    MDBX_dbi m_dbi{};
    std::size_t m_limit;
    std::size_t m_charged = 0;
};

// This small fixed-width codec is private to schema v1. Every variable field
// is length framed, every decode is bounded, and floats retain IEEE FP32 bits.
void number(std::string& out, std::uint64_t value) {
    for(unsigned i = 0; i < 8; ++i) out.push_back(static_cast<char>((value >> (i * 8U)) & 255U));
}
void field(std::string& out, std::string_view value) { number(out, value.size()); out += value; }
template<std::size_t N> std::string bytes(const std::array<std::uint8_t, N>& value) {
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}
std::string digest(const std::string& value) { return bytes(sha256(value)); }
class Reader final {
public:
    explicit Reader(std::string_view value) : m_value(value) {}
    std::uint64_t number() {
        if(m_value.size() - m_position < 8) fail(Failure::Corrupt, "truncated generation integer");
        std::uint64_t result = 0;
        for(unsigned i = 0; i < 8; ++i)
            result |= std::uint64_t(static_cast<unsigned char>(m_value[m_position++])) << (8U * i);
        return result;
    }
    std::string field(std::size_t maximum = max_binding_bytes) {
        const auto size = number();
        if(size > maximum || size > m_value.size() - m_position)
            fail(Failure::Corrupt, "invalid generation field length");
        std::string result{m_value.substr(m_position, static_cast<std::size_t>(size))};
        m_position += static_cast<std::size_t>(size);
        return result;
    }
    void end() { if(m_position != m_value.size()) fail(Failure::Corrupt, "trailing generation bytes"); }
    float fp32() {
        if(m_value.size() - m_position < 4) fail(Failure::Corrupt, "truncated generation FP32");
        std::uint32_t bits = 0;
        for(unsigned i = 0; i < 4; ++i)
            bits |= std::uint32_t(static_cast<unsigned char>(m_value[m_position++])) << (8U * i);
        float result = 0; std::memcpy(&result, &bits, 4);
        if(!std::isfinite(result)) fail(Failure::Corrupt, "nonfinite persisted exact vector");
        return result;
    }
private:
    std::string_view m_value;
    std::size_t m_position = 0;
};
void validate_descriptor(const ExactIndexSpaceDescriptor& d) {
    if(d.schema_version != 1 || d.dimensions == 0 || d.dimensions > 4096 || d.scalar_bits != 32 ||
       (d.metric != "dot" && d.metric != "negative_squared_l2") || d.normalization != "none" ||
       d.codec != "fp32-le-v1" || d.projection_kind != ProjectionKind::Original)
        fail(Failure::Incompatible, "unsupported exact generation descriptor");
    if(d.model_id.empty() || d.recipe_id.empty() || d.scope_id.empty() ||
       d.model_id.size() > max_space_text_bytes || d.recipe_id.size() > max_space_text_bytes ||
       d.scope_id.value().size() > max_space_text_bytes)
        fail(Failure::InvalidInput, "missing or oversized space identity");
}
std::string encode_descriptor(const ExactIndexSpaceDescriptor& d) {
    validate_descriptor(d);
    std::string out;
    number(out, d.schema_version); field(out, d.model_id); field(out, d.recipe_id);
    number(out, d.dimensions); number(out, d.scalar_bits); field(out, d.metric);
    field(out, d.normalization); field(out, d.codec); field(out, d.scope_id.value());
    number(out, static_cast<std::uint64_t>(d.projection_kind));
    return out;
}
ExactIndexSpaceDescriptor decode_descriptor(std::string_view value) {
    Reader r(value);
    ExactIndexSpaceDescriptor d;
    const auto version = r.number();
    if(version != 1) fail(Failure::Incompatible, "unknown exact generation schema");
    d.model_id = r.field(max_space_text_bytes); d.recipe_id = r.field(max_space_text_bytes);
    const auto dimensions = r.number(), bits = r.number();
    if(dimensions > 4096 || bits != 32) fail(Failure::Incompatible, "unsupported vector layout");
    d.dimensions = static_cast<std::uint32_t>(dimensions);
    d.metric = r.field(max_profile_text_bytes); d.normalization = r.field(max_profile_text_bytes);
    d.codec = r.field(max_profile_text_bytes);
    d.scope_id = ScopeId{r.field(max_space_text_bytes)};
    if(r.number() != static_cast<std::uint64_t>(ProjectionKind::Original))
        fail(Failure::Incompatible, "unsupported projection family");
    r.end(); validate_descriptor(d); return d;
}
void validate_vector(const std::vector<float>& values, const ExactIndexSpaceDescriptor& d) {
    if(values.empty()) fail(Failure::RebuildUnavailable, "exact retained vector input is unavailable");
    if(values.size() != d.dimensions) fail(Failure::Incompatible, "vector dimension mismatch");
    for(float value : values) if(!std::isfinite(value)) fail(Failure::InvalidInput, "nonfinite exact vector");
}
struct Row final {
    ExactIndexVectorInput input;
    std::string binding;
};
std::string encode_row(const Row& row) {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559, "IEEE FP32 required");
    if(row.binding.size() > max_binding_bytes)
        fail(Failure::InvalidInput, "oversized exact canonical binding");
    std::string out;
    number(out, row.input.unit_id.value()); number(out, row.input.unit_revision);
    field(out, row.binding); number(out, row.input.values.size());
    for(float value : row.input.values) {
        std::uint32_t bits = 0; std::memcpy(&bits, &value, 4);
        for(unsigned i = 0; i < 4; ++i) out.push_back(static_cast<char>((bits >> (i * 8U)) & 255U));
    }
    return out;
}
Row decode_row(std::string_view value, const ExactIndexSpaceDescriptor& d) {
    Reader r(value); Row row;
    row.input.unit_id = KnowledgeUnitId{r.number()}; row.input.unit_revision = r.number();
    row.binding = r.field();
    const auto count = r.number();
    // Validate count before allocation; all remaining bytes must be FP32 values.
    if(count != d.dimensions || value.size() < count * 4)
        fail(Failure::Corrupt, "invalid persisted vector dimension");
    for(std::uint64_t i = 0; i < count; ++i) row.input.values.push_back(r.fp32());
    r.end();
    if(row.input.unit_id.empty() || row.input.unit_revision == 0 || row.binding.empty())
        fail(Failure::Corrupt, "incomplete canonical candidate identity");
    return row;
}

std::pair<std::size_t, std::size_t> decode_counts(std::string_view payload) {
    Reader reader(payload);
    const auto expected = reader.number(), actual = reader.number(); reader.end();
    if(expected == 0 || expected > max_generation_rows || actual > expected)
        fail(Failure::Corrupt, "invalid build counts");
    return {static_cast<std::size_t>(expected), static_cast<std::size_t>(actual)};
}

// Canonical values come from existing authorities. The binding records exact
// resource/source/projection identity, not a caller's assertion of freshness.
std::string binding_for(const KnowledgeUnitEnvelope& unit, const SearchProjection& projection) {
    const auto& source = unit.sources.front();
    const auto& revision = *source.resource_revision;
    std::string out;
    field(out, "exact-original-binding-v1"); number(out, unit.id.value()); number(out, unit.revision);
    field(out, unit.scope_id.value()); field(out, bytes(unit.content_hash.bytes));
    field(out, source.resource_id.value()); field(out, revision.resource_id.value());
    number(out, revision.generation); number(out, static_cast<std::uint64_t>(revision.body_digest.algorithm));
    field(out, bytes(revision.body_digest.bytes)); field(out, source.uri);
    number(out, source.excerpt.offset); number(out, source.excerpt.length);
    field(out, bytes(source.quote_hash)); field(out, source.preview);
    number(out, static_cast<std::uint64_t>(source.reference_mode));
    number(out, static_cast<std::uint64_t>(source.text_origin));
    number(out, source.observed_at_ms.has_value()); number(out, source.observed_at_ms.value_or(0));
    std::uint64_t confidence = 0; static_assert(sizeof(double) == 8, "64-bit double required");
    std::memcpy(&confidence, &source.confidence, 8); number(out, confidence);
    number(out, projection.version.unit_revision_at_build); number(out, projection.version.projection_revision);
    number(out, projection.version.derivation_generation); field(out, projection.version.derivation_fingerprint);
    field(out, digest(projection.body));
    return out;
}

bool ranks_before(const ExactIndexHit& a, const ExactIndexHit& b) {
    return a.score != b.score ? a.score > b.score : a.unit.id < b.unit.id;
}

double score_row(const std::vector<float>& query, const Row& row, bool dot) {
    double score = 0;
    for(std::size_t i = 0; i < query.size(); ++i) {
        const double a = query[i], b = row.input.values[i];
        score += dot ? a * b : -(a - b) * (a - b);
    }
    return score;
}

MDBX_txn* require_dot_read(
    MDBX_env* environment, const mdbxc::Transaction& txn,
    const ExactIndexSpaceDescriptor& expected
) {
    const auto handle = txn.handle();
    const auto flags = handle ? mdbx_txn_flags(handle) : MDBX_TXN_INVALID;
    if(flags == MDBX_TXN_INVALID || (flags & MDBX_TXN_BLOCKED) != 0 || (flags & MDBX_TXN_RDONLY) == 0 ||
       mdbx_txn_env(handle) != environment || mdbx_txn_id(handle) == 0) {
        fail(Failure::InvalidInput, "capture requires an active read-only transaction from the exact index environment");
    }
    if(expected.metric != "dot") fail(Failure::Incompatible, "capture requires the exact dot descriptor");
    return handle;
}

void check_expected_binding(
    const Row& row, const MdbxExactDotExpectedMember& member,
    const ExactIndexSpaceDescriptor& space, std::size_t& bytes_left
) {
    const auto& unit = member.unit;
    const auto& projection = member.original;
    if(unit.id != row.input.unit_id || unit.revision != row.input.unit_revision ||
       unit.scope_id != space.scope_id || unit.kind != KnowledgeUnitKind::Chunk ||
       unit.lifecycle_state != KnowledgeUnitLifecycleState::Active || unit.sources.size() != 1 ||
       projection.scope_id != unit.scope_id || projection.unit_id != unit.id ||
       projection.kind != space.projection_kind || projection.version.unit_revision_at_build != unit.revision ||
       projection.version.projection_revision != unit.revision || projection.version.derivation_generation != 1) {
        fail(Failure::StaleBinding, "retained row disagrees with the expected canonical identity");
    }
    const auto& source = unit.sources.front();
    if(source.reference_mode != SourceReferenceMode::RevisionBoundQuote || !source.resource_revision)
        fail(Failure::StaleBinding, "expected canonical member has no exact source revision");
    const auto charge = [&bytes_left](std::size_t size) {
        if(size > bytes_left)
            throw MdbxExactDotReadBudgetExceeded("exact dot population exceeds its binding input byte budget");
        bytes_left -= size;
    };
    for(const auto size : {unit.scope_id.value().size(), projection.scope_id.value().size(), unit.primary_text.size(),
                           source.resource_id.value().size(), source.resource_revision->resource_id.value().size(),
                           source.uri.size(), source.preview.size(), projection.version.derivation_fingerprint.size(),
                           projection.body.size()}) {
        charge(size);
    }
    if(projection.version.derivation_fingerprint != "m0.original.primary_text.v1" ||
       projection.body != unit.primary_text || !is_valid_search_projection(projection) ||
       !is_valid_source_ref_summary(source) || binding_for(unit, projection) != row.binding) {
        fail(Failure::StaleBinding, "retained row disagrees with the expected canonical binding");
    }
}
} // namespace

struct ExactIndexGenerationData final {
    std::string generation;
    ExactIndexSpaceDescriptor descriptor;
    std::string frontier;
    std::vector<Row> rows;
    std::weak_ptr<mdbxc::Connection> owner_connection;
    std::string owner_index;
    std::string owner_prefix;
};

class MdbxExactIndexGenerationStore::Impl final {
public:
    std::shared_ptr<MdbxStorageContext> context;
    std::string prefix, index;
    MdbxKnowledgeUnitStore units;
    MdbxProjectionStore projections;
    MdbxResourceManifestStorage manifests;
    mdbxc::KeyValueTable<std::string, std::string> table;
    std::function<void()> before_commit;

    static std::shared_ptr<MdbxStorageContext> checked(std::shared_ptr<MdbxStorageContext> value) {
        if(!value) fail(Failure::InvalidInput, "exact generation requires shared MDBX context");
        return value;
    }
    static std::string checked_prefix(std::string value) {
        if(value.empty() || value.size() > 64) fail(Failure::InvalidInput, "invalid table prefix");
        for(char c : value) if(!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                (c >= '0' && c <= '9') || c == '_'))
            fail(Failure::InvalidInput, "table prefix must be ASCII alphanumeric or underscore");
        return value;
    }
    Impl(std::shared_ptr<MdbxStorageContext> c, std::string name, std::string p)
        : context(checked(std::move(c))), prefix(checked_prefix(std::move(p))), index(std::move(name)),
          units(unit_options()), projections(projection_options()), manifests(manifest_options()),
          table(context->connection(), prefix + "_exact_index_generations") {
        if(index.empty() || index.size() > 128) fail(Failure::InvalidInput, "invalid index name");
    }
    MdbxKnowledgeUnitStoreOptions unit_options() {
        MdbxKnowledgeUnitStoreOptions o; o.context = context; o.table_prefix = prefix; return o;
    }
    MdbxProjectionStoreOptions projection_options() {
        MdbxProjectionStoreOptions o; o.context = context; o.table_prefix = prefix; return o;
    }
    MdbxResourceManifestStorageOptions manifest_options() {
        MdbxResourceManifestStorageOptions o; o.context = context; o.table_prefix = prefix; return o;
    }
    std::string key(std::string_view generation, char kind, std::uint64_t ordinal = 0) const {
        if(generation.size() > max_generation_id_bytes) fail(Failure::InvalidInput, "generation identity too long");
        std::string out; field(out, index); field(out, generation); out.push_back(kind); number(out, ordinal);
        return out;
    }
    std::string required(const std::string& k, const mdbxc::Transaction& txn) const {
        return require_generation_value(table.find(k, txn));
    }
    std::pair<std::size_t, std::size_t> counts(const std::string& generation,
                                             const mdbxc::Transaction& txn) const {
        return decode_counts(required(key(generation, 'p'), txn));
    }

    auto read_owned(const mdbxc::Transaction& txn) const {
        return [this, &txn](const std::string& k, std::size_t) { return table.find(k, txn); };
    }
    std::optional<std::pair<KnowledgeUnitEnvelope, std::string>> current(
        KnowledgeUnitId id, std::uint64_t revision, const ExactIndexSpaceDescriptor& d,
        const mdbxc::Transaction& txn) const {
        auto unit = units.find_in_transaction(id, txn, 1024U * 1024U);
        if(!unit || unit->id != id || unit->revision != revision || unit->scope_id != d.scope_id ||
           unit->lifecycle_state != KnowledgeUnitLifecycleState::Active || unit->sources.size() != 1 ||
           !is_valid_source_ref_summary(unit->sources.front()) ||
           unit->sources.front().reference_mode != SourceReferenceMode::RevisionBoundQuote ||
           !unit->sources.front().resource_revision) return std::nullopt;
        ProjectionAwareLexicalRetrieverOptions options;
        options.expected_manifest_schema_id = "agent_memory.m0_resource_importer.raw_chunks_original@" + prefix;
        std::vector<SearchProjection> original;
        const OriginalProjectionListReader read_projections = [&](const ScopeId& scope, const KnowledgeUnitId& uid,
                                                                 ProjectionKind kind) {
            original = projections.list_in_transaction(scope, uid, txn, kind); return original;
        };
        const OriginalManifestReader read_manifest = [&](const ResourceId& resource) {
            return manifests.find_manifest_in_transaction(resource, txn, 1024U * 1024U);
        };
        if(!has_current_original_projection_with_readers(*unit, read_projections, read_manifest, options))
            return std::nullopt;
        for(const auto& projection : original) {
            if(projection.version.unit_revision_at_build == revision &&
               projection.version.projection_revision == revision &&
               projection.version.derivation_generation == 1 &&
               projection.version.derivation_fingerprint == "m0.original.primary_text.v1" &&
               projection.body == unit->primary_text && is_valid_search_projection(projection))
                return std::make_pair(*unit, binding_for(*unit, projection));
        }
        return std::nullopt;
    }
    template<class Read> std::shared_ptr<ExactIndexGenerationData> load(
        std::string_view generation, const mdbxc::Transaction& txn, bool check_current,
        bool require_complete, Read&& read, std::string* completed_record = nullptr) const {
        auto data = std::make_shared<ExactIndexGenerationData>(); data->generation = generation;
        data->owner_connection = context->connection();
        data->owner_index = index;
        data->owner_prefix = prefix;
        const auto encoded = require_generation_value(read(key(generation, 'd'), max_descriptor_bytes));
        data->descriptor = decode_descriptor(encoded);
        const auto count = decode_counts(require_generation_value(read(key(generation, 'p'), progress_bytes)));
        if(count.first != count.second) fail(Failure::Incomplete, "generation build is incomplete");
        Sha256Accumulator rows_hash, frontier;
        rows_hash.update(encoded);
        std::set<KnowledgeUnitId> seen;
        const auto max_row_bytes = 4 * 8 + max_binding_bytes + 4 * data->descriptor.dimensions;
        for(std::size_t i = 0; i < count.first; ++i) {
            const auto retained = read(key(generation, 'r', i), max_row_bytes);
            if(!retained) fail(Failure::Corrupt, "missing retained exact vector row");
            const auto& payload = *retained;
            auto row = decode_row(payload, data->descriptor);
            if(!seen.insert(row.input.unit_id).second) fail(Failure::Corrupt, "duplicate candidate identity");
            rows_hash.update(payload); frontier.update(row.binding);
            if(check_current) {
                const auto evidence = current(row.input.unit_id, row.input.unit_revision, data->descriptor, txn);
                if(!evidence || evidence->second != row.binding) fail(Failure::StaleBinding, "stale canonical binding");
            }
            data->rows.push_back(std::move(row));
        }
        data->frontier = bytes(frontier.finish());
        std::string completion; number(completion, 1); number(completion, count.first);
        field(completion, bytes(rows_hash.finish())); field(completion, data->frontier);
        if(require_complete && require_generation_value(read(key(generation, 'c'), completion_bytes)) != completion)
            fail(Failure::Corrupt, "generation completion checksum mismatch");
        if(completed_record) *completed_record = std::move(completion);
        return data;
    }

    template<class Read> std::shared_ptr<ExactIndexGenerationData> load_selected(
        const std::string& encoded_descriptor, const mdbxc::Transaction& txn, Read&& read,
        std::string_view approved_generation = {}) const {
        const auto selected = read(key("", 'a'), max_generation_id_bytes);
        if(!selected) fail(Failure::NotFound, "no active exact generation");
        if(!approved_generation.empty() && *selected != approved_generation)
            fail(Failure::Conflict, "active exact generation does not match the approval");
        auto data = load(*selected, txn, false, true, read);
        if(encode_descriptor(data->descriptor) != encoded_descriptor)
            fail(Failure::Incompatible, "selected descriptor mismatch");
        return data;
    }

    template<class Retain> void score_current(
        const ExactIndexGenerationData& data, const std::vector<float>& vector,
        const mdbxc::Transaction& txn,
        const std::function<bool(const KnowledgeUnitEnvelope&)>* authorize,
        Retain&& retain) const {
        for(const auto& row : data.rows) {
            auto evidence = current(row.input.unit_id, row.input.unit_revision, data.descriptor, txn);
            if(!evidence || evidence->second != row.binding || (authorize && !(*authorize)(evidence->first))) continue;
            const auto score = score_row(vector, row, data.descriptor.metric == "dot");
            retain(ExactIndexHit{std::move(evidence->first), score});
        }
    }
};

IndexGenerationError::IndexGenerationError(IndexGenerationFailure code, const std::string& message)
    : std::runtime_error(message), m_code(code) {}
ExactIndexGenerationSnapshot::ExactIndexGenerationSnapshot(std::shared_ptr<const ExactIndexGenerationData> data)
    : m_data(std::move(data)) {}
const std::string& ExactIndexGenerationSnapshot::generation_id() const { return m_data->generation; }
const ExactIndexSpaceDescriptor& ExactIndexGenerationSnapshot::descriptor() const { return m_data->descriptor; }
const std::string& ExactIndexGenerationSnapshot::source_frontier() const { return m_data->frontier; }
std::size_t ExactIndexGenerationSnapshot::size() const { return m_data->rows.size(); }
std::vector<ExactIndexVectorInput> ExactIndexGenerationSnapshot::retained_inputs() const {
    std::vector<ExactIndexVectorInput> result;
    result.reserve(m_data->rows.size());
    for(const auto& row : m_data->rows) result.push_back(row.input);
    return result;
}

MdbxExactIndexGenerationStore::MdbxExactIndexGenerationStore(std::shared_ptr<MdbxStorageContext> context,
    std::string index_name, std::string table_prefix)
    : m_impl(std::make_unique<Impl>(std::move(context), std::move(index_name), std::move(table_prefix))) {}
MdbxExactIndexGenerationStore::~MdbxExactIndexGenerationStore() = default;

void MdbxExactIndexGenerationStore::begin(const std::string& generation, const ExactIndexSpaceDescriptor& d,
                                         std::size_t expected_count) {
    if(generation.empty() || expected_count == 0 || expected_count > max_generation_rows)
        fail(Failure::InvalidInput, "invalid generation identity or cardinality");
    const auto encoded = encode_descriptor(d);
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    const auto existing = m_impl->table.find(m_impl->key(generation, 'd'), txn);
    if(existing) {
        if(*existing != encoded || m_impl->counts(generation, txn).first != expected_count)
            fail(Failure::Conflict, "generation identity already has another descriptor/count");
    } else {
        m_impl->table.insert_or_assign(m_impl->key(generation, 'd'), encoded, txn);
        std::string progress; number(progress, expected_count); number(progress, 0);
        m_impl->table.insert_or_assign(m_impl->key(generation, 'p'), progress, txn);
    }
    txn.commit();
}
void MdbxExactIndexGenerationStore::append(const std::string& generation,
                                          const std::vector<ExactIndexVectorInput>& inputs) {
    if(inputs.empty() || inputs.size() > 32) fail(Failure::InvalidInput, "append batch must contain 1..32 vectors");
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    if(m_impl->table.find(m_impl->key(generation, 'c'), txn)) fail(Failure::Conflict, "completed generation is immutable");
    const auto d = decode_descriptor(m_impl->required(m_impl->key(generation, 'd'), txn));
    auto count = m_impl->counts(generation, txn);
    if(inputs.size() > count.first - count.second) fail(Failure::Conflict, "append exceeds declared count");
    std::set<KnowledgeUnitId> seen;
    for(std::size_t i = 0; i < count.second; ++i)
        seen.insert(decode_row(m_impl->required(m_impl->key(generation, 'r', i), txn), d).input.unit_id);
    for(const auto& input : inputs) {
        validate_vector(input.values, d);
        if(!seen.insert(input.unit_id).second) fail(Failure::Conflict, "duplicate unit in generation");
        const auto evidence = m_impl->current(input.unit_id, input.unit_revision, d, txn);
        if(!evidence) fail(Failure::StaleBinding, "candidate is not canonically admitted");
        m_impl->table.insert_or_assign(m_impl->key(generation, 'r', count.second++),
                                      encode_row(Row{input, evidence->second}), txn);
    }
    std::string progress; number(progress, count.first); number(progress, count.second);
    m_impl->table.insert_or_assign(m_impl->key(generation, 'p'), progress, txn); txn.commit();
}
void MdbxExactIndexGenerationStore::complete(const std::string& generation) {
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    const bool exists = m_impl->table.find(m_impl->key(generation, 'c'), txn).has_value();
    std::string completion;
    m_impl->load(generation, txn, true, exists, m_impl->read_owned(txn),
                 exists ? nullptr : &completion);
    if(!exists) {
        // The v1 descriptor/rows have one byte encoding: exact field lengths,
        // fixed-width little-endian integers and the original finite FP32 bits.
        // load() validated the same canonical stream in this transaction.
        m_impl->table.insert_or_assign(m_impl->key(generation, 'c'), completion, txn);
    }
    txn.commit();
}
void MdbxExactIndexGenerationStore::activate(const std::string& generation, const ExactIndexSpaceDescriptor& expected) {
    const auto encoded = encode_descriptor(expected);
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
    const auto data = m_impl->load(generation, txn, true, true, m_impl->read_owned(txn));
    if(encode_descriptor(data->descriptor) != encoded) fail(Failure::Incompatible, "activation descriptor mismatch");
    m_impl->table.insert_or_assign(m_impl->key("", 'a'), generation, txn);
    if(m_impl->before_commit) m_impl->before_commit();
    txn.commit();
}
ExactIndexGenerationSnapshot MdbxExactIndexGenerationStore::pin(const ExactIndexSpaceDescriptor& expected) const {
    const auto encoded = encode_descriptor(expected);
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto data = m_impl->load_selected(encoded, txn, m_impl->read_owned(txn));
    txn.commit(); return ExactIndexGenerationSnapshot{data};
}
std::vector<ExactIndexHit> MdbxExactIndexGenerationStore::query(const ExactIndexGenerationSnapshot& snapshot,
    const ScopeId& scope, const std::vector<float>& vector, std::size_t limit,
    const std::function<bool(const KnowledgeUnitEnvelope&)>& authorize) const {
    if(!authorize) fail(Failure::InvalidInput, "host authorization/hard filter is required");
    const auto& data = *snapshot.m_data;
    const auto owner_connection = data.owner_connection.lock();
    if(!owner_connection || owner_connection.get() != m_impl->context->connection().get() ||
       data.owner_index != m_impl->index || data.owner_prefix != m_impl->prefix)
        fail(Failure::Incompatible, "snapshot belongs to another exact index or storage context");
    if(scope != data.descriptor.scope_id) fail(Failure::Incompatible, "query scope mismatch");
    validate_vector(vector, data.descriptor);
    if(limit == 0) return {};
    std::vector<ExactIndexHit> result;
    result.reserve(std::min(limit, data.rows.size()));
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    m_impl->score_current(data, vector, txn, &authorize, [&](ExactIndexHit hit) {
        if(result.size() < limit) {
            result.push_back(std::move(hit));
        } else {
            // The heap root is the worst retained hit under the final order.
            if(!ranks_before(hit, result.front())) return;
            std::pop_heap(result.begin(), result.end(), ranks_before);
            result.back() = std::move(hit);
        }
        std::push_heap(result.begin(), result.end(), ranks_before);
    });
    txn.commit();
    std::sort_heap(result.begin(), result.end(), ranks_before);
    return result;
}

MdbxExactDotCapture MdbxExactDotReadAccess::capture(
    const MdbxExactIndexGenerationStore& store, const mdbxc::Transaction& txn,
    const ExactIndexSpaceDescriptor& expected, const std::vector<float>& vector,
    std::size_t max_generation_payload_bytes) {
    const auto& impl = *store.m_impl;
    const auto handle = require_dot_read(impl.context->connection()->env_handle(), txn, expected);
    const auto encoded = encode_descriptor(expected);
    validate_vector(vector, expected);
    BoundedGenerationRead read(handle, impl.table.dbi_name(), max_generation_payload_bytes);
    const auto data = impl.load_selected(encoded, txn, read);
    std::vector<ExactIndexHit> hits;
    impl.score_current(*data, vector, txn, nullptr,
                       [&hits](ExactIndexHit hit) { hits.push_back(std::move(hit)); });
    std::sort(hits.begin(), hits.end(), ranks_before);
    return {std::move(data->generation), std::move(data->frontier), data->rows.size(), read.charged(), std::move(hits)};
}

bool MdbxExactDotReadAccess::matches_namespace(
    const MdbxExactIndexGenerationStore& store, const MdbxStorageContext& context,
    std::string_view table_prefix, std::string_view index_name
) {
    const auto& impl = *store.m_impl;
    const auto* env = context.connection()->env_handle();
    return env && env == impl.context->connection()->env_handle() &&
           table_prefix == impl.prefix && index_name == impl.index;
}

MdbxExactDotPopulationCapture MdbxExactDotReadAccess::capture_population(
    const MdbxExactIndexGenerationStore& store, const mdbxc::Transaction& txn,
    std::string_view table_prefix, const ExactIndexSpaceDescriptor& expected, const std::vector<float>& vector,
    const std::map<KnowledgeUnitId, MdbxExactDotExpectedMember>& population,
    const std::set<KnowledgeUnitId>& eligible, MdbxExactDotPopulationLimits limits,
    std::string_view approved_generation
) {
    const auto& impl = *store.m_impl;
    const auto handle = require_dot_read(impl.context->connection()->env_handle(), txn, expected);
    if(table_prefix != impl.prefix)
        fail(Failure::Incompatible, "exact dot population belongs to another namespace");
    const auto encoded = encode_descriptor(expected);
    validate_vector(vector, expected);
    if(population.size() > max_generation_rows || eligible.size() > population.size())
        fail(Failure::InvalidInput, "invalid exact dot population or eligible cardinality");
    for(const auto id : eligible) {
        if(population.find(id) == population.end())
            fail(Failure::InvalidInput, "eligible member is outside the expected exact dot population");
    }
    if(eligible.size() > limits.score_coordinates / vector.size())
        throw MdbxExactDotReadBudgetExceeded("exact dot population exceeds its scoring coordinate budget");

    BoundedGenerationRead read(handle, impl.table.dbi_name(), limits.generation_payload_bytes);
    const auto data = impl.load_selected(encoded, txn, read, approved_generation);
    if(data->rows.size() != population.size())
        fail(Failure::Incomplete, "retained generation does not cover the expected exact dot population");
    auto binding_bytes_left = limits.binding_input_bytes;
    for(const auto& row : data->rows) {
        const auto member = population.find(row.input.unit_id);
        if(member == population.end())
            fail(Failure::Incomplete, "retained generation has an unexpected exact dot member");
        check_expected_binding(row, member->second, data->descriptor, binding_bytes_left);
    }

    std::vector<MdbxExactDotPopulationHit> hits;
    hits.reserve(eligible.size());
    std::size_t scored_coordinates = 0;
    for(const auto& row : data->rows) {
        if(eligible.find(row.input.unit_id) == eligible.end()) continue;
        scored_coordinates += vector.size();
        hits.push_back({row.input.unit_id, score_row(vector, row, true)});
    }
    std::sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) {
        return a.score != b.score ? a.score > b.score : a.unit < b.unit;
    });
    return {std::move(data->generation), std::move(data->frontier), data->rows.size(), read.charged(),
            limits.binding_input_bytes - binding_bytes_left, scored_coordinates, std::move(hits)};
}

void MdbxExactIndexGenerationStore::set_before_activation_commit_hook_for_testing(std::function<void()> hook) {
    m_impl->before_commit = std::move(hook);
}
} // namespace agent_memory
#endif
