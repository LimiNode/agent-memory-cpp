#include "KnowledgeTerms.hpp"

#include <algorithm>
#include <atomic>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace agent_memory::revision {
namespace {

using detail::axis_prefix;
using detail::predicate_prefix;

bool valid_name(std::string_view name) {
    const auto split = name.find(':');
    if (name.size() > 224 || split == std::string_view::npos || !split || split + 1 == name.size()) return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == ':' || c == '-' || c == '_' || c == '.' || c == '/';
    });
}

std::uint64_t next_id() {
    // Do not accidentally interpret a handle from another live dictionary.
    // These are process-local handles only. They are never a persistence key.
    static std::atomic<std::uint64_t> next{1};
    auto id = next.load(std::memory_order_relaxed);
    do {
        if (id == std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("Term IDs exhausted");
    } while (!next.compare_exchange_weak(id, id + 1, std::memory_order_relaxed));
    return id;
}

Content make_claim(Selector selector, std::vector<Proof> alternatives, std::string access) {
    Content c;
    c.kind = Kind::Claim;
    c.target = std::move(selector.target);
    c.property = std::move(selector.property);
    c.context = std::move(selector.context);
    c.access = std::move(access);
    c.alternatives = std::move(alternatives);
    return c;
}

} // namespace

void validate_term(const TermDescriptor& term) {
    if (term.kind > TermKind::Predicate || !valid_name(term.name) || term.definition.empty()
        || term.definition.size() > 4096) throw std::invalid_argument("Invalid knowledge term");
}

struct KnowledgeTerms::Impl {
    std::mutex mutex;
    std::map<std::uint64_t, TermDescriptor> entries;
    // Keys refer to the append-only, address-stable entries above.
    std::map<std::string_view, std::uint64_t> names;

    std::uint64_t add(TermDescriptor term) {
        validate_term(term);
        std::lock_guard<std::mutex> lock(mutex);
        if (const auto it = names.find(term.name); it != names.end()) {
            const auto& original = entries.at(it->second);
            if (original.kind != term.kind || original.definition != term.definition)
                throw std::invalid_argument("Conflicting knowledge term");
            return it->second;
        }
        const auto id = next_id();
        const auto it = entries.emplace(id, std::move(term)).first;
        try {
            names.emplace(it->second.name, id);
        } catch (...) {
            entries.erase(it);
            throw;
        }
        return id;
    }

    std::string name(std::uint64_t id, TermKind kind) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto it = entries.find(id);
        if (it == entries.end() || it->second.kind != kind) throw std::invalid_argument("Foreign knowledge term");
        return it->second.name;
    }

    std::uint64_t lookup(std::string_view name, TermKind kind) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto it = names.find(name);
        return it != names.end() && entries.at(it->second).kind == kind ? it->second : 0;
    }

    std::string tag_key(Classification c) {
        return "am:tag/" + name(c.axis.value(), TermKind::Axis) + "#" + name(c.category.value(), TermKind::Category);
    }
};

KnowledgeTerms::KnowledgeTerms() : m_impl(std::make_unique<Impl>()) {}
KnowledgeTerms::KnowledgeTerms(const std::vector<TermDescriptor>& manifest) : KnowledgeTerms() {
    for (const auto& descriptor : manifest) m_impl->add(descriptor);
}
KnowledgeTerms::~KnowledgeTerms() = default;

ClassificationAxisId KnowledgeTerms::axis(std::string name, std::string definition) {
    return ClassificationAxisId{m_impl->add({TermKind::Axis, std::move(name), std::move(definition)})};
}

CategoryId KnowledgeTerms::category(std::string name, std::string definition) {
    return CategoryId{m_impl->add({TermKind::Category, std::move(name), std::move(definition)})};
}

PredicateId KnowledgeTerms::predicate(std::string name, std::string definition) {
    return PredicateId{m_impl->add({TermKind::Predicate, std::move(name), std::move(definition)})};
}

std::vector<TermDescriptor> KnowledgeTerms::manifest() const {
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    std::vector<TermDescriptor> result;
    result.reserve(m_impl->names.size());
    for (const auto& item : m_impl->names) result.push_back(m_impl->entries.at(item.second));
    return result;
}

void KnowledgeTerms::tag(Metadata& metadata, Classification c) const {
    metadata.set(m_impl->tag_key(c), "1");
}

bool KnowledgeTerms::tagged(const Metadata& metadata, Classification c) const {
    return metadata.get(m_impl->tag_key(c)) == "1";
}

Selector KnowledgeTerms::classes(Target subject, ClassificationAxisId axis, std::string context) const {
    return {std::move(subject), Role::Property, std::string(axis_prefix) + m_impl->name(axis.value(), TermKind::Axis),
            std::move(context)};
}

Content KnowledgeTerms::classify(Target subject, Classification c, std::vector<Proof> alternatives,
                                 std::string access, std::string context) const {
    auto claim = make_claim(classes(std::move(subject), c.axis, std::move(context)),
                            std::move(alternatives), std::move(access));
    claim.text = m_impl->name(c.category.value(), TermKind::Category);
    return claim;
}

std::optional<Classification> KnowledgeTerms::recognize(const Content& c) const {
    const std::string_view property(c.property);
    if (c.kind != Kind::Claim || c.role != Role::Property || c.object
        || property.substr(0, axis_prefix.size()) != axis_prefix) return std::nullopt;
    const auto axis = m_impl->lookup(property.substr(axis_prefix.size()), TermKind::Axis);
    const auto category = m_impl->lookup(c.text, TermKind::Category);
    if (!axis || !category) return std::nullopt;
    return Classification{ClassificationAxisId{axis}, CategoryId{category}};
}

Selector KnowledgeTerms::relation(Target subject, PredicateId predicate, std::string context) const {
    return {std::move(subject), Role::Property,
            std::string(predicate_prefix) + m_impl->name(predicate.value(), TermKind::Predicate),
            std::move(context)};
}

Content KnowledgeTerms::relate(Target subject, PredicateId predicate, Target object,
                               std::vector<Proof> alternatives, std::string access, std::string context) const {
    auto claim = make_claim(relation(std::move(subject), predicate, std::move(context)),
                            std::move(alternatives), std::move(access));
    claim.object = std::move(object);
    return claim;
}

} // namespace agent_memory::revision
