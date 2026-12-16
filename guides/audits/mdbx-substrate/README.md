# One production MDBX substrate

Agent Memory owns physical layout choices, key/value codecs, admission,
coordinated publication, resource quotas and evidence semantics.
`mdbx-containers` owns generic MDBX mechanics. No permanent native fallback
is approved in Agent Memory. Raw controls in `tests/` and research tools
are independent evidence, not an alternative backend.

## Snapshot and enforcement

[Snapshot](snapshot.tsv): main after #785 (`3a24d614`, 2026-12-15) and
the historical main `174c321f`, R2/Episode composition and all 125 PR heads
open at the initial capture on 2026-12-14. The integrated and prospective
trees are identical (`b661fd0e`); the former is the reproducible baseline.
These are source snapshots, not endorsement, execution or merge receipts.
Use `python tools/validate-mdbx-substrate.py --audit guides/audits/mdbx-substrate/snapshot.tsv`
with the listed Git objects (fetch by SHA; the R2/Episode composition was
local at capture). Each `cut` names production (`P`), managed (`M`) and
test/tool/benchmark (`T`) footprints; a `profile` points to deduplicated
`file` rows. The last column gives per-file operations and occurrence
counts, or managed C++ API names for `M`. Native-type and flag references
are counted separately from calls. All `src/` is in scope, even feature-
gated code. This is a conservative source inventory, not semantic C++
analysis. It ignores comments and strings, includes function pointers
and spelled-out raw handles, and does not prove what external macros do.

[Temporary debt](temporary-native.tsv) tracks current `main` by path,
symbol, normalized statement hash and count. CI compares the actual
checkout with this exact inventory and ratchets against the previous
inventory once installed. New statements and moves to another file cannot
be traded against removals. Changing a native statement requires review;
do not whitelist the new statement. `--release` requires zero. Existing
experimental Drafts are not added as exceptions: previously authorized
integration can first land and be reflected in the initial baseline.
Downstream PRs must use upstream APIs, not add production bypasses. Do not
copy native helpers into RuntimeEpisode or mixed sources.

For a prospective cut, use `--tree <commit-or-tree> --base <base-sha>`
and add `--release` for the zero-debt gate. Both production sources and
the declared inventory come from the selected tree, even if the checkout
has a different ledger. A tree predating the gate has no declaration;
use `--tree <commit-or-tree> --inventory` to enumerate it without asserting
compliance. With no `--tree`, both inputs still come from the checkout.
`--release`, `--inventory`, `--audit` and `--self-test` are separate modes;
reporting results is not a successful release check.

The initial gate installs the **exact** inventory of integrated main after
#799 and #785: 322 references (including types and flags) in eight files.
The earlier 187 references were measured before those two integrations.
The gate itself adds zero. Source inventories of the new base and candidate
match byte-for-byte; the strict release check fails as intended. No later
exception or increase is authorized.

| Port | Count on `3a24d614` | Required preservation check |
| --- | ---: | --- |
| Conversation durable | 161 | Three tables, order, quotas, canonical witnesses, exact historical targets, failure/retry |
| R2 | 112 | Original AMDR0002 receipts, qualified guards, verified recovery, transaction faults |
| Bounded destination, typed units and projections | 19 + 2 + 2 | Shared snapshot, aggregate pre-copy budget, unchanged Summary/v3 bytes |
| Canonical flat / storage identity / artifact catalog | 16 + 7 + 3 | Activation, effective capacity, historical lookup and identifier scope |

Recovery Holds, bounded artifact metadata and Compact Generation are not in
that tree. They need a managed port before crossing the ratchet, not a
baseline increase. Coordinate the latter two with the search owner. Exact
comparator qualification and transaction-local borrowed views remain
admission requirements even if the spelling-based counter reaches zero.

## Existing API and gaps

Compared Agent Memory pin `b28ce3a969ccde427e699cbb3ece74d35acc08c5`
and upstream main `1059727170e586a7c6bbf8d40368632302024613`.
Draft primitives are not yet part of either default. Distinguish:

