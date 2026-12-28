#include <agent_memory/storage/DurableRecordStore.hpp>
#include <agent_memory/storage/ManagedMemoryFacade.hpp>

#include <iostream>
#include <string>
#include <string_view>

namespace {

using namespace agent_memory;

class ProjectMemoryPolicy final : public IManagedMemoryAccessPolicy {
public:
    [[nodiscard]] bool can_read(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return true;
    }

    [[nodiscard]] bool can_edit(
        std::string_view principal, const ManagedMemoryKey& key,
        const ManagedMemoryRef&) const override {
        if(principal == "agent-a") {
            return key.name == "task" || key.name == "instructions";
        }
        if(principal == "agent-b") {
            return key.name == "task";
        }
        return principal == "agent-c" && key.name == "review";
    }

    [[nodiscard]] bool can_rebind(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return true;
    }

    [[nodiscard]] bool can_delete(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return false;
    }
};

bool require(bool condition, const char* message) {
    if(!condition) {
        std::cerr << message << '\n';
    }
    return condition;
}

CanonicalDocumentRevision project_document() {
    return CanonicalDocumentRevision{
        DocumentId{"multi-agent-project"},
        0,
        Metadata{},
        {
            ContentBlock{ContentBlockId{"task"}, 1, ContentBlockKind::Paragraph,
                         std::nullopt, "Prepare the first release."},
            ContentBlock{ContentBlockId{"instructions"}, 1, ContentBlockKind::Paragraph,
                         std::nullopt, "Preserve C++17 and review every change."},
            ContentBlock{ContentBlockId{"review"}, 1, ContentBlockKind::Paragraph,
                         std::nullopt, "Review pending."}
        }
    };
}

bool append_receipt(
    InMemoryDurableRecordStore& store, const RecordStreamId& stream,
    std::string_view operation, std::string_view detail) {
    const auto head = store.head(stream);
    if(head.status != RecordReadStatus::Found || !head.head) {
        return false;
    }
    const auto sequence = head.head->next_sequence;
    const ByteBuffer payload(detail.begin(), detail.end());
    const auto digest = digest_record_payload(
        RecordPayloadProfile{"multi-agent-scenario", 1},
        ByteView{payload.data(), payload.size()});
    const RecordBatchId batch_id{stream.scope, std::string(operation) + "-" +
        std::to_string(sequence)};
    const RecordBatch batch{
        batch_id,
        {*head.head},
        {{RecordRef{stream, sequence}, digest, payload, head.head->last_digest}}
    };
    return store.append_batch(batch) == RecordMutationStatus::Committed &&
        store.lookup_commit(batch_id).status == RecordReadStatus::Found;
}

} // namespace

