# R4.2 recovery artifact hold overlay

Status: **experimental implementation; not production-qualified**. This
profile is opt-in and fresh-only. It does not migrate the existing Raw
catalog, activate a default, delete CAS objects, or claim cross-backend ACID.

The implementation adds one named MDBX table, `<prefix>_recovery_hold_exp1`,
over the existing `MdbxArtifactCatalog` and `FileRawBlobStore`. The catalog
remains authoritative for binding, artifact digest and body bytes. The table
stores only publication and hold metadata; it never stores a path or a second
copy of the body.

## State and identity

`RecoveryArtifactPublication` is keyed by exact `ArtifactBindingId` and
stores source revision, `ArtifactId`, digest, size, state and local revision.
`RecoveryArtifactHoldRef` is `(binding, scope, obligation)`. Every hold is
independent: releasing one does not release another hold on the same
publication. Empty or oversized identifiers are rejected.

The marker is `AMRH0001` and seals the exact AMXR logical catalog identity,
host-supplied nonzero incarnation, catalog prefix and all configured quotas.
The handle borrows the catalog and its shared `MdbxStorageContext`; locations
are configuration, not proof of identity. `CreateOnly` refuses an existing
table; `ExistingOnly` performs no create and refuses a missing or incompatible
marker. Neither changes `max_dbs`.

## Encoding

Keys are `D`, `S`, `P || N(binding)`, or
`H || N(binding) || N(scope) || N(obligation)`. `N` is `be16(size)` followed
by exactly 1–256 bytes. `B` is `be32(size)` plus exact bytes, at most 4 KiB.
Table keys are bytewise. No path, body bytes, normalization, or truncation
are used. Before the seal, values are:

| Family | Value |
| --- | --- |
| `D` | Marker, `B(AMXR)`, incarnation[16], `N(prefix)`, five quota words |
| `S` | Local revision, publication count, hold count, encoded metadata charge, pending hold count |
| `P` | `N(source revision)`, decoded SHA-256[32], size, pending/finalized byte, finalization revision (zero while pending) |
| `H` | State byte, reservation revision, release revision (zero until released), `B(version=1 || owner evidence)` (empty until released) |

Counts, sizes, revisions and quota words are `be64`. The five quotas bound
publications, holds (including released), pending holds, encoded `P`/`H`
key/value bytes and decoded bytes per object. Each row terminates in
`SHA256("agent_memory.recovery.hold.exp1" || anchor || be16(key size) || key || value)`.
`anchor` is empty for `D`, and otherwise the SHA-256 of the entire sealed `D`
row. The seal detects accidental mismatch, not authorized or malicious
recomputation. Unknown versions, invalid states, trailing bytes and broken
hold/publication references are refused.

## Operations

1. `reserve()` atomically records the exact source revision, digest, size
   and pending hold, before catalog ingest. An already present binding must
   match. The host then invokes existing catalog admission; the overlay writes
   no body and allocates no second catalog.
2. `finalize()` checks the declared length against the caller's byte budget
   and requires the physical CAS length and SHA-256 to match the reservation
   using the shared exact-size verifier. It does not materialize body bytes.
   A zero budget admits only a verified empty body, not unlimited work or an
   absent file. In one MDBX writer it verifies that the catalog receipt is
   finalized and still exact, then publishes `Finalized` and `Active` together.
3. `read()` returns the exact persisted states.
4. `release()` requires a trusted host verifier for the exact publication,
   scope, obligation and versioned opaque closing receipt. An identical
   release can be reconciled by reading the original receipt; a different
   receipt conflicts. There is no TTL release or inferred abandonment.
5. `report_unheld()` bounds scanned rows and encoded bytes, returns no rows
   on incomplete work, and reports only overlay-local liveness. It is not a
   claim that the catalog, other bindings, or pending catalog ingest allow
   deletion. No operation deletes data.

The catalog/CAS verification and overlay commit are separate durability
domains. An error from the native overlay commit is `Indeterminate`, not
proof of rollback. A process restart can leave a pending row; recovery must
retry the exact binding and obligation, not infer ownership from a filename or
newer artifact. Device and power-loss durability are not covered.

## Physical limits and open gates

The proposed maximum key is 775 bytes for three 256-byte components plus the
family byte. A shared Raw catalog plus this overlay uses seven named DBIs;
the expanded 82-DBI composition becomes 83 and requires at least 99 slots
with a reserve of 16. The implementation refuses a current named-DBI
inventory that leaves less than the reserve and verifies the native key cap
before opening the profile. The pinned Windows fixture measured 2,022 bytes
at 4 KiB pages, round-tripped the 775-byte key and verified 14 DBIs with two
real catalog/hold pairs in a 32-slot context.
These figures are not a global default or full co-resident qualification.

The focused MinGW Release MDBX tests exercise binary/NUL data, strict
CreateOnly/ExistingOnly, foreign incarnation, pending/finalized/active/released
transitions, unchanged replay, conflicting evidence, independent holds,
bounded report, capacity refusal, and missing or corrupt body. Isolated child processes terminate after
reservation, CAS visibility, catalog commit before receipt, hold activation,
and release commit before acknowledgement; fresh processes resolve the same
obligation. This is not a model of interrupted native commit, committed
runtime intent confirmation or device durability. Concurrent instances and
the full co-resident Conversation/Runtime configuration remain open.
