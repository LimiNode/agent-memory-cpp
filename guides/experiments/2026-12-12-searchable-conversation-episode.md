# Searchable selected-message episode

Status: **experimental bounded consumer**, not a new default search path.
The scoped implementation starts from main `f2045ba6` and carries only the
exact-source fixture and manifest changes from #746/#761. It does not depend
on an R2 storage marker. The RuntimeEpisode receipt remains a reference R1
fixture; searchable RuntimeEpisode and mixed Conversation/Runtime inputs are
not part of this vertical slice.

A stored source manifest alone is not a retrievable unit. The selected-text
recipe creates a canonical `ConversationEpisode` in the existing typed
KnowledgeUnit store; the M0 Chunk store and ResourceManifest lexical admission
are intentionally unchanged. A replay uses the same content key when the
ordered selectors, exact content and state references, AMCE hashes, recipe
and canonical body agree. Reordered dependencies or a new representation
produce another unit. The key is a truncated SHA-256; reusing the key cannot
overwrite a different exact projection or derived manifest under the same ID.
No `EntryId` is reinterpreted as a `KnowledgeUnitId` or Resource revision.

```text
selected message roots -> complete bounded Conversation fold
    -> ordered (exact content EntryRef, exact state EntryRef) pairs + text
    -> typed KnowledgeUnit -> SearchProjection Summary revision 1
    -> existing exact-source derived body/manifest/marker commit
    -> bounded search validates unit, projection, marker and source evidence
```

The v3 direct-evidence manifest carries a distinct adapter profile for each
role. Each exact attachment frames scope and allocation namespace with `be64`
lengths, then stores `be64` conversation ID, selected message root entry ID,
exact entry ID, exact revision and occurrence commit generation. The AMCE
hash is a separate SHA-256 in the manifest. The body is a deterministic newline
join of selected message texts; each historical inspection checks the original
bytes and reconstructs the same text from exact records identified by the
trusted publication marker. It does not rerun a historical Current fold or
independently prove that those exact state/content rows were paired at a past
frontier. Restore may select old text but its new state `EntryRef` gets a
new unit identity. The projection
fingerprint binds scope, recipe, body and all ordered evidence; the projection
generation is the largest generation of those dependencies, not environment
head. Unrelated changes do not create a new unit or stale the old one.

## Persisted compatibility boundary (2026-12-14)

The later [shared episode destination](2026-12-14-runtime-and-mixed-episode-preflight.md)
retains these persisted bytes. Its new writes commit the unit, Summary
projection and publication marker in a single destination transaction.
Preparatory-row references in the original bounded-read qualification below
describe the earlier implementation. Old staged rows are never interpreted
as a published result without that marker.

Compared with pre-Episode main, this slice adds the experimental
`agent_memory.derived_publication.v3` **manifest** from #761. It is an additive
persisted contract, not a byte-compatible downgrade. The existing derived DBI,
key families, legacy v1 unit manifest and v1 unfenced/v2 fenced marker formats
are unchanged. A v3 publication uses a v1 unfenced marker whose digests cover
its actual body and v3 manifest. No automatic migration or rewriting of old
publications occurs. Distinct publication IDs can share the same derived DBI;
an existing ID cannot be rebound across formats. Keep v3 opt-in where old
consumers must keep reading every publication.

The focused derived-store test seeds actual legacy unfenced and fenced
publications, replays both through the normal writers, adds v3, then closes and
reopens the same database. All six legacy body/manifest/marker values remain
byte-identical. The fenced legacy publication still passes canonical unit/root
Current revalidation. The new direct reader matches exact ordered binary
dependencies and refuses a different order. The unit-based storage reader
returns `StoredMismatch` without a body for v3; the unit-fenced Current reader
returns `Unavailable`. Generic historical inspection can return the stored
v3 publication, but does not check exact source availability or Current.

An independent cross-version run built the same test translation unit with
`AGENT_MEMORY_TEST_LEGACY_DERIVED_READER` against pre-v3 headers and archive.
That archive was built from `54db1e516796ae90a74ded79d5cebc0ee5f7b320`, whose
complete tree `5b74db4d40470fd000e49bd4ca1d8f5b7bfeea05` is identical to actual
main merge `53301b1e78c4ebc04e2872b7afa42fb60be74456`. The control used MinGW
15.2 Release, strict C++17, pinned MDBX providers, JSON/Zstd OFF, and new
library sources from #785 `10f28371`. The old/new archive SHA-256 values were
`61f123a736dbc6d1d452d2d3dc7c96733590f48588797dc5eb2464affe391076` and
`ac970c2b0bcc390e4aa062ca1d7f588d88bdecdea34dfcc5404c6060681e9a23`.
Run four separate processes on a fresh scratch database, with the current
binary built from the `agent_memory_mdbx_derived_publication_store_test` target
and the old binary compiled with the old tree's `src` include root, same MDBX
dependency includes/definitions, and the old linked archives:

