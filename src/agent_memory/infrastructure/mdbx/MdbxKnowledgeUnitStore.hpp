#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_KNOWLEDGE_UNIT_STORE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_KNOWLEDGE_UNIT_STORE_HPP_INCLUDED

/// \file MdbxKnowledgeUnitStore.hpp
/// \brief MDBX-backed M0 knowledge-unit envelope store.

#include <agent_memory/storage/IKnowledgeUnitStore.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#if AGENT_MEMORY_HAS_MDBX

#include "MdbxStorageContext.hpp"

namespace mdbxc {
class Transaction;
}

namespace agent_memory {

    namespace mdbx_detail {
        struct KnowledgeUnitReadAccess;
    }

    /// Maximum number of knowledge-unit requests in one durable batch.
    inline constexpr std::size_t kMdbxKnowledgeUnitMaxBatchSize = 128;
    inline constexpr std::size_t kMdbxCanonicalCensusMaxRows = 4096;
    inline constexpr std::size_t kMdbxCanonicalCensusMaxBytes = 1024U * 1024U;

    struct MdbxCanonicalCensusLimits final {
        std::size_t max_rows = kMdbxCanonicalCensusMaxRows;
        std::size_t max_bytes = kMdbxCanonicalCensusMaxBytes;
    };

    enum class MdbxCanonicalCensusStatus {
        Complete,
        BudgetExceeded,
        UnsupportedLayout
    };

    struct MdbxCanonicalCensus final {
        MdbxCanonicalCensusStatus status = MdbxCanonicalCensusStatus::UnsupportedLayout;
        /// Owned envelopes, including non-active entries. Empty on refusal.
        std::vector<KnowledgeUnitEnvelope> units;
        /// In-range index rows inspected; includes the row proving truncation.
        std::size_t index_rows_examined = 0;
        /// Charged key and value bytes. The index census excludes fixed metadata.
        std::size_t bytes_examined = 0;
        /// Primary table rows inspected, including bookkeeping and the N+1 witness.
        std::size_t primary_rows_examined = 0;
    };

    /// \brief Configuration for the durable M0 knowledge-unit store.
    struct MdbxKnowledgeUnitStoreOptions final {
        std::string path;
        std::string table_prefix = "agent_memory";
        bool relative_to_exe = false;
    std::int64_t max_dbs = kDefaultMdbxMaxDbs;
    std::shared_ptr<MdbxStorageContext> context;
    std::string publication_token_guard_table_name;
};

    struct MdbxKnowledgeUnitPublicationGuard final {
        std::string table_name;
        /// ResourceId key of the token table and of the guarded source.
        std::string key;
        std::string expected_token;
    };

    /// \brief Transactional envelope store with content-key deduplication.
    ///
    /// The first M0 profile persists inline `SourceRefSummary` values only.
    /// `primary_text` is a bounded retrieval seed; canonical body bytes and
    /// locator-backed payloads remain separate capabilities. Exact hydration
    /// and multi-source identity are intentionally deferred in M0.
    class MdbxKnowledgeUnitStore final : public IKnowledgeUnitStore {
    public:
        explicit MdbxKnowledgeUnitStore(MdbxKnowledgeUnitStoreOptions options);
        ~MdbxKnowledgeUnitStore() override;

        MdbxKnowledgeUnitStore(const MdbxKnowledgeUnitStore&) = delete;
        MdbxKnowledgeUnitStore& operator=(const MdbxKnowledgeUnitStore&) = delete;

        /// Encodes one envelope with the store's versioned v1 payload codec.
        ///
        /// This narrow codec hook is provided for opt-in storage pilots. It
        /// does not open MDBX or alter the legacy store's physical tables.
        [[nodiscard]] static std::string encode_envelope_payload(
            const KnowledgeUnitEnvelope& envelope
        );

        /// Decodes one envelope with the store's versioned v1 payload codec.
        ///
        /// Invalid, unsupported, or corrupt payloads are rejected with
        /// `std::runtime_error`.
        [[nodiscard]] static KnowledgeUnitEnvelope decode_envelope_payload(
            std::string_view payload
        );

        void upsert(KnowledgeUnitEnvelope envelope) override;

        [[nodiscard]] bool erase(const KnowledgeUnitId& id) override;

