# R4 routing evidence ledger

This ledger is the canonical archive for the 2026-08--2026-09 R4 routing
experiments.  The old PRs were developed as a stacked research tree; they are
not merged here as implementation history.  Their corrected receipts and raw
artifacts remain the authoritative evidence, while this file records the
causal conclusions that should not be rediscovered by another agent.

## How to read this ledger

Each entry states the question, the result, and the architectural consequence.
The cited PR is the historical source.  A result is not a production claim
unless its receipt/audit is explicitly marked as executed and PASS.  The
152-query workload is useful for controlled comparisons, but held-out/native
confirmation is still required before a production decision.

## Causal results

### Topology membership and seed diversity — #385, #386, #389, #410

*Question.* Is the R4 topology itself unable to contain the teacher documents,
or is the loss caused by route ordering and budget allocation?

*Result.* The corrected membership ceiling for the shallow/deep route union is
about `.9961`; the three-seed K1→FF32-max frontier (historically called K1→K16;
see the recovery below) reaches approximately `.993` at `A=8192` and `.9974`
at `A=16384` under the 5k whole-posting budget.  The
best two-seed arm is `.991447` (seeds 2026082701 and 2026082703) at
`A=16384`.  These are quality frontiers,
not latency Pareto points.

*Interpretation.* The topology is not the limiting factor at the target
quality.  Seed diversity is the dominant low-budget lever.  The canonical
replacement for #410 is the clean `r4-k1-seed-pareto` experiment; the old
stacked branch is superseded by that replacement.

### Scheduler and prefix-order limitation — #387, #388

*Question.* Does a better allocation of the existing route prefixes recover
the missing teachers?

*Result.* Prefix-order and fusion controls show that naive equal-consumed-entry
fusion leaves quality below the membership ceiling.  Teacher-leaking upper
bounds can approach the ceiling, but they are diagnostic only and cannot be
used as a serving policy.

*Interpretation.* The remaining gap is primarily route ranking/scheduling, not
raw posting membership.  Do not present the oracle rows as deployable recall.

### Corrected held-out/ranker controls — #391

The held-out and null controls confirm that the observed R4 gain is not an
artifact of a single reused teacher order.  The result is archived as a
corrective control, not a production router.

### Raw and representative geometry — #392, #393, #394

*Question.* Can a compact raw-coordinate or representative-distance surrogate
replace the learned/full route?

*Result.* Raw-coordinate and representative/SPANN-like ordinal geometry do not
provide a deployable ranking.  Representative-max is a useful quality ceiling
(`.999342`) only by evaluating roughly 2.67M representative vectors per query.

*Interpretation.* This is an upper bound and a diagnostic of geometry, not an
acceptable candidate generator.

### K8/K16/K32 and native arithmetic — #395, #397

The K sweep and native arithmetic controls identify K16 as the practical
quality/footprint point.  K8 is a useful lower-cost control; K32 adds work
without a proportional routing benefit.  Native measurements, rather than
Python estimates, are required for the final gate.

### R4 cascade and page proxy — #396, #398, #408

The early K1→THQ cascade and logical page proxy are historical implementation
experiments.  They established the candidate/page accounting vocabulary but
did not constitute a native full-corpus production replay.  Do not merge the
stacked implementation branches as the canonical architecture.

### Exact representative oracle — #399

The exact representative top-R oracle provides a topology upper bound and a
diagnostic for how much quality is available if address selection were perfect.
It does not measure a realizable router and must not be used as serving latency.

### HNSW control — #400

The HNSW control is retained as a negative architecture reference (about
`836 ms/query` and roughly `7.2 GB` for the tested graph).  It is useful to
prevent repeating the mutable graph-store direction, not as a product choice.

### Intermediate native transitions — #401--#404

These PRs document the transition from K1 through K16 and the native coarse
stage.  Their final numbers are retained for lineage; the intermediate
runners are superseded by the corrected native gates.

### Native layout and page amplification — #405, #406, #407

AoSoA32 native scoring is materially faster than the scalar control (about
`7.88/8.38 ms` versus `28.73/32.77 ms` in the measured controls).  Sparse
gather/page amplification remains a storage risk.  The corrected full cascade
reaches approximately `.9974 @ A=16384`; this is the strongest current R4
quality evidence, but it is still a candidate-quality result rather than a
1M native serving benchmark.

