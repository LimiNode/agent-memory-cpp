#include "ManagedMemoryFacade.hpp"

#include <agent_memory/domain/CanonicalContent.hpp>

#include <limits>
#include <stdexcept>
#include <utility>

namespace agent_memory {

namespace {

constexpr auto last_binding_revision = (std::numeric_limits<std::uint64_t>::max)();

ManagedMemoryResult exhausted_binding(const ManagedMemoryRef& reference) {
    ManagedMemoryResult result;
    result.status = ManagedMemoryStatus::Conflict;
    result.reference = reference;
    result.message = "binding revision exhausted";
    return result;
}

} // namespace

bool operator==(const ManagedMemoryKey& left, const ManagedMemoryKey& right) noexcept {
    return left.scope == right.scope && left.name == right.name;
}

bool operator!=(const ManagedMemoryKey& left, const ManagedMemoryKey& right) noexcept {
    return !(left == right);
}

bool operator<(const ManagedMemoryKey& left, const ManagedMemoryKey& right) noexcept {
    if(left.scope != right.scope) {
        return left.scope < right.scope;
    }
    return left.name < right.name;
}

IManagedMemoryAccessPolicy::~IManagedMemoryAccessPolicy() = default;

ManagedMemoryFacade::ManagedMemoryFacade(
    const ICanonicalContentStore& content,
    ICanonicalContentEditor& editor,
    const IManagedMemoryAccessPolicy& policy,
    std::string principal)
    : m_content(&content)
    , m_editor(&editor)
    , m_policy(&policy)
    , m_principal(std::move(principal)) {
    if(m_principal.empty()) {
        throw std::invalid_argument("managed memory principal must not be empty");
    }
}

ManagedMemoryFacade::~ManagedMemoryFacade() = default;

ManagedMemoryResult ManagedMemoryFacade::invalid(std::string message) const {
    ManagedMemoryResult result;
    result.status = ManagedMemoryStatus::InvalidRequest;
    result.message = std::move(message);
    return result;
}

std::string ManagedMemoryFacade::operation_key(std::string_view operation_id) const {
    if(operation_id.empty()) {
        return {};
    }
    return m_principal + '\0' + std::string(operation_id);
}

std::string ManagedMemoryFacade::operation_fingerprint(
    const ManagedMemoryEditRequest& request) const {
    // Length-prefixing prevents aliases and operation text from becoming
    // ambiguous when an application uses separators in its names.
    std::string result;
    const auto append = [&result](std::string_view value) {
        result.append(std::to_string(value.size()));
        result.push_back(':');
        result.append(value.data(), value.size());
        result.push_back('|');
    };
    append(request.key.scope);
    append(request.key.name);
    result.append(std::to_string(request.expected_document_revision));
    result.push_back('|');
    result.append(std::to_string(request.expected_binding_revision));
    result.push_back('|');
    result.append(std::to_string(static_cast<int>(request.mode)));
    result.push_back('|');
    append(request.text);
    if(request.expected_target) {
        result.push_back('1');
        result.push_back('|');
        append(request.expected_target->document_id.value());
        append(request.expected_target->block_id.value());
        result.append(std::to_string(request.expected_target->document_revision));
        result.push_back('|');
        result.append(std::to_string(request.expected_target->binding_revision));
    } else {
        result.append("0|");
    }
    return result;
}

ManagedMemoryResult ManagedMemoryFacade::bind(
    const ManagedMemoryKey& key,
    const DocumentId& document_id,
    const ContentBlockId& block_id,
    std::optional<std::uint64_t> document_revision,
    std::uint64_t expected_binding_revision) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if(key.empty() || document_id.empty() || block_id.empty()) {
        return invalid("managed memory key and target must not be empty");
    }

