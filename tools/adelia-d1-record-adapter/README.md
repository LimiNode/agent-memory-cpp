# R3/B: D1 operations over the experimental neutral record journal

This standalone C++17 target consumes the installed Agent Memory package and
the real ADELIA `adelia::durable` target. It is not built, linked, or installed
by Agent Memory Core. Neither library depends on the other. The adapter borrows
one host-opened `IDurableRecordStore`; the fixture exercises the optional R2
MDBX implementation. This is a bounded integration candidate, not promotion.

## Accepted profile and recovery boundary

The host serializes adapter calls and binds one scope to one exact logical
store and persisted incarnation. The backend must enforce D1-compatible
integrity: `head` verifies the whole selected stream and qualified exact read
verifies the prefix, including authoritative absence. R2 documents this
behavior. An arbitrary `IDurableRecordStore` implementation does not guarantee
that stronger claim. The adapter does not replace backend recovery.

- Stream, batch and canonical-profile names are exact 1–256 byte strings,
  including NUL and non-ASCII bytes. No substitution, trimming or bare hash.
- One-based sequences preserve their values; the adapter refuses appending
  at `UINT64_MAX`, reserved by R2. The only digest algorithm is `sha-256/v1`;
  32 bytes map to/from 64 canonical lowercase hex characters with the exact
  profile and revision. Unknown semantic profiles remain opaque.
- At most 256 records, 256 guards, 2 MiB per payload and 16 MiB combined raw
  payload per proposal. Backend quotas include metadata as applicable and
  may be stricter. Reconciliation shares one `RecordReadLimits` allowance
  across capture, qualified member reads and receipt lookup. Each read gets
  the remainder; reported output items/bytes and backend work items/bytes are
  subtracted before accepting evidence, including absence. Missing or excessive
  usage refuses the whole operation, without authenticating a partial result.
  Raising backend or caller limits is not implicit. Before append, the public
  `preflight_record_reconciliation()` checks necessary complete-evidence
  output allowance using the private shared accounting implementation.
  Items count capture, all receipt guards/references and one read per member:
  `1 + guards + 2 * members` (default 64). Impossible output bytes or items
  refuse without writing. History-dependent verification work may still
  exhaust the allowance later: preflight is not a reservation or guarantee
  that any future reconciliation will complete. Previously admitted receipts
  can be reconciled with explicitly chosen larger limits.
- `append` preserves every guard (including guard-only heads) and exact
  member order in one atomic neutral batch. Only neutral `Committed` and
  `Conflict` return corresponding D1 mutation receipts. Invalid input,
  unsupported qualification, budget exhaustion and definite operational
  failures remain D1 `Result` failures. A neutral indeterminate result or
  exception at the call boundary sets `requires_reconciliation()` before
  returning a non-retryable operational failure. The instance stops writing.
- Verified neutral `NotFound` maps to D1 `Empty`; neutral corruption and
  unavailability have distinct read statuses. Unsupported algorithms,
  foreign identity and exhausted work are not absence. `Found` preserves
  the predecessor and the original batch ID, zero-based index and count.
- After unknown publication, the host reopens the exact backend profile and
  calls `reconcile` with its retained original proposal. At one owning pin
  it compares all ordered guards and references and exact bytes, qualified
  digests, predecessors and membership. It distinguishes committed, absent
  at that pin, a different proposal, and unavailable evidence. It does not
  execute tools, retry a write, clear a frozen instance or return D1
  `RecoveryStatus::Complete` based on a point lookup. A local `Conflict`
  remains a conflict; reconciliation is not an implicit replay path.

Unlike R3/A, no upstream guard-export API is needed: the caller passes all
original guards at admission and the neutral destination retains them.

## Delayed receipt checks (candidate)

`reconcile` returns `BudgetExhausted` for an explicit budget refusal, formerly
reported as `EvidenceUnavailable`. Neither result proves absence or permits a
write. Missing or inconsistent accounting is still unavailable evidence.
Consumers of this source-only adapter must handle the additional enum value.
The host may start a new read-only check with a larger explicit allowance.

Keep the exact scope, logical source, issued incarnation, original batch ID,
ordered expected heads (including read-only guards), and ordered envelopes
outside an uncertain attempt. Each envelope includes the stream, sequence,
qualified digest, predecessor and canonical bytes. An operation is identified
by the host, not inferred from equal bytes. Use the same retained proposal for
the same attempt. A later operation needs a new batch ID and current guards.
The profile keeps every receipt for the full lifetime of the incarnation;
capacity refusal never evicts evidence. There is no per-receipt TTL. A
retired, replaced, truncated or unavailable assignment cannot certify an
old attempt. Do not query a new empty journal as proof of absence.

After process restart, reopen with `ExistingOnly` and the retained assignment.
Validate the last externally confirmed historical anchor if one exists, then
audit the journal before resuming the session. A `RecordFrontier` is local to
one opened store object; it never crosses a reopen. A historical anchor binds
the store, batch and publication ordinal, not just a filename. Its visibility
cut can precede later commits. Use a fresh pin for reconciliation; the earlier
receipt must still match even when a guard-only stream has advanced. The
separate full audit and session admission have their own budgets. An undeclared
coherent rewind without an external reference is not detectable.

## 2026-12-24: delayed reconciliation on the current composition

The adapter and native fixture come from #868 (`42ab4033`). This version
uses only the metered journal prerequisite #873 (`9a0568a0`) over
`1682c0be`, including #832 and #845. The original #779 adapter
(`01d705e9`) and this adapter were built separately with the **same**
installed journal and pinned ADELIA, MinGW GCC 15.2, Ninja, Release.
Both standalone CTests passed. To reproduce the additional cross-check,
build both executables as below, then run:

