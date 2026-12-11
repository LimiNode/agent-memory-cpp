#include "MdbxArtifactCatalog.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxArtifactMetadataReadInternal.hpp"

#include <mdbx_containers/KeyValueTable.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <limits>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <agent_memory/domain/Sha256.hpp>

namespace agent_memory {
namespace {

constexpr std::string_view kSchemaKey = "schema";
constexpr std::string_view kSchemaVersion = "agent_memory.artifact_catalog.v2";
constexpr std::string_view kArtifactVersion = "agent_memory.artifact.v1";
constexpr std::string_view kBindingVersion = "agent_memory.artifact_binding.v1";
constexpr std::string_view kIntentVersion = "agent_memory.artifact_intent.v1";
constexpr std::string_view kReceiptVersion = "agent_memory.artifact_receipt.v1";

class InvalidPublicationState : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class UnsupportedPayloadVersion final : public InvalidPublicationState {
public:
    using InvalidPublicationState::InvalidPublicationState;
};

class Writer final {
public:
    void string(std::string_view value) {
        u64(static_cast<std::uint64_t>(value.size()));
        m_value.append(value.data(), value.size());
    }
    void bytes(const std::uint8_t* data, std::size_t size) {
        m_value.append(reinterpret_cast<const char*>(data), size);
    }
    void u8(std::uint8_t value) { m_value.push_back(static_cast<char>(value)); }
    void u64(std::uint64_t value) {
        for(unsigned shift = 0; shift < 64U; shift += 8U)
            m_value.push_back(static_cast<char>((value >> shift) & 0xffU));
    }
    [[nodiscard]] std::string finish() && { return std::move(m_value); }
private:
    std::string m_value;
};

class Reader final {
public:
    explicit Reader(std::string_view value) : m_value(value) {}
    std::string string() {
        const auto size = u64();
        if(size > static_cast<std::uint64_t>(m_value.size() - m_offset) ||
           size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
            throw InvalidPublicationState("artifact catalog payload string is truncated");
        std::string result(m_value.data() + m_offset, static_cast<std::size_t>(size));
        m_offset += static_cast<std::size_t>(size);
        return result;
    }
    std::array<std::uint8_t, 32> digest() {
        if(remaining() < 32U) throw InvalidPublicationState("artifact digest is truncated");
        std::array<std::uint8_t, 32> result{};
        for(auto& byte : result) byte = static_cast<std::uint8_t>(m_value[m_offset++]);
        return result;
    }
    std::uint8_t u8() {
        if(remaining() < 1U) throw InvalidPublicationState("artifact payload is truncated");
        return static_cast<std::uint8_t>(m_value[m_offset++]);
    }
    std::uint64_t u64() {
        if(remaining() < 8U) throw InvalidPublicationState("artifact payload integer is truncated");
        std::uint64_t result = 0;
        for(unsigned shift = 0; shift < 64U; shift += 8U)
            result |= static_cast<std::uint64_t>(
                static_cast<unsigned char>(m_value[m_offset++])) << shift;
        return result;
    }
    void end() const {
        if(m_offset != m_value.size()) throw InvalidPublicationState("artifact payload has trailing bytes");
    }
private:
    [[nodiscard]] std::size_t remaining() const noexcept { return m_value.size() - m_offset; }
    std::string_view m_value;
    std::size_t m_offset = 0;
};

void version(Writer& writer, std::string_view value) { writer.string(value); }
void expect_version(Reader& reader, std::string_view expected) {
    if(reader.string() != expected)
        throw UnsupportedPayloadVersion("unsupported artifact catalog payload version");
}

std::string safe_part(std::string value) {
    if(value.empty()) value = "agent_memory";
    for(char& character : value) {
        if(!(std::isalnum(static_cast<unsigned char>(character)) || character == '_'))
            character = '_';
    }
    return value;
}

std::string table_name(const std::string& prefix, std::string_view suffix) {
    return prefix + "_artifact_" + std::string{suffix};
}

std::string revision_prefix(const SourceRevisionId& source_revision_id) {
    Writer writer;
    writer.u64(static_cast<std::uint64_t>(source_revision_id.value().size()));
    writer.bytes(reinterpret_cast<const std::uint8_t*>(source_revision_id.value().data()),
                 source_revision_id.value().size());
    return std::move(writer).finish();
}

std::string revision_key(
    const SourceRevisionId& source_revision_id,
    const ArtifactBindingId& binding_id) {
    auto key = revision_prefix(source_revision_id);
    Writer writer;
    writer.u64(static_cast<std::uint64_t>(binding_id.value().size()));
    writer.bytes(reinterpret_cast<const std::uint8_t*>(binding_id.value().data()),
                 binding_id.value().size());
    key += std::move(writer).finish();
    return key;
}

std::optional<std::string> bytewise_prefix_successor(std::string prefix) {
    while(!prefix.empty() && static_cast<unsigned char>(prefix.back()) == 0xffU)
        prefix.pop_back();
    if(prefix.empty()) return std::nullopt;
    prefix.back() = static_cast<char>(static_cast<unsigned char>(prefix.back()) + 1U);
    return prefix;
}

bool checked_add(std::size_t& total, std::size_t value) noexcept {
    if(value > std::numeric_limits<std::size_t>::max() - total) return false;
    total += value;
    return true;
}

std::optional<std::size_t> max_catalog_key_bytes(
    const ArtifactCatalogIngestRequest& request,
    const Artifact& artifact) {
    std::size_t revision = 0;
    if(!checked_add(revision, sizeof(std::uint64_t)) ||
       !checked_add(revision, request.source_revision_id.value().size()) ||
       !checked_add(revision, sizeof(std::uint64_t)) ||
       !checked_add(revision, request.binding_id.value().size())) return std::nullopt;
    return std::max({request.binding_id.value().size(), request.source_revision_id.value().size(),
        artifact.id.value().size(), revision});
}

bool known_retention(ArtifactRetentionClass value) noexcept {
    return value == ArtifactRetentionClass::ReferenceOnly ||
           value == ArtifactRetentionClass::SourceOriginal ||
           value == ArtifactRetentionClass::DerivedDurable ||
           value == ArtifactRetentionClass::RebuildableCache;
}

ArtifactCatalogResult failure(ArtifactCatalogStatus status, std::string diagnostic) {
    ArtifactCatalogResult result;
    result.status = status;
    result.diagnostic = std::move(diagnostic);
    return result;
}

ArtifactCatalogReadResult read_failure(ArtifactCatalogStatus status, std::string diagnostic) {
    ArtifactCatalogReadResult result;
    result.status = status;
    result.diagnostic = std::move(diagnostic);
    return result;
}

ArtifactCatalogStatus map_raw_status(RawBlobStatus status) noexcept {
    switch(status) {
    case RawBlobStatus::NotFound:
        return ArtifactCatalogStatus::NotFound;
    case RawBlobStatus::Corrupt:
        return ArtifactCatalogStatus::Corrupt;
    case RawBlobStatus::InvalidArgument:
        return ArtifactCatalogStatus::InvalidArgument;
    case RawBlobStatus::VerificationBudgetExceeded:
        return ArtifactCatalogStatus::VerificationBudgetExceeded;
    case RawBlobStatus::IoError:
        return ArtifactCatalogStatus::IoError;
    case RawBlobStatus::Ok:
        return ArtifactCatalogStatus::Ok;
    }
    return ArtifactCatalogStatus::IoError;
}

ArtifactCatalogStatus probe_status(
    RawBlobStatus status,
    const std::optional<RawBlobMetadata>& metadata,
    std::uint64_t expected_size) noexcept {
    if(status != RawBlobStatus::Ok) return map_raw_status(status);
    if(!metadata || metadata->size_bytes != expected_size)
        return ArtifactCatalogStatus::Corrupt;
    return ArtifactCatalogStatus::Ok;
}

void encode_digest(Writer& writer, const BlobDigest& digest) {
    writer.u8(static_cast<std::uint8_t>(digest.algorithm));
    writer.bytes(digest.value.data(), digest.value.size());
}

BlobDigest decode_digest(Reader& reader) {
    BlobDigest digest;
    digest.algorithm = static_cast<BlobDigestAlgorithm>(reader.u8());
    digest.value = reader.digest();
    return digest;
}

std::string encode_artifact(const Artifact& artifact) {
    Writer writer;
    version(writer, kArtifactVersion);
    writer.string(artifact.id.value());
    encode_digest(writer, artifact.digest);
    writer.u64(artifact.size_bytes);
    return std::move(writer).finish();
}

Artifact decode_artifact(std::string_view payload) {
    Reader reader(payload);
    expect_version(reader, kArtifactVersion);
    Artifact artifact{ArtifactId(reader.string()), decode_digest(reader), reader.u64()};
    reader.end();
    if(!is_valid_artifact(artifact)) throw InvalidPublicationState("invalid artifact catalog identity");
    return artifact;
}

std::string encode_binding(const ArtifactBinding& binding) {
    Writer writer;
    version(writer, kBindingVersion);
    writer.string(binding.id.value());
    writer.string(binding.source_revision_id.value());
    writer.string(binding.artifact_id.value());
    writer.string(binding.role);
    writer.u8(static_cast<std::uint8_t>(binding.retention));
    writer.u8(binding.media_type ? 1U : 0U);
    if(binding.media_type) writer.string(*binding.media_type);
    writer.u8(binding.original_name ? 1U : 0U);
    if(binding.original_name) writer.string(*binding.original_name);
    writer.u64(binding.bound_at_ms);
    return std::move(writer).finish();
}

ArtifactBinding decode_binding(std::string_view payload) {
    Reader reader(payload);
    expect_version(reader, kBindingVersion);
    ArtifactBinding binding;
    binding.id = ArtifactBindingId(reader.string());
    binding.source_revision_id = SourceRevisionId(reader.string());
    binding.artifact_id = ArtifactId(reader.string());
    binding.role = reader.string();
    binding.retention = static_cast<ArtifactRetentionClass>(reader.u8());
    if(reader.u8() != 0U) binding.media_type = reader.string();
    if(reader.u8() != 0U) binding.original_name = reader.string();
    binding.bound_at_ms = reader.u64();
    reader.end();
    if(!is_valid_artifact_binding(binding) || !known_retention(binding.retention))
        throw InvalidPublicationState("invalid artifact binding identity");
    return binding;
}

enum class IntentPhase : std::uint8_t { Reserved = 0, CatalogPublished = 1 };

struct Intent final {
    ArtifactCatalogIngestRequest request;
    Artifact artifact;
    IntentPhase phase = IntentPhase::Reserved;
};

std::string encode_intent(const Intent& intent) {
    Writer writer;
    version(writer, kIntentVersion);
    writer.string(intent.request.source_revision_id.value());
    writer.string(intent.request.binding_id.value());
    writer.string(intent.request.role);
    writer.u8(static_cast<std::uint8_t>(intent.request.retention));
    writer.u8(intent.request.media_type ? 1U : 0U);
    if(intent.request.media_type) writer.string(*intent.request.media_type);
    writer.u8(intent.request.original_name ? 1U : 0U);
    if(intent.request.original_name) writer.string(*intent.request.original_name);
    writer.u64(intent.request.bound_at_ms);
    writer.string(intent.artifact.id.value());
    encode_digest(writer, intent.artifact.digest);
    writer.u64(intent.artifact.size_bytes);
    writer.u8(static_cast<std::uint8_t>(intent.phase));
    return std::move(writer).finish();
}

Intent decode_intent(const std::string& payload) {
    Reader reader(payload);
    expect_version(reader, kIntentVersion);
    Intent intent;
    intent.request.source_revision_id = SourceRevisionId(reader.string());
    intent.request.binding_id = ArtifactBindingId(reader.string());
    intent.request.role = reader.string();
    intent.request.retention = static_cast<ArtifactRetentionClass>(reader.u8());
    if(reader.u8() != 0U) intent.request.media_type = reader.string();
    if(reader.u8() != 0U) intent.request.original_name = reader.string();
    intent.request.bound_at_ms = reader.u64();
    intent.artifact.id = ArtifactId(reader.string());
    intent.artifact.digest = decode_digest(reader);
    intent.artifact.size_bytes = reader.u64();
    intent.phase = static_cast<IntentPhase>(reader.u8());
    reader.end();
    if(!is_valid_artifact(intent.artifact) ||
       intent.request.source_revision_id.empty() ||
       intent.request.binding_id.empty() || intent.request.role.empty() ||
       !known_retention(intent.request.retention) ||
       intent.request.retention == ArtifactRetentionClass::ReferenceOnly ||
       (intent.phase != IntentPhase::Reserved && intent.phase != IntentPhase::CatalogPublished))
        throw InvalidPublicationState("invalid artifact ingest intent");
    return intent;
}

std::string encode_receipt(const ArtifactCatalogRecord& record) {
    Writer writer;
    version(writer, kReceiptVersion);
    writer.string(record.binding.id.value());
    writer.string(record.artifact.id.value());
    writer.u8(static_cast<std::uint8_t>(record.body_state));
    writer.u64(record.binding.bound_at_ms);
    return std::move(writer).finish();
}

void validate_record(const Artifact& artifact, const ArtifactBinding& binding) {
    if(!is_valid_artifact(artifact) || !is_valid_artifact_binding(binding) ||
       binding.artifact_id != artifact.id)
        throw InvalidPublicationState("artifact catalog record identity mismatch");
}

} // namespace

mdbx_detail::ArtifactMetadataReader::ArtifactMetadataReader(
    const MdbxStorageContext& context,
    const mdbxc::Transaction& transaction,
    ArtifactMetadataReadLimits limits,
    ArtifactMetadataReadCharge& charge
) : m_transaction(transaction), m_limits(limits), m_charge(charge) {
    if(limits.max_value_bytes > kMaxArtifactMetadataValueBytes ||
       limits.max_total_bytes > kMaxArtifactMetadataReadBytes ||
       charge.bytes > limits.max_total_bytes) {
        throw std::invalid_argument("invalid artifact metadata budget");
    }
    if(!matches_read_snapshot(context, transaction)) {
        throw std::invalid_argument("artifact metadata read needs an active local read-only snapshot");
    }
}

bool mdbx_detail::ArtifactMetadataReader::matches_read_snapshot(
    const MdbxStorageContext& context, const mdbxc::Transaction& transaction
) {
    auto* handle = transaction.handle();
    auto* env = context.connection()->env_handle();
    if(!handle || !env || mdbx_txn_env(handle) != env) return false;
    const auto flags = mdbx_txn_flags(handle);
    return flags != MDBX_TXN_INVALID && (flags & MDBX_TXN_BLOCKED) == 0 &&
           (flags & MDBX_TXN_RDONLY) != 0 && mdbx_txn_id(handle) != 0;
}

std::optional<std::string_view> mdbx_detail::ArtifactMetadataReader::find(
    const std::string& table_name, std::string_view key
) {
    const auto charge = [this](std::size_t bytes) {
        if(bytes > m_limits.max_total_bytes - m_charge.bytes) {
            throw ArtifactMetadataReadFailure(ArtifactMetadataReadStatus::BudgetExceeded,
                                              "artifact metadata total budget exceeded");
        }
        m_charge.bytes += bytes;
    };
    charge(key.size());
    auto* txn = m_transaction.handle();
    MDBX_dbi dbi{};
    const auto opened = mdbx_dbi_open_ex(
        txn, table_name.c_str(), MDBX_DB_DEFAULTS, &dbi,
        mdbx_get_keycmp(MDBX_DB_DEFAULTS), mdbx_get_datacmp(MDBX_DB_DEFAULTS));
    if(opened != MDBX_SUCCESS) {
        throw ArtifactMetadataReadFailure(opened == MDBX_INCOMPATIBLE
            ? ArtifactMetadataReadStatus::Incompatible : ArtifactMetadataReadStatus::Unavailable,
            "artifact metadata table cannot be read in this snapshot");
    }
    MDBX_val native_key{const_cast<char*>(key.data()), key.size()};
    MDBX_val value{};
    const auto rc = mdbx_get(txn, dbi, &native_key, &value);
    if(rc == MDBX_NOTFOUND) return std::nullopt;
    if(rc != MDBX_SUCCESS) {
        throw ArtifactMetadataReadFailure(rc == MDBX_BAD_VALSIZE
            ? ArtifactMetadataReadStatus::Malformed : ArtifactMetadataReadStatus::Unavailable,
            "artifact metadata lookup failed");
    }
    if(value.iov_len > m_limits.max_value_bytes) {
        throw ArtifactMetadataReadFailure(ArtifactMetadataReadStatus::BudgetExceeded,
                                          "artifact metadata value budget exceeded");
    }
    charge(value.iov_len);
    ++m_charge.values;
    return value.iov_len == 0 ? std::string_view{} :
        std::string_view{static_cast<const char*>(value.iov_base), value.iov_len};
}

class MdbxArtifactCatalog::Impl final {
public:
    explicit Impl(MdbxArtifactCatalogOptions options)
        : context(options.context ? std::move(options.context)
                                  : MdbxStorageContext::open(std::move(options.path),
                                                             options.relative_to_exe,
                                                             options.max_dbs)),
          prefix(safe_part(std::move(options.table_prefix))),
          marker(context->connection(), table_name(prefix, "schema")),
          artifacts(context->connection(), table_name(prefix, "artifacts")),
          bindings(context->connection(), table_name(prefix, "bindings")),
          revisions(context->connection(), table_name(prefix, "revisions")),
          intents(context->connection(), table_name(prefix, "intents")),
          receipts(context->connection(), table_name(prefix, "receipts")),
          cas(std::move(options.raw_cas_root), options.raw_cas_options),
          max_full_body_bytes(options.max_full_body_bytes),
          fault_injector(std::move(options.fault_injector)) {
        if(cas.root().empty()) throw std::invalid_argument("artifact catalog requires a Raw CAS root");
        initialize_schema();
        recover();
    }