```text
old-reader --compat seed-legacy <scratch.mdbx>
current-test --compat add-direct <scratch.mdbx>
old-reader --compat verify-mixed <scratch.mdbx>
current-test --compat verify-mixed <scratch.mdbx>
```

The old reader still opens the database and serves legacy data, but returns
`Unavailable` for the present v3 publication (no body, not `NotFound`), on
both the storage read and resource-reader Current/historical paths. It refuses
a legacy publication under the occupied v3 ID. The last three commands emit
identical body/manifest/marker SHA-256 values for all three publications; the
first command's two legacy lines match their final values. This is serialized
reader/writer interoperability on the derived-store profile, not a guarantee
for simultaneous mixed-version writes, arbitrary downgrade, or old binaries
interpreting typed ConversationEpisode outputs.

## Consistency and work limits

The destination uses existing DBI families in an isolated caller-selected
prefix. Before the shared destination, unit and projection writes could survive
failure of the final marker write. The shared destination stages all three in
one local transaction, not a transaction spanning source adapters. No publication
means no searchable unit. Missing committed rows refuse the whole window;
verified lifecycle or revision changes instead suppress the stale hit. Publication,
projection and typed unit are read together in one destination read transaction;
that transaction closes before any source callback. Caller-held exclusive serialization
of relevant source and destination writers is required across each operation.
The host also binds the configured allocation namespace to the correct
logical Conversation history. The result is current for that observed,
serialized recipe view, not a
library-issued Current lease or an access grant. The storage seal does not
protect against an unauthorized writer capable of rewriting all rows.

At most eight selected message roots, 64 messages from one complete bounded
fold, 1,024 body bytes, 16 caller-supplied candidates, and 256 query bytes are
admitted. Each candidate uses an exact Summary projection point read, not a
projection revision census. Destination values are checked in the native mapped
view before owning decode. The application allowance is not a bound on total
allocator use, RSS or MDBX page I/O. Retrieval tokenizes with `StandardTokenizer`,
matches all query tokens and preserves candidate order. It does not claim a
corpus-wide top-K or index completeness. No dense, compact or ANN bytes are
required by the source or KnowledgeUnit contract.

## Explicit completion

`search` returns one operation result. `Complete` may have zero hits: stale,
absent and access-denied candidates are excluded without per-candidate denial
details. If any candidate requires evidence that cannot be verified,
`Unavailable` returns no hits and discards any earlier matches. A history with
65 live messages cannot satisfy this recipe's complete 64-message fold. The
fixture checks that boundary and refusal with a successful candidate in either
position.

`ConversationEpisodeSourceLimits` gives one search a shared allowance for
visited records, decoded frame bytes, and logical source output bytes across
all distinct candidates. Retained exact-source validation, fresh Current
folds, and subsequent exact reads share that allowance. Every read gets
the smaller of its existing per-call ceiling and the remaining allowance;
reported use is deducted before classifying its outcome, including on an
excluded candidate. Out-of-budget or out-of-contract evidence refuses the
whole search. The default retains the old envelope for sixteen candidates
(33,280 visits, 192 MiB decoded, and 72 MiB of logical source output);
the overload accepts explicitly smaller allowances. Zero in any dimension
refuses a required source read, not a destination-only miss.

The fixture independently sums ordinary MDBX read charges for two valid
episodes. The exact combined allowance admits both; one unit less in each
dimension independently refuses both candidate orders, even though each
candidate fits alone. This is a budget over the Conversation API's reported
charges. It does not measure storage probes absent from those counters,
destination reads, allocator use or CPU time, and does not add a writer
fence or a new authority contract. Publication and standalone inspection
retain their original per-read limits.

## Destination allowance and trusted-host reference

