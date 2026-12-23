# R2 neutral record journal: experimental MDBX profile

Status: **experimental proposal and implementation candidate**. This layout is
for fresh, explicitly created experimental environments only. It does not
approve a deployed schema, migrate existing storage, join a default profile,
or qualify an ADELIA backend. The fixed transaction probe in #731 remains a
separate historical control, not an implementation.

## Physical scope and capacity

This adapter is a bounded implementation of the R1 record API. A host supplies
one exact logical store `ExternalObjectRef` and independently issued nonzero
16-byte incarnation. Placement uses a host-selected table prefix; the bytewise
logical descriptor, not the environment path or prefix, binds a qualified
reference. An old instance pin must not be used after reopen. A retained,
qualified batch receipt with the exact publication ordinal can resolve to a new
pin. An ordinal is local publication order, not a causal clock.

One selected profile binds exactly one scope. Scope bytes are stored in the
descriptor and checked on every API input; they are not repeated in each key.
Stream, batch, and payload-profile names are exact opaque byte strings of
1–256 bytes. Embedded zero and high bytes are allowed; no hashing, trimming,
or normalization changes a name. The largest key is 267 bytes. Constructors
check the native MDBX bytewise key limit at the actual environment geometry;
an undersized environment refuses before any profile is created.
The pinned Windows Release fixture measured a 2,022-byte key limit at an
explicit 4,096-byte page size; the convenience context's default geometry
allowed only 102 bytes in that run. Use `MdbxStorageContext::attach` with a
host-owned `mdbxc::Config` specifying the supported geometry, not an implicit
size default. A 256-byte-page fixture confirms rejection before creation.

The host provides a configured writable `MdbxStorageContext` and explicitly
constructs the experimental adapter in `CreateOnly` (all three names absent) or `ExistingOnly`
(all three present; no CREATE path). A partial, wrong-comparator, unknown
format or incompatible identity/quotas profile refuses. The adapter rejects
read-only, writemap and weakened sync modes. It does not resize the map or
increase environment DBI limits. A process-exit check is not power-loss
qualification. The three optional [manifest](dbi-manifest.yaml) suffixes
consume no existing reservation:

| Enabled profiles | Named table peak | Minimum max_dbs for 16 free |
|---|---:|---:|
| Runtime only | 3 | 19 |
| Conversation + Runtime | 6 | 22 |
| Knowledge canonical inventory + Runtime | 33 | 49 |
| Expanded + Conversation + Runtime | 82 | 98 |
| Expanded + Conversation + Runtime + additional recovery metadata of n DBIs | 82 + n | 98 + n |

The canonical inventory line uses the full 30-DBI owner inventory, not an
assumption about one specific knowledge adapter. The supported expanded
combination uses a host-owned environment explicitly configured for at least 98
slots, with `companion_peak_dbis = 79` for exactly that composition. At 96,
82 installed tables leave only 14 free and refuse. The current Raw Artifact
Catalog's six DBIs are already in the expanded total; future recovery metadata
is a separate unapproved delta, not counted twice. On create/open and append
the adapter conservatively checks the MDBX main-table entry count plus any
missing selected names against the declared simultaneous companion peak plus
three; the environment maximum must still leave 16 free.

## Exact key and value grammar

All integers are unsigned big endian. `N` denotes `be16(n) || n raw bytes`
where `1 <= n <= 256`; `B` denotes `be32(n) || n raw bytes`. `Dgst` is
`N(profile-name) || be64(profile-revision) || u8(algorithm=1) || sha256[32]`.
`OptDgst` is `u8(0)` or `u8(1) || Dgst`. A `Ref` is
`N(stream) || be64(sequence)`; a `Head` is
`N(stream) || be64(next-sequence) || OptDgst(last)`.