## Disposition

The historical PRs above are superseded after this ledger and the clean #410
replacement merge.  Their branches may be archived, but raw receipts and
large source payloads must remain available at the artifact locations recorded
by their original notes.  #407's corrected result is specifically retained as
the frozen input for the #410 replacement and the next native wave.

## Historical artifact recovery at `ef99257a`

The frozen #407/#410 orders survived, but **their historical “K1→K16”
label does not describe the executed fine scorer**. The C++ coarse input
was the mean of at most 16 representatives per address, quantized as
per-dimension signed INT8 and tiled AoSoA32. The fine scorer actually took
the maximum over the **entire up-to-32 FF32 representative list** of each
selected address. FF32 here means up to 32 actual document representatives
chosen by farthest-first maximin cosine; it is not the vector data type
FP32. The native fine store uses biased INT8 coordinate bytes and a
little-endian FP32 per-vector scale. It does not evaluate the older
K8/K32/learned-R0 ranker from the [#269 lineage][r4-269].

The distinction is supported by both source and measurements:

- In [the #407 runner][r4-407-runner], `address_counts` comes directly from
  the representative codec manifest. [The codec materializer][r4-codec]
  takes the first 32 slots of the FF64 representative selection, clipped
  to the actual count. [The native loop][r4-407-native] scores every
  slot up to this count. In contrast, [the K1 mean builder][r4-k1-mean]
  explicitly clips at 16.
- All 912 measured windows (3 seeds × 152 queries × 2 A values) match
  the sum of the FF32 counts over the addresses in the frozen order,
  and none matches the sum clipped at 16. For seed 2026082701, query
  ordinal zero, A=8192, the reported count is 100,743; a K16 cap would
  have yielded 83,250 at those same addresses. #410 reuses these orders;
  it does not rerun or reduce fine scoring.

The route inherited learned **16-bit topology** even though the K1 and
representative-max *query scorer* did not use learned R0. The width
runner applies a frozen seed-specific projection/head, thresholds its
logits at per-scale document medians and assigns one address per document
per seed. The layout builder orders occupied addresses by address ID and
keeps the FF32 representative IDs at the front of each posting, then
appends the other members in stable corpus-ordinal order. The order
files index these dense occupied-address rows, not raw 16-bit bucket IDs.
The scorer keeps A=8192 or 16384 coarse rows per seed; both address
sorts break ties by lower row ordinal. Fusion chooses the highest
current stream head (earlier seed on a tie), deduplicates canonical
document ordinals and retains the whole last posting at the 5000 soft
target. Source recovery did not infer a production hard ceiling.

The read-only [recovery audit][r4-recovery] checks relocated files without
editing their historical path strings or creating a second payload.
The following paths are relative to the project-local `.artifacts`:

| Layer | Result |
|---|---|
| `legacy/r4-k1-aosoa-cascade-raw`, `legacy/r4-k1-seed-pareto-raw` | Corrected #407 native receipt SHA `4bc286df…e0e360`; its 1,216 raw rows SHA `847ec704…5077`. Frozen #410 receipt/raw hashes match the [tracked compact receipt][r4-410-receipt], 2,128 raw rows. Three 29,884,444-byte CR01 files hash-match both receipts; every stream is ordered, finite and unique within its address window. |
| `legacy/r4-k1-simd-layout-raw/materialized` | All three AoSoA32 K1 tables, per-dimension scales and manifest hash-match #407. Occupied row counts: 65,108 / 65,039 / 65,191. |
| `legacy-tmp/semantic-anchor-replay-seed-*.npz`, `legacy/r4-representative-hnsw-control-raw`, `legacy/r4-k1-native-coarse-raw` | Recover representative IDs and offsets from `centroid_documents` / `centroid_offsets`. Counts and offsets match the original codec hashes. The retained K16 FP32 matrix matches SHA `6adf653e…4aee89f182bd6818796e746870bd4315e74` and every one of its 2,104,812 rows matches the corresponding selected FP32 document. Reconstructed all three original FF32 FP32 stores and all three K1 mean tables by SHA-256; also verify the reconstructed INT8 stores against the separate full-occupied-address receipt. The NPZ `centroid_documents` arrays are **representatives**, not full postings. |
| `legacy-tmp/native-ann-confirmation-v1/de-1m/e5`, `legacy/fidelity-heavy-batch-v1/inputs` | SHA-verified DE-1M canonical vectors, IDs and qrels; rechecked the tracked 152→305 mapping by exact query-row bytes. Legacy query, teacher and qrel files match their respective tracked hashes. This proves row lineage, not independent holdout selection or regeneration of the teachers. |
| `legacy/r4-fused-candidate-materialization-raw`, `legacy-tmp/thq-full-scan-v1` | The recovered, hash-bound pre-corrective A=8192 fused file has **760,000** candidate records (5000/query), not the corrected 762,082. All retained IDs are unique per query, all associated THQ codes match the document-ordinal table, and all in-prefix teacher positions, posting visits and posting counts match #410. The missing 2,082 overshoot occurrences contain no teacher in this fixture. This is a frozen-prefix control only. These September files use 144-byte thermometer codes plus three FP32 thresholds per coordinate. They are not the later 96-byte packed-ordinal layout or a top-128 identity: #407 used THQ top-256. |

Aggregate teacher survival over the frozen #410 outputs is 0.992763 at
A=8192 and 0.997368 at A=16384 (three streams, approximately 5k);
these are not measurements of K16-max, fresh qrels, or the #815 route.
The archived full-occupied-address K sweep uses the same representative
codec source but **clips explicitly**: its K16 arm reports 0.990789 at
the 5k target. That is a different scorer window, not a drop-in
replacement for the A-based replay.

At the time of this inventory **live replay remained open**; see the
[superseding bounded replay](#live-replay-and-matched-routing-frontier-2026-12-20). The checked local
legacy roots and evidence inventory did not yield the original layout
manifest `95886a3b62eb0c2fc9182b721e94a252097395edc34d7604f7d11872bb5c039c`,
or the per-seed `occupied.u32le`, `address-offsets.u32le`,
`address-counts.u32le`, and `physical-to-document.i32le` for the
complete ordered postings. The latter counts/offsets are **membership**
extents, different from the recovered **representative** extents. Nor
did this pass locate the corresponding frozen width-16 heads, per-scale
threshold receipts and million-row assignments from which to regenerate
that topology. The original #407 THQ fixture manifest
`f58e074e481dc910ca7b12b35bc27dc51097640704fb2b0c749018bcf2edd57b`
and the whole-posting A=8192 fused output are not the earlier retained
THQ/5k-prefix files. The [fidelity artifact manifest][r4-fidelity] and
the small later codec/fresh-quality releases are separate evidence.

Next gate: find the hash-bound layout/assignment bundle, compare the
complete ordered postings for each seed and rerun address scoring and
fusion against the CR01 and whole-posting receipts. If the historical
topology cannot be recovered, port the documented builder under a new
model/generation identity and qualify it against the frozen outputs;
do not label a replacement topology, including RP-sign5, as a replay.
The exact historical query bytes and A=8192 fused prefix can be used
now as a downstream diagnostic without claiming historical live
routing, fresh quality, or product integration. No training, activation,
or product storage changes were made in this recovery.

```powershell
python -B tools/agent-memory-bench/audit-r4-historical-recovery.py --artifacts <project-artifact-root>
```

The command requires Python 3.11+ and NumPy; it emits the [small JSON
receipt][r4-local-receipt] to stdout. All large inputs are opened read-only.
No application benchmark, ANN graph build, or source re-embedding is
performed.

[r4-269]: https://github.com/LimiNode/agent-memory-cpp/pull/269
[r4-407-runner]: https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/run-r4-k1-aosoa-cascade.py#L133-L147
[r4-407-native]: https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/neuroute_r4_k1_coarse_refine.cpp#L215-L241
[r4-codec]: https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/materialize-neuroute-r4-representative-codec.py#L84-L104
[r4-k1-mean]: https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/materialize-r4-mean-coarse.py#L47-L69
[r4-recovery]: ../../tools/agent-memory-bench/audit-r4-historical-recovery.py
[r4-410-receipt]: 2026-09-15-r4-k1-seed-pareto.receipt.json
[r4-local-receipt]: r4-historical-recovery.receipt.json
[r4-fidelity]: 2026-09-29-fidelity-artifact-manifest.json

## Live replay and matched routing frontier (2026-12-20)

**Question.** Could the original topology, K8 gain and #407/#410 order
be recovered from actual inputs, and does that explain the much smaller
modern candidate budget? This supersedes the earlier missing-input status
without changing the historical [read-only inventory][r4-local-receipt].
It is measured component evidence, not independent product qualification.
See the [source and artifact pins](r4-live-replay.receipt.json) and
[continuity audit](2026-12-18-search-continuity-audit.md).

### What was recovered

#203 assigned documents before queries arrived. #217, #221, #222 and #223
concern scheduling, not those document assignments. The [#228 bank](2026-08-29-neuroute-address-multi-prototype-frontier.md)
starts with the normalized address mean and then selects up to seven
distinct members greedily minimizing maximum cosine to the prefix,
breaking ties by corpus position. #239's actual-document family instead
starts at the document nearest the centroid. [#267](2026-09-02-neuroute-local-k8-historical-replay.md)
re-ranked **1,024 addresses** with local K8 before INT8 K32/R0, Hamming768
and ADC64; its own configuration-trained bit schedulers are not #203.
Its downstream chain was **not** regenerated here. The [original scheduling
heads](#original-schedulers-separate-from-document-assignment) have now
been recovered. That does not turn #267's 76-query reconstructions into
those original models. #407/#410 do not use that chain.

The original width-16 heads, per-scale thresholds and assignments were
in the ignored width experiment directory, outside the initial inventory.
**Original** and **refit** are different files. The refit used the stock
[#203 width runner](../../tools/agent-memory-bench/run-neuroute-width-scale-budget.py)
and [raw-Euclidean treatment](../../tools/agent-memory-bench/run-neuroute-training-sanity.py)
on the V3 DE-25k source. Train/configuration/internal = 153/76/76; the
152 queries are the latter two partitions in order, not a fresh test.
Seeds 2026082701..03, 384→96→64→16 ReLU hidden layers, no batch norm.
Fit unnormalized latent distances to
`0.6 sqrt(16/384) sqrt(max(2-2cos,0))` by squared error for document
and query-document positives, with variance/covariance regularization.
Remine four source-distant documents from 32 latent neighbors at epochs
20/40/60, not query negatives. AdamW 80 epochs, fixed 0.001, decay
0.0001, batches 512 documents / 128 queries, 18 Torch threads.
Threshold document logits at per-corpus medians, independently per seed.

**Algorithmic replay:** all learned arrays match byte-for-byte, all nine
mining hashes match, and model metadata agrees except elapsed time.
All 3,000,000 DE-1M addresses and 75,000 DE-25k assignments agree.
Training with the *transfer* DE-25k rather than V3 training matrix is a
real negative control. Despite matching IDs and maximum coordinate change
about 1.01e-7, 24,988/25,000 and 999,634/1M assignments change for the
first seed. This measures sensitivity, not a relevance loss.

**K8:** 454,322 / 446,322 / 457,455 active prototypes agree with the
archived banks. The weighted fraction of teacher documents whose address
is selected (weights 1/log2(rank+1), one-based) reproduces the #228
internal mean over three seeds: K1 .636367/.799552 and K8
**.834553/.924665** at 256/1,024 addresses. This is not Top-10 recall.

**Exact live evidence, bounded:** rebuilt the postings, the first-16 mean,
AoSoA32, FF32 INT8 stores and scales; ran the [#407 executable source][r4-407-native]
and fused whole postings rather than reading a saved order as input.
All three CR01 hashes match; FF8/16 clipping also gives the same orders
between original and refit (nine comparisons; only FF32 has the external
#407 anchor). All 2,128 one/two/three-seed work, teacher address and
rank rows match #410. Stable tail, boundary ties, duplicate IDs and a
short stream are checked independently.

| Refined per seed | Occurrences | Hits / 1,520 | Independent anchor |
| ---: | ---: | ---: | --- |
| 8,192 | 762,082 | 1,509 | 760,000 early prefix IDs **and** complete later canonical ID/96 B stream, including 2,082 overshoot rows |
| 16,384 | 762,100 | 1,516 | Orders, work and teacher ranks; no second full ID stream |

The regenerated archives for both runs agree, SHA-256
`94c1c40d12bd9c2291f6375993c0b82fb4f43c25f1d3d670b8f7d58033d3db93`.
This does not recover the original layout manifest or assert a fresh
teacher, hardware equivalence or availability of every scheduler.
Changing **only** the A8192 FF32 soft target from 5,000 to 512 reduces
the mean pool from 5,013.7 to 528.9, hits from 1,509 to 1,436, and nDCG
from .65420 to .64715. It does not recreate ArguAna.

### Original schedulers: separate from document assignment

The earlier inventory missed three archived runs. Their **next** Git
contracts pin both results and evidence: listwise pins #217, decomposition
pins #221, sequential-oracle pins #223. Checked those hashes, the six
declared source hashes per run, the models and metadata. Ran the original
evaluation code on DE-25k, DE-100k and DE-1M. Required equality of complete
dataset objects and decisions, including per-query requested addresses,
postings, Hamming768, ADC64, exact Top-10 digests and metrics. The frozen
logits used by the first two evaluators remain inputs after their historical
tolerance check; this is **not** retraining those scheduling heads.

| Evaluation | Checkpoints verified / used | Partition | Scale × width × seed × policy/budget rows | Query rows |
| --- | ---: | --- | ---: | ---: |
| #217 task-aware, 14 and 16 bits | 12 / 12 | configuration | 180 | 13,680 |
| #221 listwise, 16 bits | 6 / 6 | configuration | 36 | 2,736 |
| #223 direct address, 16 bits | 30 / 6 | internal | 27 | 2,052 |

The 18,468 rows reuse 76 queries per partition, not 18,468 independent
queries. None of the three decisions licenses production selection.
#222 analyzed scheduling losses rather than fitting a new encoder. #223
kept the document topology fixed and trained a query MLP and a 65,536 ×
64 table, not a document assignment network. The nested training pools
start with 153 DE queries, then add up to 7,988 MIRACL training queries
(ES/FR/RU); supervision is from an exact E5 Top-100, not new human grades.
The selected direct-ID sizes were 8,141 for all seeds, centroid-initialized
sizes 8,141 / 153 / 153. These were selected at the original 25k calibration,
not for the K8 comparison below. No re-embedding or new model selection
is claimed. Three swapped archive roots and five single-stage last-query
digest mutations were refused locally.

In #223 itself at 1M and 2,048 probes per seed, the mean across 3 ×
76 internal rows is below. This is the archived **single-seed** cascade,
not a matched candidate budget:

| Scheduler | Candidates | Raw teacher | Hamming768 | ADC64 | Exact64 nDCG@10 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Occupied logit | 31,585 | .73640 | .72368 | .70482 | .58985 |
| Direct ID | 35,727 | .72632 | .70965 | .69737 | .63155 |
| Centroid-initialized ID | 43,698 | .69123 | .67675 | .66930 | .67535 |

A higher judged nDCG did not imply better imitation of E5. The latter
two rows also spent **more**, not fewer, candidates. #217 licensed
a native follow-up only; #221 did not and #223 did not license a sequential
follow-up.

### Recovered schedulers before K8: new diagnostic

This is **not** a rerun of #267's downstream cascade. Use the same 8,192
occupied-address budget for all preselectors, re-rank to 1,024 by the exact
K8 maximum, then apply #410's stable three-seed union and a **hard** prefix
of 528 or 5,000 before FP32. Global K8 skips preselection. Reuse global
per-address maxima for this quality-only test; check the centroid result
against actual local gathers. No local-scan time is inferred. The ridge
control uses #267's inverse-log formula on the first 76 K8 orders with
complete boundary ties, not the original shortlist bytes. The table shows
**internal 76** only. The address fraction refers to the global 1,024 per
seed; hits are out of 760 after union and ranking.

| Preselector | K8 overlap | Hits 528 | Hits 5,000 | nDCG / MRR at 5,000 |
| --- | ---: | ---: | ---: | ---: |
| `global` | 1.0 | 438 | 666 | 0.64744 / 0.67447 |
| `ridge76` | 0.83646 | 415 | 639 | 0.63892 / 0.67055 |
| `occupied` | 0.84955 | 441 | 661 | 0.64755 / 0.6747 |
| `anchored_reachability` | 0.80338 | 428 | 652 | 0.64697 / 0.67392 |
| `listwise_gain` | 0.85419 | 440 | 660 | 0.64515 / 0.67361 |
| `cascade_aware` | 0.84431 | 440 | 661 | 0.64755 / 0.6747 |
| `direct_id-153` | 0.29497 | 330 | 460 | 0.56977 / 0.6589 |
| `direct_id-8141` | 0.72386 | 429 | 648 | 0.62409 / 0.66154 |
| `centroid_initialized_id-153` | 0.36673 | 453 | 627 | 0.66489 / 0.69201 |
| `centroid_initialized_id-8141` | 0.31281 | 450 | 621 | 0.64449 / 0.67196 |
| `selected_centroid_id` | 0.34806 | 453 | 635 | 0.66242 / 0.69201 |
| `centroid` | 0.99931 | 440 | 666 | 0.64744 / 0.67447 |

All 152 query-level hit, nDCG and MRR triples for both controls at both
prefixes match the separately measured frontier. The 20-arm archive
also retains intermediate training sizes (512, 2,048, 4,096) and penalty
controls. `selected_centroid_id` uses #223's actual sizes per seed. At
5,000 on internal it loses 31 teacher hits against global K8 yet raises
mean nDCG by .01498. There were 13 improvements, 6 losses (2 drops of at
least .1, worst −.23720), and 57 unchanged. The centroid-only preselector
matches global K8 nDCG on all 76 at that budget. More multilingual training
helped direct ID here but was not a monotone win for centroid initialization.
Neither this post hoc grid nor the historical calibration is an untouched
test or a license to promote a learned route.

### Matched cost controls

All rows below gather FP32 documents and rank by dot then external ID.
Exact rescoring of the million rows recovers every teacher rank. IVF
here means a single spherical k-means index, 2,048 cells, 81,920 corpus
samples, seed 20261220, 12 iterations and stable within-cell ordinals.
It is neither the calibrated prototype-IVF nor the audit18 surrogate.
All other arms combine three seeds using the same deduplication and
posting order. Bank8 scans the actual #228 bank, not FF8. Nested
K1→K8/16 gathers the prefixes of 8,192 normalized-mean selections;
its scoring includes the mean again. All hard windows truncate **after**
merging the last posting. The soft historical route does not truncate.

| Route | Hard 528 hits | Hard 5k hits (internal /760) | nDCG / MRR at 5k | Route dots k | Model MiB | Serial p50/p95 ms |
| --- | ---: | ---: | --- | ---: | ---: | --- |
| Exact, no cut | — | 1,520 (760) | .65403 / .67784 | 1,000 full | 0 | 157 / 165 |
| IVF2048 | 487 | 1,045 (521) | .56646 / .63254 | 2.0 | 3 | 8.6 / 11.8 |
| Bank1 | 567 | 1,109 (577) | .57032 / .64075 | 195.3 | 286 | 47 / 51 |
| Bank8 | 828 | 1,270 (666) | .62151 / .65837 | 1,358.1 | 1,989 | 246 / 263 |
| Nested K8 | 830 | 1,269 (666) | .62151 / .65837 | 385.6 | 2,276 | 233 / 249 |
| Nested K16 | 849 | 1,290 (677) | .63058 / .66440 | 511.9 | 3,369 | 344 / 366 |
| FF8 A8192 | 1,321 | 1,384 (691) | .62775 / .65217 | 357.6 | 574 | 134 / 146 |
| FF16 A8192 | 1,471 | 1,495 (746) | .65445 / .67850 | 435.9 | 850 | 164 / 174 |
| FF32 A8192 | 1,439 | 1,509 (752) | .65420 / .67784 | 484.9 | 1,058 | 198 / 216 |
| FF16 A16384 | **1,477** | 1,501 (750) | .65419 / .67850 | 694.0 | 850 | 286 / 300 |
| FF32 A16384 | 1,437 | **1,516** (757) | .65420 / .67784 | 800.3 | 1,058 | 353 / 370 |

**Quality target.** First *tested hard prefix* meeting 1,444 / 1,490 /
1,505 of 1,520; entries are candidates (serial p50 ms), not tuned optima.

| Route | ≥95% | ≥98% | ≥99% |
| --- | ---: | ---: | ---: |
| IVF2048 | 131,072 (186) | 262,144 (376) | 393,216 (613) |
| FF8 A16384 | 16,384 (243) | — | — |
| FF16 A8192 | 512 (154) | 2,048 (158) | — |
| FF16 A16384 | 512 (276) | 1,024 (277) | 16,384 (309) |
| FF32 A8192 | 1,024 (191) | 1,024 (191) | 2,048 (192) |
| FF32 A16384 | 1,024 (345) | 1,024 (345) | 1,024 (345) |

Bank1/8, both nested arms and FF8 A8192 miss 95% through 16,384.
For IVF the retrospective teacher-position crossings are 88,530 /
217,841 / 288,858. The extensions are **post hoc**, not blind tests.
At a common median-time ceiling of 100 ms the best measured hit count
is IVF at 65,536 (1,413); at 160 ms FF16 A8192 at 2,048 reaches 1,492,
but exact already fits at 157.2 ms. At 200 ms FF32 A8192 at 5k reaches
1,509, still below exact. These are discrete ceilings, not interpolated
matches or proof of a faster production index.

**Equal logical work.** Give IVF the same per-query number of 384-D
dot slots as route plus 5,000 finals, spending 2,048 on its centroids.
Locate teacher IDs in that exact ordered prefix without timing hypothetical
scores. Positions reproduce all thirteen measured IVF cuts. At FF16
A8192's average 440,886 slots, IVF can reach 1,511 vs 1,495. At FF32
A8192's 489,916 it can reach 1,513 vs 1,509 (9 queries better, 5 worse);
at FF32 A16384's 805,251, 1,519 vs 1,516. Bank8 alone exceeds exhaustive
work. This **is not** equal bytes, cycles or wall time. One integer
representative dot is not one random FP32 document fetch.

**Equal final read budget.** Resident routes, six rotated arms × 152
queries, sorted distinct 4 KiB aligned synchronous Windows reads
(`FILE_FLAG_NO_BUFFERING`) from the original flat FP32 file. Stop before
a row would exceed 1,024 pages (actual 1,023–1,024); every byte gathered
was checked. Across 912 windows: 3,824,373,760 returned bytes.
IVF / bank8 / nested8 / nested16 / FF16 / FF32 at A8192 where applicable:
865 / 828 / 828 / 828 / 826 / 826 mean rows, **586 / 931 / 929 / 954 /
1,484 / 1,501** hits. The original loop measured p50 208–210 ms,
p95 222–225 ms. Because the read helper changed before publication,
repeated this control with the committed script: all 912 windows matched
on hits, quality, bytes, pages and rows; p50 197–199 ms, p95 207–219 ms.
Both receipts are retained; elapsed time is not a parity invariant.
Excludes route I/O, sorting and reranking. OS requests, not attributable
device-cache misses, flash reads or MDBX latency.

**Time and space limits.** One local Xeon E5-2696 v3 Windows host,
single-query CPU screen, BLAS limited to one thread for evaluation.
FF uses the pinned C++17 AVX2 coarse + INT8 fine runner (one measured
pass, both depths). Times sum the per-query seed/stage walls, including
Python stable posting fusion, gather, NumPy final scan and tie handling,
not loading, fitting, qrels, diagnostics or output. The other routes
use NumPy. No native per-query CPU counter was available. Refit-run
child process CPU for all three seeds including warmup, loads, both
depths and output: 89.03 / 119.14 / 139.13 s for FF8/16/32. Do not divide
these by 152 for latency. Mean measured CPU at 5k for IVF / bank1 /
bank8 / nested8 / nested16 was 9 / 47 / 247 / 232 / 346 ms. Exact
p50 CPU 156 ms. Not a controlled machine or CI timing gate.

Model counts exclude the common 1,536,000,000 B final store, IDs,
offsets, working space and posting tables (~3.8 MiB IVF, ~12.9 MiB
three streams without occupied IDs). FF8/16 charge addressed prefixes;
the diagnostic actually holds the FF32 file. Nested keeps a separate
coarse bank and gathers selected vectors. The final FP32 gather alone
uses 1,536 × K bytes before sorting temporaries. Example A8192 FF32
soft 5k: 264 postings / 5,308 entries / 5,014 unique per query. Repeated
IDs cost visits. Page counts in the grid are logical; process read bytes
and faults are not the separate direct-read experiment.

### Reproduce the bounded result

Use the original offline archives above plus the #203 width experiment
directory (models, result, evidence, manifest and assignments), V3 DE-25k
training root and training-sanity result. The package does not contain
corpus bytes or weights. Python 3.14.3 / Torch 2.12 CPU for refit;
Python 3.11 / NumPy 2.4.6, threadpoolctl, psutil, Faiss CPU 1.15 for
evaluation. Build `neuroute_r4_k1_coarse_refine.cpp` from #407 with
GNU 15.2, nlohmann/json headers, `-std=c++17 -O3 -mavx2 -ffp-contract=off
-DAGENT_MEMORY_NEUROUTE_K1_AOSOA_HAS_AVX2=1`. Do not replace it by the
modern screen. From [the bench folder](../../tools/agent-memory-bench/)
with absolute paths and fresh outputs:

```text
py -3.14 retrain-neuroute-k8.py --v3 V --training-result S --out T
python measure-neuroute-k8.py --artifacts A --width W --trained T --out K
python replay-neuroute-r4-live.py --artifacts A --width W --native EXE --out R
python replay-neuroute-r4-live.py --artifacts A --width W --native EXE --out R --clipped
python verify-neuroute-r4-live.py --artifacts A --width W --native EXE --run R
```

Repeat the last three with a separate run directory `T2` and
`--trained T`. For existing outputs use `--check-existing` on training
or `--check-only` on verification. The recorded refits came from direct
stock `train_models` with widths=[16], all three seeds, then the wrapper's
read-only check. The wrong-data fit adds `--seeds 2026082701 --control-scale
A/legacy-tmp/native-ann-confirmation-v1` to that check.

```text
python check-neuroute-replay.py R T2 K
python measure-neuroute-frontier.py --artifacts A --run R --k8 K --out F --prepare
python measure-neuroute-frontier.py --artifacts A --run R --k8 K --out F --nested
python measure-neuroute-frontier.py --artifacts A --run R --k8 K --out F
```

Then append, in separate invocations of the last command, `--deep-ivf`,
`--deep-ivf tail`, `--paired`. Windows direct-read control:
`python measure-neuroute-pages.py --artifacts A --run T2 --out F --receipt FILE`.
R and T2 correspond to `native-live` and `retrained-live` in the pins.
The grid stores per-query hits, nDCG, MRR, actual pool, visits, entries,
route dots, final pages, total dots, route/fusion/gather/final wall and
CPU in that order. Timing, ZIP, checkpoint metadata and binary hashes
identify the recorded runs; compare arrays, ranks and work across rebuilds,
not elapsed values. The recorded grid predates additional CLI options and
overwrite checks. Keep deployment decisions separate from these diagnostics.

For the recovered scheduler experiments, use complete archived roots
`P` (#217), `L` (#221), `N` (#223), with `result.json`, `evidence.json` and
the original `heads/` or `models/`, plus **both** width 14 and width 16
originals in W. X contains `native-live` (R) and `frontier` (F) from above.
The scheduler check uses original evaluators; the K8 comparison verifies
the order and teacher arrays without depending on timing or container dates.

```text
py -3.14 replay-neuroute-schedulers.py --width W --split V/v3-result/result.json --scales A/legacy-tmp/native-ann-confirmation-v1 --task P --listwise L --nonlinear N --out FILE
python measure-neuroute-scheduler-k8.py --width W --artifacts A --replay X --task P --listwise L --nonlinear N --out DIR
```


## Next-wave gate

Only after this ledger and the clean #410 replacement are merged should the
project start the native/full-corpus wave: 1M direct-ID tables, the four native
INT8/THQ arms, shared document-major K16, full-corpus THQ Flow, asymmetric R4
budgets, persistent posting layouts, held-out confirmation, and optional
independently decodable compression controls.  The protocol is recorded in
`2026-09-15-next-native-research-plan.md`.