    void inject(ArtifactCatalogFaultPoint point) const {
        if(fault_injector) fault_injector(point);
    }

    ArtifactCatalogStatus validate_key_geometry(
        const ArtifactCatalogIngestRequest& request,
        const Artifact& artifact,
        std::string& diagnostic) const {
        const auto required = max_catalog_key_bytes(request, artifact);
        if(!required) {
            diagnostic = "artifact catalog key size arithmetic overflow";
            return ArtifactCatalogStatus::InvalidArgument;
        }
        const auto limit = mdbx_env_get_maxkeysize_ex(
            context->connection()->env_handle(), MDBX_DB_DEFAULTS);
        if(limit < 0) {
            diagnostic = "artifact catalog could not read the native MDBX key limit";
            return ArtifactCatalogStatus::IoError;
        }
        if(*required > static_cast<std::size_t>(limit)) {
            diagnostic = "artifact catalog key requires " + std::to_string(*required) +
                " bytes; the current MDBX key limit is " + std::to_string(limit) + " bytes";
            return ArtifactCatalogStatus::InvalidArgument;
        }
        return ArtifactCatalogStatus::Ok;
    }

    static bool same_intent(
        const Intent& stored,
        const Intent& expected) noexcept {
        // A proposal retains its identity when its durable phase advances.
        const auto& request = expected.request;
        const auto& artifact = expected.artifact;
        return stored.artifact.id == artifact.id &&
            stored.artifact.digest.value == artifact.digest.value &&
            stored.artifact.size_bytes == artifact.size_bytes &&
            stored.request.source_revision_id == request.source_revision_id &&
            stored.request.binding_id == request.binding_id &&
            stored.request.role == request.role &&
            stored.request.retention == request.retention &&
            stored.request.media_type == request.media_type &&
            stored.request.original_name == request.original_name &&
            stored.request.bound_at_ms == request.bound_at_ms;
    }

