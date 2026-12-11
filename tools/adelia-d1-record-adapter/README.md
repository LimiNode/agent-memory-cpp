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

At 256 members the current per-call ceilings compose to at most 258 calls:
one capture, one receipt lookup and 256 exact reads. The default 16,384
items and 128 MiB of work per call therefore permit up to 4,227,072 charged
items and 32.25 GiB of charged work across a single reconciliation, not
necessarily distinct physical bytes. A smaller meaningful end-to-end ceiling
needs shared verified accounting or a batch read in one snapshot; do not
report the per-call numbers as an aggregate service budget.

Separately, on the unmodified ADELIA checkout and the same compiler,
`adelia.d1_durable_protocol` and `adelia.fixed_workflow_recovery` passed (2/2).
Those tests used upstream backends, not this adapter.

The upstream main pin above does not qualify pluggable ADELIA sessions. At that pin,
`BoundedWorkflowSession` owns `LocalFileDurableStore` concretely and relies on
its recovered record/batch counts. Substituting R3/B requires an ADELIA-owned
injection seam and verified recovery coverage. Returning synthetic counts or
pretending `reconcile` is full session recovery would not meet that contract.

## Opt-in bounded session restart candidate

Enable `AGENT_MEMORY_EXPERIMENTAL_ADELIA_SESSION_STORAGE` and supply a clean
checkout of the local ADELIA candidate `cce89143365adfeb375403c441394b9ff03afc70`
(tree `b91fc250a40a510c63c1a2d9b9149b0b0885aedb`), not the upstream main pin.
Use the relocated recovery package of Agent Memory `cb406f7c15bb528ef2fff4a02ffee09d5137dcb1`
(tree `8a96466dbd103d04131cde656656ad5b95ae3bef`). The same build command above
then runs the existing adapter fixture and a new process-level session fixture.
The ADELIA candidate has not been published or merged; the default standalone
build continues to use upstream ADELIA unchanged.

`make_session_storage` owns one exact logical R2 journal. It translates the
session's requested owner streams and count bounds into `recover_journal`.
Both returned heads and the actual batch/record counts come from that one
bounded audit, not from metadata totals or separate stream reads. Incomplete,
corrupt, foreign or over-budget journals do not yield a ready storage owner.
ADELIA still verifies paired native owner cuts and original D1 membership.
The host must exclude all other writers to this logical journal during recovery
and until session destruction; the adapter does not claim an expiring or
cross-process fencing lease. Physical MDBX environment sharing is unrelated
to that logical requirement.

Windows x64 MinGW GCC 15.2.0 Release, Python 3.14.3, libmdbx `fc8b8e4`,
mdbx-containers `b28ce3a`: targeted CTest **2/2** on these exact inputs. The
relocated static archive SHA-256 was
`98ee3be481af652b450cacc5600b9431fb68fba35a81216092a8c9b4d84d45a4`;
session fixture executable SHA-256 was
`2cb9a10c31b2644e45bfb86a0835f0eebd19d46a2fc6b03aead75ada0d461882`.
The fixture runs the real `BoundedWorkflowSession` with an effect-free
behavior and opaque binary input. Process exit immediately before the R2
commit retains the exact InFlight cut; only an explicit Continue in a fresh
process resumes the pure computation. Exit after commit but before the
acknowledgement recovers Completed without running the behavior. Both paths
match LocalFile owner bytes, digests and original membership: three verified
batches, five records. A valid foreign-owner write makes session reopen refuse.

**Not qualified:** external/provider effects or retries, full upstream D1
conformance over the adapter, shared-writer recovery, a general aggregate
reconciliation budget, Linux/MSVC/sanitizers for this session fixture, power
loss, production or release. Process termination is not device failure evidence.