int main() {
    using namespace agent_memory;

    InMemoryCanonicalContentStore content;
    if(!require(content.create_document(project_document()), "document creation failed")) {
        return 1;
    }

    ProjectMemoryPolicy policy;
    ManagedMemoryFacade publisher(content, content, policy, "agent-a");
    ManagedMemoryFacade implementer(content, content, policy, "agent-b");
    ManagedMemoryFacade reviewer(content, content, policy, "agent-c");
    const DocumentId document{"multi-agent-project"};

    const ManagedMemoryKey task{"project", "task"};
    const ManagedMemoryKey instructions{"project", "instructions"};
    const ManagedMemoryKey review{"project", "review"};

    auto published = publisher.bind(task, document, ContentBlockId{"task"});
    if(!require(published.succeeded(), "publisher could not bind task")) return 1;
    auto published_task = publisher.append(
        task, published.reference->document_revision,
        " Published by agent A.", "publish-task");
    if(!require(published_task.succeeded(), "publisher could not publish task")) return 1;

    // The implementer binds to the current canonical revision and accepts the task.
    auto accepted_binding = implementer.bind(task, document, ContentBlockId{"task"});
    if(!require(accepted_binding.succeeded(), "implementer could not accept task")) return 1;
    auto accepted = implementer.append(
        task, accepted_binding.reference->document_revision,
        " Accepted by agent B.", "accept-task");
    if(!require(accepted.succeeded(), "implementer could not record acceptance")) return 1;

    // The publisher rebases its alias before correcting the shared task.
    published = publisher.bind(task, document, ContentBlockId{"task"}, std::nullopt,
                               published.reference->binding_revision);
    if(!require(published.succeeded(), "publisher rebase failed")) return 1;
    auto corrected = publisher.replace(
        task, published.reference->document_revision,
        "Prepare the first release. Published and corrected by agent A.");
    if(!require(corrected.succeeded(), "publisher correction failed")) return 1;

    // B's old view must not silently overwrite A's correction.
    const auto stale = implementer.replace(
        task, accepted.reference->document_revision, "stale implementation");
    if(!require(stale.status == ManagedMemoryStatus::Conflict,
                "stale implementer update was not rejected")) return 1;
    const auto rebased = implementer.bind(
        task, document, ContentBlockId{"task"}, std::nullopt,
        accepted.reference->binding_revision);
    if(!require(rebased.succeeded(), "implementer rebase failed")) return 1;
    const auto resumed = implementer.append(
        task, implementer.read(task).reference->document_revision,
        " Resumed after review.", "resume-task");
    if(!require(resumed.succeeded(), "implementer could not resume")) return 1;

    auto review_binding = reviewer.bind(review, document, ContentBlockId{"review"});
    if(!require(review_binding.succeeded(), "reviewer could not bind review")) return 1;
    const auto reviewed = reviewer.replace(
        review, review_binding.reference->document_revision,
        "Reviewed by agent C; correction is safe.");
    if(!require(reviewed.succeeded(), "reviewer could not publish review")) return 1;

    auto instruction_binding = publisher.bind(
        instructions, document, ContentBlockId{"instructions"});
    if(!require(instruction_binding.succeeded(), "publisher could not bind instructions")) return 1;
    const auto updated_instructions = publisher.append(
        instructions, instruction_binding.reference->document_revision,
        " Agent C must review corrections.", "update-instructions");
    if(!require(updated_instructions.succeeded(), "instructions update failed")) return 1;

    const auto read_only_instruction_binding = implementer.bind(
        instructions, document, ContentBlockId{"instructions"});
    if(!require(read_only_instruction_binding.succeeded(),
                "implementer could not read instructions")) return 1;
    const auto denied = implementer.replace(
        instructions, updated_instructions.reference
            ? updated_instructions.reference->document_revision : 0U,
        "unauthorized instruction");
    if(!require(denied.status == ManagedMemoryStatus::Denied,
                "host policy did not deny instruction edit")) return 1;

    // A host can persist the alias state and restore it after an agent restart.
    const auto persisted = implementer.snapshot_bindings();
    ManagedMemoryFacade restarted_implementer(content, content, policy, "agent-b");
    if(!require(restarted_implementer.restore_bindings(persisted),
                "implementer restart could not restore bindings")) return 1;
    const auto resumed_view = restarted_implementer.read(task);
    if(!require(resumed_view.succeeded() && resumed_view.block &&
                resumed_view.block->text.find("Resumed after review.") != std::string::npos,
                "restored implementer view is incomplete")) return 1;

    // Receipts remain host-owned and can be recorded independently of canonical text.
    const ScopeId scope{"multi-agent-scenario"};
    InMemoryDurableRecordStore receipts(RecordStoreOptions{scope});
    const RecordStreamId actions{scope, "project/actions"};
    if(!require(append_receipt(receipts, actions, "publish", "agent-a published task") &&
                append_receipt(receipts, actions, "accept", "agent-b accepted task") &&
                append_receipt(receipts, actions, "review", "agent-c reviewed correction"),
                "host receipts were not committed")) return 1;
    const auto receipt_head = receipts.head(actions);
    if(!require(receipt_head.head && receipt_head.head->next_sequence == 4U,
                "receipt stream has an unexpected head")) return 1;

    std::cout << "multi-agent managed memory scenario: ok\n";
    std::cout << "task: " << resumed_view.block->text << "\n";
    std::cout << "review: " << reviewer.read(review).block->text << "\n";
    std::cout << "receipts: " << (receipt_head.head->next_sequence - 1U) << "\n";
    return 0;
}