    static bool same_record(const ArtifactCatalogRecord& record,
                            const Intent& intent) noexcept {
        return record.artifact.id == intent.artifact.id &&
            record.artifact.digest.value == intent.artifact.digest.value &&
            record.artifact.size_bytes == intent.artifact.size_bytes &&
            record.binding.source_revision_id == intent.request.source_revision_id &&
            record.binding.id == intent.request.binding_id &&
            record.binding.role == intent.request.role &&
            record.binding.retention == intent.request.retention &&
            record.binding.media_type == intent.request.media_type &&
            record.binding.original_name == intent.request.original_name &&
            record.binding.bound_at_ms == intent.request.bound_at_ms;
    }

    static ArtifactCatalogRecord record_from(const Artifact& artifact,
                                              const ArtifactBinding& binding,
                                              bool receipt) {
        validate_record(artifact, binding);
        ArtifactCatalogRecord result;
        result.artifact = artifact;
        result.binding = binding;
        result.body_state = BindingBodyState::Materialized;
        result.receipt_finalized = receipt;
        return result;
    }

    template<class Find>
    std::optional<ArtifactCatalogRecord> load_binding_with(
        const ArtifactBindingId& id,
        const Find& find) const {
        const auto binding_payload = find(bindings, id.value());
        if(!binding_payload) return std::nullopt;
        const auto binding = decode_binding(*binding_payload);
        if(binding.id != id) throw InvalidPublicationState("artifact binding key mismatch");
        const auto artifact_payload = find(artifacts, binding.artifact_id.value());
        if(!artifact_payload) throw InvalidPublicationState("artifact binding references missing artifact");
        const auto artifact = decode_artifact(*artifact_payload);
        const auto revision_binding = find(revisions, revision_key(binding.source_revision_id, binding.id));
        if(!revision_binding || *revision_binding != binding.id.value())
            throw InvalidPublicationState("artifact source revision index mismatch");
        const auto receipt = find(receipts, binding.id.value());
        if(receipt) {
            Reader reader(*receipt);
            expect_version(reader, kReceiptVersion);
            if(reader.string() != binding.id.value() || reader.string() != artifact.id.value())
                throw InvalidPublicationState("artifact receipt identity mismatch");
            const auto state = static_cast<BindingBodyState>(reader.u8());
            const auto bound_at_ms = reader.u64();
            reader.end();
            if(state != BindingBodyState::Materialized)
                throw InvalidPublicationState("artifact receipt body state mismatch");
            if(bound_at_ms != binding.bound_at_ms)
                throw InvalidPublicationState("artifact receipt binding time mismatch");
        }
        return record_from(artifact, binding, receipt.has_value());
    }

