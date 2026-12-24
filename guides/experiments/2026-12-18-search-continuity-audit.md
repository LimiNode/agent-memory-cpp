# Search continuity audit (2026-12-18)

## Decision boundary

This note records the continuity work for the research Search agent after
audit18 and the architecture audit. It is not a Product Search design and it
does not authorize a production default, a storage-format change, or a public
release. Product Search and release remain **HOLD**.

Independent local fixes may proceed through their own reviewed pull requests.
Population Witness, Compact Storage, and the final Search API remain separate
architecture-audit inputs; they are not merged or treated as established
contracts by this note.

## Historical Modern R4 status

The recovered A8192 and A16384 results are frozen evidence, not a live replay:

```text
A8192 seed-teacher survival:  0.992763157894737
A16384 seed-teacher survival: 0.9973684210526317
canonical query rows matched: 152
fused A8192 queries:           152
fused candidate occurrences:   760000
rows verified against FP32:    2104812
live_historical_route_replayed: false
```

The historical router genealogy is partly recoverable from Git: the merged
lines include the width-scale frontier (#203), router mechanism diagnostic
(#216), task-aware scheduler (#217), scheduler decomposition (#222), and
nonlinear direct-address scheduler (#223), with the later local-K8 replay in
#267. Their runner and protocol sources are available in the corresponding
commits. The trained checkpoint payloads for the original supervised routes,
however, are not available in the recovered artifacts. The documented K8 and
exemplar recipes can therefore be reconstructed on the frozen topology, but
must not be described as byte-identical historical models. A reconstructed
route is a new experiment until its source, checkpoint, corpus, candidate
stream, and parameters are all identified.

The same distinction applies to Modern R4. The current fresh replay remains a
prototype/canonical-pending route: it has 305 queries and a 5000-candidate
budget, but it does not yet carry the historical route/order/model manifest,
fresh postings/materialized stream, and fresh THQ4 representation required for
an apples-to-apples replay. The modern pool observed in current experiments is
about 528 candidates (739,707 unique IDs over 1,401 queries); it cannot be
compared to the historical 5000-candidate pool without an explicit population
and budget reconciliation. The `760000` occurrences in the recovered A8192
receipt are `152 * 5000` from an early truncated stream; the complete last
groups add 2,082 occurrences and contain no teacher IDs. A soft 5000 target is
not proof that every historical query emitted exactly 5000 candidates.

Before claiming recovery, the next replay must emit:

1. the exact K8/exemplar implementation and its router genealogy;
2. the pinned corpus, query order, model/checkpoint identifiers, candidate
   budget, and route parameters;
3. per-stage candidate survival and loss counts (routing, candidate
   selection, compact scoring, and final reranking);
4. per-query nDCG and MRR deltas, including worst-query and tail buckets;
5. teacher-loss distributions, not only their mean or final total; and
6. an identical-candidate-pool comparison for every codec and native packed
   scorer.

## Frozen quality anchors

The following ArguAna values remain fixed anchors for the recovered R4 receipt:

| Variant | nDCG |
| --- | ---: |
| FP32 | 0.3904669381641854 |
| TQ1+PQ8 | 0.3893580247642129 |

The relative nDCG change is approximately **-0.28%**, with 1312 final teacher
losses. A changed FP32 Top-10 membership is not, by itself, a semantic-quality
regression. The acceptance report must show the per-query nDCG/MRR changes and
loss buckets before drawing that conclusion.

## Codec and scorer registry boundary

The registry must distinguish representation quality from execution evidence.
The current rows are:

| Representation | Size (reported) | Native packed scorer | Status |
| --- | ---: | --- | --- |
| INT8 control | 384 B | yes | control |
| LSQ32 / LSQ48 | 32 / 48 B | yes | qualified research rows |
| PLSQ8x4x8 / PLSQ8x6x8 | 36 / 52 B | yes | qualified research rows |
| TQ1 | 52 B (68 B intermediate) | yes | qualified research row |
| TQ1+PQ8 | 64 B | replayed packed scorer | frozen R4 anchor |
| RSLM1 | 52 B | yes | qualified research row |
| TQ2 / TQ+ | deferred | no matched native scorer | not comparable yet |
| RQ / OPQ / PQ / RaBitQ / BBQ / QINCo2 | varies | control/reference | not selections |

Learned ADC, score-weighted residuals, and joint residual variants remain
deferred or negative on the bounded shells. No codec is a product choice until
FP32 teacher recall, nDCG, MRR, tail degradation, and packed/native cost have
been measured on the same candidate population.

## Windows production-shaped reranker correction

The diagnostic `break_even does not match observed mean crossovers` was a
numerical-contract defect, not evidence that the benchmark should be rerun
until it passes. The C++ producer computes `mean_ms_by_variant` and uses those
binary `double` means for the crossover. The validator previously re-summed
JSON samples in Python; a boundary comparison (`<=`) could then disagree after
decimal conversion.

The minimal correction is now explicit:

- the receipt records `break_even.basis = "validated mean_ms_by_variant fields"`;
- the producer computes both `mean_ms_by_variant` and `timing.mean_ms` by
  summing the observed samples in the same order (percentiles still use a
  sorted copy);
- the validator requires exact equality between those two serialized copies,
  while retaining a separate tolerance-based check for the independently
  recomputed raw-sample summary; and
- the self-test rejects both a one-ULP crossover-changing mutation and a
  `1e-12` mutation that would have passed the former `math.isclose(rel_tol=1e-9)`
  check.

This does not change benchmark samples, production defaults, dispatch policy,
or the historical v1 receipt. It only makes producer and validator use the
same numerical contract. The benchmark remains `QUALIFICATION_ONLY` and no
production dispatch is activated.

## Required follow-up evidence

The research agent should continue with bounded, source-bound replays rather
than synthesize missing historical artifacts. The next accepted report must
include:

- a live/replayed status for every claimed historical route;
- corpus, topology, route, and candidate-pool manifests;
- stage-attributed candidate losses and per-query quality tails;
- the complete codec/native-scorer registry with matched-pool results;
- the negative control for the reranker crossover defect and the corrected
  validator receipt; and
- explicit `NOT_AVAILABLE` or `NOT_EXECUTED` markers where historical data
  cannot be recovered.

Until those gates are met, the historical recovery is **PARTIAL**, the Modern
R4 replay is **PROTOTYPE_EXECUTED_CANONICAL_PENDING**, and Product Search and
release remain **HOLD**.

## Queue status (2026-12-19)

| Work item | Status | Evidence / next boundary |
| --- | --- | --- |
| #850 reranker crossover contract | **IN_PROGRESS — corrective pass complete** | Exact producer-copy equality, forged `1e-12` crossover control, MSVC Release build and exact-head receipt pass locally; hosted CI for the new head is still required before merge. |
| #790 FP64 BM25 IDF | **NOT_STARTED for current-main requalification** | Draft is behind current `main`; rebase/restack and qualify numerical values, ordering, installed API and consumers before merge. |
| #769 exact cosine reuse | **NOT_STARTED for current-main requalification** | Existing Draft has a narrow scorer/oracle slice, but its current-base compatibility and independent review remain open. |
| #789, #819, #823, #771 → #795 → #817 | **NOT_STARTED** | Keep mathematical-kernel qualification separate from any Product Search profile. |
| Historical K8 / Modern R4 algorithmic replay | **IN_PROGRESS — source recovery only** | PR genealogy and runner/protocol sources are located; no retrained checkpoint or matched replay has been executed yet. |
| Codec registry matched-pool comparison | **IN_PROGRESS — registry baseline exists** | Extend the existing codec report; quality, tail and native-cost rows still need one matched candidate population. |
| Indexed reranker admission | **NOT_STARTED** | #850 is validator-only; prepare a separate research PR for linear/sorted/hash construction cost and crossover. |
| Compact Storage / Population Witness (#844) | **HOLD** | Continue local-publication investigation with Storage; do not alter the global protocol or promise liveness. |
| Product Search / release | **HOLD** | No production defaults, storage formats or public API changes are authorized by this research note. |