The follow-up to `23611119` adds `ConversationEpisodeReadLimits` to the
six-argument search overload. The old overloads retain their source cap and
also apply the default whole-operation cap (65,536 visits, 200 MiB key/value
and reported source bytes, 80 MiB destination values and source output).
Each destination lookup consumes one visit and its key bytes, even on a miss;
accepted values additionally consume their mapped length in both byte
dimensions before decoding. Source reads receive the smaller remaining
source/whole-operation allowance and report charges deducted without reset.
Duplicate candidates are charged once. Zero whole-operation allowance cannot
establish destination absence; refusal discards all provisional hits.
This is the read-operation contract, not an allowance for store construction
or publication setup. Standalone inspection applies the default whole-operation
cap in addition to its original per-source-read ceilings.

Private native point readers reuse the existing publication, projection and
typed-unit codecs, identities, schema and no-reuse/index validation. This
bounded-read follow-up does not add tables, change stored bytes or install a
private header; the underlying v3 extension is described above. Publication
body/manifest/marker, the exact projection, typed primary/schema/used marker
and content/kind index rows all have pre-copy ceilings. No whole-table census
is introduced. Publication still has separate preparatory writes and a final
derived marker, not a cross-adapter transaction.

The main fixture independently finds each candidate's minimum complete
whole-operation allowance, then verifies their exact sum and sum-minus-one
in each dimension in both orders. The existing independently summed source
controls, missing/stale/denied distinctions, 64/65 boundary, historical
references and no-partial-results controls remain. The dedicated copy fixture
replaces each of nine destination row families in turn with 512 KiB, requires
`Unavailable` without a comparably sized owning allocation, restores the exact
row and verifies normal retrieval. Its allocating-string self-control must
work; MinGW therefore links this test executable with static libstdc++/libgcc.
This detects a large individual allocation, not all allocations or CPU work.

The same fixture, compiled against the exact old public headers/library at
`2361111926f3773c6d5b0c2ca47cb0e9e803216d`, fails specifically with
`oversized destination copied before bounded validation`. The baseline archive
SHA-256 is `1e39ebb25dd6f5bf3a67e386e673a706aa46bc17de4f18d32dac78215df9bad5`.
Earlier probes without an allocator self-control are excluded from this claim.

`episode_host_serialization_test.cpp` is a cooperative trusted-host reference,
not an authorization engine or a library-issued lease. Its immutable logical
owner binds source namespace/conversation, scope and destination prefix. Mutable
handles never escape guarded operations. Nonblocking per-owner OS file locks
cover source reads through marker publication, or destination/source reads
through the owning query result. Deterministic parent/child pipe checkpoints
show a same-owner source Correction and destination lifecycle writer refuse
during the operation, then commit after release. The next query observes stale
evidence. A different logical owner commits source and derived data in the
same physical MDBX environment while the first operation is paused: no global
MDBX transaction spans that pause. Wrong binding and busy admission return no
evidence; exception and terminated-owner controls release ownership. Windows
uses `LockFileEx`; POSIX uses `flock` with close-on-exec handles.

Every relevant writer must use that host path. Raw database bypass, mutable
policy revocation, actual ADELIA session ownership/restart, external effects,
and corpus-wide candidate discovery are not qualified by this fixture.
RuntimeEpisode and mixed-source retrieval remain separate follow-ups.

MinGW 15.2 Release, MSVC 2022 Release and Linux x86-64 GCC 15.2 Release (WSL)
each pass 6/6 focused CTests (typed units, projections, derived publication,
Episode, before-copy control and host processes). MinGW additionally passes
3/3 strict C++17 consumers against a physically relocated installed package.
All three use MDBX ON, JSON/Zstd OFF and the existing dependency pins above;
MSVC uses `/EHsc /GR /Zc:__cplusplus`. Builds live under
`.build/episode-search-completion`, `.build/episode-completion-msvc` and
`.build/episode-completion-linux-make`; the consumer build is
`.build/episode-whole-budget-relocated-consumer`. The CTest selection is
`episode_|mdbx_knowledge_unit_typed_store|mdbx_projection_store|mdbx_derived_publication_store`.
An initial MSVC command named a nonexistent build target, and an initial Linux
selection also included an unbuilt seventh test; neither is a runtime failure
or counted as a passing qualification. The corrected six-test selections above
passed. Green hosted checks on an earlier HEAD do not qualify this delta.

## Required source absence is not candidate absence