    std::optional<ArtifactCatalogRecord> load_binding(
        const ArtifactBindingId& id,
        const mdbxc::Transaction& txn) const {
        return load_binding_with(id, [&txn](const auto& table, const std::string& key) {
            return table.find(key, txn);
        });
    }

    struct Publication final {
        std::optional<ArtifactCatalogRecord> binding;
        std::optional<Intent> pending;
    };

    Publication load_publication(const ArtifactBindingId& id, const mdbxc::Transaction& txn) const {
        Publication publication;
        publication.binding = load_binding(id, txn);
        if(const auto payload = intents.find(id.value(), txn))
            publication.pending = decode_intent(*payload);
        const auto& binding = publication.binding;
        const auto& pending = publication.pending;
        if(pending && pending->request.binding_id != id)
            throw InvalidPublicationState("artifact intent key mismatch");
        if(!binding) {
            if(receipts.find(id.value(), txn))
                throw InvalidPublicationState("artifact receipt has no binding");
            if(pending && pending->phase != IntentPhase::Reserved)
                throw InvalidPublicationState("published artifact intent has no binding");
        } else if(binding->receipt_finalized) {
            if(pending)
                throw InvalidPublicationState("finalized artifact binding still has a pending intent");
        } else if(!pending || pending->phase != IntentPhase::CatalogPublished ||
                  !same_record(*binding, *pending)) {
            throw InvalidPublicationState("unfinalized artifact binding has no matching published intent");
        }
        return publication;
    }