| Need / native inventory symbols | Reuse or extend |
| --- | --- |
| Environment lifecycle, configured flags, durable/write modes | Reuse `Connection`, `Config` and `Transaction`. Existing read-only, configured DUPSORT cap, max DBIs, reader count and geometry options do not expose effective values. `MDBX_EXCLUSIVE` is whole-environment process admission; `MDBX_TXN_TRY` is nonblocking writer admission, neither fences a journal. No default change. |
| `mdbx_txn_env`, `mdbx_txn_flags`, `mdbx_txn_id`; raw guard handles | Use #338 for current-thread connection membership, read/write mode, snapshot number and opaque activation ID. They are separate. A reused read handle can see the same snapshot number. Do not use the snapshot number as authority, replica identity or cache-lifetime token. |
| `mdbx_env_get_flags`, `mdbx_env_get_maxdbs`, `mdbx_env_get_maxkeysize_ex`, `mdbx_env_info_ex`, `mdbx_dbi_stat` | #339 supplies effective geometry, flags, key/value limits, DBI ceiling, conservative catalog occupancy and explicit named-table count. Configured values and usable headroom remain distinct. |
| `mdbx_dbi_open`, `mdbx_dbi_open_ex`, `mdbx_dbi_flags`, `mdbx_get_keycmp`, `mdbx_get_datacmp` | Reuse `BaseTable::dbi_name()`, `dbi_flags()`, `connection()` and internal validation. #339 inspects catalog statistics and exact flags without rebinding a named slot; no comparator-identity guarantee. Coordinated strict creation of several DBIs, nonmutating comparator verification and efficient transaction-bound existing DBI opens are gaps. Never probe with CREATE against an unknown empty table. |
| `mdbx_get`, `mdbx_cursor_get`, `mdbx_cursor_open`, `mdbx_cursor_close` | Reuse typed find/range/bulk, serializers/`SerializeScratch`, cursor guards and comparator. #340 supplies physical point/range budgets, a comparator-neutral budgeted prefix scan, owning decode after admission and borrowed read-only views. Outstanding: fast prefix seek on a comparator-proven binding, tightly bounded *write-transaction* reads used by atomic guards, consumers needing multiple passes under one operation budget. Do not replace such reads with unbounded owning finds. |
| `mdbx_put`, `mdbx_strerror`; raw types and flags | Reuse `KeyValueTable` insert/no-overwrite and upsert, erase, range, bulk append/reconcile, and typed errors. Preserve exact unframed bytes and key order using compatible serializers. Where existing DBI opening prevents atomic reuse, extend upstream; no alternate write path. `mdbx_txn_break` in R2 is a failure-fixture seam inside a production TU, not permission to extend it. |
| Other table cardinalities | `KeyTable`: membership. `KeyMultiValueTable`: repeated pairs. `KeyOrderedMultiValueTable`: ordered occurrences. `ValueTable`: singleton. `SequenceTable`: sparse stable ids. `TableSequence`: table-local allocation. These are not interchangeable with physical comparators or domain identities. Preserve existing guard-aware overloads and their supported modes. |

