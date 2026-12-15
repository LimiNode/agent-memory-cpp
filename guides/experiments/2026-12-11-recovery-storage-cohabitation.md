# Recovery storage cohabitation fixture

Status: **tested opt-in subset; not expanded-profile qualification**. The
fixture combines the public Conversation API (main `27e3d241`), experimental
Runtime Record Store `79e80fa2`, and Recovery Holds `8efd1d28`. It does not
activate a default environment or migrate an existing profile.

| Actual adapter | Named DBIs |
| --- | ---: |
| Conversation import/history | 3 |
| Runtime Durable Record Store | 3 |
| Raw Artifact Catalog | 6 |
| Recovery Artifact Holds | 1 |
| Typed KnowledgeUnit Store | 5 |
| **Observed total** | **18** |

One host-owned `MdbxStorageContext` uses 4 KiB pages (observed native key
limit 2022 bytes) and 34 named slots, leaving the required 16 free. The
fixture opens actual adapters with exact declared peaks and distinct
prefixes. The host starts independent write operations concurrently,
then resolves exact Conversation, Runtime, Raw CAS, hold and KnowledgeUnit
data. It refuses incompatible Conversation quotas, Runtime incarnation
and hold incarnation; a native logical key/value inventory proves those
refusals and dropping a Conversation handle do not change another table.
After all handles and the connection close, a fresh context opens and
verifies all five profiles. Conversation replay does not add another entry.

MinGW 15.2 Release, Windows x64, pinned libmdbx `fc8b8e4`,
mdbx-containers `b28ce3a`: targeted CTest `recovery_storage_cohabitation`
passes 1/1. This is not the 83-DBI expanded configuration, an MDBX failure
matrix, device durability, or a claim that one cross-profile transaction
coordinates independent writes.

## 2026-12-15 — Shared host, model and cold recovery extension

The additional test profile extends the above fixture, not the public storage
API. Keep that 18-table measurement historical. Add C1 (four tables) and
one shared projection/publication table, plus the typed Resource/Artifact
join. Require 24 named tables with a 40-slot host. No configuration defaults
change. Use only a quiescent
same-version trusted local copy, per the cold offline procedure in
[Markdown preview](../markdown-technical-preview.md). This is an application-local
snapshot, **not** portable WorkspaceBackupManifestCodecV1 (artifact provenance
section 7). The host supplies the exact fixture identity and a separately
retained expected manifest; an incomplete restore stays unpublished.

Acceptance: perform replay and exact historical reads after concurrent writes
from independent adapters. Compare a repeatable edit history with an independent
model. Compete for one immutable publication, then verify every retained
reference after reopen. Reject incomplete MDBX/CAS sets or mismatched bindings.
Rebuild a missing derived view without mutating historical inputs. No online,
cross-store atomicity, general reachability/GC or power-loss claim.

### Evidence matrix (2026-12-15)

Scope: isolated qualification on the narrow #828 dependency cut
`dae8a06f`, **not** an integrated environment. The process-level checks
for the shared Episode writer are from the separate #832 tree, not
silently attributed to this cut. Test names below omit `agent_memory_`.

| Contract | Implementation | Persisted identity | Executable evidence | Not tested / limit | Disposition |
| --- | --- | --- | --- | --- | --- |
| Coexistence and owner isolation | One host Connection, independent contexts/handles, 4 concurrent writers | 24 table names, order and length-framed row hashes; 40 slots, 4 KiB pages | `mdbx_recovery_storage_cohabitation_test`: reject wrong quotas and incarnations, release handle, compare all rows | Not an atomic commit across independent writers, no bypass writers | Tested opt-in only |
| Conversation | Import sink, history and correction | Allocation namespace, exact entry/revision, source and artifact binding | Cohabitation replay, `conversation_durable_{process,correction_process,state_qualification}_test` and five allocation-failure cases | Not a sync or device failure proof | Preserve canonical/witness bytes |
| R2 | Qualified history and Verified Recovery | Store incarnation, batch ordinal, stream, exact bytes and guard-only head | `mdbx_durable_record_store_test`, foreign store, recovery after reopen | No conversion of R1, replay does not confer ownership | Fresh-only profile |
| Canonical C1 | Immutable revisions; random insert, replace, delete, no-op, stale and invalid edit | Document, revision, ordered block IDs and text | Independent vector oracle, MT seed `0xD15C0DE`, 96 operations, every revision 0–46 after each reopen | Flat paragraph subset, not arbitrary trees | Tested, retain all revisions |
| Knowledge and retained evidence | Typed unit, exact Resource join, ArtifactCatalog, Holds | Unit ID/revision, historical document@1, document@2, exact source revision → binding → SHA-256 + length | `mdbx_artifact_catalog_process_test`, hold restart/exact-size tests, cohabitation, exact/minus-one read without partial bytes | No destructive collection, hold transfer or full reachability scan | #828 required, historical CAS retained |
| Immutable publication and rebuildable projection | DerivedPublication and SearchProjection in one DBI | Winner, revision, generation and dependency digest | Two competing requests, one winner, replay, projection eviction, independent rebuild, identical table hashes | Rebuild from retained winner only; no ANN rebuild claim | Tested; never drop authority |
| Shared episode destination (separate #832) | Typed unit + projection + body/manifest/marker | Unit allocator and six logical table hashes | `episode_destination_process_test`: throws and process exit at five boundaries plus lost acknowledgement | Not a transaction over remote sources or external effects | Corrective Draft, not included here |
| Capacity and failure | Bounded stores and provider errors | Prior committed bytes, no tentative DBIs | `conversation_durable_native_failure_test` (map, readers, DBI exhaustion); derived-store oversize controls; changed/corrupt snapshot | Separate small profiles, not an exhausted 24-table production device | Tested limits only |
| Offline backup | Staged closed database and retained CAS | Independent trusted profile, source frontier, closed-file SHA-256 and length, table and artifact inventories | `storage_foundation_restore_test`: new child for each phase, no silent changes in verify, eleven rejection controls below | No online snapshot, signing, migration, hostile media or machine portability | Test protocol, not an exported API |
| Device durability | No device harness | No flash/controller guarantee inferred from transaction visibility | **NOT RUN** | Torn writes, drive caches and abrupt power loss | No claim |

Reproduction: build `agent_memory_mdbx_recovery_storage_cohabitation_test`
with MDBX and tests enabled, then
`ctest -R "storage_foundation_restore|recovery_storage_cohabitation" --output-on-failure`.
The oracle uses the historical source revision even when a newer one exists.
Restore verifies all inputs before publishing the private staging directory.
It rejects interruption after the database copy, missing/short/long/digest-
corrupt historical CAS, missing/truncated/bit-flipped database, changed profile,
changed frontier and a valid but substituted resource binding. This last control
is injected into staging after file verification and refused by the typed join.
No filename is taken from an untrusted manifest. Expected identities and the
fixture host settings are trusted out-of-band; physical file digests apply to
the unopened copy only. A successful reopen may change MDBX metadata, not
the logical inventory. No lock file or live writer lease is restored as authority.

MinGW Release SYSTEM (pinned providers), MSVC Release BUNDLED and Linux
GCC Release BUNDLED (WSL Ubuntu): both focused cases 2/2 on each. The wider
MinGW run covered 22 tests plus 5 allocation-failure cases; only the two
affected cohabitation/restore tests were rerun after strengthening the controls.
No test was counted as passing on an unsupported platform via a skip.