    auto found = m_bindings.find(key);
    if(found == m_bindings.end()) {
        if(expected_binding_revision != 0U) {
            ManagedMemoryResult result;
            result.status = ManagedMemoryStatus::Conflict;
            result.message = "new binding requires zero expected binding revision";
            return result;
        }
    } else {
        auto& entry = found->second;
        if(expected_binding_revision != entry.reference.binding_revision) {
            ManagedMemoryResult result;
            result.status = ManagedMemoryStatus::Conflict;
            result.reference = entry.reference;
            result.message = "expected binding revision does not match";
            return result;
        }
        if(!m_policy->can_rebind(m_principal, key, entry.reference)) {
            ManagedMemoryResult result;
            result.status = ManagedMemoryStatus::Denied;
            result.reference = entry.reference;
            result.message = "rebinding is denied by host policy";
            return result;
        }
    }

    ManagedMemoryRef candidate{document_id, block_id, document_revision.value_or(0U), 0U};
    const auto denied = [] {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Denied;
        result.message = "binding destination is denied by host policy";
        return result;
    };
    if(!m_policy->can_rebind(m_principal, key, candidate)) {
        return denied();
    }
    const auto document = document_revision
        ? m_content->read_revision(document_id, *document_revision)
        : m_content->read_current(document_id);
    if(!document) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.message = "canonical document revision not found";
        return result;
    }
    const bool unchanged = found != m_bindings.end() && found->second.active &&
        found->second.reference.document_id == document_id &&
        found->second.reference.block_id == block_id &&
        found->second.reference.document_revision == document->revision;
    if(found != m_bindings.end() && !unchanged && expected_binding_revision == last_binding_revision) {
        return exhausted_binding(found->second.reference);
    }
    candidate.document_revision = document->revision;
    candidate.binding_revision = unchanged ? expected_binding_revision : expected_binding_revision + 1U;
    if(!m_policy->can_rebind(m_principal, key, candidate)) {
        return denied();
    }
    const auto block = m_content->read_block(document_id, block_id, document->revision);
    if(!block) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.message = "canonical block not found";
        return result;
    }

    const auto bound = [&](ManagedMemoryStatus status, const ManagedMemoryRef& reference) {
        ManagedMemoryResult result;
        result.status = status;
        result.reference = reference;
        if(m_policy->can_read(m_principal, key, reference)) {
            result.block = *block;
        }
        return result;
    };
    if(found == m_bindings.end()) {
        BindingEntry entry;
        entry.reference = candidate;
        entry.history.push_back(BindingSnapshot{candidate});
        m_bindings.emplace(key, std::move(entry));
        return bound(ManagedMemoryStatus::Applied, candidate);
    }

    auto& entry = found->second;
    if(unchanged) {
        return bound(ManagedMemoryStatus::NoChange, entry.reference);
    }

    entry.active = true;
    entry.reference = candidate;
    entry.history.push_back(BindingSnapshot{entry.reference});
    return bound(ManagedMemoryStatus::Applied, entry.reference);
}

ManagedMemoryResult ManagedMemoryFacade::read(const ManagedMemoryKey& key) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto found = m_bindings.find(key);
    if(key.empty() || found == m_bindings.end() || !found->second.active) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.message = "managed memory key is not bound";
        return result;
    }
    const auto& entry = found->second;
    if(!m_policy->can_read(m_principal, key, entry.reference)) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Denied;
        result.message = "read is denied by host policy";
        return result;
    }
    const auto block = m_content->read_block(
        entry.reference.document_id,
        entry.reference.block_id,
        entry.reference.document_revision
    );
    if(!block) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.reference = entry.reference;
        result.message = "bound canonical revision is unavailable";
        return result;
    }
    ManagedMemoryResult result;
    result.status = ManagedMemoryStatus::Applied;
    result.reference = entry.reference;
    result.block = *block;
    return result;
}