A follow-up regression on `ace9d956` reproduces another completion distinction:
an absent destination publication is an ordinary excluded candidate, but a
missing exact input bound by an existing manifest cannot establish validity or
staleness. Likewise, a missing fresh Current view is not a complete fold proving
that the selected message is no longer live. Both source `NotFound` cases now
refuse as `Unavailable`, discarding provisional hits in either candidate order.
Denied access remains nondisclosing exclusion; a complete fold showing a
deleted/changed selection remains stale exclusion.

The fixture wraps the real durable history, preserving reported read charges,
and independently removes one required exact result or the fresh Current view.
It requires whole-search refusal in both candidate orders. Historical inspection
also refuses when exact evidence is absent, but still works if only fresh
Current is missing: historical identity does not require reconstructing Current.
The unchanged production implementation at `ace9d956` fails specifically with
`missing required source evidence became successful absence or partial hits`.
The new fixture's normal absent-destination and stale/denied controls remain.
The tightened source-absence delta passes the same six focused CTests on
MinGW Release, MSVC Release and Linux GCC Release (WSL), plus 3/3 strict C++17
consumers from a new physically relocated prefix. The earlier hosted package
result on `ace9d956` remains historical evidence for that cut, not qualification
of this subsequent refusal change.

The fixture uses the public Conversation MDBX profile and the existing typed
unit, projection and derived stores. It checks full close/reopen, deterministic
replay, unrelated input, scope denial, projection absence, correction,
tombstone, and old-content Restore without old-state reactivation.
Targeted CTest: 4/4 on Windows x64 MinGW 15.2 Release, MDBX ON and JSON/Zstd OFF;
pins libmdbx `fc8b8e4`, mdbx-containers `b28ce3a`. The focused suite and
relocated C++17 installed consumer also pass with the shared source allowance.

## 2026-12-24: selected Current roots after PM1

Question: can an episode over one live message survive the 65th unrelated
message without relaxing the recipe or equating history with Current?
PM1 #856 (`296e4d8ad27fe6f0fe845dfe808bab0d2bb73bc6`) reproduced two
publication refusals and an unavailable earlier episode at 65, even warm.
Its separate 64-item diagnostic walk spent 2046 visits at 341 and exhausted
2048 at 342 without a cache. That walk has not changed.

Implementation `1033e16580c68b17bd1832817b229dba62b8d886` on
`1682c0be6d183244401bb4eb4c32e19796cb8b0d` keeps 8 roots, 64 output
items, 512 KiB output, 2048 visits and 8 MiB decoded. The new non-pure
history extension is source-compatible with existing wrappers; rebuild
all static consumers. See the [contract](../conversation-reference-store.md#selected-current-roots).

```cpp
const auto checked = history.read_current_roots(access, conversation,
    {last.entry, first.entry}, {64, 512U * 1024U, 2048, 8U * 1024U * 1024U});
// Complete is sorted by origin and includes non-live views. Publication
// independently checks live state and preserves the caller's order.
const auto id = memory.publish(history, access, conversation, {last.entry, first.entry});
```

Reproduce with MinGW GCC 15.2, Ninja Release, MDBX ON/BUNDLED, JSON OFF,
libmdbx `a032e40c`, containers `b28ce3a9`, tests ON. Run CTest
`-R 'conversation_(episode_memory|selected_roots(_cached)?|current_cache|durable_current_regression)_test' -V`.
The 64/65/341/342/512/1024 fixture checks ordered first/last and individual
roots, repeated publication, cold/warm, cumulative candidate and operation
limits, reopen, pinned correction, tombstone, restore, sibling ambiguity
and concurrent history readers/writer. At 1024, two roots charged 1551
output bytes vs 2620017 for all. Cold visits were 1024, warm hits zero
(Current only). The installed consumer also passed the ordinary, roots
and host serialization controls. Initial local CTest: 137/137. The separate installed
PM1 replay changed the expected publication outcome, not the walk or limits:
4/4 passed. These are functional controls, not timing claims.

Negative control: at 4096 events including a restore, the 2048-visit cold
read still refuses without hits. An independently completed full cache can
serve that frontier. A cold point lookup independent of conversation length
needs separately qualified writer-maintained information (e.g. C1+). No
stored format, production Current or release decision changed.

At `cc01d08a` both hosted MSVC configurations reached the second 4096-event
fixture but timed out at 180 s. Run the two cache modes separately through
1024 and all mutations. Extend one database to 4096, then exercise **both**
readers on the same committed data, including the cold refusal and retry.
Durability settings, test timeouts and read budgets are unchanged. The
standalone `roots` invocation still exercises both variants.