| DBI suffix | Key | Value body before row digest |
|---|---|---|
| `dr_meta_exp1` | ASCII `D` | ASCII `AMDR0002`, `B(AMXR logical store)`, incarnation[16], `N(scope)`, eight be64 quotas |
| `dr_meta_exp1` | ASCII `S` | be64 publication ordinal, stream count, record count, retained logical byte charge |
| `dr_meta_exp1` | ASCII `H` followed by `N(stream)` | `Head` |
| `dr_records_exp1` | ASCII `R` followed by `Ref` | be64 publication ordinal, `Ref`, `N(batch)`, be32 original index/count, `Dgst`, `OptDgst(predecessor)`, `B(payload)` |
| `dr_receipts_exp1` | ASCII `B` followed by `N(batch)` | be64 publication ordinal, `N(batch)`, be32 guard count/member count, original `Head` list, original `Ref` list |

Quotas in descriptor order: streams, records, commits, record payload bytes,
batch records, expected heads, batch bytes, retained bytes. Count/byte quota
arithmetic mirrors R1 logical charges, not the environment's page usage.
It includes the original receipt (including its 8-byte publication ordinal
and all guard-only operands), all envelopes, the batch name, and a stream
identity once for each newly written stream. An empty guard-only stream adds
its receipt operand but no head or retained stream identity.
Factory compatibility includes every immutable byte of this descriptor.
All rows use default MDBX bytewise keys/no special flags: a fixed stream
prefix orders record sequence numerically across octet boundaries.

Each row appends SHA-256 of exact concatenation:
`"agent_memory.experimental.mdbx.record.v1" || binding || family || be16(key size) || key || body`.
`family` is the first ASCII key byte. For `D`, binding is empty; for all
other rows, it is SHA-256 of the entire sealed descriptor row. This is a
storage-integrity digest, not a signature, authority proof, or defense
against a process that can rewrite an entire journal and its checksums.
A canonical payload digest is separately checked over exact payload bytes.
An unknown payload-profile name remains opaque; an unsupported digest
algorithm refuses. Sequence exhaustion reserves UINT64_MAX, matching
the narrower R1 profile, not all D1 inputs.

`AMDR0002` is fresh-only. `ExistingOnly` refuses `AMDR0001`; the pinned
historical `AMDR0001` backend `6bba38089239d78ff302e75813492fdb2b095870`
refuses `AMDR0002`. Neither open direction converts existing data, and
`CreateOnly` does not replace a complete profile or repair a partial one.
Keep the historical binary/source with existing journals. There is no
automatic fallback, marker rewriting, conversion, or new default.

The descriptor, records and receipts never change inside an incarnation.
Only heads and state advance. Original arbitrary interleaving and guard-only
operands are retained, never reconstructed from a current head. One writer
transaction validates options and existing state, CAS operands, duplicate
batch, sequence/predecessor, payload and quotas, then inserts immutable
records, updates heads, writes the original receipt and advances the state
at the same commit. A commit-stage operational error is indeterminate.
Reconcile from the original guarded proposal, exact receipt and record bytes;
mere batch-ID equality does not prove that the same content committed.

## Strict reads and evidence boundaries

Each public read uses one snapshot transaction. The state's advertised
record/head/receipt row counts must agree with the three DBI statistics.
`head` verifies the entire selected stream and the tail digest; exact/range
verify the selected stream from sequence 1 through the requested prefix,
checking position, predecessor, content digest and immutable receipt
membership. When reaching a declared head, the next key must not hide a
record under that prefix. An absent stream or out-of-range sequence is
authoritative for that stream only after the relevant prefix was verified.
Commit lookup and historical anchor resolution check original membership and
the historical position and digest of every recorded guard, including
guard-only streams. They verify the selected prefixes and can visit the next
record of a guard-only stream to bound the guard position at that commit.
These operations do not execute effects or re-admit a batch. This check is
not a proof of guard completeness against a coherent metadata rewrite.
A logical pin does not hold a native reader transaction open. Later calls take
a fresh native snapshot and can verify one boundary row to establish a page
end or the pin cutoff. Inability to verify that boundary can cause a read
refusal; a pin does not bypass current storage-integrity checks.

Independent work operands bound visited rows and physical key/value bytes
before copying or decoding. The output count/byte limits remain separate.
Returning a frontier pin consumes one item and eight logical output bytes,
matching the reference backend. Smaller output ceilings refuse without a pin;
the actual work needed to verify that cut is backend-specific. Exact and range
requests reject zero and `UINT64_MAX` positions before reading store state.
Read range returns only owning results and can resume on the same pin;
incomplete verification reports explicit exhaustion rather than tentative
output. Temporary memory is bounded by the admitted single-row/receipt
sizes and read work/output ceilings; these are not exact RSS/page-fault
budgets. The intentionally strict current baseline may revisit a receipt
for several members. No cache/materialization or production latency claim.

