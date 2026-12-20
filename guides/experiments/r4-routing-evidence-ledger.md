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

## 2026-12-14: prospective recomposition screen (before ranking)

Separate development and reporting from #407/#410 and the 152/305
previously exposed DE queries. No tuning on this screen. New query IDs:

- Cranfield 1400, all 225 query **positions** 1..225 (not the sparse
  internal .I identifiers). Test every query; binary relevance for grades
  1 through 4 only. Do not rank the grades: the archive readme and external
  adapters disagree on direction. Exclude the -1 source document from all
  methods and teachers per query. No synthetic negatives.
- BEIR ArguAna all test.tsv IDs, lexicographically sorted, match exact
  string identifiers; score >0 relevant. Suppress self by ID in every arm.
  A separate, nonconfirmatory cue-free discovery cross-check may use these
  same queries. No claim of independent replication across those uses.

Frozen files (SHA-256):

- [cran.tar.gz](https://ir.dcs.gla.ac.uk/resources/test_collections/cran/cran.tar.gz) `8c48a8412e4a7e6e0dd5af99c959f8d75fdf88135602adc1a56aa22770652d64`
- [arg-corpus.parquet](https://huggingface.co/datasets/BeIR/arguana/resolve/9bcf8fc0320c4e3860e25b8b85fa205fcdd7078f/corpus/corpus-00000-of-00001.parquet) `18eedd19306ea9adbf83110d74a844dc9501a1bf084def48bfa5a8eab5600b86`
- [arg-queries.parquet](https://huggingface.co/datasets/BeIR/arguana/resolve/9bcf8fc0320c4e3860e25b8b85fa205fcdd7078f/queries/queries-00000-of-00001.parquet) `6c08bf568afae82e10b5e93dcd6b589d55be1d2242c1ead8e5244608c6a1a1e7`
- [arg-qrels.tsv](https://huggingface.co/datasets/BeIR/arguana-qrels/resolve/ae5468c6f1c198109a8af5f0d4dc58bd18b6fea7/test.tsv) `0c47b481fa8b47fb9ca5e74bc8a017bdea14518c0e4a5d21345291180b3aca76`

Frozen encoder: local intfloat/multilingual-e5-small
614241f622f53c4eeff9890bdc4f31cfecc418b3, FP32 CPU, attention-mask mean
pooling then L2 normalization, passage: title + text, query: text,
max 512 tokens. Use fixed DE training thresholds and TQ/PQ8 model from
the historical serving receipt (ceaa7ed3, 5b479224 payload); LSQ32 from
its frozen candidate-local model. Report any missing model rather than
refitting on test queries. Routing may use unlabeled corpus vectors only.

Ranking order: descending finite scores (ascending interval costs), then
ascending corpus ordinal. FP32 exhaustive vectors with binary64 reductions
are the teacher; ignore nonfinite inputs by refusing the run. Report
macro binary nDCG@10 under standard unjudged-as-zero evaluation, hit/recall
and teacher top-10 survival, worst single-query loss. Reject duplicate
judgments, missing IDs and empty relevant sets. No exclusion based on
outcomes. Report stage timing distributions separately from storage.

Budgets: K=10, 512 unique soft target plus whole final posting, hard 1024
unique, 4096 posting visits. Direct and THQ byte LUT 64/128/256 reranks,
standalone exhaustive compact controls. R4 three streams in seed order
2026082701..03, eight bits on these small corpora, top 64 coarse per
stream then K16-max / FF32-max. PR-IVF: 64 cells, nearest-first up to 32
cells. Hybrid: RRF k=60 over top 100 BM25 and dense, IDs deduplicated.
BM25 family uses k1=1.2, b=0.75, plus delta 1, L delta 0.5, field
weights title 2, body 1, no tuning. Incremental comparison uses the same
parameters, staged changes and matched live populations.

Prospective screening thresholds per corpus: mean nDCG@10 drop <=0.01
versus FP32, mean routed teacher survival >=0.95 before final scoring,
worst query nDCG loss <=0.25, zero authority/identity errors. Any failure
is a HOLD; an unmeasured gate is not a pass. No retrospective selection of
a passing subpopulation. These are engineering screens, not release
approval or claims of independence from encoder pretraining.

**Input-only amendment before any ranking**: 5 of 1406 ArguAna test
documents referenced in test.tsv are absent. Confirmed in both the
above BEIR revision and [MTEB mirror](https://huggingface.co/datasets/mteb/arguana/resolve/6c1bcf74b13dfd823aff056b79d4d93e702f19c7/corpus.jsonl)
(SHA-256 c5cb4da0f464e93f19577bf4cfb18e9833c3725da12631eb53554628013b0aa9).
Freeze all 1401 evaluable IDs and report 5 separately as incomplete
qrels, not zero scores. The [input validator](../../tools/agent-memory-bench/r4_screen_inputs.py)
enumerates exactly the five rejected IDs and rejects any drift. No
full-set qualification. The original source server timed out.

### Input-only and build clarification (before dense evaluation)

The original Cranfield archive really contains empty title AND text at
IDs 471 and 995. The latter is relevant to query 125. ArguAna ordinal
7735 is punctuation-only. Preserve their original ordinals, N, judgments
and encoder input (including prefix); no fake lexical token or hit. This
is a scorer screen, not proof that an empty original can be published.
The lexical preflight found these before completion; keep the two failed
attempts as scheduling diagnostics, not performance results.

Use the historical 384→96→64→bits raw-Euclidean mined-pairs trainer and
all 80 epochs, with a new **document-only** training population: pseudo
queries are every sixteenth document, positive neighbors exclude self;
no test queries or labels enter training. Quantize at a one-time median
for the initial population and retain it across incremental changes.
Reuse the historical centroid-first, farthest-first 32 actual-document
selection, representative prefix then ascending remaining ordinal,
un-normalized FP32 K16 prefix mean and three per-seed streams. Evaluate
on 8-bit addresses and retain a separate 16-bit layout builder smoke test.
This is not the lost German training split or the missing layout.

### Incremental screen, before mutation results

Read the first 6,505 ArguAna documents as the immutable initial snapshot;
ingest the remaining 2,169 rows in order. Interleave one replacement per
four insertions and one tombstone per eight. For replacements use a
deterministic normalized interpolation with the arriving document and
update that unit's source identity. These operations are **synthetic**;
there is no relevance assumption for changed text. Use fixed query
positions 0..63, suppress self, and compare against a fresh exhaustive
teacher for each live population. No tuning on this subset.

Keep the separately trained prefix models, thresholds, codebooks and
space frozen. Compare immediate flat delta, dirty-cell rebuild, bounded
reservoir, IVF mean movement with unchanged assignments and a small
split/merge/reassignment control. Flush after 256 events; a failed write
must not reserve a visible ordinal or partially publish a replacement.
Preserve the previous generation until a complete replacement is ready;
separate base, newest revision and tombstone. Deleted representatives
must neither contribute to mean-K16 nor enter FF32 scoring. A drift
comparison at the end rebuilds routing from the full live population
while preserving independently encoded document bytes. Distinguish cold
flat lookup from the cut-over experiment. Measure model assignment, event
commit, visibility, touched rows, maintenance, concurrency and recovery
separately. This is a private lifecycle reference, not a new AM format.

### Archive result and new identity

The [inventory](../../tools/agent-memory-bench/audit_r4_layout_archives.py)
of accessible local artifacts found 2,660 NPZ, 79 ZIP and 3 tar archives,
2,664 nested containers, 61,308 member entries and 414 manifests. The
three mentions of the desired SHA-256 are **references**, not its preimage.
The only three assignment arrays are residual IVF controls (nlist 1024,
4096 and smoke). No original width-16 per-document assignment vectors or
their matching ordered tails, inverse permutation and complete manifest
were recovered. The broken legacy DE payload junction was skipped; this
is a scoped negative result, not a proof of global loss. The inventory
digest is c4fcc31e9d29fc10d461389d1c4d1d7aafbf67d10a7406b4ad2c7b18d197329a.
Training below uses the new identity **R4-E5-doc16-w8-3s-FF32-v1**.
Neither a centroid_documents table nor the small w16 smoke supplies
the missing layout. Learned K8/K32/R0, historical thermometer THQ256
and later packed THQ128 remain distinct archived controls, NOT_RUN here.
A depth-256 cut of these packed bytes is **not** a thermometer replay.

### Matched native screen — 2026-12-14

**HOLD for compact-only selection.** On the two reporting populations
the only rows clearing the predeclared *quality* thresholds together are
the FP32 teacher, exhaustive THQ byte LUT → 256 → FP32 and the new
three-stream spherical-IVF surrogate → FP32. That surrogate is not
historical R4. These are exploratory screens across many correlated
configurations, not a held-out confirmation of a selected winner. No
promotion or default follows. A fully compact route must still meet the
same tail gate or return an explicitly different approximate profile.

C = 225 Cranfield queries; A = 1,401 evaluable ArguAna queries. Results
below are from live query routing in the [private C++17 runner](../../tools/r4-composition-screen/main.cpp).
Input files contain partitions, not query answers. The only per-query
routing inputs beyond query vectors are prespecified excluded IDs.
Routes see global corpus statistics, like an unfiltered index. Excluded
IDs can belong to the static representative/training population but
cannot be returned. This is **not** per-principal filtering or Product
authority. No canonical binding, CAS, authentication or T1 read is timed.

#### Where teachers disappear

For an occupied learned address, the first 16 actual ranked representatives
give one **unnormalized mean**; the fine stage maximizes over up to 32 actual
documents. "K1" here means one synthetic vector, not the top document.
Only the prefix changes for k8/k16. all16 skips the coarse cut entirely.
ivf uses one 64-cell spherical Lloyd partition and orders by centroid,
r4_ivf uses three separately seeded 256-cell Lloyd partitions with R4
representatives, rp5 three five-plane sign partitions. All start with
numeric ordinals. Never stop halfway through a posting to report success.

Coarse survival = fraction of teacher top ten in all selected cells,
a diagnostic full-membership walk excluded from latency. Gathered survival
is after fine ordering, fusion, duplicate removal and the budget, before
any final compression. qrel recall is the fraction of labeled positives
in that gathered set. Refusals count as empty results. Timings are
p50/p95/p99, not confidence intervals. one/two reuse *all three* computed
streams to isolate fusion; the ceiling only counts the enabled streams,
and the time must not be interpreted as a cheaper one/two-model search.

| Route | C: survival | A: coarse → gathered | A: qrel recall | A: mean visits / unique | A: route µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| ivf | 0.9560 | 0.9934 → 0.8070 | 0.8280 | 603.3 / 602.5 | 111/141/175 |
| r4 | 0.9947 | 0.9792 → 0.9367 | 0.8373 | 593.6 / 528.0 | 3330/3691/4152 |
| one | 0.8458 | 0.8125 → 0.7717 | 0.7031 | 531.8 / 531.0 | 3322/3688/4128 |
| two | 0.9698 | 0.9485 → 0.9196 | 0.8194 | 572.4 / 528.7 | 3320/3678/4128 |
| round | 0.9947 | 0.9792 → 0.9330 | 0.8351 | 592.6 / 527.4 | 3319/3669/4126 |
| ordinal | 0.9947 | 0.9792 → 0.9367 | 0.8373 | 593.6 / 528.0 | 3345/3699/4151 |
| k8 | 0.9947 | 0.9792 → 0.7511 | 0.7359 | 579.0 / 527.6 | 1298/1519/1779 |
| k16 | 0.9947 | 0.9792 → 0.8692 | 0.8080 | 581.8 / 527.0 | 2172/2471/2745 |
| all16 | 1.0000 | 1.0000 → 0.9042 | 0.8244 | 579.6 / 527.6 | 6834/7847/9018 |
| rp5 | 0.5809 | 1.0000 → 0.1201 | 0.1363 | 773.1 / 407.8 | 953/1115/1327 |
| r4_ivf | 0.9978 | 0.9965 → 0.9852 | 0.9929 | 808.4 / 532.0 | 2903/3262/3688 |
| int4 | 0.9916 | 0.9719 → 0.8754 | 0.8323 | 591.1 / 527.4 | 5639/6258/7983 |
| int5 | 0.9938 | 0.9764 → 0.9096 | 0.8251 | 593.2 / 527.7 | 6018/6666/7829 |
| int6 | 0.9933 | 0.9784 → 0.9255 | 0.8373 | 593.4 / 527.9 | 6228/6910/8500 |
| power5 | 0.9920 | 0.9784 → 0.9085 | 0.8258 | 593.2 / 527.9 | 6005/6757/8070 |
| mu5 | 0.9929 | 0.9752 → 0.8958 | 0.8337 | 591.7 / 527.0 | 6015/6766/7976 |
| r4int8 | 0.9942 | 0.9789 → 0.9338 | 0.8380 | 593.3 / 527.6 | 3188/3641/4301 |
| cos8 | 0.9960 | 0.9889 → 0.9314 | 0.8280 | 594.0 / 527.7 | 3261/3616/4352 |
| thq | 0.9880 | 0.9841 → 0.8445 | 0.8123 | 593.4 / 528.5 | 774/931/1205 |
| thq_dense | 0.9880 | 0.9841 → 0.8445 | 0.8123 | 593.4 / 528.5 | 579/670/898 |
| thq_hot | 0.9880 | 0.9841 → 0.8445 | 0.8123 | 593.4 / 528.5 | 655/789/1009 |
| tq | 0.9853 | 0.9709 → 0.8343 | 0.7944 | 590.8 / 528.2 | 1837/2173/3050 |
| pq | 0.9893 | 0.9723 → 0.8463 | 0.7959 | 590.2 / 527.7 | 1791/2113/3119 |
| lsq | 0.9818 | 0.9665 → 0.8297 | 0.7966 | 587.2 / 527.7 | 1582/1906/2872 |
| pq_cos | 0.9951 | 0.9868 → 0.8972 | 0.8244 | 593.4 / 527.7 | 1786/2143/2803 |
| coarse_thq | 0.9929 | 0.9841 → 0.9349 | 0.8294 | 594.0 / 527.9 | 3044/3446/4065 |
| fine_thq | 0.9938 | 0.9792 → 0.8474 | 0.8123 | 592.1 / 527.8 | 1072/1213/1488 |
| coarse_pq | 0.9898 | 0.9723 → 0.9354 | 0.8273 | 592.8 / 527.6 | 2909/3384/4151 |
| fine_pq | 0.9947 | 0.9792 → 0.8456 | 0.8023 | 590.8 / 527.9 | 1908/2246/2750 |
| fine_pq16 | 0.9947 | 0.9792 → 0.8186 | 0.7566 | 578.4 / 527.1 | 1344/1586/2056 |

- On A, the FP32 K1 cut loses 2.08 points; fine ranking and gathering
  lose another 4.25. Adding the second seed buys 14.79 points and the
  third buys 1.71 (fixed seed order, not best-seed selection). Round-robin
  is slightly worse. Reordering *within* a whole posting leaves the set
  unchanged. The mean overshoot of 15.99 distinct documents supplies
  0.05853 additional teacher hits/query beyond the first 512.
- Coarse-only THQ and PQ are close to FP32 on A; fine-only substitution
  loses about nine points. Dot restores the reconstructed vector norm
  for PQ and LSQ. Cosine changes K1 ordering and cannot be substituted
  as a layout optimization. Routing with THQ uses interval cost, not
  centroid cosine. Signed INT4/5/6 use row peaks; power5 exponent .75
  and mu5 μ=15 alter the scalar mapping. All are row-major; no AoSoA32
  inference. RP5 refuses 27 C and 596 A queries at the hard cap.
- The three THQ layouts return identical **ordered** IDs on every query.
  Shared numeric ordinals add zero code bytes. Duplicating the first 8
  or 32 rows per list on A costs 589,824 or 2,045,952 bytes respectively,
  plus 768 offsets each (6,144 bytes at 64 bits), against 832,704 bytes
  for the shared document layer. A cache miss or revision change must
  resolve against the same immutable code owner; rebuilding a copied
  prefix is extra work. The denser layout saves time in this run, not
  quality. Keep sharing by default in experiments and only add a cache
  under an explicit memory and rebuild budget.

#### Final scoring and the candidate cut

| Route : THQ depth : final | nDCG@10 C / A | A: survival before / after final | Worst nDCG loss C / A | A: prep + route + score (µs) |
| --- | ---: | ---: | ---: | ---: |
| flat:0:fp | 0.4167 / 0.3942 | 1.0000 / 1.0000 | 0.0000 / 0.0000 | 4019/4319/4645 |
| flat:0:direct384 | 0.4177 / 0.3942 | 1.0000 / 0.9910 | 0.0679 / 0.3691 | 8460/9136/10271 |
| flat:0:historical392 | 0.4177 / 0.3942 | 1.0000 / 0.9910 | 0.0679 / 0.3691 | 3667/3861/4104 |
| flat:0:tq | 0.3983 / 0.3896 | 1.0000 / 0.8352 | 0.3155 / 0.6990 | 2426/2741/3504 |
| flat:0:pq | 0.3986 / 0.3931 | 1.0000 / 0.8428 | 0.2976 / 0.6667 | 3524/3939/4811 |
| flat:0:lsq32 | 0.4038 / 0.3854 | 1.0000 / 0.8075 | 0.3491 / 0.6309 | 7988/8799/9889 |
| flat:0:lsq48 | 0.4045 / 0.3863 | 1.0000 / 0.8358 | 0.2438 / 0.5693 | 8083/8731/9425 |
| flat:0:plsq4 | 0.3915 / 0.3851 | 1.0000 / 0.8211 | 0.3491 / 0.6438 | 2261/2537/3172 |
| flat:0:plsq6 | 0.4005 / 0.3886 | 1.0000 / 0.8481 | 0.3145 / 0.6309 | 2869/3273/3960 |
| flat:0:rslm1 | 0.4016 / 0.3857 | 1.0000 / 0.8288 | 0.2713 / 0.5693 | 6546/7349/9173 |
| flat:0:rslm1cos | 0.4021 / 0.3841 | 1.0000 / 0.8300 | 0.2713 / 0.5693 | 50451/54335/60965 |
| flat:0:thq | 0.3767 / 0.3744 | 1.0000 / 0.7121 | 0.4693 / 1.0000 | 716/821/1027 |
| flat:256:fp | 0.4176 / 0.3942 | 0.9996 / 0.9996 | 0.0000 / 0.0000 | 981/1159/1441 |
| ivf:0:fp | 0.4162 / 0.3655 | 0.8070 / 0.8070 | 0.2372 / 1.0000 | 434/530/606 |
| ivf:0:pq | 0.3977 / 0.3661 | 0.8070 / 0.7314 | 0.2976 / 1.0000 | 900/1046/1181 |
| ivf:128:pq | 0.3977 / 0.3661 | 0.8069 / 0.7314 | 0.2976 / 1.0000 | 989/1202/1357 |
| r4:0:fp | 0.4159 / 0.3905 | 0.9367 / 0.9367 | 0.1175 / 1.0000 | 3610/4004/4500 |
| r4:0:pq | 0.3988 / 0.3894 | 0.9367 / 0.8430 | 0.2976 / 1.0000 | 4203/4637/5128 |
| r4:64:pq | 0.3986 / 0.3894 | 0.9362 / 0.8431 | 0.2976 / 1.0000 | 4180/4606/5019 |
| r4:128:pq | 0.3988 / 0.3894 | 0.9366 / 0.8430 | 0.2976 / 1.0000 | 4212/4655/5091 |
| r4:256:pq | 0.3988 / 0.3894 | 0.9367 / 0.8430 | 0.2976 / 1.0000 | 4269/4707/5116 |
| r4_ivf:0:fp | 0.4168 / 0.3944 | 0.9852 / 0.9852 | 0.0000 / 0.0000 | 3154/3543/4057 |
| pq:0:pq | 0.3984 / 0.3757 | 0.8463 / 0.7802 | 0.2976 / 1.0000 | 2565/2951/3907 |

Depth 0 is direct. Worst loss is the largest teacher-minus-arm nDCG
on one query. A mean loss within tolerance does **not** excuse a failed
tail gate: e.g. R4 → PQ loses 1 on test-culture-mmciahbans-pro03a and
.297596 on Cranfield 119. Even flat INT8 loses .369070 on
test-law-hrpepthwuto-con03a. The two INT8 arms match aggregate metrics
here, not necessarily every score or ordering.

The table reports quantiles of per-query sums of route, candidate gathering,
THQ shortlist, final rank and distinct required preparation samples.
They exclude input/model loading, unmeasured allocation outside the
components, oracle and output. Reuse is charged once only for a matching
query, model, stage table and numerical profile. Major profiles retain
100 FP/PQ winners for fusion; diagnostic routes and other codecs retain
10. This is not equal-heap microbenchmarking or wall-clock Product time.
All 37 routes and 382 final combinations (including THQ64/128/256)
are in each local report; 138 C and 3 A quality-only passes.

#### Matched fusion control

| BM25 + second list | C nDCG | A nDCG / recall | Worst vs FP32 C / A | A serial estimates µs |
| --- | ---: | ---: | ---: | ---: |
| none | 0.4047 | 0.4585 / 0.7380 | 0.7977 / 1.0000 | 80387/147474/200137 |
| flat:0:fp | 0.4537 | 0.4594 / 0.7366 | 0.5856 / 1.0000 | 86383/153272/206006 |
| flat:0:pq | 0.4435 | 0.4615 / 0.7416 | 0.5856 / 1.0000 | 85855/152826/205581 |
| r4:0:fp | 0.4525 | 0.4469 / 0.7031 | 0.5856 / 1.0000 | 86099/153518/205500 |
| r4:0:pq | 0.4432 | 0.4506 / 0.7116 | 0.5856 / 1.0000 | 86758/153863/206162 |
| ivf:0:fp | 0.4522 | 0.4181 / 0.6717 | 0.5856 / 1.0000 | 82811/150289/202271 |
| ivf:0:pq | 0.4451 | 0.4233 / 0.6824 | 0.5856 / 1.0000 | 83297/150710/202692 |

For fusion pass `--lexical <workspace>/N.rows` to the verifier. These
are numeric one-based DAAT ordinals, not BEIR string IDs. BM25 is the
classic k1=1.2 b=.75 StandardTokenizer arm from the private selected-view
family over the same inputs and exclusions. See the separate lexical
experiment; this screen uses `2026-12-14-selected-lexical-v3`,
C `a17e4cafc3c91eb7d8474882721508cfcf0cea8f888f5915464d8163d268d20e`,
A `d024d1f4be408f97a312f1fde6f8ffeb965749287f34036f8d4907beb8b95888`.
RRF uses exact rational addition and ascending numeric ties. Serial
estimates sum per-query DAAT, dense components and Python reference fusion
from separate executions. No native Hybrid latency, ACL, hydration,
independent second split, training or reranker claim. BM25 + flat FP32
improves mean C but barely moves A; adding R4 + PQ instead can lose
against BM25 alone. Do not select weights or change defaults from this.

#### Bytes and preparation

Each independently usable THQ row holds 384 two-bit coordinates (96 B).
The encoder's thresholds take 4,608 B, the centroid table 6,144 B.
The latter is byte-identical across six materialized models. No centroid
table can substitute for proven threshold, transform and source identities.
Numbers below are logical bytes of arrays, excluding allocator, container,
model identities, query vector and generator scratch. Sidecar alternatives
are not added together when costing a single composition.

| Representation | B/row including base | Extra model B beyond common tables | Prepared arrays B | A prepare p50 µs |
| --- | ---: | ---: | ---: | ---: |
| FP32 | 1,536 | 0 | 0 | — |
| Direct INT8 / historical scalar | 384 / 392 | 0 | 0 | — |
| THQ interval v3 | 96 | 0 | 98,304 | 136 |
| TQ sign + scale + double norm | 156 | fixed rotation | 294,912 | 137 + 177 |
| TQ1+PQ8 | 160 | 393,216 | 311,296 | 600 |
| LSQ32 | 132 | 12,582,912 | 262,144 | 5,880 |
| LSQ48 | 148 | 18,874,368 | 294,912 | 137 + 5,998 |
| PLSQ8×4 / ×6 | 132 / 148 | 1,572,864 / 2,359,296 | 262,144 / 294,912 | 137 + 559 / 822 |
| RSLM1 scaled dot | 148 | C4 + permutation + signs | 198,144 | 137 + 7 |

- TQ-only scoring reuses the 48 sign bytes and FP32 scale from the PQ
  producer and computes its **own** norm. It is not a second persisted
  TQ layer. PQ adds eight code bytes and its own FP32 norm. LSQ/PLSQ use
  one byte/stage/split plus a four-byte norm. LSQ32 gathers combined
  rows into scratch; storage still has a single THQ owner.
- direct384 calls the shared scalar ranker in disjoint ≤8,192-row
  shards and merges the local top K under the same numeric order.
  historical392 uses code + two floats (positive scale cancels and
  inverse code norm remains), scalar FP32 reduction. The benchmark also
  retains separate 388 B scale-dot and norm controls. No AVX parity claim.
- For A, common THQ plus PQ side totals 1,387,840 document bytes.
  Add 104,088 B for three uint32 posting permutations, 122,880 B for
  768 PQ-coded means, or 1,179,648 B for FP32 means. Actual-document FF
  references use posting prefixes. The diagnostic runner deliberately
  retains FP32 source, several alternative layers, vector containers,
  per-cell metadata and temporary score buffers simultaneously. These
  estimates are **not** whole-process RSS or a physical MDBX footprint.
  Independent canonical bindings, directory, CAS and source verification
  are separate experiments (#825–#827), not zero-cost components.
- The A run measured 1.454 s loading inputs, 111 ms loading/constructing
  all models and 1.814 s native encoding/checking 9,442 rows. Offline
  LSQ32/48 took 143.56/366.60 s, PLSQ4/6 16.65/36.90 s, RSLM1 2.47 s.
  A faster row loop need not win once preparation is paid.

### Reproduction and audit trail

Local workspace: `.artifacts/agent-memory-workspaces/2026-12-14-r4-recomposition-v1`
(R below). S is the immutable `canonical-r4-screen-source/payload`
sibling. A is the project artifact root; the archived relative model
paths and exact SHA-256 values are in
[the producer](../../tools/agent-memory-bench/r4_screen_layers.py).
Do not repopulate the source in place. If starting with only the four
verified raw inputs, embed once into a fresh staging directory with
`python r4_screen_inputs.py S --model-dir <snapshot>` before freezing.
The builder enforces the four binary matrix digests. T below denotes
`tools/agent-memory-bench`. Use the source of #827 at
`b0b0acfbb3c22d880e9c7d7c5455d41140634642` for PACK and #823 at
`5786994fa56bfb8a8638e6252f8ad38512d95f85` for LSQ. No submodule
update or external service. CMake invocation is from the repo root;
replace symbolic paths and run each collection with N = cran, arg.

```text
python T/audit_r4_layout_archives.py A --out R/archive-nested.json
python T/r4_screen_build.py S R/training-1
python T/r4_screen_layers.py A S R/training-1 R/layers-1
python T/r4_screen_routes.py S R/training-1 R/routes-1
cmake -S tools/r4-composition-screen -B B -G Ninja -DCMAKE_BUILD_TYPE=Release -DPACKED_SOURCE=PACK -DLSQ_SOURCE=LSQ
cmake --build B --target r4_screen
B/r4_screen S R/layers-1 N R/routes-1/N.routes A/legacy-tmp/thq-full-scan-v1/thq4-quantile-thresholds.f32 A/legacy/rslm1-faithful-closure-v1/thq4-centroids.f32 R/native-N-2
python T/r4_screen_verify.py S N R/native-N-2 R/report-N.json
python T/r4_screen_verify_codecs.py S A R/training-1 R/layers-1 N R/native-N-2 R/routes-1/N.routes
```

Native source `14af23ad`; frozen controls `8a95706d`, `ebe525a3` and
`9f3efcbc`. MSVC 19.44 x64 Debug/Release and MinGW 15.2 Release.
Xeon E5-2696 v3, Windows; Python 3.11.9, NumPy 2.4.6, SciPy 1.17.1,
Torch 2.8 CPU, Transformers 4.57.3, PyArrow 26, Faiss CPU 1.15,
threadpoolctl 3.6. Single search thread, no isolated cores, concurrent
lexical work, one timing sample per query per arm. Quantiles describe
the recorded run, not a stable p99 SLO.

[Study identity](../../tools/agent-memory-bench/r4_screen_identity.json)
pins the ten model/layout pairs, five extracted books, materialized
layers, route files and native side outputs. A different BLAS, encoder,
Faiss build or threaded reduction can produce different bytes; refuse
the fixture identity and mint a different experiment rather than
accepting approximate equality. Numerical agreement is a second test.

The full verifier checks every FP32 subset and ordering, exclusions,
eligibility of winners for their parent stages, work bounds and nested
THQ cuts. Separately, an explicit block Walsh matrix, direct codebook
sums and independently grouped interval costs reproduced 71,550 C and
445,518 A ranked lists (318 per query) and 1,125 C / 7,005 A route ID
sequences (five policies per query). No RSLM near-tie exception was
needed. Swapping A/C route files and side files independently
gave four refusals. A second MinGW run (native-N-3) reproduced the
non-time results and side bytes of native-N-2. MSVC Release did so for
C. Digests below hash the normalized B/R/S/F records without timestamps
or prep records, then the native 64-byte side file (SHA-256):

- C: `825581ce2f3615bac6f29a9cb77431e36ea89f1050583114d18c9fecc3e0bc72`
- A: `51700e56503b0be50a7f15ef2094b3e88a2580247d667720959b2961f2428ddb`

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

**Why FF16 can beat FF32.** The [prefix replay](../../tools/agent-memory-bench/r4_prefix_pressure.py)
holds fixed the first-16 coarse means, all three address sets, the physical
order and the teacher. Increasing the fine maximum from 16 to 32 can only
raise scores, and only on long lists. The replay verifies this at **every**
refined address, remerges the streams by a different method and checks
hard/soft hits and probe counts per query against the saved frontier.
A changed set, a decreasing maximum and an impossible rise are rejected.

| Depth | Raised addresses / comparisons | 128 | 528 | 1,024 | 5,000 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 8,192 | 244,710 / 3,735,552 | 634 / 518 | 1,471 / 1,439 | 1,484 / 1,504 | 1,495 / 1,509 |
| 16,384 | 532,882 / 7,471,104 | 613 / 502 | 1,477 / 1,437 | 1,490 / 1,511 | 1,501 / 1,516 |

Columns give hard FP32 hits out of 1,520, FF16 / FF32. At 528 with
A8192, FF32 wins 21 positions (all in slots >16 of promoted lists) but
displaces 53 (all in the first 16 slots of unpromoted lists). 27 queries
get worse and 14 better, worst −4. FF32 reads longer postings (19.78 vs
17.43 entries per probe), fits fewer probes (28.57 vs 32.09) and visits
more promoted lists (3.97 vs 0.22). Finishing its last posting recovers
only five of the 53. A16384: +21/−61, again just five recovered.

Counterfactuals separate the two effects. At **32 probes** A8192 FF32
now reaches 1,505 vs 1,484, but reads 625.0 vs 546.3 distinct candidates.
At 16 probes it still trails 1,001 vs 1,125: the order itself matters.
Limiting each posting to 16 entries at hard 528 ties at 1,472 (1,479 at
A16384) but excludes all later slots even at large budgets. This is a
diagnostic, not a recommended cutoff. No relevance improvement follows
from the teacher counts. With lists no longer than 16 the effect vanishes.

Run `python tools/agent-memory-bench/r4_prefix_pressure.py RUN FRONTIER.npz OUT.json`
on the retrained DE layout with both order streams. The output retains
per-change query, row and retaining/losing [distinct rank, probe, slot, raised]
(null if beyond the replay), input hashes and a cap-8 control. Local
`pressure.json` SHA-256 `6ea129faa3f5f7b96f3a2f4b1440329c27d3e7ddfb27177a916f9c9c850af9b4`.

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


## Transfer and fusion controls (2026-12-20)

Follow-up to #829 on the same exposed qrels, **not** a new holdout or
a Product route. [Matched scorers](codec-evaluation-report.md#matched-final-scorers-2026-12-20)
and [receipt](r4-matched-pools.receipt.json). Question: if the historical
head is restored, does increasing address width or the number of probed
cells restore quality at the *same* cost on another corpus?

**Full layout cross-check.** [The #244–257 archive](2026-09-09-neuroute-r4-wave-evidence.md)
also contains the [#245 result](2026-08-31-neuroute-r4-physical-layout.md)
pinned by [#246](../../tools/agent-memory-bench/neuroute-r4-int8-kernel.example.json).
Its layout digest is the missing manifest's `95886a3b…`. Gather the full
DE matrix by each regenerated posting permutation, including tail rows.
All three address-major FP32 and INT8 streams, and the common document-major
INT8 stream, match the historical hashes (6,160,000,000 bytes). INT8 here
stores offset codes +127 and an FP32 scale, 388 B. This is stronger than
representative-prefix agreement but not a full external ID proof:
415 groups (955 rows) have byte-identical FP32 vectors. Each group shares
an address per seed, so swapping IDs within one could preserve both hashes.
The original manifest remains missing.

### Isolate topology from final scoring

[Transfer runner](../../tools/agent-memory-bench/r4_transfer_controls.py):
recompute corpus medians. Compare the locally learned 8-bit (#829)
heads with the first 8 outputs of each original DE head and all 16
outputs of those same heads. Truncation is **not** a trained 8-bit
baseline. Same three seeds and actual-document ordering, stable seed
fusion, eligibility exclusions, FP32 inputs with binary64 dots and exact
reranking. Rebuilt all local layouts, checked every exhaustive Top-10
and the entire native R4 soft-512 order for 1,401 + 225 queries. No
THQ in this ablation. Exhaustive intermediates make this a quality and
logical-work control only. Missing complete pools do not get a score.

| Collection / FF32 | Depth per seed | Mean route dots | Soft 512 teacher hits | Hard 528 | Hard 5,000 |
| --- | ---: | ---: | ---: | ---: | ---: |
| ArguAna, local 8 | 64 | 5,863 | 13,123 | 13,129 | incomplete |
| ArguAna, transfer 8 | 64 | 4,763 | 11,152 | 11,138 | incomplete |
| ArguAna, transfer 16 | 64 | 21,798 | incomplete | incomplete | incomplete |
| ArguAna, local 8 | all | 22,080 | 12,592 | 12,598 | 14,009 |
| ArguAna, transfer 8 | all | 19,996 | 11,303 | 11,294 | 13,991 |
| ArguAna, transfer 16 | all | 47,614 | 14,010 | 14,010 | 14,010 |
| Cranfield, local 8 | 64 | 1,764 | 2,238 | 2,238 | n/a |
| Cranfield, transfer 8 | 64 | 1,738 | 2,219 | 2,219 | n/a |
| Cranfield, transfer 16 | 64 | 4,269 | incomplete | incomplete | n/a |

The 64-cell limit on the 16-bit layout is insufficient even for 512:
**0/1,401** and **0/225** complete windows. ArguAna has only 8,674
documents distributed among 7,397 / 7,116 / 7,079 occupied addresses.
A8192 therefore means all cells, not 8,192 distinct cells; perfect
retention costs more route dots than an exhaustive document scan,
before finalization. Even at fixed local width, opening every address
does not monotonically improve a *small* final pool. Changing the set
of refined cells changes the ranking of entire postings. On Cranfield
5,000 is impossible from a 1,400-document collection. These controls
isolate transfer under #829 arithmetic, not #407 INT8, and a width-head
transfer also changes the training distribution. Neither one factor
nor compression alone explains the historical vs modern gap.

### Disjoint query transfer: MIRACL RU dev

[Fixed grid](../../tools/agent-memory-bench/r4_transfer_ru.py) at
`8d65649a`, one 22,607-document slice, 1,252 queries, 13,100 judgments.
Separate from fitting: no identical document/query IDs or vector rows
with the DE training inputs, nor query matches with the 7,988 extra
training queries. This slice had prior use in the project. It is
**not** a new project-blind set or evidence for full MIRACL. No
retraining, choice of winner or sweep based on these judgments.

Compare 256/2,048-cell spherical IVF (12 iterations, seed 20261220,
corpus only) with the same #203 transfers. Same FP32 document dot for
every final; exact ordered tens agree on 1,252/1,252 with reversed-column
FP32 and FP64 scans. Sorted external ID resolves equal scores. K8 bank
uses up to 8 prototypes per cell. Nested picks by normalized mean, then
recomputes the maximum including that mean. FF uses the unnormalized
prefix mean, then actual FP32 representatives (not #407 INT8). Merge
three ranked streams as before, include the last posting before taking
the hard prefix. All 40 windows tested; only 32 have full coverage.
No exhaustive fallback or quality conditional on completion.

Hits out of 12,520. Large = nDCG down ≥0.10 from exhaustive. Dots =
mean route work **before** final FP32. Pages are logical 4 KiB pages
for those final rows, not disk reads. CPU mean and wall p50/p95 in ms.

| Route · bits / depth | Pool | Hits | nDCG / MRR | Large | Dots | Pages | CPU | Wall |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Exact | 22,607 | 12,520 | .80145 / .81302 | 0 | 0 | 8,478 | 3.18 | 3.25 / 3.77 |
| IVF256 | 528 | 9,643 | .68642 / .73741 | 310 | 256 | 564 | 0.61 | 0.64 / 0.73 |
| IVF2048 | 528 | 11,653 | .78466 / .80350 | 62 | 2,048 | 572 | 1.02 | 1.14 / 1.31 |
| IVF2048 | 5,000 | 12,449 | .79829 / .81014 | 7 | 2,048 | 4,270 | 6.86 | 6.95 / 7.85 |
| FF32 · 8 / 64 | 528 | 6,616 | .59236 / .70886 | 646 | 6,904 | 626 | 6.35 | 6.26 / 7.23 |
| FF32 · 8 / 64 | 5,000 | 10,734 | .74252 / .78255 | 225 | 6,904 | 4,599 | 12.02 | 11.74 / 13.57 |
| Bank8 · 16 / 8192 | 528 | 12,190 | .80036 / .81299 | 8 | 67,757 | 611 | 16.57 | 16.11 / 20.04 |
| Bank8 · 16 / 8192 | 5,000 | 12,515 | .80145 / .81302 | 0 | 67,757 | 4,564 | 31.79 | 30.72 / 41.21 |
| Nested8 · 16 / 8192 | 528 | 12,190 | .80036 / .81299 | 8 | 91,473 | 611 | 57.15 | 56.58 / 62.46 |
| Nested16 · 16 / 8192 | 528 | 12,190 | .80036 / .81299 | 8 | 91,537 | 611 | 56.06 | 56.21 / 59.95 |
| FF16 · 16 / 8192 | 528 | 12,520 | .80145 / .81302 | 0 | 82,778 | 607 | 48.76 | 48.62 / 52.15 |
| FF32 · 16 / 8192 | 528 | 12,520 | .80145 / .81302 | 0 | 82,778 | 607 | 51.47 | 50.37 / 59.96 |

16-bit lists never exceed 16 rows. Thus FF16 and FF32 do the same work
and return **all** exact tens at 528. They still require more dots than
a full scan, plus gathering and fusion. At 5k Bank8 differs from exact
on three ordered results with no change in either quality measure.
For the 16-bit layout, storing three FP32 prefix banks and coarse
matrices costs 171.5 MiB for FF16/32, vs 99.3 MiB for just Bank8,
3 MiB for IVF2048, and a common 33.1 MiB final corpus. Matrix terms
only; exclude IDs, offsets, working space and other arms.

**Why A64 fails at 16 bits.** Post hoc, vary only L2 normalization
and the mean's 16-row cap. Before refinement, of 192 chosen cells,
173.6 are singletons without normalization vs 23.4 with. Merging all
their documents yields mean 121.5 vs 547.2 unique, maximum 181 vs 801.
This explains 0 vs 748 complete 528-prefixes (neither completes 5k).
Removing the cap changes no counts. Normalizing the FF mean would
change the algorithm, not repair an implementation discrepancy.

One in-memory pass per arm, one thread, same Windows host under load.
Wall covers scoring, sorting, gathers and Python fusion, not model
construction, I/O, metric calculation or page accounting. Charge the
common routing measurement to each budget. CPU is averaged because
the Windows process counter advances in 15.625 ms steps. No native
timing, fresh benchmark selection or cross-machine inference. Reproduce
from the bench directory with the [pinned sources](r4-matched-pools.receipt.json),
using the original RU E5 export plus V, N and W as above:

```text
python r4_transfer_ru.py --ru RU --de V/e5 --extra N/queries --width W --out RUOUT
```

### What fixed access estimated

The audit18 fixed-access supplement is a **different selection algorithm**.
Take up to 32 entries in depth/rank/stream order from 64 lists per
partition. At 3,584 visits, pay for 2,048 eligible unique IDs chosen by
equal-interval centers (`spread`) or frequency then ID (`votes`).
Use paid scores to prioritize lists, visit 448 more entries, fill to
512 with paid IDs, THQ to 128. On ArguAna FP32 final hits for R4 / IVF
were 11,490 / 13,145 with spread and 12,613 / 13,463 with votes.
For R4 the losses before the 128 cutoff change from 292 + 2,224 to
292 + 1,097; the ordering heuristic materially affects the comparison.
Neither #410 nor frozen #829 uses those sampling rules. Making the
surrogate pay the same visit and refinement budget also removes its
option to use only inexpensive centroids. Equal logical work here
does not imply equal latency, device reads or optimal allocation.
The supplement's PQ and LSQ32 columns use decoded screen references,
not timed packed scorers. PQ denotes the TQ1+PQ8 composite, while
LSQ32 uses a different book from #823. See the table swap control in
the [codec report](codec-evaluation-report.md#equivalence-and-non-equivalence).

### Rank-only fusion

[Offline control](../../tools/agent-memory-bench/r4_matched_fusion.py),
not a public combinator. Use the preserved prepared DAAT log, classic
variant 0 (19 header fields, corpus N and DF, per-query exclusions).
Use the same eligible windows of at most 100 per child: lexical, R4
and IVF with TQ1+PQ8 on THQ128. Pair = lexical and R4, flat = all three,
nested = merge the dense pair, truncate, then merge with lexical.
At each node either keep best rank or sum exact rational 1/(60+rank);
rank starts at one, break ties by document ordinal. Root returns 10.

| Rule | Cranfield nDCG / MRR | ArguAna nDCG / MRR |
| --- | ---: | ---: |
| BM25 | 0.40474 / 0.62021 | 0.45847 / 0.37170 |
| Pair BestRank | 0.42889 / 0.62731 | 0.46833 / 0.38307 |
| Pair RRF | 0.44385 / 0.66492 | 0.44986 / 0.36881 |
| Flat RRF | 0.43889 / 0.66100 | 0.42368 / 0.34333 |
| RRF → 10 → RRF | 0.43688 / 0.66388 | 0.43455 / 0.34937 |
| RRF → 100 → RRF | 0.44630 / 0.66610 | 0.44570 / 0.36205 |
| BestRank → 100 → RRF | 0.44558 / 0.66304 | 0.45781 / 0.37307 |

R4 shares 85.54 / 44.25 IDs with IVF but 43.70 / 28.08 with lexical
on average (Cranfield / ArguAna). Shared evidence is not independent
support. Copying R4 into the pair changes 225 / 1,393 ordered Top-10s
under RRF, none under BestRank. A duplicate effectively reweights RRF;
it is not another retrieval improvement. BestRank still trails two-way
RRF on Cranfield. Use an explicit policy and child budget per node,
and test families as well as duplicate inputs on unseen queries.

## Next-wave gate

The [September plan](2026-09-15-next-native-research-plan.md) predates
the native measurements. See the [subsequent serving studies](codec-evaluation-report.md#native-compressed-retrieval)
and the live replays above before scheduling another run. Identity,
posting order and packed scores are now checked on specific inputs.
These results do not qualify persistent layouts, a new blind split or
a default route. A future profile decision needs a declared workload,
independent relevance labels and end-to-end costs on its actual storage.
