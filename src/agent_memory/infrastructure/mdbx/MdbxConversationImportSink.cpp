#include "MdbxConversationImportSink.hpp"

#if AGENT_MEMORY_HAS_MDBX
#include "MdbxConversationDurableInternal.hpp"

#include <utility>

namespace agent_memory {
namespace {

using detail::conversation_durable::CodecCode;
using detail::conversation_durable::CodecError;
using detail::conversation_durable::DurableOptions;
using detail::conversation_durable::MdbxConversationDurable;
using detail::conversation_durable::ProfileBootstrap;

const char* description(ConversationDurableProfileFailure code) noexcept {
    switch(code) {
    case ConversationDurableProfileFailure::Missing: return "Conversation profile does not exist";
    case ConversationDurableProfileFailure::AlreadyExists: return "Conversation profile tables already exist";
    case ConversationDurableProfileFailure::Incompatible: return "Incompatible Conversation profile or environment";
    case ConversationDurableProfileFailure::Corrupt: return "Unreadable Conversation profile metadata";
    case ConversationDurableProfileFailure::ResourceLimit: return "Conversation profile bootstrap resource limit";
    }
    return "Conversation profile refusal";
}

std::unique_ptr<IConversationImportSink> make_sink(std::shared_ptr<MdbxStorageContext> context,
    const ConversationDurableProfileOptions& profile, ProfileBootstrap mode) {
    const auto& q = profile.quotas;
    DurableOptions options{std::move(context), profile.allocation_namespace,
        {q.conversations, q.entries, q.revisions_per_entry, q.canonical_bytes, q.mapping_rows,
            q.mapping_bytes},
        {profile.map_upper_bytes, profile.map_growth_bytes}};
    const auto& d = profile.descriptor;
    options.descriptor = {d.codec, d.max_observation_bytes, d.max_transaction_bytes,
        d.bucket_rows, d.bucket_bytes};
    options.table_prefix = profile.table_prefix;
    options.other_profile_peak_dbis = profile.other_profile_peak_dbis;
    options.max_live_bytes = profile.max_live_bytes;
    options.max_read_raw_bytes = profile.max_read_raw_bytes;
    options.max_read_rows = profile.max_read_rows;
    options.max_current_cache_bytes = profile.max_current_cache_bytes;
    try {
        return std::make_unique<MdbxConversationDurable>(std::move(options), mode);
    } catch(const CodecError& error) {
        switch(error.code()) {
        case CodecCode::InvalidLimits:
        case CodecCode::InvalidValue:
            throw std::invalid_argument("Invalid Conversation durable descriptor");
        case CodecCode::UnsupportedSchema:
            throw ConversationDurableProfileError(ConversationDurableProfileFailure::Incompatible);
        case CodecCode::Corruption:
            throw ConversationDurableProfileError(ConversationDurableProfileFailure::Corrupt);
        case CodecCode::ResourceLimit:
            throw ConversationDurableProfileError(ConversationDurableProfileFailure::ResourceLimit);
        }
        throw;
    }
}

} // namespace

ConversationDurableQuotas::ConversationDurableQuotas(std::uint64_t conversations,
    std::uint64_t entries, std::uint64_t revisions_per_entry, std::uint64_t canonical_bytes,
    std::uint64_t mapping_rows, std::uint64_t mapping_bytes) noexcept
    : conversations(conversations), entries(entries), revisions_per_entry(revisions_per_entry),
      canonical_bytes(canonical_bytes), mapping_rows(mapping_rows), mapping_bytes(mapping_bytes) {}

ConversationDurableProfileOptions::ConversationDurableProfileOptions(std::string allocation_namespace,
    ConversationDurableQuotas quotas, std::uint64_t map_upper_bytes, std::uint64_t map_growth_bytes)
    : allocation_namespace(std::move(allocation_namespace)), quotas(quotas),
      map_upper_bytes(map_upper_bytes), map_growth_bytes(map_growth_bytes) {}

ConversationDurableProfileError::ConversationDurableProfileError(ConversationDurableProfileFailure code)
    : std::runtime_error(description(code)), m_code(code) {}

std::unique_ptr<IConversationImportSink>
create_mdbx_conversation_import_sink(std::shared_ptr<MdbxStorageContext> context,
    const ConversationDurableProfileOptions& profile) {
    return make_sink(std::move(context), profile, ProfileBootstrap::CreateOnly);
}

std::unique_ptr<IConversationImportSink>
open_mdbx_conversation_import_sink(std::shared_ptr<MdbxStorageContext> context,
    const ConversationDurableProfileOptions& profile) {
    return make_sink(std::move(context), profile, ProfileBootstrap::OpenExisting);
}

} // namespace agent_memory
#endif
