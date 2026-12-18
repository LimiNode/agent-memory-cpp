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

Exact historical **live route replay remains open**. The checked local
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

## Next-wave gate

Only after this ledger and the clean #410 replacement are merged should the
project start the native/full-corpus wave: 1M direct-ID tables, the four native
INT8/THQ arms, shared document-major K16, full-corpus THQ Flow, asymmetric R4
budgets, persistent posting layouts, held-out confirmation, and optional
independently decodable compression controls.  The protocol is recorded in
`2026-09-15-next-native-research-plan.md`.

### Frozen routing under edits

**Decision: qualify a bounded visible overlay, not an automatic rebalance.**
The [lifecycle proposal](../index-lifecycle-roadmap.md#bounded-mutable-search-scope-review-proposal-2026-12-14)
keeps the [frozen transfer](2026-08-27-neuroute-frozen-scale-transfer.md),
[resource edit](2026-10-06-incremental-edit-reindex-screen.md),
[point repair](2026-10-26-incremental-point-update-design.md) and
[segment](2026-10-26-segmented-v2-implementation.md) constraints. A good
initial layout does not guarantee maintained recall. Rebuilding the entire
index per edit is not necessary to make the revision visible.

[DeDrift](https://arxiv.org/abs/2308.02752) separates recomputing routing
centroids without full reassignment (Lazy) from repartitioning imbalanced
clusters (Split). A residual may still need a historical centroid to decode.
[SPFresh/LIRE](https://arxiv.org/abs/2410.14452) splits and merges partitions
and limits reassignment using geometry and neighboring postings. Neither
paper is reproduced here. We test which transformations are legal for the
existing document and routing layers; the three-cell diagnostic below is
not LIRE and does not inherit its cost or quality.

#### Physical visibility and recovery

The [input](../../tools/agent-memory-bench/r4_screen_stream.py) follows the
schedule frozen above (`ff8d4724`). Starting with 6,505 inserts, it appends
2,169 inserts, 542 replacements (normalized 60:40 old/arriving vector)
and 271 deletions, disjoint old UIDs. It ends with 8,403 live UIDs and
9,487 immutable versions including tombstones. These edits are synthetic,
not real temporal relevance labels. Use ArguAna queries 0–63 in fixed
order and exclude their matching UIDs, including after replacement.

The [C++17 MDBX probe](../../tools/r4-composition-screen/delta.cpp) commits
event E (UID, kind, IVF and three R4 addresses, SHA-256 of input record,
96 B THQ plus 64 B PQ side for a live row), selector H and contiguous
frontier F together. Default MDBX durability. Fresh readers verify all
three. The original reader remains pinned across the first commit.
The first replacement is also cut by a child process exiting without
unwinding before and just after commit. Reopen recovered exactly the prior
6,509 or new 6,510 versions, not a reserved hole. The two process checks
took 1.12/1.11 s **including** re-encoding every event, not time to open
MDBX. The final dump and *every* head are checked again after close/reopen.
This tests process termination, not loss of device power.

Times below are p50/p95/p99 in µs on the same shared host, journal-6.
Hash + encode is outside the writer. First verified read measures that
step through direct committed read-back; it excludes queueing, embedding,
model assignment, maintenance, canonical writes, and Product search. These
are joint samples, not sums of independently computed percentiles.

| Event | n | Hash + encode | Writer through commit | Read-back | First verified read | Dirty / put |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| insert | 2169 | 159.0/218.9/294.4 | 434.6/604.7/747.9 | 6.3/7.7/11.4 | 606.5/811.4/956.9 | 116.424 |
| replace | 542 | 160.6/219.3/265.4 | 439.5/606.5/786.9 | 6.2/7.7/12.6 | 608.4/810.2/986.2 | 113.68 |
| delete | 271 | 9.7/16.3/29.5 | 430.4/1787.2/2329.5 | 6.3/23.8/32.5 | 446.6/1812.0/2371.4 | 354.684 |

Logical writes are 235 / 235 / 75 bytes including keys. Precommit dirty
MDBX bytes divided by logical put bytes were 123.258× overall, **not**
physical SSD writes. Grouping 32 operations per transaction (94 batches,
short last) gave 33.139×, commit 2,140/3,580/5,173 µs, encode through
visible batch 6,898/8,498/9,948 µs, **excluding batch fill time**. The batch
arm has no concurrent reader. Do not select a default batch size from it.

- Concurrent single-event arm: 8,089 THQ probes of just the latest
  1–256-event segment, filtering stale and deleted records before scoring,
  220/344/493 µs. This is not a complete query.
- Separate concurrent writer replay: 212 full flat TQ1+PQ8 searches,
  212 distinct snapshot sequences 6,506–9,474. Each verifies the entire
  selector-vector hash, live count and ordered physical top ten against
  independent event replay and dense Walsh/PQ reconstruction after the
  run. Including preparation, reading all selectors and live codes and
  ranking: 8,767/9,949/11,920 µs, of which read p50 6,625 µs.
  A second run reproduced all checks on 215 different snapshots.
  This is a fixed UID-range control, not a scalable traversal.
- Largest sampled file extent and peak working set: 5 MiB and 33,390,592 B
  with the segment reader, 6 MiB and 36,253,696 B with full scans, 5 MiB
  and 31,014,912 B batched. The [driver](../../tools/agent-memory-bench/r4_screen_journal.py)
  samples each child every 5 ms (not a hard peak bound); Python verifier,
  external source, lock files and model files are not included. No
  separate THQ copy for the reranker. The event dump SHA-256 was
  `4d036fa4026c083007155ea0fb92123d89d7ceb81b1a378a209f6b97a19fb245`
  for all three writer modes, unchanged on replay.

#### Small population without routing

| N | Recall vs live FP | Prepare | Read | Score + K | Total |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 1 | 302.6/328.9/405.0 | 1.7/3.0/16.1 | 0.6/0.9/1.9 | 304.9/332.7/421.1 |
| 16 | 0.9625 | 318.4/389.5/511.7 | 6.0/7.5/12.4 | 5.3/5.6/6.0 | 329.9/402.0/533.0 |
| 128 | 0.871875 | 308.3/427.0/454.6 | 51.8/88.3/98.7 | 29.8/55.4/58.3 | 391.5/565.7/598.9 |
| 512 | 0.825 | 311.6/344.8/439.1 | 272.6/304.7/398.4 | 109.3/130.1/137.2 | 698.8/742.0/928.8 |
| 1024 | 0.80625 | 411.3/496.1/554.5 | 599.8/668.4/961.7 | 218.1/238.5/360.3 | 1235.3/1336.9/1829.0 |
| 2048 | 0.782812 | 447.5/716.7/755.7 | 1268.8/2092.8/2295.3 | 468.9/978.7/1135.0 | 2188.3/3877.4/4095.6 |

Flat TQ1+PQ8, 64 queries per size from a growing MDBX store. The first
documents require no new fit with a compatible existing encoder. All 384
rankings match direct reconstruction. Recall against the FP teacher is
not the same test. Even 128 documents fail the .95 mean screen. Do not
adopt a size-only switch or assume an available, suitable learned model.
Use exact search within capacity; cross over only after qualifying a
complete routed publication on the **same** live set.

#### Membership quality after each flush

The three prefix networks and one 64-cell spherical IVF are fixed.
**Do not recompute the prefix.** Re-running with a different GEMM batch
shape changed five old addresses at the medians (per seed: 2143/2294,
1622/1741, 5791). Point versus bulk assignment of **new** and replacement
rows agreed 2,711/2,711; joint point assignment was 193/365/429 µs for
IVF and all three networks. The durable old addresses are authoritative.

The [reference](../../tools/agent-memory-bench/r4_screen_maintenance.py)
uses fresh exhaustive FP64 reductions on live FP32 vectors, UID tie breaks,
64 queries × 12 checkpoints. Teacher top-ten survival before FP rerank
equals final recall by construction. The teacher provides FF prefix
scores, never cell selection. The two delta rows search the prior
postings with obsolete versions removed before computing the means or
scoring, **plus** all live additions and replacements since the last flush.
Charge separately up to 256 events beyond the 512 soft, 1,024 hard base
and 4,096 visit cap (observed peak 840 visits). Final delta = 151 live
versions. Other arms are post-maintenance with no overlay. Do not compare
those rows as equal-work. First, sixth and twelfth flush populations:
6,669, 7,484 and 8,403. No recalibration on these queries.

| Routing | First flush | Sixth | Last | Final candidates |
| --- | ---: | ---: | ---: | ---: |
| ivf_delta | 0.8375 | 0.6656 | 0.6188 | 784.2 |
| ivf_fresh | — | — | 0.5250 | 617.6 |
| ivf_frozen | 0.6891 | 0.6312 | 0.5859 | 644.2 |
| ivf_local | 0.6844 | 0.6219 | 0.5703 | 641.5 |
| ivf_move | 0.6844 | 0.6219 | 0.5703 | 642.5 |
| r4_delta | 0.9844 | 0.9453 | 0.8609 | 681.7 |
| r4_dirty | 0.9734 | 0.9234 | 0.8375 | 531.5 |
| r4_fresh_median | — | — | 0.8984 | 525.8 |
| r4_local | 0.9719 | 0.9250 | 0.8406 | 530.5 |
| r4_reservoir | 0.9688 | 0.9187 | 0.8266 | 532.2 |

The final checkpoint (maintenance-6, one Python timing, single math
thread) illustrates the costs:

- Frozen IVF repaired 37 cells in 1.64 ms. Recomputing means over unchanged
  members took another 10.03 ms. A one-step overlay splits the largest,
  merges the smallest with a neighbor and does three local Lloyd rounds
  on the three affected cells (411 rows, 15 changed, 15.06 ms including
  finding them). Neither improved the final mean. Refit 261.51 ms;
  numeric IDs changed for 8,153 rows, not a permutation-invariant drift
  metric. Fresh fit does not guarantee better candidate survival.
- R4 dirty FF32 read 11,652 previous references and rebuilt 11,970 across
  335 cells in 236 ms. The bottom-32 deterministic priority sample bounds
  only representative selection, not membership (215 ms). Local overlay
  moved 9/14/13 addresses; repairing its 74 affected cells cost 54 ms
  on top of ~91 ms for finding and locally changing the three streams.
  These overlays are diagnostic alternatives per checkpoint, not a
  cumulatively maintained topology or an amortized service time.
- New medians on the **same networks** moved 1,395/1,221/1,309 live
  assignments (134 ms including evaluation), full FF rebuild 25,209
  references / 768 cells / 519 ms. All four stale-posting substitutions
  (one IVF, three R4) failed even with complete counts. The SHA over
  ordered document-code hashes stayed unchanged; an actual
  centroid-relative residual reconstructed the wrong vector under a
  different centroid. Bind that dependency where it exists.
- At the last checkpoint even the fresh median R4 route misses .95;
  worst single-query survival .5. The positive lifecycle result therefore
  does **not** release a frozen topology. Delta and dirty maintenance
  buy availability and limit immediate work, not recall equivalence.

The diagnostic map still constructs full live masks, audits all
memberships and runs full teacher scans outside the dirty timers. Split
selection reads global statistics. There is no durable cut-over of the
regenerated routing tables in this probe. A bounded Product implementation
still needs authenticated memberships, change capture for all writers,
backpressure, fenced activation, reader-safe reclamation and full source
verification. The selector checks above are not an authority witness.

#### Reproduce the mutation controls

Use the same S, T, R, A, B and native sources as the matched screen, a
fresh destination for each output, psutil and the explicit MDBX package
prefix. Run after the original model and layer checks. These are private
little-endian host fixtures. No installation or conversion on open.

```text
cmake -S tools/r4-composition-screen -B B -DR4_DELTA=ON -DCMAKE_PREFIX_PATH=MDBX_PREFIX
cmake --build B --target r4_delta
python T/r4_screen_stream.py S R/training-1 R/edits-1
python T/r4_screen_journal.py S R/edits-1 A R/layers-1 R/native-arg-2 B/r4_delta R/journal-6
python T/r4_screen_maintenance.py S R/training-1 R/edits-1 R/journal-6 R/maintenance-6.json
```

The independent replay (edits-2, journal-7, maintenance-7) matched
schedule, centers, dump, cold rankings and all checkpoint quality
fields. Sample timing and concurrency counts vary by run.

[Input, tool and observation hashes](r4-routing-recomposition.receipt.json)
bind the original runs to their actual inputs and record the separate
Windows rebuild with target-local `NOMINMAX`. On that rebuild MinGW
Release and MSVC x64 Release/Debug verified 212, 204 and 100 concurrent
full-frontier observations respectively, plus both interrupted-process
cuts and 384 cold rankings per run. All three journal dumps matched
the original SHA-256 `4d036fa4026c083007155ea0fb92123d89d7ceb81b1a378a209f6b97a19fb245`.
This is replay agreement, not a comparability claim about wall time or
a storage format guarantee. MSVC used the matching static libmdbx build
for each runtime; no project dependency or provider selection changed.

## Retrospective follow-up: 2026-12-15

Separate inputs and questions. None replaces the earlier measurements
or authorizes the next release profile.

- [Protocol and sealed splits](2026-12-15-reconstruction-controls.md).
- [Reconstructed routing and address replay](2026-12-15-r4-matched-routing.md):
  exact #407 score replay, new memberships, measured coarse and fine work.
- [Anchor geometry](2026-12-15-r4-anchor-geometry.md):
  sensitivity to document-only training exposure.
- [Matched final precision](2026-12-15-r4-matched-precision.md):
  archived and refitted books, query-level losses and bounded refinement.
- [Retention and drift](2026-12-15-r4-retention-drift.md):
  reindexing without persistent FP32, regeneration and 32,768 more edits.

The learned and spherical controls trade off teacher recall and work.
Neither the historical route label nor a favorable mean authorizes
replacement of the whole-document oracle. Keep visibility and quality
as separate decisions; no automatic topology change or gate relaxation.
