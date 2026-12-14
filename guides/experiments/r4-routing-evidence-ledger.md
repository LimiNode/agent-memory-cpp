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

## Next-wave gate

Only after this ledger and the clean #410 replacement are merged should the
project start the native/full-corpus wave: 1M direct-ID tables, the four native
INT8/THQ arms, shared document-major K16, full-corpus THQ Flow, asymmetric R4
budgets, persistent posting layouts, held-out confirmation, and optional
independently decodable compression controls.  The protocol is recorded in
`2026-09-15-next-native-research-plan.md`.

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