ManagedMemoryResult ManagedMemoryFacade::edit_locked(
    const ManagedMemoryEditRequest& request) {
    if(request.key.empty() || request.expected_binding_revision == 0U ||
       (request.mode != ManagedMemoryEditMode::Replace &&
        request.mode != ManagedMemoryEditMode::Append)) {
        return invalid("edit requires a key, expected revisions and a valid mode");
    }
    const auto found = m_bindings.find(request.key);
    if(found == m_bindings.end() || !found->second.active) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.message = "managed memory key is not bound";
        return result;
    }
    auto& entry = found->second;
    if(!m_policy->can_edit(m_principal, request.key, entry.reference)) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Denied;
        result.message = "edit is denied by host policy";
        return result;
    }
    const auto operation = operation_key(request.operation_id);
    const auto fingerprint = operation.empty() ? std::string{} : operation_fingerprint(request);
    if(!operation.empty()) {
        const auto receipt = m_operations.find(operation);
        if(receipt != m_operations.end()) {
            // A conflict may itself have been caused by a stale target. Match
            // the actual binding at admission, not the rejected precondition.
            const auto& prior = receipt->second.result;
            if(receipt->second.fingerprint == fingerprint && prior.reference &&
               prior.reference->binding_revision == entry.reference.binding_revision &&
               prior.reference->document_id == entry.reference.document_id &&
               prior.reference->block_id == entry.reference.block_id) {
                if(prior.block && !m_policy->can_read(m_principal, request.key, *prior.reference)) {
                    ManagedMemoryResult denied;
                    denied.status = ManagedMemoryStatus::Denied;
                    denied.message = "operation replay is denied by host policy";
                    return denied;
                }
                return prior;
            }
            ManagedMemoryResult result;
            result.status = ManagedMemoryStatus::Conflict;
            result.reference = entry.reference;
            result.message = "operation id does not match the input or binding";
            return result;
        }
    }
    const auto record = [&](const ManagedMemoryResult& result) {
        if(!operation.empty() && (result.succeeded() || result.status == ManagedMemoryStatus::Conflict)) {
            m_operations.emplace(operation, OperationReceipt{fingerprint, result});
        }
    };
    const bool target_mismatch = request.expected_target &&
        (entry.reference.document_id != request.expected_target->document_id ||
         entry.reference.block_id != request.expected_target->block_id ||
         request.expected_document_revision != request.expected_target->document_revision ||
         request.expected_binding_revision != request.expected_target->binding_revision);
    if(target_mismatch || entry.reference.binding_revision != request.expected_binding_revision ||
       entry.reference.document_revision != request.expected_document_revision) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Conflict;
        result.reference = entry.reference;
        result.message = target_mismatch ? "exact edit target does not match the current binding"
                                         : "edit precondition does not match the current binding";
        record(result);
        return result;
    }

    const auto current = m_content->read_block(
        entry.reference.document_id,
        entry.reference.block_id,
        entry.reference.document_revision
    );
    if(!current) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.reference = entry.reference;
        result.message = "bound canonical revision is unavailable";
        return result;
    }

    std::string next_text = request.text;
    if(request.mode == ManagedMemoryEditMode::Append) {
        next_text = current->text + request.text;
    }
    // Only the editor can check the live head and decide NoChange atomically.
    CanonicalEditRequest canonical_request;
    canonical_request.document_id = entry.reference.document_id;
    canonical_request.expected_revision = entry.reference.document_revision;
    canonical_request.operations.emplace_back(
        ReplaceBlockText{entry.reference.block_id, std::move(next_text)}
    );
    const auto edit = m_editor->commit(canonical_request);
    ManagedMemoryResult result = finish_edit(
        request.key, entry, request, *current, edit
    );
    if(result.block && !m_policy->can_read(m_principal, request.key, *result.reference)) {
        result.block.reset();
    }
    record(result);
    return result;
}

