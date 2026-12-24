#pragma once
#ifndef AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_REVISION_VIEW_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_INFRASTRUCTURE_MDBX_MDBX_REVISION_VIEW_HPP_INCLUDED

/// \file MdbxRevisionView.hpp
/// \brief Optional bounded selection of a freshly admitted R1 page.

#include "MdbxStorageContext.hpp"
#include <agent_memory/storage/RevisionStore.hpp>

#if AGENT_MEMORY_HAS_MDBX
namespace agent_memory::revision {

enum class ViewMode { Flat, Lazy, Cached, Materialize };
enum class ViewSource { None, Flat, Computed, Cached, Published };

struct ViewRecipe final {
    ViewMode mode = ViewMode::Flat;
    /// Change this stable name with the algorithm and any external parameters.
    std::string id;
    /// Deterministic local selection of zero-based positions in this page.
    /// No extra reads, authority or retained copies. nullopt requests flat
    /// fallback. A selection cannot duplicate hits or promote demoted hits
    /// above normal ones. Pages over 64 hits retain the verified flat order.
    using Records = std::vector<std::reference_wrapper<const Record>>;
    std::function<std::optional<std::vector<std::size_t>>(const Records&)> select;
    /// Optional lower ceiling on distinct Unit dependencies across this
    /// operation. Always subject to the existing B1 input and byte limits.
    std::size_t max_units = std::numeric_limits<std::size_t>::max();
};

struct ViewResult final {
    /// The authorized page, selected and ordered when a view was available.
    /// next always continues the underlying flat query, not a global sort.
    Page page;
    ViewSource source = ViewSource::None;
    /// Ordered versions before selection, distinct from final inclusions.
    Proof retrieved;
    /// Nonempty only for a verified publication. Never an access grant.
    std::string publication_id;
};

/// One call reruns Prepared admission exactly once. Durable selections use
/// existing B1/B2/B3 Unit and resource checks; no copy of the page text.
/// Host binds one authoritative revision space and Unit namespace, holds a
/// stable access policy through the call and serializes restore/attachment.
/// No atomic commit across authorities. Historical tickets are not Current.
class MdbxRevisionView final {
public:
    explicit MdbxRevisionView(std::shared_ptr<MdbxStorageContext>,
                              std::string table_prefix = "agent_memory");
    [[nodiscard]] ViewResult deliver(const RevisionStore&, const Prepared&,
                                     const Access&, const ViewRecipe&) const;
    /// Fresh admission and view selection; never format an old ViewResult.
    [[nodiscard]] Context context(const RevisionStore&, const Prepared&, const Access&,
                                  const ViewRecipe&, std::size_t max_bytes) const;
private:
    [[nodiscard]] ViewResult select_page(const RevisionStore&, const Prepared&, const Access&,
                                         const ViewRecipe&, std::vector<std::size_t>* positions) const;
    std::shared_ptr<MdbxStorageContext> m_context;
    std::string m_prefix;
};

} // namespace agent_memory::revision
#endif
#endif
