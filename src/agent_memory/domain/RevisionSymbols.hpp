#pragma once
#ifndef AGENT_MEMORY_HEADER_DOMAIN_REVISION_SYMBOLS_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_DOMAIN_REVISION_SYMBOLS_HPP_INCLUDED

/// \file RevisionSymbols.hpp
/// \brief Explicit schema names for selected, reusable R1 fields.

#include "KnowledgeTerms.hpp"

#include <memory>
#include <string_view>
#include <utility>

namespace agent_memory::revision {

/// A name is unique within one namespace, not across unrelated fields.
enum class SymbolKind : std::uint8_t {
    Axis, Category, Predicate, EmbeddingSpace, EmbeddingRecipe, AccessLabel, Context, Topic
};

/// Portable meaning. A changed definition needs a new qualified name and version.
/// Display names and aliases are host UI metadata, not record bytes or grants.
struct SymbolDescriptor final {
    SymbolKind kind;
    std::string name;
    std::uint32_t version;
    std::string definition;
};

struct SymbolPresentation final {
    SymbolKind kind;
    std::string canonical;
    std::string display;
    std::vector<std::string> aliases;
};

/// A typed shortcut into one immutable snapshot. Never export the ordinal
/// alone. Re-resolve the portable name when changing profiles or restoring.
template<SymbolKind Kind>
class SymbolId final {
public:
    [[nodiscard]] std::uint32_t ordinal() const noexcept { return m_ordinal; }
    friend bool operator==(const SymbolId& a, const SymbolId& b) noexcept {
        return a.m_owner == b.m_owner && a.m_ordinal == b.m_ordinal;
    }
    friend bool operator!=(const SymbolId& a, const SymbolId& b) noexcept { return !(a == b); }
private:
    friend class RevisionSymbols;
    SymbolId(std::shared_ptr<const void> owner, std::uint32_t ordinal)
        : m_owner(std::move(owner)), m_ordinal(ordinal) {}
    std::shared_ptr<const void> m_owner;
    std::uint32_t m_ordinal;
};

using AccessLabelId = SymbolId<SymbolKind::AccessLabel>;

/// Opt-in, bounded schema vocabulary. Hosts supply a complete ordered
/// manifest, never untrusted user text or erasable private data. Import
/// descriptors by meaning; a new local manifest may assign different IDs.
/// Only append to a published manifest. No ambient registry or writer lock.
class RevisionSymbols final {
public:
    explicit RevisionSymbols(std::vector<SymbolDescriptor> manifest,
                             std::vector<SymbolPresentation> presentation = {});
    ~RevisionSymbols();
    RevisionSymbols(const RevisionSymbols&) = delete;
    RevisionSymbols& operator=(const RevisionSymbols&) = delete;

    [[nodiscard]] const std::vector<SymbolDescriptor>& manifest() const noexcept;
    /// Merge a foreign manifest by meaning, not ordinal. Preserve the local
    /// prefix and UI. Identical definitions are idempotent; conflicts throw.
    [[nodiscard]] std::shared_ptr<const RevisionSymbols> with_imported(
        const RevisionSymbols& foreign) const;
    [[nodiscard]] std::string_view display(SymbolKind kind, std::string_view name) const;

    /// Explicit user-interface resolution may accept aliases. This is
    /// never part of access control or canonical row encoding.
    template<SymbolKind Kind>
    [[nodiscard]] std::optional<SymbolId<Kind>> resolve(std::string_view name) const {
        auto n = lookup(Kind, name, true);
        if (!n) return std::nullopt;
        return SymbolId<Kind>(m_owner, n);
    }

    template<SymbolKind Kind>
    [[nodiscard]] const SymbolDescriptor& describe(const SymbolId<Kind>& id) const {
        return checked(Kind, id.m_ordinal, id.m_owner == m_owner);
    }

    /// Canonical name only. Zero denotes a literal, never a default symbol.
    [[nodiscard]] std::uint32_t ordinal(SymbolKind kind, std::string_view name) const;
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    std::shared_ptr<const void> m_owner;
    std::uint32_t lookup(SymbolKind, std::string_view, bool) const;
    const SymbolDescriptor& checked(SymbolKind, std::uint32_t, bool) const;
};

} // namespace agent_memory::revision

#endif
