// Functional work counters on one fixed conversation. No wall-clock claim.
#include <agent_memory/storage/ConversationStore.hpp>
#include <iostream>
#include <stdexcept>

namespace am = agent_memory;

int main() {
    for (const unsigned count : {32u, 64u, 128u, 256u, 512u}) {
        am::ConversationStoreOptions config;
        config.allocation_namespace = "fixture";
        am::InMemoryConversationStore store(config);
        const am::ConversationStoreAccess access{am::ScopeId{"scope-a"}, "policy-a"};
        const am::ConversationRef conversation{"fixture", am::ConversationId{std::uint64_t{1}}};
        if (store.create_conversation(access, conversation).status != am::ConversationWriteStatus::Applied)
            throw std::runtime_error("create");
        for (std::uint64_t id = 1; id <= count; ++id) {
            am::ConversationEntry entry;
            entry.ref = {conversation, am::EntryId{id}, am::EventRevision{std::uint64_t{1}}};
            entry.scope = access.scope;
            entry.actor = am::ActorRef{"fixture", am::ActorId{std::uint64_t{7}}};
            entry.llm_role = am::ConversationLlmRole::User;
            entry.payload = am::ConversationMessageCreated{{std::string(128, 'a'), {}}};
            if (store.append(access, am::make_conversation_envelope(std::move(entry))).status
                != am::ConversationWriteStatus::Applied)
                throw std::runtime_error("append");
        }
        for (bool current : {false, true}) {
            std::optional<am::ConversationContinuation> cursor;
            am::ConversationReadLimits limits;
            limits.max_items = 8;
            std::size_t visited = 0, decoded = 0, emitted = 0, pages = 0;
            do {
                const auto page = current ? store.read_current(access, conversation, limits, cursor)
                                          : store.read_history(access, conversation, limits, cursor);
                if (++pages > count || page.status != (page.continuation ? am::ConversationReadStatus::Partial
                                                                      : am::ConversationReadStatus::Complete))
                    throw std::runtime_error("unexpected page");
                cursor = page.continuation;
                visited += page.visited_records;
                decoded += page.decoded_bytes;
                for (const auto& item : page.messages)
                    if (item.origin.entry.value() != ++emitted) throw std::runtime_error("current order");
                for (const auto& item : page.records)
                    if (item.envelope.metadata.ref.entry.value() != ++emitted) throw std::runtime_error("history order");
            } while (cursor);
            if (emitted != count) throw std::runtime_error("missing item");
            std::cout << (current ? "current" : "history") << ' ' << count << ' ' << pages << ' '
                      << visited << ' ' << decoded << '\n';
        }
    }
}