Upstream Drafts: [#338](https://github.com/LimiNode/mdbx-containers/pull/338),
[#339](https://github.com/LimiNode/mdbx-containers/pull/339),
[#340](https://github.com/LimiNode/mdbx-containers/pull/340).
Both latter PRs depend only on #338. C++11/17 and sync ON/OFF tested
locally; #339 and #340 also checked against Agent Memory's 0.14-series
libmdbx. Independent cross-version review reproduced destructive native
comparator probing on #339's initial cut with 0.14; corrected #339
`868e3cf6` reads the caller's catalog snapshot without acquiring or losing
a DBI slot. #340 `6f0bdc1e` charges the stored key (including when different
from the queried key), and counts nonmatches in the prefix traversal.
The benchmark compares point/range latency, throughput and allocations,
not prefix seek or downstream serving.

## Sync boundary

| Path | Capture / supported boundary |
| --- | --- |
| Conversation Durable; R2 Record Store; Recovery Holds; Compact Generation | Four production native `mdbx_put` families across the pinned cuts. No direct `mdbx_del`, `mdbx_drop` or native bulk-write API was found in `src/`. Native writes miss table validation, logical change accumulation and `BaseTable::record_op`. Calling `Transaction::commit` alone cannot reconstruct those operations. |
| Managed KV insert, upsert, erase, clear, append/reconcile | Pin routes successful mutations through table validation/capture, including per-row work in bulk operations; `KEYEXIST`/missing deletes do not record a new row. Pre-commit flush and rollback/discard share the physical transaction. Independent upstream tests found a separate fault gap: caller-retained transactions could commit after an allocation exception during event preparation, leaving the row without a changelog entry. Retained evidence is not qualification of an Agent Memory multi-DBI publication. |
| Named DBI opening, metadata diagnostics and bounded readers | Read-only admission and noncreating inspection need no capture. Initial schema/profile publication writes are *not* diagnostics and require the write/capture contract if ever replicated. Legacy raw scope and snapshot validation cannot prove write coverage. |
| Agent Memory MDBX | Currently sync OFF; fail closed at configure and compilation for sync ON. No schema/format/default/pin change. MDBX-disabled build remains available. Do not link objects built with different `MDBXC_SYNC_ENABLED` definitions or attach a sync-enabled Connection to a sync-OFF build. |
| Replicas and ownership | Replicating a lease row does not create distributed exclusion. No sync transport should replay that metadata as authority for workflow execution. Require a separately designed epoch/authority and failure model first. |

Concrete pre-gate reproduction: build `174c321f` and its consumer
consistently with `-DMDBXC_SYNC_ENABLED=1` as a **compiler** definition,
pin `b28ce3a` and libmdbx `fc8b8e4`, and compile
[the historical control](../../../tests/infrastructure/mdbx/unsupported_sync_reproducer.cpp)
against that build. In a fresh working directory the managed insert obtains
`recorded=1, flush=1`, then Conversation create obtains
`recorded=0, flush=1` and survives reopen. The post-gate equivalent must be
refused at compile/configure. This does not claim a bug in the supported
sync-OFF configuration, and does not block the earlier authorized stack.

## Ownership

| Layer | Authority |
| --- | --- |
| MDBX environment | Host controls process lifetime and settings; the context can retain a host connection without taking shutdown ownership. MDBX serializes write transactions. |
| Transaction | A managed guard owns one activation on one thread. Use only a short write transaction for admission and commit. |
| Logical resource | Optional, scope-qualified fence on a physical journal/resource. It is not a database-wide lock, a session ID, a credential or a journal record. |
| Journal publication | Agent Memory checks exact heads, members, authorization and fence (when specified) in the same commit transaction. An expected-head CAS is sufficient for competing appends, but not permission to execute a workflow. |
| Workflow execution | ADELIA/host chooses when to execute or resume. Its local `WriterClaim` prevents simultaneously cooperating owners of the same journal before they execute. It releases on process exit; it is not distributed authority and gives no exactly-once effect guarantee. |
| Knowledge access | Trusted application policy controls access/derivation; journal leases and published search projections grant none. |

`MdbxResourceImporter` persists owner, deadline and monotonically increasing
epoch in a short atomic claim; renewal replaces the token; takeover checks
expected intent and age and advances epoch. Expected release compares the
token and intent; canonical and lexical stores enforce the token in their
protected write transactions. Earlier read checks are only advisory.

The test-only `logical_ownership_test` proves a separate lease table can
provide short acquire/renew/release and atomic publish-time validation
using existing `KeyValueTable`. It uses injected logical time, retains
the epoch on release, rejects backward time, fences at equality of deadline,
models owner crash before commit and normal release, protects head CAS, and
allows another journal to advance in the same environment. A lease
survives a process exit until expiry; an OS writer claim does not. This
fixture is not a production clock policy, a new generic lease API, a new
DBI in a supported profile, or proof of exactly-once side effects. Keep
protected publication scope separate from session resume policy.

## Adoption order

1. Establish #338 activation/ownership before sharing any borrowed
   snapshot. Land nonbinding catalog inspection and bounded
   table primitives independently; then qualify missing atomic opens and
   transaction-local reads upstream. No submodule movement in this audit.
2. Replace Conversation Durable physical CRUD/range/guards first; qualify
   unchanged bytes, targets and witness/profile compatibility. Then Runtime
   Record Store (#799); qualify AMDR0001↔0002 refusal, same-transaction head
   checks, Fault/Retry and recovery. No copy of the old native layer.
3. Use these primitives for #785 bounded destination reads and reuse them
   for RuntimeEpisode. Keep #755 → #770 → #784, not a dependency of #828
   beyond #770 and its Holds/R2 prerequisites. Share one exact-size CAS
   verifier; do not make a new Catalog reader for recovery. Port canonical
   metadata and identity/projection checks with #339/#340.
4. Coordinate Compact Generation with search owner; no concurrent
   implementation. Establish snapshot/activation proof, table ordering and
   bounded scans before measuring production read/write coexistence.
5. Remove the remaining debt entries as ports land. For each cut compare
   exact bytes, comparator/flags, old/new reopen with supported profiles,
   atomic fault/refusal, aggregate budgets, malloc/copy behavior and
   latency with independent controls. Sync remains OFF until an explicit
   end-to-end admission/capture/replay qualification authorizes a profile.
   Release requires the strict zero-debt gate; green local estimates or
   advisory Draft checks do not qualify release.
