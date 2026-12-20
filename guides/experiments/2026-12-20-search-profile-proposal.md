# Smallest coherent Search profile — design for review

20 December 2026. **Proposal, not a normative API or release change.**
Approval of an arithmetic kernel says nothing about authorization,
coverage, freshness, durability or a default retrieval policy.

## Compose one pipeline

Start at [RetrievalQuery](../../src/agent_memory/retrieval/Retrieval.hpp),
not at an algorithm-specific request. Reuse the
[existing retrieval composition](../../src/agent_memory/retrieval/HybridRetrievalEngine.hpp)
where its contract fits. Do not copy its chunk-only result into a
revision-bound response by just filling in a status. Preserve the existing
[revision-bound boundary](../../src/agent_memory/retrieval/RevisionBoundRetrieval.hpp)
and [MDBX facade](../../src/agent_memory/infrastructure/mdbx/MdbxKb0RetrievalFacade.hpp).
They are not already a qualified vector/hybrid facade.

1. **Admit.** Resolve one explicit collection/tenant, validated access
   decision, filter semantics, query text and/or compatible embedding.
   Check model, transform, dimension, direction, finite values and norm,
   nonzero K and total work limits before candidate work. Unknown access
   does not mean public. Do not estimate accessible cardinality from the
   size of the database or from an already truncated result.
2. **Capture.** Storage owns the read pin and the authoritative eligible
   roster at T0. Verify complete index coverage for this exact population,
   model, corpus statistics, generation and route. Pin immutable handles by
   identity, never use a same-shape model by accident. No callback reentry
   into storage, no pointer into mapped bytes after its callback, no
   unbounded list of decoded rows. A local per-row check is not a census.
3. **Choose physical work.** Exact scans original values with stable Top-K.
   Compact scans a complete compatible code column and reranks a bounded
   shortlist. ANN probes a *separately selected* route; deduplicate in
   deterministic probe order, enforce reads before consuming more work,
   then optionally preselect and rerank. A scan over all codes is not
   exhaustive in the FP32 metric. A score calculated on FP32 finalists
   cannot recover a missed row.
4. **Compose.** BM25 uses trusted snapshot-local postings, lengths, N, DF
   and total tokens; admit only positive finite contributions. Apply access
   and supported filters before a bounded list can evict an eligible row.
   Merge hybrid arms by stable revision-bound identity, not text or a bare
   local row number. Rank fusion avoids assuming comparable score scales.
   Define the window and tie order, provenance and diagnostics policy.
   Reserve work for final verification. Charge every arm and retry against
   one request envelope, not independent allowances per stage.
5. **Validate and release.** Bind the selected object, revision, projection,
   space and source evidence. Copy only bounded owned evidence out of the
   read pin. Check source bytes and, where required, revalidate access and
   the frontier at T1 before disclosure. If a candidate disappears, continue
   within budget or report incompleteness; never return stale bytes as
   current. Validate any reranker output fully against trusted candidates
   before exposing an item. Rehydrate trusted rows; reject foreign,
   duplicate or excess output. Deduplicate and apply final K after admission.