    enum class CatalogTransition : std::uint8_t { LostReservation, NeedsFinalization, Finalized };

    CatalogTransition publish_catalog(const Intent& intent) {
        // CAS publication may take place between transactions. Re-check the
        // durable proposal here before writing any catalog rows or advancing it.
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        const auto publication = load_publication(intent.request.binding_id, txn);
        if(publication.binding) {
            txn.rollback();
            if(!same_record(*publication.binding, intent)) return CatalogTransition::LostReservation;
            return publication.binding->receipt_finalized ? CatalogTransition::Finalized
                                                          : CatalogTransition::NeedsFinalization;
        }
        if(!publication.pending || !same_intent(*publication.pending, intent)) {
            txn.rollback();
            return CatalogTransition::LostReservation;
        }
        const auto existing_artifact = artifacts.find(intent.artifact.id.value(), txn);
        if(existing_artifact) {
            const auto stored = decode_artifact(*existing_artifact);
            if(stored.digest.value != intent.artifact.digest.value ||
               stored.size_bytes != intent.artifact.size_bytes)
                throw InvalidPublicationState("artifact digest identity collision");
        } else {
            artifacts.insert_or_assign(intent.artifact.id.value(), encode_artifact(intent.artifact), txn);
        }
        ArtifactBinding binding{
            intent.request.binding_id,
            intent.request.source_revision_id,
            intent.artifact.id,
            intent.request.role,
            intent.request.retention,
            intent.request.media_type,
            intent.request.original_name,
            intent.request.bound_at_ms};
        validate_record(intent.artifact, binding);
        bindings.insert_or_assign(binding.id.value(), encode_binding(binding), txn);
        revisions.insert_or_assign(
            revision_key(binding.source_revision_id, binding.id),
            binding.id.value(),
            txn);
        intents.insert_or_assign(binding.id.value(),
            encode_intent(Intent{intent.request, intent.artifact, IntentPhase::CatalogPublished}), txn);
        txn.commit();
        return CatalogTransition::NeedsFinalization;
    }

    bool finalize(const Intent& intent) {
        auto txn = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        const auto publication = load_publication(intent.request.binding_id, txn);
        const auto& record = publication.binding;
        if(!record || !same_record(*record, intent)) {
            txn.rollback();
            return false;
        }
        if(record->receipt_finalized) {
            txn.rollback();
            return true;
        }
        receipts.insert_or_assign(intent.request.binding_id.value(), encode_receipt(*record), txn);
        intents.erase(intent.request.binding_id.value(), txn);
        txn.commit();
        return true;
    }

    void initialize_schema() {
        auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        const auto stored = marker.find(std::string{kSchemaKey}, read);
        read.rollback();
        if(stored) {
            if(*stored != kSchemaVersion) throw std::runtime_error("unsupported artifact catalog schema");
            return;
        }
        auto write = context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        const auto again = marker.find(std::string{kSchemaKey}, write);
        if(again) {
            if(*again != kSchemaVersion) throw std::runtime_error("unsupported artifact catalog schema");
            write.commit();
            return;
        }
        marker.insert_or_assign(std::string{kSchemaKey}, std::string{kSchemaVersion}, write);
        write.commit();
    }

    void recover() {
        std::vector<std::pair<std::string, std::string>> pending;
        {
            auto txn = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            intents.load(pending, txn);
            txn.commit();
        }
        for(const auto& row : pending) {
            // The enumeration only discovers work. Re-read the live proposal
            // and its binding together; an earlier worker may have finished it.
            auto read = context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
            const auto publication = load_publication(ArtifactBindingId(row.first), read);
            read.rollback();
            if(!publication.pending) continue;
            const auto& intent = *publication.pending;
            std::string geometry_diagnostic;
            if(validate_key_geometry(intent.request, intent.artifact, geometry_diagnostic) !=
               ArtifactCatalogStatus::Ok) {
                throw InvalidPublicationState("artifact catalog cannot replay stored intent: " +
                    geometry_diagnostic + "; intent preserved for owner inspection");
            }
            const auto probe = cas.probe(intent.artifact.id);
            if(probe.status == RawBlobStatus::NotFound) {
                if(publication.binding) {
                    throw std::runtime_error("published artifact binding lost its Raw CAS body");
                }
                continue;
            }
            if(probe.status != RawBlobStatus::Ok || !probe.metadata ||
               probe.metadata->size_bytes != intent.artifact.size_bytes) {
                throw std::runtime_error("artifact intent CAS body failed recovery validation");
            }
            inject(ArtifactCatalogFaultPoint::BeforeRecoveryCatalogTransition);
            const auto transition = publish_catalog(intent);
            if(transition == CatalogTransition::NeedsFinalization)
                static_cast<void>(finalize(intent));
        }
    }

