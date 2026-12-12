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

## Consistency and work limits

The destination uses existing DBI families in an isolated caller-selected
prefix. Unit and projection writes precede the existing derived marker commit;
this candidate claims neither cross-adapter atomicity nor orphan-free writes.
No marker means no searchable unit; a missing/mismatched projection, canonical
revision, lifecycle or exact source also suppresses the hit. Publication and
projection are read together in one destination read transaction, while the
typed unit and source use their own reads. Caller-held exclusive serialization
of relevant source and destination writers is required across each operation.
The host also binds the configured allocation namespace to the correct
logical Conversation history. The result is current for that observed,
serialized recipe view, not a
library-issued Current lease or an access grant. The storage seal does not
protect against an unauthorized writer capable of rewriting all rows.

At most eight selected message roots, 64 messages from one complete bounded
fold, 1,024 body bytes, 16 caller-supplied candidates, and 256 query bytes are
admitted. Each candidate uses an exact Summary projection point read, not a
projection revision census. The point-read payload ceiling guards decode, but
is applied after the MDBX-container's owned lookup copy. No bound on allocator
use for arbitrary persisted rows is claimed. Retrieval tokenizes with `StandardTokenizer`,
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

The fixture uses the public Conversation MDBX profile and the existing typed
unit, projection and derived stores. It checks full close/reopen, deterministic
replay, unrelated input, scope denial, projection absence, correction,
tombstone, and old-content Restore without old-state reactivation.
Targeted CTest: 4/4 on Windows x64 MinGW 15.2 Release, MDBX ON and JSON/Zstd OFF;
pins libmdbx `fc8b8e4`, mdbx-containers `b28ce3a`. The focused suite and
relocated C++17 installed consumer also pass with the shared source allowance.
