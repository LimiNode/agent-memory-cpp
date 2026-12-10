#include <agent_memory/storage/DurableRecordStore.hpp>

#include <iostream>

namespace am = agent_memory;

int main() {
    const am::ScopeId scope{"example-tenant"};
    const am::RecordStreamId workflow{scope, "example-owner/workflow"};
    const am::RecordStreamId attempts{scope, "example-owner/provider-attempts"};
    const am::RecordStreamId authority{scope, "example-owner/authority-evidence"};
    const am::RecordBatchId id{scope, "transaction-1"};
    am::InMemoryDurableRecordStore store(am::RecordStoreOptions{scope});
    const am::ByteBuffer state_bytes{0x00, 0x80};
    const am::ByteBuffer attempt_bytes{0x01, 0xff};

    // The host produced these opaque bytes; the store never dispatches anything.
    const am::RecordBatch proposal{id,
        {{workflow, 1, {}}, {attempts, 1, {}}, {authority, 1, {}}},
        {{{workflow, 1}, am::digest_record_payload({"example-owner/workflow-state", 1},
              {state_bytes.data(), state_bytes.size()}), state_bytes, {}},
         {{attempts, 1}, am::digest_record_payload({"example-owner/provider-attempt", 1},
              {attempt_bytes.data(), attempt_bytes.size()}), attempt_bytes, {}}}};

    if(store.append_batch(proposal) != am::RecordMutationStatus::Committed) return 1;
    const auto receipt = store.lookup_commit(id);
    if(receipt.status != am::RecordReadStatus::Found || !receipt.commit ||
        receipt.commit->ordered_records.size() != 2 || receipt.commit->expected_heads.size() != 3) {
        return 2;
    }

    const auto pinned = store.capture_frontier();
    if(pinned.status != am::RecordReadStatus::Found || !pinned.frontier) return 3;
    const auto page = store.read_range(workflow, 1, *pinned.frontier);
    if(page.status != am::RecordReadStatus::Found || page.records.size() != 1) return 3;
    const auto& state = page.records.front();
    if(!(state.membership.batch == id) || state.membership.record_index != 0 ||
        state.membership.record_count != 2 || state.envelope.canonical_payload != state_bytes) {
        return 4;
    }
    std::cout << "A two-stream record batch committed under an authority guard.\n";
    return 0;
}
