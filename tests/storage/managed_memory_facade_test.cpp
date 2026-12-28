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

    std::cout << "managed memory facade: ok\n";
    return 0;
}