The scope is strict validation of selected prefixes and their receipt
links. It is not a full database scrub or proof against a coherent rewrite.

### Sharing a read allowance across reconciliation

The read-accounting subset of #779 (`01d705e9`) adds optional `usage` to
the results for frontier capture, exact/qualified record reads and receipt
lookup. Rebuild consumers; structured binding arity changes. It adds no
fields to stored AMDR0002 records, heads, receipts or state. This is not a
claim that every backend, range, historical rebind or refusal returns usage.

Pass one remaining `RecordReadLimits` to successive reads on one owning pin;
call `consume_record_read_usage(remaining, result.usage)` after each, including
absence. Missing or excessive charges fail without partially subtracting.
Do not treat unmetered evidence as free, or unavailability as absence.
For a retained proposal with G guards and M appends, a frontier, receipt and
one exact read per member need **1 + G + 2M** output items. The preflight
checks necessary limits only. Later prefix verification can still exhaust
work. This does not authorize an append or substitute a current stream head
for an original receipt. The optional D1 consumer is reviewed separately.

## Historical `AMDR0001` qualification

Windows x64, GNU 15.2 Release, MDBX **ON**, at the repository's pinned
libmdbx (`fc8b8e4`) and mdbx-containers (`b28ce3a`): the R1 and R2 targeted
CTest entries passed. The R2 test covers reference parity, two competing
process writers, first-write and pre-/post-commit process termination,
fresh-process receipt verification, bounded paging, reopen and foreign
identity/frontier refusal, a missing receipt, a missing earlier position, a
malformed head and an earlier corrupt row. An intact record copied from a
different store incarnation is rejected even though its local key and content
match. Intact rows from deliberately diverged test-only histories under the
same descriptor separately exercise predecessor, original member index and
member count checks without changing the row seals. Fresh-process verification
compares the original guards in order and the complete original member
sequence, digests and payload bytes. A concurrent
reader keeps its old logical pin while observing only full publications on
unpinned reads. A reader-slot exhaustion control confirms `Unavailable` rather
than authoritative absence and normal service after readers release.
A sealed receipt from a separate fixture with matching members but a wrong
historical guard-only digest is rejected; advancing the genuine guard stream
does not invalidate the original receipt.
The fixture rejects 96 DBIs for a declared peak of 82, admits a new profile
at 98, and verifies a native map-full refusal leaves neither partial rows nor
a receipt. This is a declared-capacity fixture, not a simultaneous real
Knowledge/Conversation storage qualification. A relocated installed
C++17 consumer built against packaged dependencies and passed qualified
round-trip through reopen. A private injected failure after successful native
commit returns `Indeterminate` while a lookup still finds the original receipt.

Manifest validation passed locally. A private fixture marks an admitted
transaction broken with `mdbx_txn_break()` before calling the real native
commit through the ordinary wrapper. The backend reports `Indeterminate`;
reopen proves this deliberately broken transaction left no receipt or member.
A separate exception before calling commit yields `Unavailable` with no
receipt. Neither control injects filesystem I/O failure in native commit.
That I/O failure coverage, retained-history scale, Linux and
sanitizer qualification, D1 parity beyond the R1 profile, and
device/power-loss testing remain separate promotion gates.

## MSVC reader-slot control

Windows x64 MSVC 19.44 Release, MDBX ON and pinned dependencies: the earlier
`fba9d7a5` fixture reached native reader exhaustion and correctly reported
`Unavailable`, but failed after the tasks completed. MDBX retains a sticky
slot after abort, and completion of an MSVC `std::async` task need not exit
its worker thread. Explicitly unregister each fixture reader after abort.
With that test-only change, and with historical guard verification enabled,
the targeted R1/R2 suite passes 2/2 on both MSVC and MinGW. This does not
change the production backend's threading policy or imply platform-wide
release qualification.
