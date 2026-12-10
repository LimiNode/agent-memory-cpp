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
  may be stricter. `RecordReadLimits` applies per neutral operation. Receipt
  reconciliation has a bounded number of such operations (at most one
  qualified read per member, one pin capture and one receipt lookup), not a
  shared end-to-end budget. Raising backend or caller limits is not implicit.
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

## Build and observed evidence

Use the same compiler/ABI for the installed Agent Memory and MDBX dependencies
and this consumer. ADELIA must be a separate clean checkout at
`30a27a22e4163e505ee7b6cae04667b7dd6d3186`. Supply an MDBX-enabled R2 package
and its installed dependency prefixes; the fixture creates all writable files
in isolated temporary directories.

```sh
cmake -S tools/adelia-d1-record-adapter -B /path/to/build \
  -DCMAKE_BUILD_TYPE=Release -DADELIA_SOURCE_DIR=/path/to/adelia \
  '-DCMAKE_PREFIX_PATH=/path/to/r2;/path/to/mdbx-containers;/path/to/libmdbx'
cmake --build /path/to/build --config Release
ctest --test-dir /path/to/build -C Release --output-on-failure
```

The standalone CTest passed (1/1) in Windows x64 MinGW GCC 15.2.0 Release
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