    std::shared_ptr<MdbxStorageContext> context;
    std::string prefix;
    mutable std::mutex mutex;
    mdbxc::KeyValueTable<std::string, std::string> marker;
    mdbxc::KeyValueTable<std::string, std::string> artifacts;
    mdbxc::KeyValueTable<std::string, std::string> bindings;
    mdbxc::KeyValueTable<std::string, std::string> revisions;
    mdbxc::KeyValueTable<std::string, std::string> intents;
    mdbxc::KeyValueTable<std::string, std::string> receipts;
    FileRawBlobStore cas;
    std::uint64_t max_full_body_bytes;
    ArtifactCatalogFaultInjector fault_injector;
};

MdbxArtifactCatalog::MdbxArtifactCatalog(MdbxArtifactCatalogOptions options)
    : m_impl(std::make_unique<Impl>(std::move(options))) {}

bool mdbx_detail::ArtifactCatalogReadAccess::matches_namespace(
    const MdbxArtifactCatalog& store, std::string_view prefix,
    const mdbxc::Transaction& transaction
) {
    return store.m_impl->prefix == prefix &&
           ArtifactMetadataReader::matches_read_snapshot(*store.m_impl->context, transaction);
}

mdbx_detail::ArtifactMetadataReadResult<ArtifactCatalogRecord>
mdbx_detail::ArtifactCatalogReadAccess::find(
    const MdbxArtifactCatalog& store,
    const ArtifactBindingId& binding_id,
    const mdbxc::Transaction& transaction,
    ArtifactMetadataReadLimits limits
) {
    if(binding_id.empty()) throw std::invalid_argument("empty artifact binding id");
    const auto& impl = *store.m_impl;
    ArtifactMetadataReadResult<ArtifactCatalogRecord> result;
    ArtifactMetadataReader reader(*impl.context, transaction, limits, result.charge);
    // The catalog instance already owns these DBIs. Read their snapshot
    // directly; do not enter a writer's mutex or run catalog recovery.
    try {
        const auto schema = reader.find(impl.marker.dbi_name(), kSchemaKey);
        if(!schema) {
            result.status = ArtifactMetadataReadStatus::Unavailable;
            return result;
        }
        if(*schema != kSchemaVersion) {
            result.status = ArtifactMetadataReadStatus::Incompatible;
            return result;
        }
        result.record = impl.load_binding_with(binding_id,
            [&reader](const auto& table, std::string_view key) {
                return reader.find(table.dbi_name(), key);
            });
        result.status = result.record ? ArtifactMetadataReadStatus::Found
                                      : ArtifactMetadataReadStatus::Missing;
    } catch(const ArtifactMetadataReadFailure& error) {
        result.status = error.status;
    } catch(const UnsupportedPayloadVersion&) {
        result.status = ArtifactMetadataReadStatus::Incompatible;
    } catch(const InvalidPublicationState&) {
        result.status = ArtifactMetadataReadStatus::Malformed;
    }
    return result;
}

MdbxArtifactCatalog::~MdbxArtifactCatalog() = default;

const std::shared_ptr<MdbxStorageContext>& MdbxArtifactCatalog::storage_context() const noexcept {
    return m_impl->context;
}

const std::string& MdbxArtifactCatalog::table_prefix() const noexcept {
    return m_impl->prefix;
}

ArtifactCatalogResult MdbxArtifactCatalog::ingest(
    const ArtifactCatalogIngestRequest& request) {
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if(request.source_revision_id.empty() || request.binding_id.empty() || request.role.empty() ||
       !known_retention(request.retention))
        return failure(ArtifactCatalogStatus::InvalidArgument, "artifact ingest intent is incomplete");
    if(request.retention == ArtifactRetentionClass::ReferenceOnly)
        return failure(ArtifactCatalogStatus::InvalidArgument,
                       "Raw ingest requires a materialized retention class");

    BlobDigest digest;
    digest.value = sha256(request.body);
    const Artifact artifact{artifact_id_for_digest(digest), digest,
                            static_cast<std::uint64_t>(request.body.size())};
    const Intent intent{request, artifact, IntentPhase::Reserved};
    std::string geometry_diagnostic;
    if(const auto status = m_impl->validate_key_geometry(request, artifact, geometry_diagnostic);
       status != ArtifactCatalogStatus::Ok)
        return failure(status, geometry_diagnostic);

    Impl::Publication publication;
    bool created_intent = false;
    try {
        // Reservation and its conflict decision are one writer transaction.
        // This is the cross-process ownership boundary; no stale read result
        // is used to justify an unconditional upsert.
        auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::WRITABLE);
        publication = m_impl->load_publication(request.binding_id, txn);
        if(publication.binding) {
            txn.rollback();
            if(!Impl::same_record(*publication.binding, intent))
                return failure(ArtifactCatalogStatus::Conflict, "artifact binding already points elsewhere");
        } else if(publication.pending) {
            txn.rollback();
            if(!Impl::same_intent(*publication.pending, intent))
                return failure(ArtifactCatalogStatus::Conflict,
                               "binding id already has a different pending ingest intent");
        } else {
            m_impl->inject(ArtifactCatalogFaultPoint::BeforeIntent);
            if(!m_impl->intents.insert(request.binding_id.value(), encode_intent(intent), txn)) {
                txn.rollback();
                return failure(ArtifactCatalogStatus::Conflict,
                               "binding reservation was concurrently claimed");
            }
            created_intent = true;
            txn.commit();
        }
    } catch(const InvalidPublicationState& error) {
        return failure(ArtifactCatalogStatus::Corrupt, error.what());
    }
    if(created_intent) {
        m_impl->inject(ArtifactCatalogFaultPoint::AfterIntent);
    }