ManagedMemoryResult ManagedMemoryFacade::finish_edit(
    const ManagedMemoryKey&,
    BindingEntry& entry,
    const ManagedMemoryEditRequest&,
    const ContentBlock& current,
    const CanonicalEditResult& edit) {
    if(edit.status == CanonicalEditStatus::Conflict) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Conflict;
        result.reference = entry.reference;
        result.block = current;
        result.message = edit.message;
        return result;
    }
    if(edit.status == CanonicalEditStatus::NotFound) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.reference = entry.reference;
        result.message = edit.message;
        return result;
    }
    if(edit.status == CanonicalEditStatus::InvalidEdit) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::InvalidRequest;
        result.reference = entry.reference;
        result.message = edit.message;
        return result;
    }
    if(edit.status == CanonicalEditStatus::NoChange) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NoChange;
        result.reference = entry.reference;
        result.block = current;
        return result;
    }

    if(!edit.revision) {
        throw std::logic_error("canonical editor did not return the published revision");
    }
    const auto block = m_content->read_block(
        entry.reference.document_id, entry.reference.block_id, edit.revision->revision);
    if(!block) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.reference = entry.reference;
        result.message = "published canonical block could not be read";
        return result;
    }
    entry.reference.document_revision = edit.revision->revision;
    entry.history.push_back(BindingSnapshot{entry.reference});
    ManagedMemoryResult result;
    result.status = ManagedMemoryStatus::Applied;
    result.reference = entry.reference;
    result.block = *block;
    return result;
}

ManagedMemoryResult ManagedMemoryFacade::edit(const ManagedMemoryEditRequest& request) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return edit_locked(request);
}

ManagedMemoryResult ManagedMemoryFacade::replace(
    const ManagedMemoryKey& key,
    std::uint64_t expected_document_revision,
    std::string text) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto found = m_bindings.find(key);
    if(found == m_bindings.end()) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.message = "managed memory key is not bound";
        return result;
    }
    return edit_locked(ManagedMemoryEditRequest{
        key, expected_document_revision, found->second.reference.binding_revision,
        ManagedMemoryEditMode::Replace, std::move(text), {}
    });
}

ManagedMemoryResult ManagedMemoryFacade::append(
    const ManagedMemoryKey& key,
    std::uint64_t expected_document_revision,
    std::string text,
    std::string operation_id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto found = m_bindings.find(key);
    if(found == m_bindings.end()) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.message = "managed memory key is not bound";
        return result;
    }
    return edit_locked(ManagedMemoryEditRequest{
        key, expected_document_revision, found->second.reference.binding_revision,
        ManagedMemoryEditMode::Append, std::move(text), std::move(operation_id)
    });
}

ManagedMemoryResult ManagedMemoryFacade::detach(
    const ManagedMemoryKey& key,
    std::uint64_t expected_binding_revision) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto found = m_bindings.find(key);
    if(key.empty() || found == m_bindings.end()) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.message = "managed memory key is not bound";
        return result;
    }
    auto& entry = found->second;
    if(expected_binding_revision != entry.reference.binding_revision) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Conflict;
        result.reference = entry.reference;
        result.message = "expected binding revision does not match";
        return result;
    }
    if(!m_policy->can_rebind(m_principal, key, entry.reference)) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Denied;
        result.reference = entry.reference;
        result.message = "detaching is denied by host policy";
        return result;
    }
    if(!entry.active) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NoChange;
        result.reference = entry.reference;
        return result;
    }
    if(entry.reference.binding_revision == last_binding_revision) {
        return exhausted_binding(entry.reference);
    }
    entry.active = false;
    ++entry.reference.binding_revision;
    entry.history.push_back(BindingSnapshot{entry.reference});
    ManagedMemoryResult result;
    result.status = ManagedMemoryStatus::Applied;
    result.reference = entry.reference;
    return result;
}

ManagedMemoryResult ManagedMemoryFacade::erase(
    const ManagedMemoryKey& key,
    std::uint64_t expected_document_revision) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return erase_locked(key, expected_document_revision, std::nullopt);
}

