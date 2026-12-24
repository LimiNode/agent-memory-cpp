#include "RevisionSymbols.hpp"

#include <map>
#include <stdexcept>
#include <utility>

namespace agent_memory::revision {

struct RevisionSymbols::Impl {
    using Key = std::pair<SymbolKind, std::string_view>;
    std::vector<SymbolDescriptor> descriptors;
    std::vector<SymbolPresentation> labels;
    std::map<Key, std::uint32_t> names;
    std::map<Key, std::uint32_t> aliases;
    std::map<std::uint32_t, std::string_view> display;
};

RevisionSymbols::RevisionSymbols(std::vector<SymbolDescriptor> manifest, std::vector<SymbolPresentation> labels)
    : m_impl(std::make_unique<Impl>()), m_owner(std::make_shared<const char>(0)) {
    if (manifest.empty() || manifest.size() > 65536)
        throw std::invalid_argument("Invalid revision symbol count");
    m_impl->descriptors = std::move(manifest);
    m_impl->labels = std::move(labels);
    std::uint32_t n = 0;
    for (const auto& entry : m_impl->descriptors) {
        if (entry.kind > SymbolKind::Topic || entry.name.empty() || entry.name.size() > 256 ||
            !entry.version || entry.definition.empty() || entry.definition.size() > 4096 ||
            !m_impl->names.emplace(Impl::Key{entry.kind, entry.name}, ++n).second)
            throw std::invalid_argument("Invalid or duplicate revision symbol");
        if (entry.kind <= SymbolKind::Predicate)
            validate_term({static_cast<TermKind>(entry.kind), entry.name, entry.definition});
    }
    for (const auto& ui : m_impl->labels) {
        const auto id = ordinal(ui.kind, ui.canonical);
        if (!id || ui.display.empty() || !m_impl->display.emplace(id, ui.display).second)
            throw std::invalid_argument("Unknown or duplicate revision label");
        for (const auto& alias : ui.aliases) {
            if (alias.empty() || ordinal(ui.kind, alias) ||
                !m_impl->aliases.emplace(Impl::Key{ui.kind, alias}, id).second)
                throw std::invalid_argument("Ambiguous revision alias");
        }
    }
}

RevisionSymbols::~RevisionSymbols() = default;

const std::vector<SymbolDescriptor>& RevisionSymbols::manifest() const noexcept {
    return m_impl->descriptors;
}

std::uint32_t RevisionSymbols::lookup(SymbolKind kind, std::string_view name, bool aliases) const {
    const auto key = Impl::Key{kind, name};
    const auto it = m_impl->names.find(key);
    if (it != m_impl->names.end()) return it->second;
    if (!aliases) return 0;
    const auto alias = m_impl->aliases.find(key);
    return alias != m_impl->aliases.end() ? alias->second : 0;
}

std::uint32_t RevisionSymbols::ordinal(SymbolKind kind, std::string_view name) const {
    return lookup(kind, name, false);
}

std::shared_ptr<const RevisionSymbols> RevisionSymbols::with_imported(const RevisionSymbols& foreign) const {
    auto extended = manifest();
    for (const auto& descriptor : foreign.manifest()) {
        const auto n = ordinal(descriptor.kind, descriptor.name);
        if (!n) {
            if (extended.size() == 65536) throw std::invalid_argument("Too many revision symbols");
            extended.push_back(descriptor);
            continue;
        }
        const auto& local = manifest()[n - 1];
        if (local.version != descriptor.version || local.definition != descriptor.definition)
            throw std::invalid_argument("Conflicting revision symbol definition");
    }
    return std::make_shared<const RevisionSymbols>(std::move(extended), m_impl->labels);
}

const SymbolDescriptor& RevisionSymbols::checked(SymbolKind kind, std::uint32_t n, bool local) const {
    if (!local || !n || n > manifest().size() || manifest()[n - 1].kind != kind)
        throw std::invalid_argument("Unknown or foreign revision symbol");
    return manifest()[n - 1];
}

std::string_view RevisionSymbols::display(SymbolKind kind, std::string_view name) const {
    const auto id = lookup(kind, name, true);
    const auto& entry = checked(kind, id, true);
    const auto it = m_impl->display.find(id);
    return it != m_impl->display.end() ? it->second : std::string_view(entry.name);
}

} // namespace agent_memory::revision
