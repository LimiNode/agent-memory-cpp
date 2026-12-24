#pragma once
#ifndef AGENT_MEMORY_HEADER_DOMAIN_KNOWLEDGE_TERMS_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_DOMAIN_KNOWLEDGE_TERMS_HPP_INCLUDED

/// \file KnowledgeTerms.hpp
/// \brief Local names for portable, host-defined R1 predicates and categories.

#include "Metadata.hpp"
#include "RevisableKnowledge.hpp"

#include <memory>

namespace agent_memory::revision {

namespace detail {
inline constexpr std::string_view axis_prefix = "am:axis/";
inline constexpr std::string_view predicate_prefix = "am:predicate/";
} // namespace detail

using ClassificationAxisId = detail::Ordinal<struct ClassificationAxisTag>;
using CategoryId = detail::Ordinal<struct CategoryTag>;
using PredicateId = detail::Ordinal<struct PredicateTag>;

struct Classification final {
    ClassificationAxisId axis;
    CategoryId category;
};

enum class TermKind : std::uint8_t { Axis, Category, Predicate };

/// A stable namespaced name identifies one meaning. Issue a new name (e.g.
/// with a /v2 suffix) when the definition changes. Never persist numeric IDs.
struct TermDescriptor final {
    TermKind kind;
    std::string name;
    std::string definition;
};

/// Validate the portable grammar without assigning a process-local ID.
void validate_term(const TermDescriptor&);

/// An optional append-only interner. No extra DBI or ambient vocabulary.
/// Concurrent registration is supported. Import/export descriptors, not IDs.
/// Unknown terms are still ordinary R1 data and acquire no built-in semantics.
class KnowledgeTerms final {
public:
    KnowledgeTerms();
    explicit KnowledgeTerms(const std::vector<TermDescriptor>& manifest);
    ~KnowledgeTerms();
    KnowledgeTerms(const KnowledgeTerms&) = delete;
    KnowledgeTerms& operator=(const KnowledgeTerms&) = delete;

    [[nodiscard]] ClassificationAxisId axis(std::string name, std::string definition);
    [[nodiscard]] CategoryId category(std::string name, std::string definition);
    [[nodiscard]] PredicateId predicate(std::string name, std::string definition);
    [[nodiscard]] std::vector<TermDescriptor> manifest() const;

    /// A technical tag on host-owned metadata, with no epistemic force.
    void tag(Metadata&, Classification) const;
    [[nodiscard]] bool tagged(const Metadata&, Classification) const;

    /// Semantic membership is an ordinary revisable claim. Supply the exact
    /// subject version in every proof when targeting an R1 record.
    [[nodiscard]] Content classify(Target subject, Classification, std::vector<Proof> alternatives,
                                   std::string access, std::string context = {}) const;
    [[nodiscard]] Selector classes(Target subject, ClassificationAxisId, std::string context = {}) const;
    [[nodiscard]] std::optional<Classification> recognize(const Content&) const;

    /// Reify an n-ary relation as an event with one named participant per
    /// argument. Domain predicates never implement a built-in role implicitly.
    [[nodiscard]] Content relate(Target subject, PredicateId, Target object,
                                 std::vector<Proof> alternatives, std::string access,
                                 std::string context = {}) const;
    [[nodiscard]] Selector relation(Target subject, PredicateId, std::string context = {}) const;
private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace agent_memory::revision

#endif
