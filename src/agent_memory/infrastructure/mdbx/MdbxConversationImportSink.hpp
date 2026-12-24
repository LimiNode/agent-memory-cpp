#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_CONVERSATION_IMPORT_SINK_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_CONVERSATION_IMPORT_SINK_HPP_INCLUDED

/// \file MdbxConversationImportSink.hpp
/// \brief Explicit opt-in creation or opening of a canonical Conversation profile.

#if AGENT_MEMORY_HAS_MDBX
#include <agent_memory/infrastructure/mdbx/MdbxStorageContext.hpp>
#include <agent_memory/ingestion/ConversationSourceImporter.hpp>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

namespace agent_memory {

/// \brief Persisted admission quotas. Zero forbids new consumption.
struct ConversationDurableQuotas final {
    ConversationDurableQuotas(std::uint64_t conversations, std::uint64_t entries,
        std::uint64_t revisions_per_entry, std::uint64_t canonical_bytes,
        std::uint64_t mapping_rows, std::uint64_t mapping_bytes) noexcept;

    std::uint64_t conversations;
    std::uint64_t entries;
    std::uint64_t revisions_per_entry;
    std::uint64_t canonical_bytes;
    std::uint64_t mapping_rows;
    std::uint64_t mapping_bytes;
};

/// \brief Immutable persisted admission and physical input limits.
struct ConversationDurableDescriptor final {
    ConversationCodecLimits codec;
    std::uint64_t max_observation_bytes = 2U * 1024U * 1024U;
    std::uint64_t max_transaction_bytes = 32U * 1024U * 1024U;
    std::uint64_t bucket_rows = 16;
    std::uint64_t bucket_bytes = 8U * 1024U * 1024U;
};

/// \brief Requirements for a profile in an already-configured shared environment.
struct ConversationDurableProfileOptions final {
    ConversationDurableProfileOptions(std::string allocation_namespace,
        ConversationDurableQuotas quotas, std::uint64_t map_upper_bytes,
        std::uint64_t map_growth_bytes);

    std::string allocation_namespace;
    std::string table_prefix = "agent_memory"; ///< Exact physical selector, not a path.
    ConversationDurableDescriptor descriptor;
    ConversationDurableQuotas quotas;
    std::uint64_t map_upper_bytes;  ///< Required actual environment setting, not a resize request.
    std::uint64_t map_growth_bytes; ///< Required actual environment setting, not a resize request.
    std::uint64_t other_profile_peak_dbis = 0; ///< Include all co-resident DBIs and reserves.
    std::uint64_t max_live_bytes = 128U * 1024U * 1024U; ///< Instance charged buffers, not RSS.
    std::uint64_t max_read_raw_bytes = 32U * 1024U * 1024U;
    std::uint64_t max_read_rows = 262144;
    std::uint64_t max_current_cache_bytes = 0; ///< Instance-only cache; disabled by default.
};

enum class ConversationDurableProfileFailure {
    Missing, AlreadyExists, Incompatible, Corrupt, ResourceLimit
};

/// \brief A construction refusal classified without parsing diagnostic text.
class ConversationDurableProfileError final : public std::runtime_error {
public:
    explicit ConversationDurableProfileError(ConversationDurableProfileFailure);
    [[nodiscard]] ConversationDurableProfileFailure code() const noexcept { return m_code; }
private:
    ConversationDurableProfileFailure m_code;
};

/// \brief Create the profile only if all three selected tables are absent.
///
/// The presence check and initialization use one writer transaction. The
/// context is retained; the sink never shuts down a host-attached connection.
/// Expected operations return the existing read/write statuses. Backend or
/// integrity failures may throw. If commit acknowledgement is lost, reconcile
/// from the store (or retry the original observation under the same occurrence
/// key); an exception does not establish that the transaction rolled back.
/// Creation may have committed even if opening the committed tables fails.
/// Resolve such a refusal with open-existing; recreate attached sinks after
/// a host connection is disconnected and reopened.
/// Calls may run concurrently using separate backend transactions. Do not
/// close the connection or destroy the sink while operations or references to
/// its borrowed history are in use. Owning results and continuations can
/// outlive the sink; continuations are not accepted by a different instance.
///
/// \throws std::invalid_argument Invalid configuration values.
/// \throws ConversationDurableProfileError Expected profile refusal.
/// \throws std::runtime_error Operational backend failure.
[[nodiscard]] std::unique_ptr<IConversationImportSink>
create_mdbx_conversation_import_sink(std::shared_ptr<MdbxStorageContext> context,
    const ConversationDurableProfileOptions& profile);

/// \brief Open a compatible existing profile; never initialize or migrate.
///
/// The verification transaction is read-only, but the sink requires a writable
/// environment. Ownership, operation and failure rules are the same as for
/// create_mdbx_conversation_import_sink().
[[nodiscard]] std::unique_ptr<IConversationImportSink>
open_mdbx_conversation_import_sink(std::shared_ptr<MdbxStorageContext> context,
    const ConversationDurableProfileOptions& profile);

} // namespace agent_memory
#endif

#endif
