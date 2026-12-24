# Smallest coherent Search profile — design for review

20 December 2026. **Proposal, not a normative API or release change.**

21 December update: all earlier crossover numbers describe the **old**
physical baseline. Do not calibrate policy with them. Use the
[blocked and compact comparison](../../tools/search-serving-screen/compact/README.md)
and [new evidence](2026-12-20-search-serving.md#compact-only-follow-up).
The implementation-linked matrix below extends this proposal in place.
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

The following calibration describes the **earlier** runner. It is not
portable even within this project. The [blocked follow-up](2026-12-20-search-serving.md#compact-only-follow-up)
changed the reference, so discard this mapped L for that path.
Start from the measured layout and both optimized controls.

For a **warm, seekable** range on the original runner, the initial
sweep used L = 1,000–1,500 eligible rows with signed INT8 followed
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

## Algorithm inventory for the configuration owner

2026-12-20/21, research input to the existing proposal, **not an API**.
Product Search, #843, #844, shared dependencies and release remain on hold.
The [codec contract](../derived-representations-and-codecs.md#codec-neutral-vector-contract),
[optimization roadmap](../optimization-roadmap.md#evidence-backed-compact-retrieval-profiles-m2-research),
[stack specification](../memory-stacks-roadmap.md),
[retrieval execution](../retrieval-execution-roadmap.md),
[reindexing](../resource-reindexing.md),
[partition routing](../memory-routing-roadmap.md) and
[federation](../federated-retrieval-roadmap.md) retain ownership.
Use the [continuity inventory](2026-12-18-search-continuity-audit.md)
with the later [replay](https://github.com/LimiNode/agent-memory-cpp/blob/4810a84fd74bb343675a3bff6172a0a02cb47a68/guides/experiments/r4-routing-evidence-ledger.md)
and [matched evidence](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/codec-evaluation-report.md#matched-final-scorers-2026-12-20),
not an old status in isolation. The [shared evidence index](https://github.com/LimiNode/agent-memory-cpp/blob/889bc9a23b7907be9e5bef6c7d2a0cd77d3011fb/guides/experiments/evidence-index.md)
is a separate coordination change. No superseded or release-2 row is
removed from the history.

### Build, update and query are different lifetimes

The runnable sources here are [preparation](../../tools/search-serving-screen/prepare_screen.py),
[routing](../../tools/search-serving-screen/routed.cpp),
[scoring](../../tools/search-serving-screen/execute.hpp) and the controlled
[runner](../../tools/search-serving-screen/screen.cpp). Historical sources:
[assignment and banks](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/tools/agent-memory-bench/r4_transfer_controls.py)
and [representative construction](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/tools/agent-memory-bench/replay-neuroute-r4-live.py).
Numbers below describe fixtures, not defaults. Update requirements are
preconditions, **not** claims of a mutable ANN implementation.

| Strategy / candidate generator | Fit or freeze | Build and persist | Mutation under a fixed model | Query controls and meaning |
| --- | --- | --- | --- | --- |
| Exact scan | Embedding space only | Current full values + stable row map, eligible enumeration | Replace/remove exact row in the same scope revision | Exhaustive over eligible rows. Public ExactVectorIndex metric per configuration; here raw FP32 dot on normalized 384-D E5. K after validation. No approximate cut. |
| Compact scan | Selected descriptor(s) below | Complete ordered code rows and sidecars, dense extent or equivalent coverage | Encode new input, patch/tombstone affected rows and proof; no corpus refit implied | Choose direct final or stages, e.g. ordinal ADC to 128 then INT8. K, access shape and work cap independent of storage geometry. |
| IVF | Spherical Faiss K-means, d=384, 12 iterations, seed 20261220, min points 1, nlist=min(2048,max(8,N/32)) integer, NFCorpus override 256 | FP32 unit centers, assign max dot in blocks of 4096, stable IDs per list, counts/offsets including empty lists | Reassign new vector, remove old membership, insert once. Preserve ordering, space, assignment rule and centroid generation. Retraining means new assignments. | Rank centers by dot. #852 **does not apply depth to IVF**: probe until unique hard cap or exhaustion. 65536 in the name is not nlist or measured nprobe. A true nprobe would be a separate query-side ceiling with a short-result outcome, not a rebuild or an alias of candidate count. |
| Modern R4 K1→FF | See historical recipe below. Address function, medians, occupied IDs, seed set and representative selection are build identity | Per seed: address postings in representative-first order, stable tail. Mean of first min(16,length) actual members, **not normalized**. Coarse per-coordinate max/127, 32-address INT8 tiles. Fine max/127 per vector, biased by 127 plus scale; full file stores min(32,length) rows. | Frozen medians and head weights can assign incoming original without old originals. Removing a representative or changing its selection set makes a locally recomputed bank a new artifact; exact reselection needs members. Rebuild if model/topology changes; do not silently serve stale postings. | Coarse dot, A best addresses **per seed**, then max dot on first min(16 or 32,length). FF16/32 are refinement depths of one family, not IEEE half/single. A smaller depth is query-selectable only when the ordered prefix is present. A8192/A16384 are not document caps. |
| Bank8 | Same address family as above in this screen; #228 prototype recipe | Normalized address mean plus distinct greedily farthest members (minimize maximum cosine to prefix; corpus-position ties); min(8,length) vectors per occupied address. Not the #239 all-document prefix. | Membership affects the mean and later choices. Freeze/version banks explicitly or regenerate affected groups from suitable inputs. | Max FP32 prototype dot per address, no K1 shortlist or FF refinement. Separate address-scoring policy requiring its own bank; not a different final codec or an interchangeable FF8 file. #267 local K8 after a scheduler cut is a different pipeline. |
| Auto | No model training implied. Optional calibration scoped to hardware, physical layout, residency and scorer | Only allow-listed, fully admitted profiles; may include different ANN choices | Invalidate availability on loss of required model/coverage. Do not silently relax Exact or build in a read. | Trusted addressable eligible count **and** allowed access pattern, known budget, desired tail/quality tradeoff, freshness. A 300-row interval and 300 matches hidden in 1M need different costs. No universal crossover. |
| BM25 + vector | Versioned tokenizer, corpus statistics, embedding/score spaces | Statistics, lengths, postings and postings-to-unit/revision map plus independently admitted dense route | Reindex changed terms/lengths and authoritative revision, update statistics in scope. Do not fit IDF on a shortlist. | Bound both branches before rank fusion, retain route evidence, common ID dedup, ties, explicit rank constant/weights (#852: 60, equal), branch depth (128 each; k1=1.2, b=0.75) and final K. Different scores are not automatically comparable. See H0 in the execution roadmap. |

The live #203 DE treatment is **not** refit on 1M queries: V3 DE-25k
training corpus, 153 training queries, 76+76 already-seen checks. Three
seeds 2026082701–03. 384→96→64→16, hidden ReLU, no batch norm. Raw
Euclidean distance target 0.6 sqrt(16/384) sqrt(max(2−2cos,0)),
variance/covariance regularization, four negatives remined among 32
latent neighbors at epochs 20/40/60, AdamW 80 epochs, 0.001 learning
rate, 0.0001 decay, document/query batch 512/128. Per-seed document
median thresholds for bit addresses. The transfer family uses
document pseudo-queries and other scales, including width 8. Head
weights/medians are for assignment; #852 does **not** use the head
network at query time. K1/FF on the frozen postings needs coarse and
fine tiles or an explicitly different original-representative control.
The latter requires access to the relevant FP32 rows. A request without
that access must not take it.

Within each seed ties use address order, across seeds the earlier seed
wins equal maxima. Visit postings in that order, dedup across seeds by
document ID, stop at unique-document limit or exhaustion. Keep probe,
posting work and unique counts separate. Historical group completion
(762,082 entries at A8192 over 152 topics) and truncating to 760,000
are different contracts. `Arm`, filenames, A, nlist, nprobe, refinement
width, output K and costs cannot substitute for one another.

### Scorer requirements and readiness

Values below are for dimension 384 in the measured line. D = inner
product, C = reconstructed cosine, not a general metric conversion.
Unless stated otherwise, build from a finite original in the declared
space and use a query with matching role, template and normalization.
Every mutation replaces the entire applicable row, including its
scales/norm; a dependent side cannot outlive or cross generations
with its base. Threshold/model changes invalidate **all** dependent
rows. Re-encoding or ANN reassignment does not mean retraining.
`B` is the exact THQ4 ordinal base (96 bytes, little two-bit lanes),
**plus** the agreed original-coordinate transform, threshold identity,
384×4 centroid table and model version for residuals. Same-size rows
are not interchangeable.

| Final or intermediate | Training / build and compatible bytes per row | Query inputs / score, update constraint | Existing implementation evidence |
| --- | --- | --- | --- |
| FP32 | None, 1536 original bytes | D here, all eligible rows for Exact; replacement needs original. No THQ. | [VectorSimilarityComputer](../../src/agent_memory/index/VectorSimilarityComputer.cpp), ExactVectorIndex. |
| FP16 | No fit. IEEE binary16 nearest-even, 768 | F16C expand, FP32 accumulation D. Re-encode changed original; lossy, not Exact or FF16. No THQ. | [F16C dot and bounds checks](../../tools/search-serving-screen/compact/final.cpp), research only. Reject non-finite or overflowing output. |
| INT8 | No fit. Max-abs/127, zero point 0, signed 384 + 4 inverse-length here | C; new code and inverse together. D instead needs a scale. No THQ. Distinguish shared 384, historical 392 and normalized 388. | [Shared core](../../src/agent_memory/index/SharedInt8ScoringInternal.hpp) and [bench shim](../../tools/search-serving-screen/kernels.cpp); not one wire format. |
| THQ3/4 thermometer Hamming | Per-dimension cutoffs/transform and thermometer packing, 2/3 bits per coordinate = 96/144 | XOR+popcount against same encoded query, lower distance first. Not raw Hamming of ordinal IDs. Replace code when source changes. | [Full](../../tools/agent-memory-bench/native_thq_full_scan.cpp) and [IVF](../../tools/agent-memory-bench/native_thq_ivf_bakeoff.cpp) historical controls; no blanket THQ5 support. |
| THQ4 interval ADC | 3 ordered thresholds per coordinate, B ordinals; 4608 threshold bytes. THQ3 packed also occupies 96 but is not B. | Query intervals; lower penalty first, **not cosine**. #795 profile-bound binary64 and #817 binary32 four-accumulator byte LUT are distinct; bind transform/profile before scoring. | [ADC](https://github.com/LimiNode/agent-memory-cpp/blob/34d39cb21973181edaa747281d8c526144afc5c7/src/agent_memory/index/Thq4IntervalAdcInternal.hpp) research dependency, not a production pin. |
| TQ1 | B + 48 sign bytes + 4 residual scale (148), fixed signed rotation | D on reconstructed base + correction. C here adds its own binary64 reconstructed length (156 total). Cannot reuse PQ final norm. | [Matched native](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/tools/r4-composition-screen/main.cpp), [norm calculation](../../tools/search-serving-screen/compact/tq_norm.cpp). Rotation is part of identity. |
| TQ1+PQ8 | B + above + eight learned 48-D subspace indices and 4 final norm (160); 399360 model bytes with centers | C via prepared LUT; update all fields together. 64-byte side is **not** standalone. | [Internal kernel](../../src/agent_memory/index/PackedTq1Pq8ScorerInternal.hpp); encoder in separate research tree, not the public library. |
| LSQ32 | B + 32 additive indices + 4 norm (132), 32×256×384 FP32 codebook | C, full-stage binary64 LUT. Update with same assignment policy; 12589056 model bytes with centers. | [Internal kernel](../../src/agent_memory/index/PackedLsq32ScorerInternal.hpp), not interchangeable with another 32-stage book. |
| PLSQ8×4 / 8×6 | B + eight independent 48-D subspaces × 4/6 stages of 256 choices + 4 norm (132/148) | C, split-specific LUT. Keep split order, book, assignment recipe, norm and arithmetic together. | Matched native; 1579008 / 2365440 model bytes with centers. Not unsplit LSQ. |
| RSLM1 | B + 48 bytes C4 symbols (high nibble first) + two UE7M9 scales (148), fixed permutation, signs and two FWHT passes | D applies outer scale; C recomputes denominator or needs qualified extra norm (+4). Update packed symbols with both scales. | [Transform](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/tools/agent-memory-bench/Rslm1Transform.hpp); no generic TQ compatibility. |

Each residual row includes B **once**. A final can need B even when
the query skips ADC. Conversely THQ filtering followed by FP16 or INT8
requires *both* independent representations. None of the eight compact
finals requires original document FP32 at search time. Query, model and
centroid floats still count. LSQ/PLSQ use offline fit or pinned books;
the full DE rows are the flat assignments, not the candidate-local
assignments in the same family. Those can differ even with identical
books. Keep native, persisted, qualified and product evidence separate:
these are existing research/native candidates and specific persistence
experiments, **not** release qualification. LSQ48, TQ2, TQ+, LTHQ,
low-bit/nonlinear alternatives and external quantizers retain their
historical evidence, not new profile claims.

The [source-bound tables](../../tools/search-serving-screen/compact/materialize_de.py),
[cross-domain encoders](../../tools/search-serving-screen/compact/transfer.py),
[direct scorer implementations](../../tools/search-serving-screen/compact/final.cpp)
and [real block reader](../../tools/search-serving-screen/compact/serve.cpp)
provide reproducible examples. The descriptor needs the **exact** served
rows as well as model hashes. In particular, reassigning by another
equally plausible fitting recipe is not a storage-layout change.

The follow-up [mapped comparison](2026-12-20-search-serving.md#same-stored-ordinals-two-different-shortlists)
adds one **implementation** of thermometer distance for B: encode
the query under those same four levels and sum per-level absolute
differences over the packed ordinals. This is equivalent to Hamming
over the corresponding 144-byte thermometer rows, not their layout
or identity. It reuses B and needs no extra stored column. It is
a different stage scorer from interval ADC; it cannot be selected
silently when ADC is required. Raw XOR/popcount on B is invalid.
Changing the scorer requires a fresh quality and budget decision;
it does not retrain the cutoffs. The 96-byte three-level thermometer
layout is still **not** B.

### Fitting is not assigning rows

The four fit receipts were checked against their model files and
**16,908,288 bytes** of extracted tables against the actual DE serving
books (not just equal dimensions). The transfer sets use the same
books. Keep these knobs on the producer side, not in every query.

| Producer | Fit identity in this screen | Separate assignment or serving choice |
| --- | --- | --- |
| THQ | Thresholds per coordinate; the archived four-level cuts match .25/.50/.75 quantiles of the first 100k DE documents. Residual reconstruction uses **different** training statistics: conditional means on 25k. Three-level .333/.667 cuts use a separate fit. | Compare strictly greater than each threshold. Ordered levels permit exact thermometer distance by L1; bitwise XOR needs actual thermometer bits. Neither operation infers interval penalties. |
| TQ1+PQ8 | Canonical THQ centers, fixed TQ1 rotation and sign correction, **second residual** on 25k. K-means per 48-D subspace, 256 centroids, 25 iterations, 3 restarts, seed 20260924 + 1009 × zero-based subspace. | Encode once against the pinned book. Store norm of the **full** reconstruction; same signs do not bind the norm. |
| LSQ32 | Faiss 1.15.0, 25k residuals and 25k base fit, seed 20260925, 25 training and 8 training-ILS iterations, ICM 4, perturbations 4. | Historical fit receipt lists 16 encoding ILS iterations; the DE **flat** replay uses 1 ILS, 1 ICM and 1 perturbation. |
| PLSQ8×4 / 8×6 | Same counts, residual training independently on eight coordinate splits, seed 74565 per split, 8 Faiss threads. | Same flat vs fit distinction; do not use the single 384-D optimizer or interchange 4- and 6-stage rows. |

The historical [flat replay](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/tools/agent-memory-bench/r4_lsq_flat_replay.py)
matched all 1M LSQ32 rows with 65,536-row batches (encoder seed
74565, chunk 10,000). Encoding only the first 4096 preserved just
76 of those codes. The analogous split checks preserved 243 and 112.
The [transfer producer](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/tools/agent-memory-bench/r4_screen_layers.py)
instead assigns fixed additive tables using seed 20260921, 16 ILS,
4 ICM and 4 perturbations. That is a cross-dataset **and assignment**
change; do not attribute every difference to language. A compatible
decoder is not a guarantee of byte-identical single-row re-encoding.
Version the producer recipe, make per-row determinism a separate
decision and preserve previously published codes where required.

### Minimal typed extension, for owner review before implementation

No parallel public facade. [RetrievalRequest](../../src/agent_memory/retrieval/IRetrievalEngine.hpp)
already has text, limit and mandatory metadata filters; it is not the
full roadmap RetrievalPlan. The roadmap DenseIndexConfig and
MemoryProfileSpec describe build and capabilities. Evolve those owners,
not a new standalone Search request. Retain the existing
[SimilarityMetric](../../src/agent_memory/embedding/enums.hpp) for vector
metrics. Hamming or ADC stage distances are not new embedding metrics.

1. Storage descriptors identify *instances*: space (model revision, roles,
   exact preprocessing, projection, dimension, metric, normalization),
   encoding, layout, codec version/config, transform, trained bytes,
   numeric convention, generation, coverage, retained sources and
   migration policy. A strongly typed reference resolves exactly one
   descriptor; an encoding enum is not a model identity.
2. Keep the finite family, layout and scorer choices as scoped enums.
   A build variant owns IVF fitting or the R4 topology and bank recipe.
   A query variant owns IVF probe ceilings **or** R4 address/refinement
   limits, constrained by that build. Do not duplicate the variant
   discriminator. Keep the common unique candidate cap outside the
   variant. Stage list = typed scorer + bound descriptor reference(s)
   + optional output limit. CPU dispatch is internal.
3. Validate once for direct C++ and decoded JSON (YAML adapter optional).
   Decode stable names, not enum ordinals. No arbitrary plugin strings,
   user-supplied code, or parser-side second validator. Check again at
   read activation for freshness, grants, incarnation and coverage.
   Unknown/missing/ambiguous, stale model, incompatible layout/metric,
   malformed norms or an explicit unavailable route fail visibly.
4. Intermediate output limits are at least K, positive, non-increasing
   and no larger than their input cap. Terminal output is request K;
   zero K is a no-work request. Actual pools may be short. Bound
   total visits, unique candidates, bytes, decoded work, scratch and
   deadline **across** stages. A hard cut is distinct from an exhausted
   work limit or a stale source. Do not mask partial results. Explicit
   Exact cannot be satisfied by approximate generation plus exact final.

Review examples (type-level intent, **not declarations**):

- Build IVF(2048), query probe limit 32 if implemented, cap 5000,
  ADC(B)→512, TQ1+PQ8(B, side)→K. Changing probe limit or 512
  does not alter storage. Changing nlist or thresholds does.
- Build Modern R4(FF32), query A8192/cap 5000, ADC(B)→512,
  TQ1+PQ8→64, INT8→16, FP16→K=10 only if each descriptor is current;
  cost every stage, including the independent INT8 and FP16 rows.
- INT8 direct needs no ANN or THQ. INT8-only to exact FP32, ordinal
  bitwise Hamming, a missing PQ side, mismatched base/model, a
  representative fallback without originals, or implicit fallback from
  an explicit profile must be rejected. Extra FP32 is not an error.

### Field ownership for the DTO review

Review notation only; angle brackets indicate a type choice, not
exported names or a proposed wire grammar. No second request, provider
registry, result type, query language or implicit builder.

| Owner | Smallest field group to discuss | Invalid example |
| --- | --- | --- |
| Installed `RetrievalRequest` | Keep `query`, `limit` (K), `metadata_filters`. Resolve an allowed profile from the owning plan/context. | An index budget that silently overrides K or skips a filter. |
| Roadmap `MemoryProfileSpec.dense_index_config` | Descriptor instances: scoped encoding and layout enums, typed layout parameters, versioned space and dependencies, optional original-source binding. A residual descriptor refers to the exact base instance. | A 64-byte PQ side alone, or replacing its ordinal base by thermometer bits. |
| Dense build recipe | Optional build variant: IVF{nlist, fit recipe or fitted model reference} or R4{assignment model, seeds, address recipe, bank variant}. The bank variant selects either K1+fine{stored prefix, packing} or prototype bank{recipe, width}. | Selecting both a bank enum and a contradictory payload variant. |
| Mutable index owner | No new training parameters per edit. Resolve expected source and route generation, predecessor, immutable descriptor and required incoming data. Treat model replacement as a different operation. | Removing the old posting by quantizing a lossy decoded vector. |
| Retrieval plan | Scoped strategy Exact, CompactScan, ANN or Auto; optional typed route variant IVF{optional probe ceiling} or R4{address budget, optional fine prefix}; reference the corresponding build. No redundant algorithm enum. | Fine width larger than stored prefix, IVF probes on R4 or claiming a probe limit the provider cannot enforce. |
| Stages and common envelope | Ordered list of (scoped scorer, typed descriptor references, optional output bound); use a variant only for scorer-specific settings. Unique route cap, visits and scratch plus roadmap I/O budget shared across stages. | Making the route cap a probe count, or multiplying byte limits per stage. |
| Auto only | Deployment-calibrated plan choices constrained by quality and availability, direct access shape, expected reuse and policy budgets. | Hidden construction or a switch on total database size alone. |

Do **not** reinterpret the roadmap's five `DenseIndexMode` values
as these four execution strategies or reserve their numeric order
for serialization. In particular `BinaryOnly` is not a synonym for
any compact scorer. The existing `SimilarityMetric` values are
Cosine, DotProduct and Euclidean. Do not equate any of these with
interval penalties or assume Euclidean support from normalized dot
tests. A model trained with a Euclidean loss does not grant Euclidean
query semantics. Existing encoder/model identifiers can identify
artifacts; they are not an untyped algorithm switch.

For example, the **same built** IVF2048 artifact can be used with
route cap 5000 and stages ADC→128 then PQ→K, or with a different
cap and PQ→K directly. Neither plan needs a different cascade class.
A JSON object selecting IVF at build time carries its list count;
a query selecting that build carries supported probe constraints,
the unique cap and stage limits, never an alternative list count.
Reject contradictory fields during loading just as for typed C++.
For the present runner leave the probe ceiling absent. Count the
actual lists visited, not the mnemonic in a CLI name. These field
groups and examples are inputs to the development owner's review,
not permission to implement them.

At the C++17 boundary the choice is structural. Use `enum class` for
a closed set with no distinct payloads (strategy, built-in layout,
encoding, scorer). Where payloads differ, use the alternative itself
as the discriminator, e.g. `std::variant<IvfBuild, R4Build>` **or**
no index in the build owner, independently of
`std::variant<IvfQuery, R4Query>` **or** no route in the query plan.
These are type sketches, not new installed names. For an IVF-only
build the query cannot select R4. In R4 the prototype-bank alternative
does not take an FF refinement limit. An installed model reference
must also match the owning descriptor and generation; the variant
alone does not prove that. The same checked stage list can serve:

| Stored instances | Requested work (K = 10) | Validation |
| --- | --- | --- |
| B, INT8; no index | CompactScan, thermometer distance on B → 128, INT8 → K | Admit if coverage and budgets match; no second thermometer row. |
| Same | CompactScan, interval ADC on B → 512, INT8 → K | Same storage, different scorer and budget; never substitute the preceding plan. |
| Same | ANN(IVF), cap 5000 or Exact | Reject: no matching index or original values, respectively. |
| B, PQ side bound to B, fitted IVF | ANN(IVF), cap 5000, interval ADC → 512, PQ → K | Existing index, bounded refinement. Reject a side bound to a different B even at identical width. |

### Publication and federation handoff

The development agent owns the shared context, main sequence, DTO and
physical schema. Search needs **local** predecessor checks, not equality
of a global write transaction ID. Prepare outside the writer. Inside one
write activation, reread the current source identity + incarnation,
revision, allowed transition, membership and model/descriptor stamps,
prior derived slot (including absence/tombstone) and latest containing
block. Rebase against that block. Update the slot, reverse map, required
membership/coverage records and evidence atomically. Reread mandatory
staged rows in the same activation, verify untouched siblings, abort on
any mismatch or exhausted budget. A delete/recreate must change
incarnation. Repeated writes to the same slot may still conflict.

An unrelated eligible insertion need not block an independent patch,
but a stale population witness can **never** seal a complete result.
Require an authoritative current roster or a snapshot plus bounded
delta catch-up and a final verified cut; if not caught up, report
incomplete/unavailable. No liveness guarantee when deltas outrun
processing. No scan of the entire corpus in a foreground transaction.
Pin reads to the matching complete generation. Historical, integrity
audit, repair and restore/epoch renewal are separate paths. Confirm
coverage authority, restore boundary and failure dispositions with
Storage before any integration. See the [earlier counterexamples](#handoff-to-storage--decisions-pending).

For multiple databases, compose selected local retrieval engines,
not a second API hierarchy. Allow explicit scoped lookup of one
configured context. Retain per-space manifest, source revision,
placement, completion and provenance through union and dedup. Compare
like scores only under an identical metric/precision and space.
For heterogeneous spaces require calibrated fusion or RRF, not a
shared vector comparison. Keep candidate workspace ephemeral and
bounded. The federation is not one transaction.

New placement can use explicit, round-robin, tag match, compatible
semantic profile or a host selector (no LLM dependency); validate the
allow-list, permission, context and compatibility. Bind the first
accepted placement to a stable idempotency key. Retry, update and
delete follow its authoritative generation; movement is a separate
operation. A search-time partition router is not a write directory.