        [[nodiscard]] std::vector<KnowledgeUnitId> scan_by_scope_and_kind(
            const ScopeId& scope_id,
            KnowledgeUnitKind kind
        ) const override;

        [[nodiscard]] std::vector<KnowledgeUnitId> scan_by_scope(
            const ScopeId& scope_id
        ) const override;

        [[nodiscard]] KnowledgeUnitEnvelope create_or_get_unit(
            KnowledgeUnitCreateRequest request
        ) override;

        [[nodiscard]] KnowledgeUnitEnvelope create_or_get_unit_guarded(
            KnowledgeUnitCreateRequest request,
            MdbxKnowledgeUnitPublicationGuard guard
        );

        /// Creates or replays a bounded batch in one writable MDBX transaction.
        ///
        /// The batch is atomic: validation, content-key deduplication, id
        /// allocation, envelope writes, and by-kind index updates all commit
        /// together or none of them become visible. Empty and oversized
        /// batches are rejected.
        [[nodiscard]] std::vector<KnowledgeUnitEnvelope> create_or_get_units(
            std::vector<KnowledgeUnitCreateRequest> requests
        );

        /// Creates or replays a bounded batch while checking one durable token
        /// in the same writable transaction as every envelope and index write.
        /// Every request must contain exactly one source whose ResourceId equals
        /// `guard.key`; a stale or cross-resource token rejects the whole batch
        /// without partial publication.
        [[nodiscard]] std::vector<KnowledgeUnitEnvelope> create_or_get_units_guarded(
            std::vector<KnowledgeUnitCreateRequest> requests,
            MdbxKnowledgeUnitPublicationGuard guard
        );

        [[nodiscard]] std::optional<KnowledgeUnitEnvelope> find(
            const KnowledgeUnitId& id
        ) const override;

        /// \brief Reads one envelope from a caller-owned read transaction.
        ///
        /// This overload is intentionally narrow: it lets a frontier reader
        /// combine unit and resource reads without emulating a snapshot with
        /// sequential adapter-owned transactions.
        [[nodiscard]] std::optional<KnowledgeUnitEnvelope> find_in_transaction(
            const KnowledgeUnitId& id,
            const mdbxc::Transaction& transaction,
            std::size_t max_payload_bytes = std::numeric_limits<std::size_t>::max(),
            std::size_t* observed_payload_bytes = nullptr
        ) const;

        /// \brief Reads a bounded scope/kind census for the backend coordinator.
        ///
        /// Uses one caller-owned active read-only transaction in this context.
        /// Complete requires exhausting the prefix; a row beyond max_rows is
        /// observed without decoding it. Limits apply before copying values or
        /// decoding envelopes; zero is a literal limit. Legacy packed index rows
        /// refuse as UnsupportedLayout without migration or full materialization.
        /// No returned envelope borrows storage or implies current eligibility.
        /// \throws std::invalid_argument for an invalid scope, kind, budget or
        /// transaction (foreign, inactive or writable).
        /// \throws MdbxPersistedMetadataError for inconsistent persisted rows.
        [[nodiscard]] MdbxCanonicalCensus census_in_transaction(
            const ScopeId& scope_id,
            KnowledgeUnitKind kind,
            const mdbxc::Transaction& transaction,
            MdbxCanonicalCensusLimits limits = {}
        ) const;

        /// Bounded reference census of primary envelopes, independent of by-kind membership.
        /// All primary rows (including out-of-scope rows and bookkeeping) consume budget.
        /// Complete describes only primary population, not current eligibility or search coverage.
        [[nodiscard]] MdbxCanonicalCensus primary_census_in_transaction(
            const ScopeId& scope_id,
            KnowledgeUnitKind kind,
            const mdbxc::Transaction& transaction,
            MdbxCanonicalCensusLimits limits
        ) const;

        [[nodiscard]] std::optional<KnowledgeUnitId> find_by_content_key(
            const KnowledgeUnitKey& key
        ) const override;

        [[nodiscard]] KnowledgeUnitEnvelope update_mutable_fields(
            const KnowledgeUnitId& id,
            KnowledgeUnitMutablePatch patch
        ) override;

    private:
        class Impl;
        std::unique_ptr<Impl> m_impl;
        friend struct mdbx_detail::KnowledgeUnitReadAccess;
    };

} // namespace agent_memory

#endif // AGENT_MEMORY_HAS_MDBX

#endif