Do not extend a read transaction through external calls. A continuation
needs the same verifiable frontier or a bounded restart. Respect
[the product lexical M/A/F decisions](../product-lexical-path-proposal.md#canonical-owner-decisions):
nonempty unsupported predicates are refused, not ignored. The explicit
trusted-local option is not a fallback for other access models. No hidden
IDs, snippets, scores, aggregate counts or route diagnostics before the
owner authorizes them. An otherwise complete bounded response is not a
claim of exhaustive neighbor recall. Preserve separate operation
completeness, hit freshness, materialization and ranking scope. Existing
status values are not automatically sufficient to express approximation.

## First profile and optional steps

[M0 and M1a](../milestones.md) retain their existing gates. First
qualify the lexical document profile with real authoritative reads,
statistics, revision admission, limits and failure diagnostics. For a
minimal **opt-in vector/hybrid** slice, qualify one normalized vector
space at a time: exhaustive dot as the reference and an explicit
BM25 + vector rank fusion option. Carry ranking scores only when
permitted. Keep a single result boundary. A separately built compact
column can then become an explicit approximate arm after coverage,
freshness and quality qualification. Require its backing originals if
it promises FP32 reranking. A configured ANN index, compressed-only
final scores, dynamic access, optional rerankers and learned fusion
are further choices, not prerequisites for a useful small collection.
None of these choices changes the milestone manifest.

For a bounded reranker response, check the return limit before lookup.
The [22-case admission study](https://github.com/LimiNode/agent-memory-cpp/blob/e2abe76bf6365efb76df8b282de7b699fa85afd8/guides/experiments/2026-11-19-production-reranker-admission.md#minimum-admission-profile-20-december)
supports linear membership in the trusted input for K up to ten,
with at most N×K identity comparisons and K×(K−1)/2 duplicate checks.
This is a simplicity recommendation, not a uniform speed win. At the
measured K of 1 or 10, linear won the median against a hash index in
13/16 MSVC and 15/16 GNU cells; against sorted lookup, 16/16 and 13/16.
These counts include construction but do not quantify uncertainty.
When K=N≥500 both indexed alternatives won all four medians on each
compiler. A separate bulk profile
would need an explicit use case and memory budget, not an N-only switch.

A policy is selection data, not a second public query hierarchy. The
[executable decision check](../../tools/search-serving-screen/screen.hpp)
is intentionally internal and does not dispatch a production read.

| Requested mode | Decision for this pin |
| --- | --- |
| Exact | Exhaustive in the declared metric, or fail explicitly if infeasible. Never silently narrow. |
| CompactScan | Require current complete codes, shortlist policy and reranking input. Label approximate. |
| Ann | Require a caller-selected algorithm, current matching coverage and explicit probe, candidate and read bounds. Label approximate. |
| Auto | With trusted eligible count E, choose Exact if E ≤ L, CompactScan if L < E ≤ H, else the configured ANN. Require L ≤ H. |

Keep algorithm identity independent of the mode. Do not construct an
index in a query. An unavailable selected strategy is a refusal unless a
separate **bounded, explicitly permitted** fallback exists. Unknown E
is not zero. Treat E as usable only when the eligible rows themselves
can be enumerated at the intended cost: 300 documents in a separately
addressable collection may justify scanning 300 rows even inside a
million-row database; a late filter over a million does not. A known
empty eligible set is different from missing coverage. Neither strategy
nor diagnostics may expose an unauthorized count.

Use two static, per-deployment cutoffs only after measuring the
particular representation, coverage shape, page geometry and storage
regime. Disable ANN selection if no qualified crossing exists. Compare
per-query quality at the same target, include tails, then choose the
simplest plan meeting a wall-clock and read budget. The
[serving screen](../../tools/search-serving-screen/README.md) provides
calibration data, **not** release cutoffs. The test thresholds are
artificial boundary checks. No global predictor or private full scan
cache is proposed.

### What to calibrate, not defaults

For a **warm, seekable** range on the measured host, start a validation
sweep around L = 1,000–1,500 eligible rows with signed INT8 followed
by 128 original scores. For contiguous RAM the same pair first changes
order around 15,000–17,500. Include 20,000: at 17,500 the original
p95 favored exact, and the [120-topic follow-up](2026-12-20-search-serving.md#follow-up-on-the-remaining-120-dev-topics)
did not show a win on every pass. The first tested sizes meeting the
follow-up criteria were 1,250 mapped and 20,000 resident. These are
not exact switch points. Do not copy either threshold to scattered
reads, compressed-only final scores, another metric or another device.
A full scan of THQ4 with a 128-row original rerank has a different
loss curve and a different crossover. The [measured cases](2026-12-20-search-serving.md#eligible-work-not-the-global-population)
use one specific dense key shape.

There is **no qualified H**. For evaluation only, start the next
ANN comparison at 250k, 500k and 1M under the same retention, tail,
read and residency limits. A low-latency, low-retention configuration
does not establish a crossing. Until independently qualified, leave
automatic ANN disabled: set H at the largest supported eligible count
and refuse any unbudgeted scan. A current, complete, explicitly
selected index is still necessary when testing ANN. Never initiate
training or repair as part of this selection.

## Handoff to Storage — decisions pending

This is a request for joint review, not sign-off on #843 or #844.
Coordinate with [Storage](../storage-backend-integration-roadmap.md)
before selecting any new witness, DBI, lock, geometry or public type.

| Question | Minimal evidence requested by Search |
| --- | --- |
| Identity | Environment/incarnation, collection, owner and object, revision, resource generation; deletion and recreation cannot revive a stale writer. |
| Admission | Check the selected source and prior publication plus model, transform, quantizer and metric identity **at commit**, not just before computation. |
| Atomicity | Remove old membership, publish new row, membership and dependency state together; abort on any gap or conflicting update. Demonstrate reopen and interrupted commit separately. |
| Coverage | A roster independent of derived postings; one missing eligible row must not become a successful empty search. Define who supplies it at T0. |
| Invalidation | A change to an unrelated owner alone need not cancel a local publication. Shared dependencies (e.g. recomputed thresholds or corpus statistics) are not unrelated. |
| Restore | Name the authority for a new incarnation/trusted frontier, rebuild or audit before reuse. An old self-consistent snapshot alone cannot attest currentness. |
| Audit | Local validation only covers visited rows. Require an independent census and derivation check after out-of-protocol writes, suspected damage, restore or migration. |

Use the agreed managed read boundary. Confirm ordering, lifetime, aggregate
byte/row/step limits and behavior on cancellation, missing rows and sparse
selections. Cross-check 256 vs 4096 byte geometry against **real** key
limits, block size, update amplification and the target device before
making any threshold normative.

### What the local prototype did and did not settle

The isolated two-owner prototype at local `b789ce41717443a7b640b61f88dc4edc2e2f8d19`
is in the review package (`prototype-b789ce41.zip`, SHA-256
`87ca4d1368930e7593e6b1ad0c0e462e5cec0590d3a518c0e253e9177f6bee5c`).
It is not a proposed Storage patch. With cooperative writers and updates
to an unrelated Y, X published 768/768 times on each Windows compiler.
The test exercised source and model ABA, rollback between writes,
competing predecessors and reopen. A bypass writer can still drop Y's
posting unnoticed by X, and an older internally consistent database
can pass local checks. Those are counterexamples, not successful
coverage or recovery guarantees.

For 100k synthetic secondaries, reference plus digest instead of a
duplicate 384-byte body cut logical bytes from 43.2 to 4.8 MB. It did
not uniformly reduce read time. For the [measured ANN gathers](2026-12-20-search-serving.md#are-fewer-candidate-ids-fewer-reads)
even a large candidate reduction did not imply fewer mapped blocks.
Please confirm eligible range discovery, accounting and recovery
before using either observation to choose a layout.

Acceptance counterexamples include an inaccessible leader at K=1, stale
model with identical dimensions, missing posting outside the returned
Top-K, revoked grant at T1, stale projection after a replacement, writer
abort following removal, partial candidate pool, duplicate reranker ID,
restore to an older consistent snapshot and changing an unrelated owner.
All remain product integration gates, not outcomes of the benchmark.
