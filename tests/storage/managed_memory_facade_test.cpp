#include <agent_memory/storage/ManagedMemoryFacade.hpp>

#include <iostream>

namespace {

using namespace agent_memory;

class DenyEditPolicy final : public IManagedMemoryAccessPolicy {
public:
    [[nodiscard]] bool can_read(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return true;
    }
    [[nodiscard]] bool can_edit(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return false;
    }
    [[nodiscard]] bool can_rebind(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return true;
    }
    [[nodiscard]] bool can_delete(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return true;
    }
};

bool require(bool condition, const char* message) {
    if(!condition) {
        std::cerr << message << '\n';
    }
    return condition;
}

CanonicalDocumentRevision initial_document() {
    return CanonicalDocumentRevision{
        DocumentId{"managed-memory"},
        0,
        Metadata{},
        {
            ContentBlock{ContentBlockId{"human"}, 1, ContentBlockKind::Heading,
                         std::nullopt, "Human"},
            ContentBlock{ContentBlockId{"preferences"}, 1, ContentBlockKind::Paragraph,
                         std::nullopt, "Uses C++17."}
        }
    };
}

} // namespace

int main() {
    using namespace agent_memory;

    InMemoryCanonicalContentStore content;
    if(!require(content.create_document(initial_document()), "create document failed")) {
        return 1;
    }

    AllowAllManagedMemoryAccessPolicy policy;
    ManagedMemoryFacade facade(content, content, policy, "agent-a");
    const ManagedMemoryKey preferences{"project", "preferences"};
    const ManagedMemoryKey human{"project", "human"};

    const auto bound = facade.bind(
        preferences, DocumentId{"managed-memory"}, ContentBlockId{"preferences"});
    if(!require(bound.status == ManagedMemoryStatus::Applied && bound.reference &&
                bound.reference->document_revision == 0U,
                "initial bind failed")) {
        return 1;
    }
    if(!require(facade.read(preferences).block->text == "Uses C++17.",
                "initial read failed")) {
        return 1;
    }

    const auto replaced = facade.replace(preferences, 0U, "Uses C++17 and keeps history.");
    if(!require(replaced.status == ManagedMemoryStatus::Applied && replaced.reference &&
                replaced.reference->document_revision == 1U,
                "replace failed")) {
        return 1;
    }

    const auto appended = facade.append(
        preferences, 1U, "\nReview is required.", "append-review");
    if(!require(appended.status == ManagedMemoryStatus::Applied && appended.reference &&
                appended.reference->document_revision == 2U,
                "append failed")) {
        return 1;
    }
    const auto retry = facade.append(
        preferences, 1U, "\nReview is required.", "append-review");
    if(!require(retry.status == ManagedMemoryStatus::Applied && retry.block &&
                retry.block->text == "Uses C++17 and keeps history.\nReview is required.",
                "idempotent append retry duplicated or failed")) {
        return 1;
    }

    const auto stale = facade.replace(preferences, 1U, "stale");
    if(!require(stale.status == ManagedMemoryStatus::Conflict,
                "stale edit did not conflict")) {
        return 1;
    }

    const auto rebind = facade.bind(
        human, DocumentId{"managed-memory"}, ContentBlockId{"human"});
    if(!require(rebind.status == ManagedMemoryStatus::Applied,
                "second binding failed")) {
        return 1;
    }

    const auto detached = facade.detach(preferences, appended.reference->binding_revision);
    if(!require(detached.status == ManagedMemoryStatus::Applied &&
                facade.read(preferences).status == ManagedMemoryStatus::NotFound,
                "detach did not hide the active binding")) {
        return 1;
    }

    const auto history = facade.history(preferences, 8U);
    if(!require(history.status == ManagedMemoryHistoryStatus::Complete &&
                history.entries.size() >= 3U,
                "history did not retain canonical revisions")) {
        return 1;
    }
    if(!require(history.entries.front().block.text ==
                    "Uses C++17 and keeps history.\nReview is required.",
                "history is not newest-first")) {
        return 1;
    }

    DenyEditPolicy deny_edit;
    ManagedMemoryFacade read_only(content, content, deny_edit, "reviewer");
    const auto review_binding = read_only.bind(
        ManagedMemoryKey{"review", "preferences"},
        DocumentId{"managed-memory"}, ContentBlockId{"preferences"});
    if(!require(review_binding.succeeded(), "read-only binding failed")) {
        return 1;
    }
    if(!require(read_only.replace(ManagedMemoryKey{"review", "preferences"},
                                 review_binding.reference->document_revision,
                                 "must be denied").status == ManagedMemoryStatus::Denied,
                "host edit policy was not enforced")) {
        return 1;
    }

    const auto persisted_bindings = facade.snapshot_bindings();
    InMemoryCanonicalContentStore reopened_content;
    if(!require(reopened_content.create_document(initial_document()),
                "reopen document setup failed")) {
        return 1;
    }
    // Reproduce the canonical revisions before restoring alias metadata. A
    // binding snapshot never contains the text corpus itself.
    if(!require(reopened_content.commit(CanonicalEditRequest{
            DocumentId{"managed-memory"}, 0U,
            {ReplaceBlockText{ContentBlockId{"preferences"},
                "Uses C++17 and keeps history."}}
        }).succeeded(), "reopen revision one failed")) {
        return 1;
    }
    if(!require(reopened_content.commit(CanonicalEditRequest{
            DocumentId{"managed-memory"}, 1U,
            {ReplaceBlockText{ContentBlockId{"preferences"},
                "Uses C++17 and keeps history.\nReview is required."}}
        }).succeeded(), "reopen revision two failed")) {
        return 1;
    }
    ManagedMemoryFacade reopened(
        reopened_content, reopened_content, policy, "agent-a");
    if(!require(reopened.restore_bindings(persisted_bindings),
                "binding snapshot restore failed")) {
        return 1;
    }
    if(!require(reopened.read(preferences).status == ManagedMemoryStatus::NotFound &&
                reopened.history(preferences, 8U).entries.size() >= 3U,
                "restored detached binding lost history")) {
        return 1;
    }

    // A delayed command carries the exact target it observed. Rebinding the
    // same name must not redirect that command to a different canonical block.
    ManagedMemoryFacade delayed(content, content, policy, "agent-a-delayed");
    const ManagedMemoryKey delayed_key{"project", "delayed"};
    const auto delayed_bound = delayed.bind(
        delayed_key, DocumentId{"managed-memory"}, ContentBlockId{"preferences"});
    if(!require(delayed_bound.succeeded() && delayed_bound.reference,
                "delayed-command binding failed")) {
        return 1;
    }
    const auto delayed_target = *delayed_bound.reference;
    const auto delayed_rebind = delayed.bind(
        delayed_key, DocumentId{"managed-memory"}, ContentBlockId{"human"},
        std::nullopt, delayed_target.binding_revision);
    if(!require(delayed_rebind.succeeded() && delayed_rebind.reference,
                "delayed-command rebind failed")) {
        return 1;
    }
    ManagedMemoryEditRequest delayed_edit;
    delayed_edit.key = delayed_key;
    delayed_edit.expected_document_revision = delayed_target.document_revision;
    delayed_edit.expected_binding_revision = delayed_target.binding_revision;
    delayed_edit.mode = ManagedMemoryEditMode::Replace;
    delayed_edit.text = "must not redirect";
    delayed_edit.expected_target = delayed_target;
    if(!require(delayed.edit(delayed_edit).status == ManagedMemoryStatus::Conflict,
                "delayed edit was redirected after rebinding")) {
        return 1;
    }
    if(!require(delayed.erase_exact(delayed_key, delayed_target).status ==
                    ManagedMemoryStatus::Conflict,
                "delayed erase was redirected after rebinding")) {
        return 1;
    }
    if(!require(delayed.read(delayed_key).block &&
                delayed.read(delayed_key).block->text == "Human",
                "rebinding target was unexpectedly modified")) {
        return 1;
    }

    // A failed restore must not replace the live alias map or discard retry
    // receipts. The active last reference is deliberately unavailable in the
    // lagging canonical store.
    ManagedMemoryFacade restore_guard(content, content, policy, "agent-a-guard");
    const ManagedMemoryKey guard_key{"project", "guard"};
    const auto guard_bound = restore_guard.bind(
        guard_key, DocumentId{"managed-memory"}, ContentBlockId{"preferences"});
    if(!require(guard_bound.succeeded() && guard_bound.reference,
                "restore guard binding failed")) {
        return 1;
    }
    const auto guard_append = restore_guard.append(
        guard_key, guard_bound.reference->document_revision, " guard", "guard-op");
    if(!require(guard_append.succeeded() && guard_append.reference,
                "restore guard append failed")) {
        return 1;
    }
    InMemoryCanonicalContentStore lagging_content;
    if(!require(lagging_content.create_document(initial_document()),
                "lagging store setup failed")) {
        return 1;
    }
    ManagedMemoryFacade lagging(
        lagging_content, lagging_content, policy, "agent-a-guard");
    const auto lagging_bound = lagging.bind(
        guard_key, DocumentId{"managed-memory"}, ContentBlockId{"preferences"});
    if(!require(lagging_bound.succeeded() && lagging_bound.reference,
                "lagging store binding failed")) {
        return 1;
    }
    const auto lagging_append = lagging.append(
        guard_key, lagging_bound.reference->document_revision, " lagging", "lagging-op");
    if(!require(lagging_append.succeeded() && lagging_append.reference,
                "lagging store append failed")) {
        return 1;
    }
    ManagedMemoryBindingSnapshot unavailable;
    unavailable.key = guard_key;
    unavailable.active = true;
    unavailable.history.push_back(ManagedMemoryRef{
        DocumentId{"managed-memory"}, ContentBlockId{"preferences"}, 0U, 1U});
    unavailable.history.push_back(ManagedMemoryRef{
        DocumentId{"managed-memory"}, ContentBlockId{"preferences"}, 99U, 2U});
    if(!require(!lagging.restore_bindings({unavailable}),
                "restore accepted unavailable active head")) {
        return 1;
    }
    const auto lagging_retry = lagging.append(
        guard_key, lagging_bound.reference->document_revision, " lagging", "lagging-op");
    if(!require(lagging_retry.succeeded() && lagging_retry.reference &&
                lagging_retry.reference->document_revision == lagging_append.reference->document_revision,
                "failed restore discarded operation receipt")) {
        return 1;
    }

    std::cout << "managed memory facade: ok\n";
    return 0;
}
