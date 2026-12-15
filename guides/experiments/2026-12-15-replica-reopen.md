# Frozen publication → upstream apply → Agent Memory reopen

2026-12-15. **Evidence only. No supported sync mode.** Hypothesis: one
authoritative writer can publish this small, closed multi-DBI image in a
single existing upstream batch, and a replica can reconstruct the same
historical references without transferring an expendable projection.

## Boundary

The [24-DBI host](2026-12-11-recovery-storage-cohabitation.md) is not
a replicator. A separate [process](../../tests/infrastructure/mdbx/replica_probe/replica_probe.cpp)
uses upstream sync ON **without linking Agent Memory**. AM producer and
verifier remain sync OFF. A synthetic bootstrap transaction is not the
source application's original commit history. No new transport, replication
codec, general-purpose exporter or product-level backup is implied.

| Data | Rule in this experiment | Limit for a future supported profile |
|---|---|---|
| Canonical bodies, revisions, metadata | Include every historical row at the closed cut, including older bindings | Require authoritative store identity and a verified frontier, not a row count |
| Conversation, Runtime | Preserve source mappings, witness, events, receipts, ordinals and guard-only head | No promotion of a replicated runtime record to global fencing authority |
| Knowledge, publication | Copy exact typed rows including ID ledger and accepted publication together | Built-in bytewise or native UInt64 only; a compatible logical adapter is still required across platforms |
| Index/projection | Keep the manifest and published body in the shared table; evict Summary only, rebuild explicitly on a staged copy | No claim for Compact Generation, text or vector indexes; never drop the entire shared DBI |
| CAS and Holds | Preserve retention evidence; resolve all three exact object bindings separately | Availability requires verified bytes, not just a replicated hold or metadata |
| Caches, leases, local identities | No host caches, lock files or writer ownership records transferred; distinct local sync state | Writer selection, process fencing and replica admission remain host duties |

## Procedure and oracle

- Use the existing test-only producer, verify its full fingerprint, then evict the
  view. Accept changes only in the projection table, never the source frontier.
- In a **fresh** environment initialize all 24 declared tables (22 bytewise,
  two UInt64), including an empty one, plus separate sync metadata. Bind
  comparators before raw apply. Read only the bounded fixture image (1,024
  rows / 8 MiB total). A mapped visitor copies test rows before any reentry.
- Insert the image in one managed writer under `SyncCaptureScope`. Decode
  the actual logged bytes, check origin, index, sequence, operation count,
  round trip and no extra batch. Apply using `SyncEngine` to a separate file.
  A child exits without unwinding immediately before/after each commit.
  Reopen to check exact ordered rows and sequence or cursor (empty/0 then
  complete/1); replay must be Skipped. No sleeps, no simulated commit.
- Export **from the replica** in one read snapshot, checking cursor and rows
  together. Restage only the table allow-list into a fresh 40-slot host.
  Missing CAS fails at retained document resolution. After separate CAS transfer
  the missing Summary still fails verification. Rebuild in another process,
  compare all 24 logical fingerprints, three bindings, lengths, hashes and
  frontier with the original. Recheck the replica and frozen input.

## Reproduction and result

Use C++17 and the same page size (4096), ABI and provider for each pair.
From the repository root build the standard MDBX-enabled tests with sync
OFF and target `agent_memory_mdbx_recovery_storage_cohabitation_test`.
Separately, with installed upstream packages on `CMAKE_PREFIX_PATH`:

```text
cmake -S tests/infrastructure/mdbx/replica_probe -B .build/replica-probe -DCMAKE_BUILD_TYPE=Release
cmake --build .build/replica-probe --config Release
python -B tests/infrastructure/mdbx/check_replica_reopen.py <path-to-cohabitation-test> <path-to-replica_probe>
```

Local PASS: MinGW GCC 15.2 Release, #834 `027dae9f`, CMake with installed
mdbx-containers `18b4dd0d3530ffd9d4938d0ee98734bcb161f6c6` for the
standalone probe; Linux GCC 15.2 (WSL), managed composition `d86acfa7`,
direct C++17 build using the same upstream headers and that host's static
libmdbx. Both used libmdbx gitlink `fc8b8e46`; both observed one batch,
135 operations, 29,250 bytes. These are two local runs, **not** a
cross-machine, cross-ABI or hosted qualification.

No network, live tailing, failover, concurrent writers, deletes, table clears,
legacy flag inference, unbounded payloads, untrusted media or power-loss
guarantee. Changing host identity, schema, replica count or wire compatibility
requires fresh qualification. No admission of sync ON for Agent Memory.