```sh
python tools/adelia-d1-record-adapter/check_adapter.py /path/to/new/adelia_d1_record_adapter_test \
  --previous /path/to/old/adelia_d1_record_adapter_test
```

In both writer/reader directions, lose the acknowledgement either by
process exit or a returned failure. The new fixture adds a third batch,
including an advance of the original guard-only stream. Reopen separately
for the opposite reader's original check and the new delayed check. Compare
the journal image before and after **each** check. Four cases passed:
six records, three commits, original ordinal 2, last ordinal 3, next
sequences 4/3/2, no append attempts on delayed recovery. This checks these
two adapter builds over one AMDR0002 implementation, not general historical
file compatibility. The default upstream store remains LocalFile.

## Build and observed evidence

Use the same compiler/ABI for the installed Agent Memory and MDBX dependencies
and this consumer. ADELIA must be a separate clean checkout at
`30a27a22e4163e505ee7b6cae04667b7dd6d3186`. Supply an MDBX-enabled R2 package
and its installed dependency prefixes; the fixture creates all writable files
in isolated temporary directories.

The pinned ADELIA repository is private. Agent Memory's public Packaging
workflow neither checks out ADELIA nor accepts a token for it; it reports the
cross-repository D1 consumer as **NOT RUN**. Normal MDBX packaging success
does not qualify this consumer. Hosted qualification belongs in trusted,
private ADELIA-owned CI using a reviewed, exact published Agent Memory SHA and
a clean ADELIA pin. Do not execute unreviewed PR code with private sources or
publish private source/build artifacts from that workflow. Record both actual
source SHAs, installed-package provenance, and test results. Until that lane
runs, record the local fixture separately from hosted D1.

```sh
cmake -S tools/adelia-d1-record-adapter -B /path/to/build \
  -DCMAKE_BUILD_TYPE=Release -DADELIA_SOURCE_DIR=/path/to/adelia \
  '-DCMAKE_PREFIX_PATH=/path/to/r2;/path/to/mdbx-containers;/path/to/libmdbx'
cmake --build /path/to/build --config Release
ctest --test-dir /path/to/build -C Release --output-on-failure
```

The first standalone CTest passed (1/1) in Windows x64 MinGW GCC 15.2.0 Release
with Python 3.14.3, the relocated `49f6c7497e824394f0db337c06e63f8d7896c6f6`
R2 package and the pinned ADELIA. The comparative fixture:

- Generates real fixed-plan in-flight and completed checkpoints with ADELIA's
  `LocalWorkflowCoordinator` and native codec. It reads them back and decodes
  with that codec. Fixture-owned attempt/authority records exercise opaque
  data and guard-only CAS; they are not a real provider or authority ledger.
- Compares the same admitted/refused D1 proposals, heads and exact read results
  against the upstream `LocalFileDurableStore`: binary IDs, payload profile,
  bytes, digest, predecessor and ordered membership. It checks stale guard,
  duplicate ID, changed content, omitted guard, foreign store, typed limits
  and that early physical corruption cannot become a verified later record,
  stream head, missing record, or receipt.
- Terminates the MDBX writer immediately before commit and after commit before
  acknowledgement. Independent reopen processes reconcile the retained fixed
  proposal (no append, provider, or tool on the recovery path). It also injects
  a returned uncertain outcome and verifies its adapter refuses to re-append.

A separate MinGW Release replay passed 1/1 with adapter source
`f1cdda58271c683b0b38829b7bf77a8b0e36cc8c`, relocated R2
`79e80fa2f339e8d9ff43f495428aaaac7e7e7d20` (tree
`f8fa783c64fba8e8e967b807efcf2e4229e1c5e5`), libmdbx `fc8b8e4`,
mdbx-containers `b28ce3a` and the same ADELIA pin. SHA-256 of the installed
static archive: `a76f6a11abfc10fc8dec448ee6957e4484d252f509c7069b8d2e0c73b03670e6`;
fixture executable: `f2c3b5d587dcad43931d0156c7b4bb5ac3230db4b2f783b9a738b594a0cb6d61`.
This is a new receipt, not a relabeling of the original run.

Historically, at 256 members the per-call ceilings composed to at most 258 calls:
one capture, one receipt lookup and 256 exact reads. The default 16,384
items and 128 MiB of work per call therefore permit up to 4,227,072 charged
items and 32.25 GiB of charged work across a single reconciliation, not
necessarily distinct physical bytes. A smaller meaningful end-to-end ceiling
needed shared verified accounting or a batch read in one snapshot. The current
candidate fixes the budget reset; these historical numbers do not describe
its aggregate bound. Backend physical/logical work charges remain distinct
from CPU time, RSS, or device I/O; core wire/profile bytes are unchanged.

Separately, on the unmodified ADELIA checkout and the same compiler,
`adelia.d1_durable_protocol` and `adelia.fixed_workflow_recovery` passed (2/2).
Those tests used upstream backends, not this adapter.

**Not qualified:** runtime/provider effect recovery, full upstream conformance
suite over the adapter, ADELIA sessions with a pluggable store, general D1
inputs, Linux/MSVC/sanitizers, power loss, production or release. At this pin,
`BoundedWorkflowSession` owns `LocalFileDurableStore` concretely and relies on
its recovered record/batch counts. Substituting R3/B requires an ADELIA-owned
injection seam for `head/read/append` **and** verified recovery/coverage
evidence. Returning synthetic counts or pretending `reconcile` is full session
recovery would not meet that contract.
