#pragma once
#ifndef AGENT_MEMORY_HEADER_TOOLS_CONVERSATION_QUALIFICATION_CURRENT_PROBE_SUPPORT_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_CONVERSATION_QUALIFICATION_CURRENT_PROBE_SUPPORT_HPP_INCLUDED

// Shared mechanics of the synthetic interval, journal and Current probes.
// Each executable is a separate, private qualification target.
#include <agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp>
#include <agent_memory/storage/ConversationStoreInternal.hpp>
#include <mdbx_containers/common.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace am = agent_memory;
namespace cd = am::detail::conversation_durable;
namespace {
using Clock = std::chrono::steady_clock;
using Id = std::uint64_t;
using Status = am::ConversationMessageState;
constexpr Id kMiB = 1024 * 1024;
constexpr Id kTail = 64;
constexpr Id kPage = 32;
void require(bool ok, const char* message) {
    if(!ok) throw std::runtime_error(message);
}
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
am::ConversationRef conversation() { return {"current-screen", am::ConversationId{std::uint64_t{1}}}; }
am::ConversationStoreAccess access() { return {am::ScopeId{"screen"}, "screen-host-policy"}; }
am::ConversationSourceObservation observation(std::size_t id, const std::string& text) {
    am::ConversationSourceObservation result;
    result.conversation = conversation(); result.scope = access().scope; result.producer = "authored-screen-v1";
    result.source.identity = am::ConversationSourceIdentity::ExternalEvent;
    result.source.event = am::ExternalObjectRef{"fixture", "current-screen", "run", "event", std::nullopt,
        am::ExternalObjectKey{std::to_string(id)}};
    result.source.revision = am::SourceRevisionId{"authored-v1"};
    result.source.adapter_recipe = "current-screen-v1";
    result.source.evidence = {am::ArtifactBindingId{"authored-screen"}, "records/" + std::to_string(id)};
    result.llm_role = am::ConversationLlmRole::User;
    result.payload = am::ConversationSourceMessage{am::ConversationSourceMessageKind::Created, {text, {}}};
    return result;
}
struct FixtureOptions final {
    // Opt in to a distinct large plain fixture. Never change a stored quota.
    bool large = false;
    bool scale_limits = false;
    cd::QualificationHooks hooks{};
};
struct Store final {
    std::shared_ptr<am::MdbxStorageContext> context;
    std::unique_ptr<cd::MdbxConversationDurable> sink;
    Store(const std::string& path, bool initialize, bool extended = true, std::uint64_t cache_bytes = 0,
        FixtureOptions fixture = {}) {
        require(!fixture.scale_limits || fixture.large, "scale overrides require a large fixture");
        const Id entries = fixture.large ? 131072 : 65536;
        mdbxc::Config config;
        config.pathname = path; config.no_subdir = true; config.relative_to_exe = false;
        config.max_dbs = 96; config.size_upper = (fixture.large ? 512 : 256) * kMiB; config.growth_step = kMiB;
        config.sync_durable = true; config.writemap_mode = false;
        context = am::MdbxStorageContext::attach(mdbxc::Connection::create(config));
        MDBX_envinfo info{};
        require(mdbx_env_info_ex(context->connection()->env_handle(), nullptr, &info, sizeof(info)) == MDBX_SUCCESS,
            "environment geometry unavailable");
        cd::DurableOptions options(context, conversation().allocation_namespace,
            {4, entries, 1024, 256 * kMiB, entries, 256 * kMiB}, {info.mi_geo.upper, info.mi_geo.grow});
        options.allow_initialize = initialize;
        if(extended) { options.max_live_bytes = 256 * kMiB; options.max_read_raw_bytes = 256 * kMiB; }
        options.max_current_cache_bytes = cache_bytes;
        if(fixture.scale_limits) {
            options.max_read_rows = 262146;
            options.max_live_bytes = 512 * kMiB;
        }
        sink = std::make_unique<cd::MdbxConversationDurable>(std::move(options), fixture.hooks);
    }
};
am::ConversationImportOptions oracle_options() {
    am::ConversationImportOptions result;
    result.store.allocation_namespace = conversation().allocation_namespace;
    result.store.max_entries = 65536; result.store.max_revisions_per_entry = 1024;
    result.store.max_storage_bytes = 256 * kMiB;
    result.max_mappings = 65536; result.max_mapping_bytes = 256 * kMiB;
    return result;
}
am::ConversationReadLimits limits(std::size_t page, bool extended) {
    am::ConversationReadLimits result;
    result.max_items = page;
    if(extended) { result.max_visited_records = 262144; result.max_decoded_bytes = 256 * kMiB; }
    return result;
}

void require_current_page_equal(const am::ConversationReadResult& actual,
    const am::ConversationReadResult& expected, const char* context) {
    // Work counters are intentionally not semantic parity fields: a cache hit
    // need not decode the reference store's full history again.
    require(actual.status == expected.status && actual.commit_generation == expected.commit_generation &&
        actual.output_bytes == expected.output_bytes && actual.messages.size() == expected.messages.size() &&
        actual.records.empty() && expected.records.empty() &&
        (actual.status == am::ConversationReadStatus::Partial) == expected.continuation.has_value(), context);
    for(std::size_t i = 0; i < actual.messages.size(); ++i) {
        const auto& x = actual.messages[i]; const auto& y = expected.messages[i];
        require(x.origin == y.origin && x.state == y.state && x.content_ref == y.content_ref &&
            x.status == y.status && x.is_snapshot_origin == y.is_snapshot_origin &&
            x.content.has_value() == y.content.has_value(), "Current oracle identity mismatch");
        if(x.content) require(x.content->text == y.content->text && x.content->attachments == y.content->attachments,
            "Current oracle content mismatch");
        am::ConversationEnvelope x_metadata, y_metadata;
        x_metadata.metadata = am::copy_conversation_metadata(x.origin_metadata);
        y_metadata.metadata = am::copy_conversation_metadata(y.origin_metadata);
        x_metadata.payload = am::ConversationPayload{am::ConversationSnapshotObserved{{"metadata-probe", {}}}};
        y_metadata.payload = am::ConversationPayload{am::ConversationSnapshotObserved{{"metadata-probe", {}}}};
        require(am::serialize_conversation_envelope(x_metadata) == am::serialize_conversation_envelope(y_metadata),
            "Current oracle metadata mismatch");
    }
}


} // namespace
#endif
