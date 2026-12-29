#include <agent_memory/storage/ManagedMemoryFacade.hpp>

#include <iostream>
#include <limits>
#include <utility>

namespace {

using namespace agent_memory;

class TestAccessPolicy final : public IManagedMemoryAccessPolicy {
public:
    bool allow_edit = false;
    std::optional<std::uint64_t> denied_read;
    std::optional<ContentBlockId> denied_target;
    std::optional<std::uint64_t> denied_destination_revision;
    [[nodiscard]] bool can_read(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef& ref) const override {
        return !denied_read || ref.document_revision != *denied_read;
    }
    [[nodiscard]] bool can_edit(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return allow_edit;
    }
    [[nodiscard]] bool can_rebind(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef& ref) const override {
        return (!denied_target || ref.block_id != *denied_target) &&
            (ref.binding_revision == 0U || !denied_destination_revision ||
             ref.document_revision != *denied_destination_revision);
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

class CountingEditor final : public ICanonicalContentEditor {
public:
    InMemoryCanonicalContentStore content;
    std::size_t commits = 0;

    bool create_document(CanonicalDocumentRevision initial) override {
        return content.create_document(std::move(initial));
    }

    CanonicalEditResult commit(const CanonicalEditRequest& request) override {
        ++commits;
        return content.commit(request);
    }
};

bool check_binding_authority() {
    InMemoryCanonicalContentStore content;
    if(!require(content.create_document(initial_document()), "binding setup failed")) return false;
    TestAccessPolicy policy;
    policy.allow_edit = true;
    ManagedMemoryFacade facade(content, content, policy, "author");
    const ManagedMemoryKey key{"project", "work"};
    const ManagedMemoryKey fresh{"project", "new"};
    const DocumentId doc{"managed-memory"};
    const ContentBlockId one{"preferences"}, two{"human"};
    const auto denied = ManagedMemoryStatus::Denied;
    policy.denied_target = two;
    if(!require(facade.bind(key, doc, two).status == denied &&
                facade.bind(key, doc, one).succeeded() &&
                facade.append(key, 0U, " change", "id").succeeded(),
                "initial binding policy failed")) return false;

    const auto refused = facade.bind(key, doc, two, 0U, 1U);
    policy.denied_target = one;
    if(!require(refused.status == denied && !refused.block &&
                facade.bind(key, doc, two, 0U, 1U).status == denied,
                "binding ignored source or destination policy")) return false;
    policy.denied_target.reset();
    policy.denied_destination_revision = 1U;
    if(!require(facade.bind(fresh, doc, one).status == denied &&
                facade.read(fresh).status == ManagedMemoryStatus::NotFound &&
                facade.bind(key, doc, two).status == ManagedMemoryStatus::Conflict &&
                facade.append(key, 0U, " change", "id").succeeded(),
                "denied binding changed alias or receipt")) return false;

    policy.denied_destination_revision.reset();
    const auto old = facade.bind(key, doc, two, 0U, 1U);
    policy.denied_destination_revision = 1U;
    const auto implicit = facade.bind(key, doc, two, std::nullopt, 2U);
    const auto history = facade.snapshot_bindings();
    return require(old.reference && old.reference->binding_revision == 2U &&
                   implicit.status == denied && !implicit.block &&
                   history.size() == 1U && history.front().history.size() == 3U &&
                   history.front().history.back().document_revision == 0U,
                   "implicit rebind skipped resolved destination check");
}

bool check_last_generation() {
    CountingEditor editor;
    if(!require(editor.create_document(initial_document()), "edge setup failed")) return false;
    AllowAllManagedMemoryAccessPolicy policy;
    ManagedMemoryFacade facade(editor.content, editor, policy, "author");
    const ManagedMemoryKey key{"project", "work"};
    const DocumentId doc{"managed-memory"};
    const ContentBlockId one{"preferences"}, two{"human"};
    constexpr auto last = (std::numeric_limits<std::uint64_t>::max)();
    const auto conflict = ManagedMemoryStatus::Conflict;
    const auto noop = ManagedMemoryStatus::NoChange;
    const ManagedMemoryBindingSnapshot previous{key, true, {{doc, one, 0U, last - 1U}}};
    const ManagedMemoryBindingSnapshot retired{key, false, {{doc, two, 1U, last}}};
    if(!require(facade.restore_bindings({previous}),
                "restore near limit failed")) return false;
    const auto final = facade.bind(key, doc, two, 0U, last - 1U);
    if(!require(final.succeeded() && final.reference && final.reference->binding_revision == last &&
                facade.bind(key, doc, two, 0U, last).status == noop &&
                facade.bind(key, doc, one, 0U, last).status == conflict &&
                facade.detach(key, last).status == conflict &&
                facade.erase_exact(key, *final.reference).status == conflict &&
                facade.erase(key, 0U).status == conflict && editor.commits == 0U,
                "generation wrapped or erase reached canonical content")) return false;
    return require(facade.append(key, 0U, " edit").succeeded() &&
                   facade.restore_bindings(facade.snapshot_bindings()) &&
                   facade.restore_bindings({retired}) &&
                   facade.detach(key, last).status == noop &&
                   facade.bind(key, doc, two, 1U, last).status == conflict &&
                   facade.read(key).status == ManagedMemoryStatus::NotFound,
                   "final generation round trip or reactivation failed");
}

bool check_new_edit_and_replay() {
    CountingEditor editor;
    if(!require(editor.create_document(initial_document()), "two-agent setup failed")) return false;
    TestAccessPolicy policy;
    policy.allow_edit = true;
    ManagedMemoryFacade a(editor.content, editor, policy, "agent-a");
    ManagedMemoryFacade b(editor.content, editor, policy, "agent-b");
    const ManagedMemoryKey key{"project", "retry"};
    const DocumentId doc{"managed-memory"};
    const ContentBlockId block{"preferences"};
    const auto initial = a.bind(key, doc, block);
    if(!require(initial.reference && b.bind(key, doc, block).succeeded(), "bind failed")) return false;
    const auto old = *initial.reference;
    const ManagedMemoryEditRequest noop{key, 0U, 1U, ManagedMemoryEditMode::Replace,
        "Uses C++17.", "noop", old};
    if(!require(b.edit(noop).status == ManagedMemoryStatus::NoChange,
                "current identical edit was not a no-op")) return false;
    const auto update = a.append(key, 0U, " Edited.", "edit-a");
    if(!require(update.reference && update.reference->document_revision == 1U &&
                update.status == ManagedMemoryStatus::Applied, "writer failed")) return false;
    const auto replay = b.edit(noop);
    if(!require(replay.status == ManagedMemoryStatus::NoChange && replay.reference &&
                replay.reference->document_revision == 0U && replay.block &&
                replay.block->text == noop.text, "lost historical no-op")) return false;
    auto fresh = noop;
    fresh.operation_id = "fresh-noop";
    const auto conflict = b.edit(fresh);
    if(!require(!conflict.succeeded() && conflict.status == ManagedMemoryStatus::Conflict &&
                b.edit(fresh).status == ManagedMemoryStatus::Conflict &&
                b.append(key, 0U, "").status == ManagedMemoryStatus::Conflict &&
                editor.commits == 4U, "stale no-op accepted or receipt re-executed")) return false;

    // Both the editor rejection and the facade rejection consume the ID.
    const ManagedMemoryKey other{"project", "other"};
    if(!require(b.bind(other, doc, block).succeeded() &&
                b.append(other, 1U, "wrong", fresh.operation_id).status == ManagedMemoryStatus::Conflict,
                "canonical conflict did not reserve the ID")) return false;
    const auto stale = a.edit(fresh);
    ManagedMemoryEditRequest rebased{key, 1U, 1U, ManagedMemoryEditMode::Replace,
        "Rebased", fresh.operation_id, update.reference};
    if(!require(stale.status == ManagedMemoryStatus::Conflict &&
                a.edit(rebased).status == ManagedMemoryStatus::Conflict &&
                editor.commits == 4U, "early conflict did not reserve the ID")) return false;
    auto saved = a.snapshot_bindings();
    auto candidate = saved.front();
    candidate.key = other;
    auto invalid = saved.front();
    invalid.history.back().document_revision = 99U;
    if(!require(!a.restore_bindings({candidate, invalid}) &&
                a.read(other).status == ManagedMemoryStatus::NotFound &&
                a.read(key).succeeded() &&
                a.edit(rebased).status == ManagedMemoryStatus::Conflict,
                "failed restore changed bindings or discarded a conflict")) return false;
    rebased.operation_id = "after-rebase";
    const auto applied = a.edit(rebased);
    const auto late = a.edit(fresh);
    if(!require(applied.status == ManagedMemoryStatus::Applied && applied.reference &&
                applied.reference->document_revision == 2U && editor.commits == 5U &&
                late.status == ManagedMemoryStatus::Conflict && late.reference &&
                late.reference->document_revision == 1U,
                "rebase or historical conflict replay failed")) return false;
    saved = a.snapshot_bindings();
    return require(a.restore_bindings(saved) &&
                   a.edit(rebased).status == ManagedMemoryStatus::Conflict &&
                   a.append(key, 2U, " after restore", fresh.operation_id).succeeded() &&
                   b.restore_bindings(b.snapshot_bindings()) &&
                   b.edit(noop).status == ManagedMemoryStatus::Conflict,
                   "successful restore retained local receipts");
}

bool check_exact_targets() {
    CountingEditor editor;
    auto second = initial_document();
    second.document_id = DocumentId{"second"};
    if(!require(editor.create_document(initial_document()) &&
                editor.create_document(std::move(second)), "target setup failed")) return false;
    TestAccessPolicy policy;
    policy.allow_edit = true;
    const ManagedMemoryKey key{"project", "target"};
    ManagedMemoryFacade origin(editor.content, editor, policy, "author");
    const auto bound = origin.bind(key, DocumentId{"managed-memory"}, ContentBlockId{"preferences"});
    if(!require(bound.reference.has_value(), "original target missing")) return false;
    for(const bool other_document : {false, true}) {
        ManagedMemoryFacade delayed(editor.content, editor, policy, "author");
        const auto actual = delayed.bind(key,
            other_document ? DocumentId{"second"} : bound.reference->document_id,
            other_document ? bound.reference->block_id : ContentBlockId{"human"});
        if(!require(actual.reference && actual.reference->document_revision == 0U &&
                    actual.reference->binding_revision == 1U, "target revisions differ")) return false;
        ManagedMemoryEditRequest request{key, 0U, 1U, ManagedMemoryEditMode::Replace,
            "wrong target", "id", bound.reference};
        if(!require(delayed.edit(request).status == ManagedMemoryStatus::Conflict &&
                    delayed.erase_exact(key, *bound.reference).status == ManagedMemoryStatus::Conflict,
                    "equal revisions redirected a delayed operation")) return false;
        request.expected_target = actual.reference;
        if(!require(delayed.edit(request).status == ManagedMemoryStatus::Conflict,
                    "changed target reused a rejected ID")) return false;
        request.operation_id = "document-mismatch";
        ++request.expected_target->document_revision;
        if(!require(delayed.edit(request).status == ManagedMemoryStatus::Conflict,
                    "contradictory document revision accepted")) return false;
        request.operation_id = "generation-mismatch";
        request.expected_target = actual.reference;
        ++request.expected_target->binding_revision;
        if(!require(delayed.edit(request).status == ManagedMemoryStatus::Conflict &&
                    editor.commits == 0U, "contradictory binding revision accepted")) return false;
    }
    policy.allow_edit = false;
    const auto denied = origin.append(key, 0U, " denied", "not-admitted");
    policy.allow_edit = true;
    return require(denied.status == ManagedMemoryStatus::Denied && !denied.block &&
                   origin.append(key, 0U, " allowed", "not-admitted").succeeded() &&
                   editor.commits == 1U, "denial reserved an ID");
}

bool check_read_permissions() {
    InMemoryCanonicalContentStore content;
    if(!require(content.create_document(initial_document()), "permission setup failed")) return false;
    TestAccessPolicy policy;
    policy.allow_edit = true;
    policy.denied_read = 0U;
    ManagedMemoryFacade facade(content, content, policy, "writer");
    const ManagedMemoryKey key{"project", "write-only"};
    const DocumentId doc{"managed-memory"};
    const ContentBlockId block{"preferences"};
    const auto bound = facade.bind(key, doc, block);
    const auto noop = facade.append(key, 0U, "", "empty");
    if(!require(bound.succeeded() && !bound.block && !facade.bind(key, doc, block, 0U, 1U).block &&
                noop.status == ManagedMemoryStatus::NoChange && !noop.block,
                "write-only binding or no-op returned text")) return false;
    policy.denied_read = 1U;
    const auto write = facade.append(key, 0U, " new", "write");
    policy.denied_read = 0U;
    const auto history = facade.history(key);
    const auto replay = facade.append(key, 0U, " new", "write");
    return require(write.status == ManagedMemoryStatus::Applied && !write.block &&
                   replay.status == ManagedMemoryStatus::Applied && !replay.block &&
                   facade.read(key).block && history.status == ManagedMemoryHistoryStatus::Denied &&
                   history.entries.empty(), "write result or history leaked unreadable text");
}

bool check_exact_retries() {
    using namespace agent_memory;
    InMemoryCanonicalContentStore content;
    if(!require(content.create_document(initial_document()), "retry setup failed")) return false;
    TestAccessPolicy policy;
    policy.allow_edit = true;
    ManagedMemoryFacade facade(content, content, policy, "retry-agent");
    const ManagedMemoryKey key{"project", "retry"};
    const auto bound = facade.bind(key, DocumentId{"managed-memory"}, ContentBlockId{"preferences"});
    if(!require(bound.succeeded() && bound.reference, "retry binding failed")) return false;
    const auto head = *bound.reference;
    const ManagedMemoryEditRequest request{
        key, head.document_revision, head.binding_revision, ManagedMemoryEditMode::Append,
        " X", "retry-1", head};
    const auto first = facade.edit(request);
    if(!require(first.status == ManagedMemoryStatus::Applied && first.reference &&
                first.reference->document_revision == 1U && first.block &&
                first.block->text == "Uses C++17. X", "first exact edit failed")) return false;
    const auto retry = facade.edit(request);
    if(!require(retry.status == ManagedMemoryStatus::Applied && retry.reference &&
                retry.reference->document_revision == 1U && retry.block &&
                retry.block->text == "Uses C++17. X", "lost response on exact retry")) return false;
    auto changed = request;
    changed.text = " changed";
    auto stale = request;
    stale.operation_id = "fresh";
    if(!require(facade.edit(changed).status == ManagedMemoryStatus::Conflict &&
                facade.edit(stale).status == ManagedMemoryStatus::Conflict,
                "changed or stale request accepted")) return false;
    const auto next = facade.append(key, 1U, " Y", "retry-2");
    if(!require(next.succeeded() && next.reference && next.reference->document_revision == 2U,
                "follow-up edit failed")) return false;
    policy.denied_read = 1U;
    const auto denied_read = facade.edit(request);
    policy.denied_read.reset();
    policy.allow_edit = false;
    const auto denied_edit = facade.edit(request);
    policy.allow_edit = true;
    const auto late = facade.edit(request);
    if(!require(denied_read.status == ManagedMemoryStatus::Denied && !denied_read.block &&
                denied_edit.status == ManagedMemoryStatus::Denied && !denied_edit.block &&
                late.status == ManagedMemoryStatus::Applied && late.block && late.reference &&
                late.reference->document_revision == 1U && late.block->text == first.block->text,
                "replay policy or retention failed")) return false;
    const auto away = facade.bind(key, head.document_id, ContentBlockId{"human"},
                                  std::nullopt, head.binding_revision);
    if(!require(away.succeeded() && away.reference &&
                facade.edit(request).status == ManagedMemoryStatus::Conflict,
                "receipt followed a rebind")) return false;
    const auto back = facade.bind(key, head.document_id, head.block_id, std::nullopt,
                                  away.reference->binding_revision);
    if(!require(back.succeeded() && back.reference &&
                facade.edit(request).status == ManagedMemoryStatus::Conflict &&
                facade.erase_exact(key, *next.reference).status == ManagedMemoryStatus::Conflict &&
                facade.erase_exact(key, *back.reference).status == ManagedMemoryStatus::Applied,
                "ABA rebind or exact delete failed")) return false;
    return require(facade.restore_bindings(facade.snapshot_bindings()) &&
                   facade.read(key).status == ManagedMemoryStatus::NotFound,
                   "deleted binding was not retired");
}

bool check_restore_lineage() {
    using namespace agent_memory;
    InMemoryCanonicalContentStore content;
    if(!require(content.create_document(initial_document()), "history setup failed")) return false;
    AllowAllManagedMemoryAccessPolicy policy;
    ManagedMemoryFacade facade(content, content, policy, "history-agent");
    const ManagedMemoryKey key{"project", "lineage"};
    if(!require(facade.bind(key, DocumentId{"managed-memory"}, ContentBlockId{"preferences"}).succeeded() &&
                facade.append(key, 0U, " X", "op").succeeded(), "history preparation failed")) return false;
    auto invalid = facade.snapshot_bindings();
    invalid.front().history.back().block_id = ContentBlockId{"human"};
    if(!require(!facade.restore_bindings(invalid), "same-generation target change accepted")) return false;
    auto backwards = facade.snapshot_bindings();
    std::swap(backwards.front().history.front(), backwards.front().history.back());
    if(!require(!facade.restore_bindings(backwards), "same-generation backwards history accepted")) return false;
    if(!require(facade.append(key, 0U, " X", "op").succeeded(), "invalid restore lost receipt")) return false;
    if(!require(facade.bind(key, DocumentId{"managed-memory"}, ContentBlockId{"human"},
                           0U, 1U).succeeded() && facade.restore_bindings(facade.snapshot_bindings()),
                "explicit historical rebind rejected")) return false;
    const auto pinned = facade.read(key);
    return require(pinned.reference && pinned.reference->document_revision == 0U &&
                   pinned.block && pinned.block->text == "Human", "historical binding advanced");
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

    TestAccessPolicy deny_edit;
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
    const auto unchanged = delayed.read(delayed_key);
    if(!require(unchanged.block && unchanged.block->text == "Human",
                "rebinding target was unexpectedly modified")) {
        return 1;
    }

    // A failed restore must not replace the live alias map or discard retry
    // receipts. The active last reference is deliberately unavailable in the
    // lagging canonical store.
    const ManagedMemoryKey guard_key{"project", "guard"};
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

    if(!check_new_edit_and_replay() || !check_exact_targets() || !check_exact_retries()) {
        return 1;
    }
    if(!check_binding_authority() || !check_last_generation() ||
       !check_restore_lineage() || !check_read_permissions()) {
        return 1;
    }

    std::cout << "managed memory facade: ok\n";
    return 0;
}
