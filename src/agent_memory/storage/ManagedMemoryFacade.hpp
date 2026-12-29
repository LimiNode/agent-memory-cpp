#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_MANAGED_MEMORY_FACADE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_MANAGED_MEMORY_FACADE_HPP_INCLUDED

/// \file ManagedMemoryFacade.hpp
/// \brief Exact scoped names over canonical content and its revisions.

#include <agent_memory/storage/CanonicalContentStore.hpp>

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace agent_memory {

/// \brief Exact lookup key owned by an application scope.
///
/// Keys are aliases, not content identities. They never authorize access and
/// do not duplicate the canonical text they refer to.
struct ManagedMemoryKey final {
    std::string scope;
    std::string name;

    [[nodiscard]] bool empty() const noexcept {
        return scope.empty() || name.empty();
    }
};

[[nodiscard]] bool operator==(const ManagedMemoryKey&, const ManagedMemoryKey&) noexcept;
[[nodiscard]] bool operator!=(const ManagedMemoryKey&, const ManagedMemoryKey&) noexcept;
[[nodiscard]] bool operator<(const ManagedMemoryKey&, const ManagedMemoryKey&) noexcept;

/// \brief Exact canonical target currently attached to a managed key.
struct ManagedMemoryRef final {
    DocumentId document_id;
    ContentBlockId block_id;
    std::uint64_t document_revision = 0;
    std::uint64_t binding_revision = 0;
};

/// \brief Host-owned authorization boundary for named memory operations.
///
/// Implementations must not infer authority from a key or identifier. The
/// facade calls this policy for every operation; the policy remains outside
/// Agent Memory's canonical storage and prompt compiler.
class IManagedMemoryAccessPolicy {
public:
    virtual ~IManagedMemoryAccessPolicy();

    [[nodiscard]] virtual bool can_read(
        std::string_view principal,
        const ManagedMemoryKey&, const ManagedMemoryRef&) const = 0;
    [[nodiscard]] virtual bool can_edit(
        std::string_view principal,
        const ManagedMemoryKey&, const ManagedMemoryRef&) const = 0;
    /// Predicate on the previous reference, the proposed target before
    /// lookup (generation zero), and the exact installed destination.
    /// See guides/managed-memory-facade.md, "Authorizing a binding transition".
    [[nodiscard]] virtual bool can_rebind(
        std::string_view principal,
        const ManagedMemoryKey&, const ManagedMemoryRef&) const = 0;
    [[nodiscard]] virtual bool can_delete(
        std::string_view principal,
        const ManagedMemoryKey&, const ManagedMemoryRef&) const = 0;
};

/// \brief Explicit test and embedding policy that allows every operation.
class AllowAllManagedMemoryAccessPolicy final : public IManagedMemoryAccessPolicy {
public:
    [[nodiscard]] bool can_read(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return true;
    }
    [[nodiscard]] bool can_edit(
        std::string_view, const ManagedMemoryKey&, const ManagedMemoryRef&) const override {
        return true;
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

enum class ManagedMemoryStatus {
    Applied,
    NoChange,
    NotFound,
    Conflict,
    Denied,
    InvalidRequest
};

struct ManagedMemoryResult final {
    ManagedMemoryStatus status = ManagedMemoryStatus::InvalidRequest;
    std::optional<ManagedMemoryRef> reference;
    /// Binding and editing may succeed without read access to the result.
    std::optional<ContentBlock> block;
    std::string message;

    [[nodiscard]] bool succeeded() const noexcept {
        return status == ManagedMemoryStatus::Applied ||
            status == ManagedMemoryStatus::NoChange;
    }
};

enum class ManagedMemoryEditMode {
    Replace,
    Append
};

/// \brief Explicit mutation preconditions for the lower-level API.
struct ManagedMemoryEditRequest final {
    ManagedMemoryKey key;
    std::uint64_t expected_document_revision = 0;
    std::uint64_t expected_binding_revision = 0;
    ManagedMemoryEditMode mode = ManagedMemoryEditMode::Replace;
    std::string text;
    /// Optional per-facade key across all aliases. Authorized Applied, NoChange
    /// and Conflict outcomes (including rejected preconditions) reserve the ID
    /// until successful restore or destruction. Use a new ID after rebase.
    /// In the same active generation, authorized exact retries return the
    /// original outcome even after later edits, subject to historical read
    /// permission for text. Different input or a rebind is a conflict.
    std::string operation_id;
    /// Optional exact target captured by a delayed command. When supplied,
    /// document and block identity must still match the current binding in
    /// addition to the optimistic revisions above.
    std::optional<ManagedMemoryRef> expected_target = std::nullopt;
};

enum class ManagedMemoryHistoryStatus {
    Complete,
    NotFound,
    Denied,
    BudgetExceeded,
    Incomplete
};

struct ManagedMemoryHistoryEntry final {
    ManagedMemoryRef reference;
    ContentBlock block;
};

struct ManagedMemoryHistoryResult final {
    ManagedMemoryHistoryStatus status = ManagedMemoryHistoryStatus::NotFound;
    std::vector<ManagedMemoryHistoryEntry> entries;
    std::string message;
};

/// \brief Host-persistable alias state without canonical text duplication.
///
/// The history contains exact canonical references only. The host may encode
/// these records into its selected durable record backend and restore them
/// after constructing a new facade over the same canonical store.
struct ManagedMemoryBindingSnapshot final {
    ManagedMemoryKey key;
    bool active = true;
    std::vector<ManagedMemoryRef> history;
};

/// \brief Small high-level facade over one canonical content store.
///
/// The facade owns only scoped bindings and operation receipts. Text, history,
/// revisions and structural edits remain in the supplied canonical store. It
/// is therefore an exact convenience layer, not a second key/value corpus.
class ManagedMemoryFacade final {
public:
    ManagedMemoryFacade(
        const ICanonicalContentStore& content,
        ICanonicalContentEditor& editor,
        const IManagedMemoryAccessPolicy& policy,
        std::string principal);
    ~ManagedMemoryFacade();

    ManagedMemoryFacade(const ManagedMemoryFacade&) = delete;
    ManagedMemoryFacade& operator=(const ManagedMemoryFacade&) = delete;

    /// \brief Creates or explicitly rebinds a scoped key to a block.
    ///
    /// A zero expected binding revision is valid only for a new key. Rebinding
    /// and editing the target are separate operations. Transitions requiring
    /// a new generation conflict instead of wrapping, including detach and erase.
    [[nodiscard]] ManagedMemoryResult bind(
        const ManagedMemoryKey& key,
        const DocumentId& document_id,
        const ContentBlockId& block_id,
        std::optional<std::uint64_t> document_revision = std::nullopt,
        std::uint64_t expected_binding_revision = 0);

    /// \brief Reads the exact revision selected by the current binding.
    [[nodiscard]] ManagedMemoryResult read(const ManagedMemoryKey& key) const;

    /// \brief Applies an explicit optimistic edit with both preconditions.
    /// A new edit checks the canonical head even for identical text.
    /// See guides/managed-memory-facade.md, "New edits and recorded outcomes".
    [[nodiscard]] ManagedMemoryResult edit(const ManagedMemoryEditRequest& request);

    /// \brief Convenience replacement using the current binding revision.
    [[nodiscard]] ManagedMemoryResult replace(
        const ManagedMemoryKey& key,
        std::uint64_t expected_document_revision,
        std::string text);

    /// \brief Convenience append; an operation id makes retries idempotent.
    [[nodiscard]] ManagedMemoryResult append(
        const ManagedMemoryKey& key,
        std::uint64_t expected_document_revision,
        std::string text,
        std::string operation_id = {});

    /// \brief Detaches a name without deleting canonical content or history.
    [[nodiscard]] ManagedMemoryResult detach(
        const ManagedMemoryKey& key,
        std::uint64_t expected_binding_revision);

    /// \brief Deletes the currently bound leaf block and retires the binding.
    [[nodiscard]] ManagedMemoryResult erase(
        const ManagedMemoryKey& key,
        std::uint64_t expected_document_revision);

    /// \brief Strict deletion for a delayed command.
    ///
    /// The target identity and both revisions must match the current binding;
    /// a rebinding of the same name cannot redirect this operation.
    [[nodiscard]] ManagedMemoryResult erase_exact(
        const ManagedMemoryKey& key,
        const ManagedMemoryRef& expected_target);

    /// \brief Reads bounded exact historical snapshots of a binding.
    [[nodiscard]] ManagedMemoryHistoryResult history(
        const ManagedMemoryKey& key,
        std::size_t max_entries = 64) const;

    /// \brief Exports deterministic alias metadata for host persistence.
    [[nodiscard]] std::vector<ManagedMemoryBindingSnapshot> snapshot_bindings() const;

    /// \brief Restores alias metadata after validating canonical references.
    ///
    /// Failure preserves all bindings and receipts. Success clears all
    /// receipts, even for an identical snapshot. They are host-owned retry
    /// metadata, not part of a binding snapshot. Cross-process idempotency
    /// requires a durable host protocol.
    [[nodiscard]] bool restore_bindings(
        const std::vector<ManagedMemoryBindingSnapshot>& snapshots);

private:
    struct BindingSnapshot final {
        ManagedMemoryRef reference;
    };
    struct BindingEntry final {
        bool active = true;
        ManagedMemoryRef reference;
        std::vector<BindingSnapshot> history;
    };
    struct OperationReceipt final {
        std::string fingerprint;
        ManagedMemoryResult result;
    };

    [[nodiscard]] ManagedMemoryResult invalid(std::string message) const;
    [[nodiscard]] std::string operation_key(std::string_view operation_id) const;
    [[nodiscard]] std::string operation_fingerprint(const ManagedMemoryEditRequest&) const;
    [[nodiscard]] ManagedMemoryResult edit_locked(const ManagedMemoryEditRequest& request);
    [[nodiscard]] ManagedMemoryResult erase_locked(
        const ManagedMemoryKey&,
        std::uint64_t,
        const std::optional<ManagedMemoryRef>&);
    [[nodiscard]] ManagedMemoryResult finish_edit(
        const ManagedMemoryKey&, BindingEntry&, const ManagedMemoryEditRequest&,
        const ContentBlock&, const CanonicalEditResult&);

    const ICanonicalContentStore* m_content;
    ICanonicalContentEditor* m_editor;
    const IManagedMemoryAccessPolicy* m_policy;
    std::string m_principal;
    mutable std::mutex m_mutex;
    std::map<ManagedMemoryKey, BindingEntry> m_bindings;
    std::map<std::string, OperationReceipt> m_operations;
};

} // namespace agent_memory

#endif