ManagedMemoryResult ManagedMemoryFacade::erase_exact(
    const ManagedMemoryKey& key,
    const ManagedMemoryRef& expected_target) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return erase_locked(key, expected_target.document_revision, expected_target);
}

ManagedMemoryResult ManagedMemoryFacade::erase_locked(
    const ManagedMemoryKey& key,
    std::uint64_t expected_document_revision,
    const std::optional<ManagedMemoryRef>& expected_target) {
    const auto found = m_bindings.find(key);
    if(key.empty() || found == m_bindings.end() || !found->second.active) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::NotFound;
        result.message = "managed memory key is not bound";
        return result;
    }
    auto& entry = found->second;
    if(expected_target &&
       (entry.reference.document_id != expected_target->document_id ||
        entry.reference.block_id != expected_target->block_id ||
        entry.reference.document_revision != expected_target->document_revision ||
        entry.reference.binding_revision != expected_target->binding_revision)) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Conflict;
        result.reference = entry.reference;
        result.message = "exact erase target does not match the current binding";
        return result;
    }
    if(entry.reference.document_revision != expected_document_revision) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Conflict;
        result.reference = entry.reference;
        result.message = "expected document revision does not match";
        return result;
    }
    if(!m_policy->can_delete(m_principal, key, entry.reference)) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Denied;
        result.reference = entry.reference;
        result.message = "deletion is denied by host policy";
        return result;
    }
    // Reserve the retiring generation before deleting canonical content.
    if(entry.reference.binding_revision == last_binding_revision) {
        return exhausted_binding(entry.reference);
    }
    CanonicalEditRequest request;
    request.document_id = entry.reference.document_id;
    request.expected_revision = expected_document_revision;
    request.operations.emplace_back(DeleteBlock{entry.reference.block_id});
    const auto edit = m_editor->commit(request);
    if(edit.status == CanonicalEditStatus::Conflict) {
        ManagedMemoryResult result;
        result.status = ManagedMemoryStatus::Conflict;
        result.reference = entry.reference;
        result.message = edit.message;
        return result;
    }
    if(edit.status == CanonicalEditStatus::InvalidEdit || edit.status == CanonicalEditStatus::NotFound) {
        ManagedMemoryResult result;
        result.status = edit.status == CanonicalEditStatus::NotFound
            ? ManagedMemoryStatus::NotFound : ManagedMemoryStatus::InvalidRequest;
        result.reference = entry.reference;
        result.message = edit.message;
        return result;
    }
    entry.active = false;
    if(edit.revision) {
        entry.reference.document_revision = edit.revision->revision;
    }
    ++entry.reference.binding_revision;
    entry.history.push_back(BindingSnapshot{entry.reference});
    ManagedMemoryResult result;
    result.status = edit.status == CanonicalEditStatus::NoChange
        ? ManagedMemoryStatus::NoChange : ManagedMemoryStatus::Applied;
    result.reference = entry.reference;
    result.message = "canonical block deleted; historical revisions remain addressable";
    return result;
}

