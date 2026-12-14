#include "MdbxResourceManifestStorage.hpp"

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxResourceManifestReadInternal.hpp"
#include "MdbxPointReadBudgetInternal.hpp"

#include <mdbx_containers/KeyValueTable.hpp>

#include <cctype>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace agent_memory {

    namespace {

        constexpr std::string_view RESOURCE_MANIFEST_PAYLOAD_VERSION_V1 =
            "agent_memory.resource_manifest.v1";
        constexpr std::string_view RESOURCE_MANIFEST_PAYLOAD_VERSION_V2 =
            "agent_memory.resource_manifest.v2";
        constexpr std::string_view RESOURCE_MANIFEST_PAYLOAD_VERSION_V3 =
            "agent_memory.resource_manifest.v3";
        constexpr std::string_view RESOURCE_MANIFEST_PAYLOAD_VERSION_V4 =
            "agent_memory.resource_manifest.v4";
        constexpr std::string_view RESOURCE_MANIFEST_PAYLOAD_VERSION_V5 =
            "agent_memory.resource_manifest.v5";
        constexpr std::string_view RESOURCE_MANIFEST_PAYLOAD_VERSION_V6 =
            "agent_memory.resource_manifest.v6";

        std::string sanitize_table_part(std::string value) {
            if(value.empty()) {
                return "agent_memory";
            }

            for(char& c : value) {
                const auto unsigned_c = static_cast<unsigned char>(c);
                if(!std::isalnum(unsigned_c)) {
                    c = '_';
                }
            }
            return value;
        }

        std::string table_name(const std::string& prefix, std::string_view suffix) {
            std::string result = sanitize_table_part(prefix);
            result.push_back('_');
            result.append(suffix.data(), suffix.size());
            return result;
        }

        void append_size(std::string& payload, std::size_t value) {
            payload += std::to_string(value);
            payload.push_back(':');
        }

        void append_string(std::string& payload, std::string_view value) {
            append_size(payload, value.size());
            payload.append(value.data(), value.size());
        }

        void append_uint64(std::string& payload, std::uint64_t value) {
            append_string(payload, std::to_string(value));
        }

        void append_manifest_state(std::string& payload, ResourceManifestState state) {
            append_string(
                payload,
                state == ResourceManifestState::Active ? "active" : "erase_pending"
            );
        }

        void append_body_digest(
            std::string& payload,
            const std::optional<ResourceBodyDigest>& digest
        ) {
            if(!digest) {
                append_string(payload, "none");
                return;
            }

            switch(digest->algorithm) {
            case ResourceBodyDigestAlgorithm::Sha256:
                append_string(payload, "sha256");
                break;
            default:
                throw std::invalid_argument("Unsupported resource body digest algorithm");
            }
            std::string bytes;
            bytes.reserve(digest->bytes.size());
            for(const auto byte : digest->bytes) {
                bytes.push_back(static_cast<char>(byte));
            }
            append_string(payload, bytes);
        }

        void append_text_origin(
            std::string& payload,
            SourceTextOrigin origin,
            const std::optional<DerivedTextProvenance>& provenance
        ) {
            switch(origin) {
            case SourceTextOrigin::OriginalText:
                if(provenance) {
                    throw std::invalid_argument(
                        "OriginalText resource revision must not carry derived provenance"
                    );
                }
                append_string(payload, "original");
                return;
            case SourceTextOrigin::DerivedExtraction:
                if(!provenance || !is_valid_derived_text_provenance(*provenance)) {
                    throw std::invalid_argument(
                        "DerivedExtraction resource revision requires complete provenance"
                    );
                }
                append_string(payload, "derived");
                append_string(payload, provenance->source_media_type);
                append_string(payload, provenance->extractor_id);
                append_string(payload, provenance->extractor_version);
                return;
            }
            throw std::invalid_argument("Unsupported resource text origin");
        }

        class PayloadReader final {
        public:
            explicit PayloadReader(std::string_view payload)
                : m_payload(payload) {}

            [[nodiscard]] std::size_t read_size() {
                if(m_position >= m_payload.size()) {
                    throw std::runtime_error("Unexpected end of payload");
                }

                std::size_t value = 0;
                bool has_digit = false;
                while(m_position < m_payload.size() && m_payload[m_position] != ':') {
                    const unsigned char c = static_cast<unsigned char>(m_payload[m_position]);
                    if(!std::isdigit(c)) {
                        throw std::runtime_error("Invalid payload size marker");
                    }
                    const auto digit = static_cast<std::size_t>(
                        c - static_cast<unsigned char>('0')
                    );
                    if(value > (std::numeric_limits<std::size_t>::max() - digit) / 10) {
                        throw std::runtime_error("Payload size marker overflow");
                    }
                    value = value * 10 + digit;
                    has_digit = true;
                    ++m_position;
                }

                if(!has_digit || m_position >= m_payload.size() || m_payload[m_position] != ':') {
                    throw std::runtime_error("Missing payload size delimiter");
                }

                ++m_position;
                return value;
            }

            [[nodiscard]] std::string read_string() {
                const auto size = read_size();
                if(size > m_payload.size() - m_position) {
                    throw std::runtime_error("Payload string exceeds available data");
                }

                std::string value{m_payload.data() + m_position, size};
                m_position += size;
                return value;
            }

            [[nodiscard]] std::uint64_t read_uint64() {
                const auto text = read_string();
                if(text.empty()) {
                    throw std::runtime_error("Missing uint64 payload value");
                }

                std::uint64_t value = 0;
                for(const unsigned char c : text) {
                    if(!std::isdigit(c)) {
                        throw std::runtime_error("Invalid uint64 payload value");
                    }
                    const auto digit = static_cast<std::uint64_t>(
                        c - static_cast<unsigned char>('0')
                    );
                    if(value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10U) {
                        throw std::runtime_error("Uint64 payload value overflow");
                    }
                    value = value * 10U + digit;
                }
                return value;
            }

            void require_end() const {
                if(m_position != m_payload.size()) {
                    throw std::runtime_error("Unexpected trailing payload data");
                }
            }

        private:
            std::string_view m_payload;
            std::size_t m_position = 0;
        };

        void append_record(std::string& payload, const DerivedRecordRef& record) {
            append_string(payload, to_string(record.kind));
            append_string(payload, record.chunk_id.value());
            append_string(payload, record.key);
            append_uint64(payload, record.ordinal);
        }

        DerivedRecordRef read_record(PayloadReader& reader) {
            DerivedRecordKind kind = DerivedRecordKind::Custom;
            if(!parse_derived_record_kind(reader.read_string(), kind)) {
                throw std::runtime_error("Invalid derived record kind");
            }

            const auto chunk_id = reader.read_string();
            auto key = reader.read_string();
            const auto ordinal = reader.read_uint64();
            if(ordinal > std::numeric_limits<std::uint32_t>::max()) {
                throw std::runtime_error("Derived record ordinal overflow");
            }

            return DerivedRecordRef{
                kind,
                ChunkId{chunk_id},
                std::move(key),
                static_cast<std::uint32_t>(ordinal)
            };
        }

        ResourceManifestState read_manifest_state(PayloadReader& reader) {
            const auto text = reader.read_string();
            if(text == "active") {
                return ResourceManifestState::Active;
            }
            if(text == "erase_pending") {
                return ResourceManifestState::ErasePending;
            }
            throw std::runtime_error("Invalid resource manifest state");
        }

        std::optional<ResourceBodyDigest> read_body_digest(PayloadReader& reader) {
            const auto algorithm = reader.read_string();
            if(algorithm == "none") {
                return std::nullopt;
            }
            if(algorithm != "sha256") {
                throw std::runtime_error("Unsupported resource body digest algorithm");
            }

            const auto bytes = reader.read_string();
            if(bytes.size() != ResourceBodyDigest{}.bytes.size()) {
                throw std::runtime_error("Invalid SHA-256 resource body digest length");
            }

            ResourceBodyDigest digest;
            for(std::size_t index = 0; index < digest.bytes.size(); ++index) {
                digest.bytes[index] = static_cast<std::uint8_t>(
                    static_cast<unsigned char>(bytes[index])
                );
            }
            return digest;
        }

        void read_text_origin(
            PayloadReader& reader,
            ResourceRevision& revision
        ) {
            const auto origin = reader.read_string();
            if(origin == "original") {
                revision.text_origin = SourceTextOrigin::OriginalText;
                revision.derived_text_provenance.reset();
                return;
            }
            if(origin == "derived") {
                revision.text_origin = SourceTextOrigin::DerivedExtraction;
                revision.derived_text_provenance = DerivedTextProvenance{
                    reader.read_string(),
                    reader.read_string(),
                    reader.read_string()
                };
                return;
            }
            throw std::runtime_error("Unsupported resource text origin");
        }

        std::string serialize_manifest(const ResourceManifest& manifest) {
            if(!is_valid_resource_manifest(manifest)) {
                throw std::invalid_argument("ResourceManifest is invalid");
            }

            std::string payload;
            append_string(payload, RESOURCE_MANIFEST_PAYLOAD_VERSION_V6);
            append_string(payload, manifest.revision.resource_id.value());
            append_uint64(payload, manifest.revision.generation);
            append_uint64(payload, manifest.revision.content_hash);
            append_uint64(payload, manifest.revision.pipeline_config_hash);
            append_body_digest(payload, manifest.revision.body_digest);
            append_text_origin(
                payload,
                manifest.revision.text_origin,
                manifest.revision.derived_text_provenance
            );
            append_manifest_state(payload, manifest.state);
            append_size(payload, manifest.records.size());
            for(const auto& record : manifest.records) {
                append_record(payload, record);
            }
            append_size(payload, manifest.pending_reclaim_records.size());
            for(const auto& record : manifest.pending_reclaim_records) {
                append_record(payload, record);
            }
            append_string(payload, manifest.schema.schema_id);
            append_uint64(payload, manifest.schema.schema_version);
            return payload;
        }

        ResourceManifest deserialize_manifest(
            std::string_view payload,
            std::size_t max_records = std::numeric_limits<std::size_t>::max()) {
            PayloadReader reader{payload};
            const auto version = reader.read_string();
            if(
                version != RESOURCE_MANIFEST_PAYLOAD_VERSION_V1
                && version != RESOURCE_MANIFEST_PAYLOAD_VERSION_V2
                && version != RESOURCE_MANIFEST_PAYLOAD_VERSION_V3
                && version != RESOURCE_MANIFEST_PAYLOAD_VERSION_V4
                && version != RESOURCE_MANIFEST_PAYLOAD_VERSION_V5
                && version != RESOURCE_MANIFEST_PAYLOAD_VERSION_V6
            ) {
                throw std::runtime_error("Unsupported resource manifest payload version");
            }

            ResourceManifest manifest;
            manifest.revision.resource_id = ResourceId{reader.read_string()};
            manifest.revision.generation = reader.read_uint64();
            manifest.revision.content_hash = reader.read_uint64();
            manifest.revision.pipeline_config_hash = reader.read_uint64();
            if(
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V3 ||
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V4 ||
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V5
                || version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V6
            ) {
                manifest.revision.body_digest = read_body_digest(reader);
            }
            if(version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V6) {
                read_text_origin(reader, manifest.revision);
            }
            if(
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V2 ||
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V3 ||
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V4 ||
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V5 ||
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V6
            ) {
                manifest.state = read_manifest_state(reader);
            }

            const auto count = reader.read_size();
            if(count > max_records) {
                throw std::length_error("resource manifest exceeds its record budget");
            }
            for(std::size_t i = 0; i < count; ++i) {
                manifest.records.push_back(read_record(reader));
            }
            if(
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V4 ||
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V5 ||
                version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V6
            ) {
                const auto pending_count = reader.read_size();
                if(pending_count > max_records - count) {
                    throw std::length_error("resource manifest exceeds its record budget");
                }
                for(std::size_t i = 0; i < pending_count; ++i) {
                    manifest.pending_reclaim_records.push_back(read_record(reader));
                }
            }
            if(version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V5 ||
               version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V6) {
                manifest.schema.schema_id = reader.read_string();
                const auto schema_version = reader.read_uint64();
                if(schema_version > std::numeric_limits<std::uint32_t>::max()) {
                    throw std::runtime_error(
                        "Resource manifest schema version exceeds uint32 range"
                    );
                }
                manifest.schema.schema_version = static_cast<std::uint32_t>(schema_version);
            }
            reader.require_end();

            if(version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V1) {
                manifest.payload_version = ResourceManifestPayloadVersion::V1;
            } else if(version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V2) {
                manifest.payload_version = ResourceManifestPayloadVersion::V2;
            } else if(version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V3) {
                manifest.payload_version = ResourceManifestPayloadVersion::V3;
            } else if(version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V4) {
                manifest.payload_version = ResourceManifestPayloadVersion::V4;
            } else if(version == RESOURCE_MANIFEST_PAYLOAD_VERSION_V5) {
                manifest.payload_version = ResourceManifestPayloadVersion::V5;
            } else {
                manifest.payload_version = ResourceManifestPayloadVersion::V6;
            }

            if(!is_valid_resource_manifest(manifest)) {
                throw std::runtime_error("Invalid resource manifest payload");
            }
            return manifest;
        }

    } // namespace

    class MdbxResourceManifestStorage::Impl final {
    public:
        explicit Impl(MdbxResourceManifestStorageOptions options)
            : m_table_prefix(sanitize_table_part(std::move(options.table_prefix)))
            , m_context(options.context ? std::move(options.context)
                                        : MdbxStorageContext::open(
                                              options.path,
                                              options.relative_to_exe,
                                              options.max_dbs))
            , m_connection(m_context->connection())
            , m_manifests(m_connection, table_name(m_table_prefix, "resource_manifests"))
            , m_publication_guard_table_name(options.publication_guard_table_name)
            , m_publication_guard_table(
                  options.publication_guard_table_name.empty()
                      ? nullptr
                      : std::make_unique<mdbxc::KeyValueTable<std::string, std::string>>(
                            m_connection,
                            options.publication_guard_table_name
                        )
              ),
              m_publication_token_guard_table_name(
                  options.publication_token_guard_table_name
              ),
              m_publication_token_guard_table(
                  options.publication_token_guard_table_name.empty()
                      ? nullptr
                      : std::make_unique<mdbxc::KeyValueTable<std::string, std::string>>(
                            m_connection,
                            options.publication_token_guard_table_name
                        )
              ) {}

        void upsert_manifest(ResourceManifest manifest) {
            m_manifests.insert_or_assign(
                manifest.revision.resource_id.value(),
                serialize_manifest(manifest)
            );
        }

        void upsert_manifest_if_unchanged(
            ResourceManifest manifest,
            const std::optional<ResourceManifest>& expected,
            const std::optional<MdbxManifestPublicationGuard>& guard = std::nullopt
        ) {
            const auto key = manifest.revision.resource_id.value();
            const auto payload = serialize_manifest(manifest);
            const auto expected_payload = expected
                ? std::optional<std::string>{serialize_manifest(*expected)}
                : std::nullopt;
            auto txn = m_connection->transaction(mdbxc::TransactionMode::WRITABLE);
            if(guard) {
                if(guard->table_name.empty() || guard->key.empty()) {
                    txn.rollback();
                    throw std::invalid_argument("manifest publication guard is incomplete");
                }
                if(!m_publication_guard_table ||
                   guard->table_name != m_publication_guard_table_name) {
                    txn.rollback();
                    throw std::invalid_argument(
                        "manifest publication guard table is not configured"
                    );
                }
                const auto current_guard = m_publication_guard_table->find(guard->key, txn);
                if(!current_guard ||
                   (guard->expected_token.empty() && *current_guard != guard->expected_value)) {
                    txn.rollback();
                    throw std::runtime_error("manifest publication fence rejected the update");
                }
                if(!guard->expected_token.empty()) {
                    if(!m_publication_token_guard_table ||
                       guard->token_table_name != m_publication_token_guard_table_name) {
                        txn.rollback();
                        throw std::invalid_argument(
                            "manifest publication token table is not configured"
                        );
                    }
                    const auto token = m_publication_token_guard_table->find(
                        guard->key,
                        txn
                    );
                    if(!token || *token != guard->expected_token) {
                        txn.rollback();
                        throw std::runtime_error(
                            "manifest publication fence rejected the token"
                        );
                    }
                }
            }
            const auto current = m_manifests.find(key, txn);
            if(current != expected_payload) {
                txn.rollback();
                throw std::runtime_error(
                    "resource manifest changed before conditional publication"
                );
            }
            m_manifests.insert_or_assign(key, payload, txn);
            txn.commit();
        }

        [[nodiscard]] std::optional<ResourceManifest> find_manifest(
            const ResourceId& resource_id
        ) const {
            auto txn = m_context->connection()->transaction(
                mdbxc::TransactionMode::READ_ONLY
            );
            const auto result = find_manifest_in_transaction(
                resource_id, txn, std::numeric_limits<std::size_t>::max(), nullptr);
            txn.commit();
            return result;
        }

        [[nodiscard]] std::optional<ResourceManifest> find_manifest_in_transaction(
            const ResourceId& resource_id,
            const mdbxc::Transaction& txn,
            const std::size_t max_payload_bytes,
            std::size_t* observed_payload_bytes
        ) const {
            const auto payload = m_manifests.find(resource_id.value(), txn);
            if(!payload) {
                return std::nullopt;
            }
            if(observed_payload_bytes) *observed_payload_bytes = payload->size();
            if(payload->size() > max_payload_bytes) {
                throw std::runtime_error("resource manifest payload exceeds frontier read budget");
            }
            auto manifest = deserialize_manifest(*payload);
            if(manifest.revision.resource_id != resource_id) {
                throw std::runtime_error(
                    "Resource manifest key does not match payload resource id"
                );
            }
            return manifest;
        }

        [[nodiscard]] bool erase_manifest(const ResourceId& resource_id) {
            return m_manifests.erase(resource_id.value());
        }

        [[nodiscard]] bool matches_namespace(const MdbxStorageContext& context,
                                             std::string_view prefix) const noexcept {
            return m_connection.get() == context.connection().get() && m_table_prefix == prefix;
        }

        [[nodiscard]] std::optional<ResourceManifest> find_bounded(
            const ResourceId& resource_id,
            const mdbxc::Transaction& transaction,
            std::size_t max_payload_bytes,
            std::size_t max_records,
            std::size_t* remaining_metadata_bytes
        ) const {
            auto* handle = transaction.handle();
            auto* env = m_connection->env_handle();
            if(!env || !handle || mdbx_txn_env(handle) != env)
                throw std::invalid_argument("manifest read requires the local MDBX environment");
            const auto flags = mdbx_txn_flags(handle);
            if(flags == MDBX_TXN_INVALID || (flags & MDBX_TXN_BLOCKED) != 0 ||
               (flags & MDBX_TXN_RDONLY) == 0)
                throw std::invalid_argument("manifest read requires an active read-only snapshot");
            const auto max_key_size = mdbx_env_get_maxkeysize_ex(env, MDBX_DB_DEFAULTS);
            if(resource_id.empty() || max_key_size <= 0 ||
               resource_id.value().size() > static_cast<std::size_t>(max_key_size))
                throw std::invalid_argument("manifest read identity is invalid");

            mdbxc::SerializeScratch scratch;
            const auto key = mdbxc::serialize_key(resource_id.value(), scratch);
            mdbx_detail::debit_point_read_bytes(remaining_metadata_bytes, key.iov_len);
            MDBX_dbi dbi{};
            mdbxc::check_mdbx(mdbx_dbi_open(handle, m_manifests.dbi_name().c_str(),
                                           MDBX_DB_DEFAULTS, &dbi), "open manifest read table");
            MDBX_val value{};
            const auto status = mdbx_get(handle, dbi, &key, &value);
            if(status == MDBX_NOTFOUND) return std::nullopt;
            mdbxc::check_mdbx(status, "read resource manifest");
            if(value.iov_len > max_payload_bytes)
                throw std::length_error("resource manifest exceeds its byte budget");
            mdbx_detail::debit_point_read_bytes(remaining_metadata_bytes, value.iov_len);
            const auto bytes = value.iov_len == 0 ? std::string_view{} :
                std::string_view{static_cast<const char*>(value.iov_base), value.iov_len};
            auto manifest = deserialize_manifest(bytes, max_records);
            if(manifest.revision.resource_id != resource_id)
                throw std::runtime_error("Resource manifest key does not match payload resource id");
            return manifest;
        }

    private:
        std::string m_table_prefix;
        std::shared_ptr<MdbxStorageContext> m_context;
        std::shared_ptr<mdbxc::Connection> m_connection;
        mdbxc::KeyValueTable<std::string, std::string> m_manifests;
        std::string m_publication_guard_table_name;
        std::unique_ptr<mdbxc::KeyValueTable<std::string, std::string>>
            m_publication_guard_table;
        std::string m_publication_token_guard_table_name;
        std::unique_ptr<mdbxc::KeyValueTable<std::string, std::string>>
            m_publication_token_guard_table;
    };

    MdbxResourceManifestStorage::MdbxResourceManifestStorage(
        MdbxResourceManifestStorageOptions options
    )
        : m_impl(std::make_unique<Impl>(std::move(options))) {}

    MdbxResourceManifestStorage::~MdbxResourceManifestStorage() = default;

    MdbxResourceManifestStorage::MdbxResourceManifestStorage(
        MdbxResourceManifestStorage&& other
    ) noexcept = default;

    MdbxResourceManifestStorage& MdbxResourceManifestStorage::operator=(
        MdbxResourceManifestStorage&& other
    ) noexcept = default;

    void MdbxResourceManifestStorage::upsert_manifest(ResourceManifest manifest) {
        m_impl->upsert_manifest(std::move(manifest));
    }

    void MdbxResourceManifestStorage::upsert_manifest_if_unchanged(
        ResourceManifest manifest,
        const std::optional<ResourceManifest>& expected
    ) {
        m_impl->upsert_manifest_if_unchanged(std::move(manifest), expected);
    }

    void MdbxResourceManifestStorage::upsert_manifest_if_unchanged_guarded(
        ResourceManifest manifest,
        const std::optional<ResourceManifest>& expected,
        MdbxManifestPublicationGuard guard
    ) {
        m_impl->upsert_manifest_if_unchanged(
            std::move(manifest),
            expected,
            std::move(guard)
        );
    }

    std::optional<ResourceManifest> MdbxResourceManifestStorage::find_manifest(
        const ResourceId& resource_id
    ) const {
        return m_impl->find_manifest(resource_id);
    }

    std::optional<ResourceManifest>
    MdbxResourceManifestStorage::find_manifest_in_transaction(
        const ResourceId& resource_id,
        const mdbxc::Transaction& transaction,
        const std::size_t max_payload_bytes,
        std::size_t* observed_payload_bytes
    ) const {
        return m_impl->find_manifest_in_transaction(
            resource_id, transaction, max_payload_bytes, observed_payload_bytes);
    }

    bool MdbxResourceManifestStorage::erase_manifest(const ResourceId& resource_id) {
        return m_impl->erase_manifest(resource_id);
    }

    std::optional<ResourceManifest> mdbx_detail::ResourceManifestReadAccess::find_bounded(
        const MdbxResourceManifestStorage& store,
        const ResourceId& resource,
        const mdbxc::Transaction& transaction,
        std::size_t max_payload_bytes,
        std::size_t max_records,
        std::size_t* remaining_metadata_bytes
    ) {
        return store.m_impl->find_bounded(
            resource, transaction, max_payload_bytes, max_records, remaining_metadata_bytes);
    }

    bool mdbx_detail::ResourceManifestReadAccess::matches_namespace(
        const MdbxResourceManifestStorage& store, const MdbxStorageContext& context,
        std::string_view table_prefix
    ) noexcept {
        return store.m_impl->matches_namespace(context, table_prefix);
    }

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX
