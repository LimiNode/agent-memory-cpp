#ifndef AGENT_MEMORY_HEADER_TOOLS_ADELIA_D1_RECORD_ADAPTER_SESSION_STORAGE_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_TOOLS_ADELIA_D1_RECORD_ADAPTER_SESSION_STORAGE_HPP_INCLUDED

#include <adelia/integration/BoundedWorkflowSession.hpp>
#include <agent_memory/infrastructure/mdbx/MdbxDurableRecordStore.hpp>

#include <memory>

namespace adelia_d1_record_adapter {

/// A separate R2 journal owner for one bounded session. The caller must fence
/// external writers to this logical journal for the lifetime of the adapter.
/// No claim is made about other journals in the same MDBX environment.
std::unique_ptr<adelia::integration::SessionStorage> make_session_storage(
    std::unique_ptr<agent_memory::experimental::MdbxDurableRecordStore>,
    agent_memory::ScopeId scope, agent_memory::RecordStoreIdentity identity,
    agent_memory::RecordReadLimits = {});

} // namespace adelia_d1_record_adapter

#endif