ManagedMemoryHistoryResult ManagedMemoryFacade::history(
    const ManagedMemoryKey& key, std::size_t max_entries) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    ManagedMemoryHistoryResult result;
    if(max_entries == 0U) {
        result.status = ManagedMemoryHistoryStatus::BudgetExceeded;
        result.message = "history budget must be non-zero";
        return result;
    }
    const auto found = m_bindings.find(key);
    if(key.empty() || found == m_bindings.end()) {
        result.status = ManagedMemoryHistoryStatus::NotFound;
        return result;
    }
    const auto& entry = found->second;
    if(!m_policy->can_read(m_principal, key, entry.reference)) {
        result.status = ManagedMemoryHistoryStatus::Denied;
        return result;
    }
    std::vector<ManagedMemoryRef> seen;
    for(auto it = entry.history.rbegin(); it != entry.history.rend() &&
        result.entries.size() < max_entries; ++it) {
        bool duplicate = false;
        for(const auto& previous : seen) {
            if(previous.document_id == it->reference.document_id &&
               previous.block_id == it->reference.block_id &&
               previous.document_revision == it->reference.document_revision) {
                duplicate = true;
                break;
            }
        }
        if(duplicate) {
            continue;
        }
        seen.push_back(it->reference);
        if(!m_policy->can_read(m_principal, key, it->reference)) {
            result.entries.clear();
            result.status = ManagedMemoryHistoryStatus::Denied;
            return result;
        }
        const auto block = m_content->read_block(
            it->reference.document_id, it->reference.block_id,
            it->reference.document_revision
        );
        if(!block) {
            result.status = ManagedMemoryHistoryStatus::Incomplete;
            continue;
        }
        result.entries.push_back(ManagedMemoryHistoryEntry{it->reference, *block});
    }
    if(result.entries.empty()) {
        result.status = ManagedMemoryHistoryStatus::NotFound;
    } else if(result.status != ManagedMemoryHistoryStatus::Incomplete) {
        result.status = result.entries.size() >= max_entries
            ? ManagedMemoryHistoryStatus::BudgetExceeded
            : ManagedMemoryHistoryStatus::Complete;
    }
    return result;
}

std::vector<ManagedMemoryBindingSnapshot>
ManagedMemoryFacade::snapshot_bindings() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<ManagedMemoryBindingSnapshot> result;
    result.reserve(m_bindings.size());
    for(const auto& item : m_bindings) {
        ManagedMemoryBindingSnapshot snapshot;
        snapshot.key = item.first;
        snapshot.active = item.second.active;
        snapshot.history.reserve(item.second.history.size());
        for(const auto& entry : item.second.history) {
            snapshot.history.push_back(entry.reference);
        }
        result.push_back(std::move(snapshot));
    }
    return result;
}

bool ManagedMemoryFacade::restore_bindings(
    const std::vector<ManagedMemoryBindingSnapshot>& snapshots) {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::map<ManagedMemoryKey, BindingEntry> candidate;
    for(const auto& snapshot : snapshots) {
        if(snapshot.key.empty() || snapshot.history.empty() ||
           candidate.find(snapshot.key) != candidate.end()) {
            return false;
        }
        BindingEntry entry;
        entry.active = snapshot.active;
        std::uint64_t previous_binding_revision = 0U;
        bool found_canonical_history = false;
        bool last_reference_available = false;
        for(const auto& reference : snapshot.history) {
            if(reference.document_id.empty() || reference.block_id.empty() ||
               reference.binding_revision == 0U ||
               reference.binding_revision < previous_binding_revision) {
                return false;
            }
            // Edits can advance the document within a single binding, but
            // changing targets or selecting an older revision requires rebind.
            if(!entry.history.empty() && reference.binding_revision == previous_binding_revision) {
                const auto& prior = entry.history.back().reference;
                if(reference.document_id != prior.document_id ||
                   reference.block_id != prior.block_id ||
                   reference.document_revision < prior.document_revision) {
                    return false;
                }
            }
            previous_binding_revision = reference.binding_revision;
            const bool available = static_cast<bool>(m_content->read_block(
                reference.document_id,
                reference.block_id,
                reference.document_revision));
            if(available) {
                found_canonical_history = true;
            }
            last_reference_available = available;
            entry.history.push_back(BindingSnapshot{reference});
        }
        if(!found_canonical_history || (snapshot.active && !last_reference_available)) {
            return false;
        }
        entry.reference = entry.history.back().reference;
        candidate.emplace(snapshot.key, std::move(entry));
    }
    m_bindings = std::move(candidate);
    // Receipts are intentionally not part of the alias snapshot. A host that
    // needs cross-process retry idempotency persists them separately.
    m_operations.clear();
    return true;
}

} // namespace agent_memory
