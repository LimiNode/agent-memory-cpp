#ifndef AGENT_MEMORY_HEADER_TOOLS_ADELIA_D1_RECORD_ADAPTER_ADAPTER_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_ADELIA_D1_RECORD_ADAPTER_ADAPTER_HPP_INCLUDED

#include <adelia/durable/protocol.hpp>
#include <agent_memory/storage/DurableRecordStore.hpp>

namespace adelia_d1_record_adapter {

enum class Reconciliation {
    OriginalCommitted,
    OriginalAbsent,
    DifferentProposal,
    EvidenceUnavailable,
    /// Explicit refusal, never proof that the original operation is absent.
    BudgetExhausted,
};

/// A D1 storage facade over a caller-owned, already opened neutral journal.
/// Not a D1 file-log recovery engine. The host binds the scope and the exact
/// store identity, and serializes calls. On an uncertain append it must stop
/// executing effects, reopen the exact store and reconcile the retained proposal.
class Adapter final {
public:
    Adapter(agent_memory::IDurableRecordStore&, agent_memory::ScopeId,
            agent_memory::RecordStoreIdentity, agent_memory::RecordReadLimits = {});
    Adapter(const Adapter&) = delete;
    Adapter& operator=(const Adapter&) = delete;

    [[nodiscard]] adelia::Result<adelia::durable::DurableStreamHead> head(
        const adelia::durable::DurableStreamId&) const;
    [[nodiscard]] adelia::Result<adelia::durable::ReadResult> read(const adelia::durable::ReadRequest&) const;
    [[nodiscard]] adelia::Result<adelia::durable::MutationReceipt> append(const adelia::durable::DurableBatch&);
    /// Once uncertain, this instance never appends again. Read is still an observation.
    [[nodiscard]] bool requires_reconciliation() const noexcept { return m_requires_reconciliation; }

    /// Compare a retained original proposal at one owning pin. Never re-append
    /// or re-execute; even OriginalAbsent is an observation at that cut only.
    [[nodiscard]] Reconciliation reconcile(const adelia::durable::DurableBatch&) const;

private:
    agent_memory::IDurableRecordStore& m_store;
    const agent_memory::ScopeId m_scope;
    const agent_memory::RecordStoreIdentity m_identity;
    const agent_memory::RecordReadLimits m_limits;
    bool m_requires_reconciliation = false;
};

} // namespace adelia_d1_record_adapter

#endif
