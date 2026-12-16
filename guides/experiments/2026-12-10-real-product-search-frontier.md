# Raw Markdown and persistent BM25: real-data frontier controls

Date: 2026-12-10. Baseline: `main@07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`.
Runner source: `86fb12ed71e088163051ed005ca30ee5c92f2c05`.
GNU C++17 Release: **19/19 checks passed**.
[Source and binary receipt](2026-12-10-real-product-search-frontier.receipt.json).
**CONDITIONAL** for the conservative reference in this fixture;
**HOLD** for a shared operation snapshot and product completeness.

## What actually ran

[The standalone runner](../../tools/real-product-search-frontier/frontier.cpp)
imports single-Chunk UTF-8 Raw Markdown into a real MDBX environment and
local Raw CAS. It uses canonical KnowledgeUnits, Original projections,
ResourceManifests and the typed revision-to-artifact join. Raw import does
**not** publish the persistent flat-v2 index. The runner explicitly
publishes each Original into that index and uses the existing bounded
`generate_window` BM25 scorer, current revision admission and authoritative
article hydrator. It does not use the import facade's projection-scan
retrieval as a lexical stand-in. No library, schema or default changes.

The fixture grants are explicit resource IDs within a bounded scope and an
independently fixed revision/body universe, not an authority provider.
The scorer still visits full-scope postings and uses full-scope statistics.
The experiment filters that private window before canonical admission and
CAS hydration; it does not prove pre-score authorization or rank, timing
or diagnostic noninterference. Final K=1 is applied only to the verified
owned results. A real authority and disclosure policy are separate
requirements (see [#721](https://github.com/LimiNode/agent-memory-cpp/pull/721)).

### Two separate proofs

1. **Was the fixture already coherent?** Compare all active Chunk IDs in
   the scope to the fixture's independent resource/body list. One short
   owned read uses transaction-aware point readers to check the exact
   source range, Original bytes and version, manifest, and typed catalog
   join. Full lexical membership, unit lengths, collection N/length,
   dictionary activity, DF/CF and term frequencies must match the source
   evidence. Separately compare the *complete set* of BM25 candidate IDs
   with all matching canonical IDs, before checking grants. Compute the
   expected one-term winner from literal document lengths and counts,
   without reading ranking or statistics from the index. On success
   compare all returned bytes with the original fixture input.
2. **Did anything commit while the query ran?** Each operation uses the
   same continuously open MDBX context. Fresh native read IDs bracket the
   scope scan, point reads, flat rebuild/scoring, admission and verified
   hydration. No read transaction spans CAS I/O. If T1 differs from T0,
   discard even already privately hydrated bytes. Equal IDs cannot
   replace step 1, check external policy or prove CAS integrity; the
   hydrator verifies CAS separately.

This is a **multi-read comparator**. It does not repurpose the opaque
snapshot pin as an MDBX transaction. There is no supported caller-owned
transaction seam for the scope scan or flat snapshot + scorer as a single
operation. The minimal next data seam is a narrow transaction-aware
lexical decode into bounded owning data plus a scorer over that data;
the canonical universe reader also needs an explicit bounded coverage
contract. Both need owner review. A lexical generation alone misses
canonical mutations; a global MDBX witness refuses unrelated writes too.
A scoped producer witness, or a separately measured bounded pinned
reader, remains a hypothesis, not a weaker default.

### Publication boundaries

The Raw importer publishes guarded legacy lexical data, canonical Chunk
and Original stages, then the active manifest. CAS/catalog and the typed
join complete separately in the facade. Flat-v2 updates replace one
persisted payload atomically per index write but do not participate in
that publication. Canonical and projection operations also have
independent mutation seams. Stable native IDs therefore say nothing
about omissions committed before T0.

## Controls and outcomes

| Group | Evidence expected and checked |
| --- | --- |
| Stable result, K, absence and budget | Verify the literal BM25 winner; with K=1 and a denied leader return the allowed second result; distinguish never-indexed term from truncation or missing context. |
| Same-ID incomplete publication | Stop the importer after catalog, before the typed join, and index the Chunk anyway. Refuse missing join and substituted binding; refuse an incorrect persisted posting and an omitted nonwinning candidate in a window marked complete. |
| Writes during search | Change the selected or nonselected source; add a stronger candidate; add a canonical candidate without a flat-v2 change; delete a Chunk; remove and restore an Original (ABA). Discard already private bytes. |
| Stale and off-path evidence | Missing Original refuses publication; same-length corrupt CAS refuses hydration without a DB transaction change. An unrelated scope write conservatively refuses; a later stable observation succeeds. |
| Retired dictionary entry | Valid flat-v2 corpus, term ID retained but no active postings: current adapter refuses rather than proving empty. Keep this availability boundary distinct from a genuinely unknown term. |
| External writer | A child process publishes the stronger Raw Markdown candidate after the reader has privately verified bytes. The parent refuses the first result and selects the new winner on the next stable read. Readiness is signaled by an atomic marker rename, not sleep-based timing. |

This suite is deterministic evidence for this bounded corpus only; no
availability estimates or throughput are inferred. Multiple chunks per
resource, production grants, changing host policy, arbitrary scopes,
dynamic work budgets and a mixed publication recovery protocol remain
outside the qualified boundary.

## Shared use with exact semantic search

The [durable dot fixture](https://github.com/LimiNode/agent-memory-cpp/pull/722)
and this runner can share a host-owned context, canonical input and
revision-qualified hydration. The concrete boundaries are:

| Boundary | Common or route-specific |
| --- | --- |
| Execution and release | Same scoped context, owning intermediates, no external call under a read transaction, explicit final validation and policy-safe release. Neither fixture proves a dynamic grant. |
| Generation and candidates | Keep the flat descriptor, publication, term windows and BM25 stats separate from the exact store's descriptor, selected durable generation, full row set and double scores. Candidate scores are not interchangeable. |
| Eligibility and admission | Same scope/lifecycle, full Original revision and source rules. The lexical fixture filters a private already-scored window; the dot store can filter each row before scoring. The existing fixtures are not a common authority implementation. |
| Hydration and top-K | Use the same typed join, verified bounded CAS reads and owning bytes. The lexical fixture verifies a whole small allowed window; the dot fixture verifies its leader and fails closed, without refill. |
| Completeness and output | Each producer must prove its own universe coverage. A common response can express incomplete without exposing raw scores, counts or backend diagnostics; this needs an explicit host disclosure decision. |

Next executable slice: import the same two single-Chunk Markdown sources
once with a shared context and prefix. In the first example, build their
Original postings and query BM25 for `alpha`, with A as the known winner.
In the second, publish hand-bound two-dimensional dot vectors, query
`[1, 0]`, and expect B. Compare each route with independent expected
source bytes and provenance. Then import C and update only flat-v2: it
must win the lexical example while exact semantic reports an incomplete
current universe, despite stable T0/T1. A new complete dot generation
should restore the separately predicted winner. This is a proposed
shared-corpus test; the published runners use different fixtures.

No common `SearchEngine` abstraction is needed to write those examples.
Approximate producers could later supply generation-qualified
observations and their own coverage status; they do not inherit an
exactness or completeness claim. Hybrid fusion and ANN remain HOLD.

## Reproduce

Check out the runner source above with its pinned MDBX submodules. Build
and pass an unused leaf under a test-owned directory; the runner leaves
its small evidence fixtures in place. In PowerShell, with the MinGW
runtime available on PATH:

```powershell
git submodule update --init external/libmdbx external/mdbx-containers
$frontierBuild = 'E:/experiment-builds/real-frontier'
$frontierFixtures = 'E:/experiment-builds/real-frontier-fixtures'
cmake -S tools/real-product-search-frontier -B $frontierBuild -G Ninja -DCMAKE_BUILD_TYPE=Release -DAGENT_MEMORY_ENABLE_JSON=OFF
cmake --build $frontierBuild --target real_product_search_frontier --parallel 5
python tools/real-product-search-frontier/run-controls.py "$frontierBuild/bin/real_product_search_frontier.exe" $frontierFixtures
```

Hosted CI does not build or execute this standalone runner.