    if(publication.binding) {
        auto& existing = *publication.binding;
        const auto probe = m_impl->cas.probe(existing.artifact.id);
        const auto probe_result = probe_status(
            probe.status, probe.metadata, existing.artifact.size_bytes);
        if(probe_result != ArtifactCatalogStatus::Ok)
            return failure(probe_result, "existing artifact binding has no verified Raw CAS body");
        if(!existing.receipt_finalized) {
            try {
                if(!m_impl->finalize(intent))
                    return failure(ArtifactCatalogStatus::Conflict,
                                   "artifact finalization no longer owns its binding");
            } catch(const InvalidPublicationState& error) {
                return failure(ArtifactCatalogStatus::Corrupt, error.what());
            }
            existing.receipt_finalized = true;
        }
        return ArtifactCatalogResult{ArtifactCatalogStatus::Ok, std::move(existing), {}};
    }
    m_impl->inject(ArtifactCatalogFaultPoint::BeforeCasPublication);
    const auto stored = m_impl->cas.put(request.body);
    if(stored.status != RawBlobStatus::Ok || !stored.metadata)
        return failure(ArtifactCatalogStatus::IoError,
                       "Raw CAS publication failed: " + stored.diagnostic);
    if(stored.metadata->artifact_id != artifact.id || stored.metadata->size_bytes != artifact.size_bytes)
        return failure(ArtifactCatalogStatus::Corrupt, "Raw CAS publication identity mismatch");
    m_impl->inject(ArtifactCatalogFaultPoint::AfterCasPublication);
    m_impl->inject(ArtifactCatalogFaultPoint::BeforeCatalogCommit);
    try {
        if(m_impl->publish_catalog(intent) == Impl::CatalogTransition::LostReservation) {
            return failure(ArtifactCatalogStatus::Conflict, "artifact publication no longer owns its intent");
        }
    } catch(const InvalidPublicationState& error) {
        return failure(ArtifactCatalogStatus::Corrupt, error.what());
    }
    m_impl->inject(ArtifactCatalogFaultPoint::AfterCatalogCommit);
    m_impl->inject(ArtifactCatalogFaultPoint::BeforeReceiptFinalization);
    try {
        if(!m_impl->finalize(intent))
            return failure(ArtifactCatalogStatus::Conflict,
                           "artifact finalization no longer owns its binding");
    } catch(const InvalidPublicationState& error) {
        return failure(ArtifactCatalogStatus::Corrupt, error.what());
    }
    return ArtifactCatalogResult{ArtifactCatalogStatus::Ok,
                                 Impl::record_from(artifact,
                                                   ArtifactBinding{request.binding_id,
                                                                   request.source_revision_id,
                                                                   artifact.id,
                                                                   request.role,
                                                                   request.retention,
                                                                   request.media_type,
                                                                   request.original_name,
                                                                   request.bound_at_ms},
                                                   true), {}};
}

ArtifactCatalogResult MdbxArtifactCatalog::read_binding(
    const ArtifactBindingId& binding_id) const {
    if(binding_id.empty()) return failure(ArtifactCatalogStatus::InvalidArgument, "empty artifact binding id");
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    ArtifactCatalogRecord record;
    {
        auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
        try {
            const auto loaded = m_impl->load_binding(binding_id, txn);
            txn.commit();
            if(!loaded) return failure(ArtifactCatalogStatus::NotFound, "artifact binding was not found");
            record = *loaded;
        } catch(...) {
            txn.rollback();
            throw;
        }
    }
    const auto probe = m_impl->cas.probe(record.artifact.id);
    const auto probe_result = probe_status(
        probe.status, probe.metadata, record.artifact.size_bytes);
    if(probe_result != ArtifactCatalogStatus::Ok)
        return failure(probe_result,
                       "catalog binding has no verified Raw CAS body");
    return ArtifactCatalogResult{ArtifactCatalogStatus::Ok, std::move(record), {}};
}

ArtifactCatalogResult MdbxArtifactCatalog::read_binding_metadata(
    const ArtifactBindingId& binding_id) const {
    if(binding_id.empty())
        return failure(ArtifactCatalogStatus::InvalidArgument,
                       "empty artifact binding id");
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    auto txn = m_impl->context->connection()->transaction(
        mdbxc::TransactionMode::READ_ONLY);
    try {
        const auto loaded = m_impl->load_binding(binding_id, txn);
        txn.commit();
        if(!loaded)
            return failure(ArtifactCatalogStatus::NotFound,
                           "artifact binding was not found");
        return ArtifactCatalogResult{
            ArtifactCatalogStatus::Ok, *loaded, {}};
    } catch(...) {
        txn.rollback();
        throw;
    }
}

ArtifactCatalogResult MdbxArtifactCatalog::read_binding_in_transaction(
    const ArtifactBindingId& binding_id,
    const mdbxc::Transaction& transaction
) const {
    if(binding_id.empty())
        return failure(ArtifactCatalogStatus::InvalidArgument,
                       "empty artifact binding id");
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return read_binding_for_hold(binding_id, transaction);
}

ArtifactCatalogResult MdbxArtifactCatalog::read_binding_for_hold(
    const ArtifactBindingId& binding_id,
    const mdbxc::Transaction& transaction
) const {
    // The overlay already owns a shared-context transaction. It must not take
    // the catalog operation mutex while holding the MDBX writer lock.
    try {
        const auto record = m_impl->load_binding(binding_id, transaction);
        if(!record)
            return failure(ArtifactCatalogStatus::NotFound,
                           "artifact binding was not found");
        return ArtifactCatalogResult{ArtifactCatalogStatus::Ok, *record, {}};
    } catch(const std::exception& error) {
        return failure(ArtifactCatalogStatus::Corrupt, error.what());
    }
}

ArtifactCatalogCollectionResult MdbxArtifactCatalog::read_source_revision_bindings(
    const SourceRevisionId& source_revision_id) const {
    if(source_revision_id.empty())
        return ArtifactCatalogCollectionResult{
            ArtifactCatalogStatus::InvalidArgument, {}, "empty source revision id"};
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    ArtifactCatalogCollectionResult result;
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    const auto prefix = revision_prefix(source_revision_id);
    const auto upper = bytewise_prefix_successor(prefix);
    if(!upper) {
        txn.commit();
        return ArtifactCatalogCollectionResult{
            ArtifactCatalogStatus::NotFound, {}, "source revision was not found"};
    }
    m_impl->revisions.for_each_range(
        prefix, *upper, [&](const std::string& key, const std::string& binding_id) {
            if(key.compare(0, prefix.size(), prefix) != 0) return false;
            if(key.size() == prefix.size())
                throw InvalidPublicationState("artifact revision index key has no binding suffix");
            const ArtifactBindingId id(binding_id);
            const auto record = m_impl->load_binding(id, txn);
            if(!record || record->binding.source_revision_id != source_revision_id)
                throw std::runtime_error("artifact revision index binding mismatch");
            result.records.push_back(*record);
            return true;
        },
        txn);
    txn.commit();
    for(const auto& record : result.records) {
        const auto probe = m_impl->cas.probe(record.artifact.id);
        const auto status = probe_status(
            probe.status, probe.metadata, record.artifact.size_bytes);
        if(status != ArtifactCatalogStatus::Ok) {
            result.records.clear();
            result.status = status;
            result.diagnostic = "source revision binding has no verified Raw CAS body";
            return result;
        }
    }
    result.status = result.records.empty() ? ArtifactCatalogStatus::NotFound
                                           : ArtifactCatalogStatus::Ok;
    if(result.records.empty()) result.diagnostic = "source revision was not found";
    return result;
}

ArtifactCatalogResult MdbxArtifactCatalog::read_source_revision(
    const SourceRevisionId& source_revision_id) const {
    const auto collection = read_source_revision_bindings(source_revision_id);
    if(collection.status != ArtifactCatalogStatus::Ok || collection.records.empty())
        return failure(collection.status, collection.diagnostic);
    if(collection.records.size() != 1U)
        return failure(ArtifactCatalogStatus::Conflict,
                       "source revision has multiple bindings; enumerate them explicitly");
    return ArtifactCatalogResult{
        ArtifactCatalogStatus::Ok, collection.records.front(), {}};
}

ArtifactCatalogReadResult MdbxArtifactCatalog::read_body(
    const ArtifactBindingId& binding_id) const {
    const auto record = read_binding(binding_id);
    if(record.status != ArtifactCatalogStatus::Ok || !record.record)
        return read_failure(record.status, record.diagnostic);
    const auto cas_limit = m_impl->cas.max_read_range_bytes();
    if(record.record->artifact.size_bytes > m_impl->max_full_body_bytes ||
       record.record->artifact.size_bytes > cas_limit)
        return read_failure(ArtifactCatalogStatus::InvalidArgument,
                            "full-body materialization exceeds the catalog or CAS range budget");
    if(record.record->artifact.size_bytes >
       static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
        return read_failure(ArtifactCatalogStatus::InvalidArgument,
                            "full-body materialization exceeds size_t");
    std::string bytes;
    bytes.reserve(static_cast<std::size_t>(record.record->artifact.size_bytes));
    const auto part = m_impl->cas.read_range(
        record.record->artifact.id, 0, record.record->artifact.size_bytes);
    if(part.status != RawBlobStatus::Ok)
        return read_failure(map_raw_status(part.status), part.diagnostic);
    bytes = part.bytes;
    return ArtifactCatalogReadResult{ArtifactCatalogStatus::Ok, std::move(bytes), {}};
}

ArtifactCatalogReadResult MdbxArtifactCatalog::read_body_range(
    const ArtifactBindingId& binding_id,
    std::uint64_t offset,
    std::uint64_t length) const {
    return read_body_range(
        binding_id, offset, length,
        (std::numeric_limits<std::uint64_t>::max)());
}

ArtifactCatalogReadResult MdbxArtifactCatalog::read_body_range(
    const ArtifactBindingId& binding_id,
    std::uint64_t offset,
    std::uint64_t length,
    std::uint64_t verification_budget_bytes) const {
    const auto record = read_binding_metadata(binding_id);
    if(record.status != ArtifactCatalogStatus::Ok || !record.record)
        return read_failure(record.status, record.diagnostic);
    if(offset > record.record->artifact.size_bytes ||
       length > record.record->artifact.size_bytes - offset)
        return read_failure(ArtifactCatalogStatus::InvalidArgument,
                            "artifact body range is outside the catalog body");
    if(length > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
        return read_failure(ArtifactCatalogStatus::InvalidArgument,
                            "artifact body range exceeds size_t");
    if(length > m_impl->cas.max_read_range_bytes())
        return read_failure(ArtifactCatalogStatus::InvalidArgument,
                            "artifact body range exceeds the configured CAS range budget");
    const auto part = m_impl->cas.read_range_bounded(
        record.record->artifact.id, offset, length, verification_budget_bytes);
    if(part.status == RawBlobStatus::InvalidArgument) {
        return read_failure(ArtifactCatalogStatus::Corrupt,
                            "Raw CAS body is shorter than its catalog metadata");
    }
    if(part.status != RawBlobStatus::Ok)
        return read_failure(map_raw_status(part.status), part.diagnostic);
    if(part.bytes.size() != static_cast<std::size_t>(length))
        return read_failure(ArtifactCatalogStatus::Corrupt,
                            "Raw CAS range returned an unexpected size");
    return ArtifactCatalogReadResult{ArtifactCatalogStatus::Ok, part.bytes, {}};
}

void MdbxArtifactCatalog::recover() {
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->recover();
}

std::vector<ArtifactId> MdbxArtifactCatalog::gc_candidates() const {
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    std::vector<std::pair<std::string, std::string>> artifact_rows;
    std::vector<std::pair<std::string, std::string>> binding_rows;
    std::set<std::string> referenced;
    auto txn = m_impl->context->connection()->transaction(mdbxc::TransactionMode::READ_ONLY);
    m_impl->artifacts.load(artifact_rows, txn);
    m_impl->bindings.load(binding_rows, txn);
    for(const auto& row : binding_rows) referenced.insert(decode_binding(row.second).artifact_id.value());
    txn.commit();
    std::vector<ArtifactId> result;
    for(const auto& row : artifact_rows) {
        const auto artifact = decode_artifact(row.second);
        if(referenced.find(artifact.id.value()) == referenced.end()) result.push_back(artifact.id);
    }
    return result;
}

const FileRawBlobStore& MdbxArtifactCatalog::raw_cas() const noexcept { return m_impl->cas; }

} // namespace agent_memory

#endif
