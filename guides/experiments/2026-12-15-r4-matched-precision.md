# Compact precision: query-matched score and order checks

**Keep the gates.** Matching the old downstream scorer succeeds;
using that scorer to replace FP32 without a quality qualification
does not. We isolated route, prefilter and final error on common
IDs. The old improvements in *average* relevance are real on their
reported inputs. So are the large individual losses.

## Historical map

| PR, historical head | What can be compared |
| --- | --- |
| [#446](https://github.com/LimiNode/agent-memory-cpp/pull/446) `629fd63c` | Corrected 152 shell: PQ8 .660526, bounded LSQ32/48 .655921/.663288; two larger-budget LSQ32 fits .660215/.659335. Different seeds/effort, not one immutable model. QJL, RaBitQ and other non-finalists are controls, not additional promoted arms. |
| [#449](https://github.com/LimiNode/agent-memory-cpp/pull/449) `865bedb4` | Candidate-local final-only 64 B versus intermediate-capable 68 B TQ1+PQ8. Use **64** for the paired final; TQ1 without its extra stored norm is an analytical control. |
| [#451](https://github.com/LimiNode/agent-memory-cpp/pull/451) `f123f17b` | Norm, book and order provenance. Keep 25 vs 50 iterations and deferred LSQ100 distinct. Include both PLSQ8×4/6×8, residual IP and cosine. |
| [#460](https://github.com/LimiNode/agent-memory-cpp/pull/460) `13e4c71f` | Three sets of seven full-flat and routed serving results; warm native timing excluded route generation and MDBX. Do not equate serving parity with new-label quality. |
| [#467](https://github.com/LimiNode/agent-memory-cpp/pull/467) `2b1365fd` | 305 full queries and paired 152 replay below. Model and routing labels do **not** make this the learned FF32 route. |
| [#819](https://github.com/LimiNode/agent-memory-cpp/pull/819) / [#823](https://github.com/LimiNode/agent-memory-cpp/pull/823) | Current library **scorers**, not new encoders. Their distinct byte sources and replay are described below. |
| [#829](https://github.com/LimiNode/agent-memory-cpp/pull/829) `8fc7ee67` | Transfer to Cranfield and ArguAna. Reused the frozen queries, suppression, positive judgments, physical windows, ordinal ties and selected layers. No restored historical membership claim. |

The old PR numbers are evidence links, not a series to merge. This
follow-up did not repeat the rejected-family training sweep. It
compares all seven retained arms: INT8, TQ1, TQ1+PQ8, LSQ32, LSQ48,
PLSQ8×6×8 and RSLM1 plus extra controls. No stronger product claim
follows from winning a mean on 152 historical queries.

## Which comparison should be exact?

There are three different comparisons here. Only the first is a
straight port. The [paired replay](../../tools/agent-memory-bench/r4_match_old_windows.py)
separates them rather than comparing end-to-end means and attributing
the difference to one implementation.

1. With **identical bytes and supplied IDs**, rebuild #819 at
   `7120b5ff` and #823 at `07320ab5`. On each of MinGW 15.2 and
   MSVC 19.44 Release, TQ1+PQ8 matched all 19,456 historical scores
   and LSQ32 all 19,456 scores from the separate native control.
   Zero maximum error, 152/152 ordered top tens, including LSQ's
   FP32-narrowed heap control.
2. With the **same supplied IDs**, re-encode documents using the new
   packed producer. The 18,362 distinct TQ1+PQ8 rows agree on all
   48 sign bytes and eight PQ indices. In 3,743 scales and 4,166
   final norms there is a one-FP32-step difference. Maximum absolute
   score difference 1.073e-7 (rounded up), zero changed top tens.
   LSQ32 uses the same full ordinal rows, exact scores.
3. With the **same executable**, change the candidate population.
   The original TQ1 artifact records 762,082 visits, versus 760,000
   retained prefix occurrences. In 23 queries, 24 members of the
   historical THQ128 are absent from the entire corresponding prefix.
   Every missing shortlist ID is outside that prefix. Reranking the
   observed union recovers all 152 historical sets. The LSQ order
   agrees everywhere; TQ1 has one tied swap at zero-based q105,
   ranks 121/122, IDs 868921 and 615897. No change to any ordered
   FP32, TQ1+PQ8 or LSQ32 top ten; nDCG .654201 / .660526 / .655163.
   This does **not** recover 2,082 posting occurrences, prove their
   order, or certify the untouched queries.

### Independent replay of the #467 release

The [v9 release](https://github.com/LimiNode/agent-memory-cpp/releases/tag/evidence/fresh-packed-quality-v9)
was available, including both 305 × 5000 ordinal streams. **Different
experiment**: its `modern_r4` label denotes a spherical three-seed
256 × 8 probe prototype, not learned addressing, #407, or the new
matched FF32 spherical arm. The archived PR-IVF stream is also distinct
from the new 256 × 32 retraining in the [routing comparison](2026-12-15-r4-matched-routing.md).
The release target `fe01a305`, ZIP `5776eadb…2bd3` and raw result
`65587b2f…5818` agree with the committed [receipt](2026-10-03-fresh-packed-quality.result.json).

The [archive audit](../../tools/agent-memory-bench/r4_match_archive.py)
checks the source, candidate identities and all seven ranked lists per
route against the admitted IDs. Recomputed 305-request stage metrics
from judgments with the existing auditor. For the embedded exhaustive
MRR evidence this checks proof consistency only. Rerunning the exact
top-128 with FP64 accumulation gave identical sets on 305/305, same
top ten, five swapped adjacent pairs at ranks 53/54 or deeper. Full
FP32 matrix-vector replay recovers all five orders (four exact FP32
ties ordered by external ID, one rounding reversal). The candidates
were frozen; we did not select training IDs by their outcomes.

Checked all **949,939** distinct query/row pairs in the matched
union under the two routes; the independent inverse agreed with
the C++ scores. No changes in THQ128 sets or ordered FP32, TQ1+PQ8
or LSQ32 top tens on those 152 requests, whether using stored or
recomputed THQ finalists. See [receipt](r4-matched-archive.receipt.json).
IDs are not scores: this establishes parity at the reported order
boundary, not bit equality with every Python stage.

| Frozen input | n | FP32 | TQ1+PQ8 | Max paired PQ loss | LSQ32 | Max paired LSQ loss |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| PR-IVF | 305 | .65977 | .66843 | .36907 | .65413 | .50000 |
| Spherical prototype | 305 | .64559 | .65641 | .36907 | .64099 | .50000 |
| PR-IVF | 152 | .64591 | .65468 | .36181 | .64224 | .36907 |
| Spherical prototype | 152 | .63272 | .64505 | .18458 | .62931 | .39781 |

All scores here are mean binary nDCG@10 after THQ128. Both 305-query
TQ1+PQ8 means beat FP32 **on those windows**, but neither recovers the
global FP32 .672395. The favorable .18458 maximum on a subset is not
grounds for changing either the controls or the threshold.

## Separate three causes of loss

The [frozen protocol](2026-12-15-reconstruction-controls.md) is retrospective.
Use the same 1,401 ArguAna and 225 Cranfield evaluated queries as #829
and the 152 DE controls. Compute binary nDCG@10 on available positive
judgments, not an inference that unjudged documents are irrelevant.
These are **not** 1,778 independent new tests. The #829 R4 and IVF
are the original small-corpus controls, not either DE reconstruction.

1. Global teacher: FP32 coordinates with double accumulation (DE
   archived teacher identities checked against exhaustive scoring).
2. Route loss: teacher minus FP32 on exactly the admitted IDs. Use
   three routes per corpus. For DE they are the retained prefix and
   the two new 16-bit families, 8192 cells, 5000-unique goal. For the
   others: all eligible rows after suppression, legacy IVF and R4.
3. Filter loss: routed FP32 minus FP32 on the shared THQ shortlist.
   Sort by interval cost, then ascending corpus ordinal. Check the
   native windows at 64/128/256 and extend to 512 before evaluating
   any new final scorer. Reject short sets, duplicates or foreign IDs.
4. Final loss: shortlisted FP32 minus the contender on **exactly the
   same rows**. Negative means the contender improved nDCG. Web-scale
   labels, query mix and authorization are not simulated. Never add
   stage quantiles, maxima or counts to claim an end-to-end bound.

All three deltas telescope per query. In particular removing a
nonrelevant competitor can improve nDCG while losing a teacher ID.
Top-ten overlap here is a fraction of IDs, not an order test.

The complete matrix has 414,504 per-query final observations before
selective correction: 12 windows per query (3 routes × 4 depths),
19 arms on ArguAna and Cranfield, 24 on DE including matched recodes.
All four reported means and both paired and end-to-end losses are
derived from the same ordered queries. Repeated outcomes are not extra
independent samples.

### Same route, same depth

Depth 128. All columns except retain and keep are mean nDCG@10
values or deltas. Retain and keep measure fractions of the **global**
teacher's ten after routing and after THQ, respectively, not relevance.
PQ is TQ1+PQ8. Deltas use original/transfer books; see the separate
[measurement excerpt](r4-matched-quality.receipt.json) for exact
inputs, model hashes and the paired distribution on each reference
window. Rounded values can hide nonzero losses.

| Route | Teacher | Route Δ | Filter Δ | Shortlist FP32 | Retain | Keep | PQ Δ | LSQ32 Δ |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| ArguAna / flat | .39419 | .00000 | .00025 | .39393 | 1.00000 | .99686 | .00106 | .00856 |
| ArguAna / ivf | .39419 | .02869 | .00000 | .36549 | .80700 | .80692 | -.00064 | .00408 |
| ArguAna / r4 | .39419 | .00372 | .00000 | .39047 | .93669 | .93662 | .00111 | .00475 |
| Cranfield / flat | .41674 | .00000 | -.00082 | .41756 | 1.00000 | .99689 | .01899 | .01372 |
| Cranfield / ivf | .41674 | .00057 | -.00084 | .41700 | .95600 | .95511 | .01927 | .01435 |
| Cranfield / r4 | .41674 | .00087 | -.00082 | .41669 | .99467 | .99200 | .01791 | .01433 |
| DE / legacy | .65403 | -.00017 | .00000 | .65420 | .99276 | .99276 | -.00633 | -.00096 |
| DE / rebuilt | .65403 | -.00053 | .00000 | .65456 | .99868 | .99868 | -.00643 | -.00020 |
| DE / spherical | .65403 | -.00124 | .00000 | .65527 | .99671 | .99671 | -.00641 | -.00030 |

ArguAna R4 loses almost all missing teacher entries before THQ.
Cranfield R4 keeps more teacher documents but its final compact loss
is much larger. The historical DE mean advantage survives the new
16-bit routes. None of these statements implies order equivalence.

Vary **only** the THQ depth. Use flat after suppression on the two
smaller collections and the actual retained legacy prefix on DE.
The last four columns use only the shared shortlist as reference.

| Corpus / depth | Keep | FP32 | PQ Δ | PQ worst | LSQ32 Δ | LSQ32 worst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| ArguAna / 64 | .98587 | .39403 | .00116 | .66667 | .00864 | .61315 |
| ArguAna / 128 | .99686 | .39393 | .00106 | .66667 | .00856 | .63093 |
| ArguAna / 256 | .99957 | .39419 | .00106 | .66667 | .00882 | .63093 |
| ArguAna / 512 | .99993 | .39419 | .00106 | .66667 | .00882 | .63093 |
| Cranfield / 64 | .98400 | .41583 | .01779 | .29760 | .01259 | .34908 |
| Cranfield / 128 | .99689 | .41756 | .01899 | .29760 | .01372 | .34908 |
| Cranfield / 256 | .99822 | .41756 | .01899 | .29760 | .01372 | .34908 |
| Cranfield / 512 | .99911 | .41674 | .01817 | .29760 | .01290 | .34908 |
| DE / 64 | .99211 | .65420 | -.00633 | .33333 | -.00096 | .36907 |
| DE / 128 | .99276 | .65420 | -.00633 | .33333 | -.00096 | .36907 |
| DE / 256 | .99276 | .65420 | -.00633 | .33333 | -.00096 | .36907 |
| DE / 512 | .99276 | .65420 | -.00633 | .33333 | -.00096 | .36907 |

At depth 512 ArguAna retains all but one of the 14,010 teacher IDs.
The .66667 worst PQ loss persists. Conversely, DE at 64 has a
slightly worse keep fraction but the same mean nDCG. Simply raising
the depth does not repair within-list inversions.

### How small are the margins?

FP32 gaps between adjacent ranks 1–11, pooled, then 10/11 alone.
Linear empirical percentiles here and in the paired table, **not**
the latency study's nearest-rank rule.

| Corpus | Median | p95 | p99 | 10/11 median | p95 | p99 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| ArguAna | .0013046 | .0107002 | .0327142 | .0006571 | .0037430 | .0070664 |
| Cranfield | .0011639 | .0086893 | .0177582 | .0006066 | .0027856 | .0048951 |
| DE | .0023712 | .0155039 | .0266858 | .0011564 | .0064379 | .0135194 |

ArguAna, flat → 128, n = 1,401. Overlap is now against the
**same-window** teacher. Signed losses, percent exceeding .05 and
mean absolute score error over all 128 rows. The last three counts
are queries with changed membership, a different document at rank
ten and strict score reversal of the FP32 10/11 pair (not equality).
They are not disjoint. The receipt includes p99 and peak absolute
error and the same measurements for Cranfield, DE and all refits.

| Final | Overlap | Mean | p95 | p99 | Worst | >.05 % | MAE | Set | Rank 10 | Flip |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| FP32 | 1.0000 | .000000 | .0000 | .0000 | .0000 | 0.00 | .0000000 | 0 | 0 | 0 |
| FP16 | .9996 | .000247 | .0000 | .0000 | .3691 | 0.07 | .0000043 | 5 | 7 | 5 |
| INT16 | 1.0000 | .000000 | .0000 | .0000 | .0000 | 0.00 | .0000005 | 0 | 2 | 0 |
| INT8 | .9909 | .000009 | .0000 | .0229 | .3691 | 0.57 | .0001198 | 126 | 200 | 109 |
| IP8 | .9834 | .000474 | .0000 | .0693 | .3691 | 1.36 | .0002190 | 227 | 360 | 187 |
| Centroid | .7341 | .020007 | .3691 | .5000 | 1.0000 | 19.70 | .0075131 | 1335 | 1291 | 588 |
| TQ1 | .8363 | .004272 | .2891 | .5000 | .6990 | 12.42 | .0035399 | 1203 | 1227 | 574 |
| TQ1+PQ8 | .8443 | .001061 | .2003 | .3869 | .6667 | 11.35 | .0032348 | 1197 | 1211 | 582 |
| LSQ32 | .8086 | .008561 | .3155 | .3869 | .6309 | 14.06 | .0046702 | 1274 | 1253 | 580 |
| LSQ48 | .8374 | .007803 | .2891 | .3691 | .5693 | 13.42 | .0035052 | 1220 | 1234 | 579 |
| PLSQ4 | .8226 | .008846 | .3299 | .3869 | .6438 | 14.20 | .0039163 | 1240 | 1228 | 568 |
| PLSQ6 | .8495 | .005513 | .2976 | .3691 | .6309 | 11.35 | .0033467 | 1210 | 1209 | 585 |
| RSLM1 | .8304 | .008470 | .3155 | .4307 | .5693 | 14.13 | .0045954 | 1236 | 1235 | 549 |
| RSLM1 cosine | .8318 | .009791 | .3155 | .3869 | .5693 | 14.06 | .0045814 | 1235 | 1221 | 544 |

INT16 changed the tenth-ranked **identity** twice even without
changing top-ten sets or measured relevance. A zero p99 loss for
FP16 conceals a large single failure. On DE the archived PLSQ6
control reaches a .1856 worst paired loss; on ArguAna it loses
.6309. Neither the favorable sample nor a bad transfer establishes
a universal verdict on a codec.

### Which books, and which rows?

One global E5-small transform, 384 coordinates. Keep the four-level
per-coordinate thresholds and base centroids fixed. Code lengths in
bytes per document, **including** the common 96-byte layer once for
residual methods, before maps, model, proof and allocator overhead:

- FP32 1,536; FP16 768; INT8 or INT16 cosine 388 or 772 (one FP32
  norm); scaled IP8 uses the scale instead. The FP16 and integer
  comparisons use FP32 queries, not quantized queries.
- Centroid-only 96; TQ1 analytic inverse with computed norm 148;
  TQ1+PQ8 160. Neither analytical inverse magically supplies a
  stored norm for a different serving kernel. RSLM1 148 with compressed
  scales vs normalizing that same reconstruction as a separate control.
- LSQ32 or PLSQ8×4 132, LSQ48 or PLSQ8×6 148, including FP32 norm.
  Their **model** costs differ: at 384-D a full 32-stage LSQ table is
  12,582,912 B vs 1,572,864 B for four partitioned stages. Those costs
  are shared, not free for small collections.

[Fit](../../tools/agent-memory-bench/r4_match_codec_fit.py) only on
documents: shuffle seed 20260921; first min(4096, floor(.8 N)) indices.
No query or judgment loader in the trainer. The frozen base and TQ1
sign recipe are not refitted. Fit 8 independent 48-D PQ subspaces
after sign correction (256 centroids, 25 iterations). Also fit both LSQ
and both partitioned LSQ books with 25 train iterations, 8 training
ILS, 16 encoding ILS. Same fixed
[encoder effort](../../tools/agent-memory-bench/r4_match_recode.py)
for each matched pair. This is **transductive**: calibration documents
can be searched, not an unseen-document generalization claim. The paired
window union includes 1,120/1,120 calibration IDs on Cranfield,
4,096/4,096 on ArguAna and 595/4,096 on DE. Fitting five models
cost respectively 2,907, 7,557 and 6,280 wall seconds across the
individual fits on the shared machine. These are not serving times.

DE needs a third arm. Its archived LSQ32/48 **flat** tables are not
the #829 serving books. Check the original ordinal sequence, row,
norm, base and distinct table bytes. Compare those rows with the same
books encoded afresh under the matched recipe, then compare that
second run with the new books. Re-encoding changes search effort and
batch geometry, not only the model. The two other corpora already use
the common transferred-book encoder. In all cases a smaller vector
residual need not mean smaller loss of judged relevance.

Paired **mean loss / maximum loss / top-ten overlap** after THQ128.
Middle column isolates the encoder on DE, not an additional fit.
The comparison of the last two columns on DE is the controlled
book change.

| Corpus / codec | Original or transferred | Same books re-encoded | In-domain fit |
| --- | --- | --- | --- |
| ArguAna TQ1+PQ8 | 0.00106 / 0.66667 / 0.8443 | — | 0.00538 / 0.56932 / 0.8509 |
| ArguAna LSQ32 | 0.00856 / 0.63093 / 0.8086 | — | 0.00877 / 0.64379 / 0.8750 |
| ArguAna LSQ48 | 0.00780 / 0.56932 / 0.8374 | — | 0.00474 / 0.50000 / 0.8944 |
| ArguAna PLSQ4 | 0.00885 / 0.64379 / 0.8226 | — | 0.00388 / 0.56932 / 0.8457 |
| ArguAna PLSQ6 | 0.00551 / 0.63093 / 0.8495 | — | 0.00742 / 0.61315 / 0.8562 |
| Cranfield TQ1+PQ8 | 0.01899 / 0.29760 / 0.8200 | — | 0.01568 / 0.24408 / 0.8396 |
| Cranfield LSQ32 | 0.01372 / 0.34908 / 0.7876 | — | 0.00469 / 0.14607 / 0.9227 |
| Cranfield LSQ48 | 0.01310 / 0.24377 / 0.8196 | — | 0.00721 / 0.13744 / 0.9191 |
| Cranfield PLSQ4 | 0.02602 / 0.34908 / 0.7964 | — | 0.02046 / 0.34908 / 0.7302 |
| Cranfield PLSQ6 | 0.01708 / 0.31446 / 0.8276 | — | 0.02004 / 0.30885 / 0.8040 |
| DE TQ1+PQ8 | -0.00633 / 0.33333 / 0.9079 | -0.00633 / 0.33333 / 0.9079 | -0.00257 / 0.33333 / 0.9132 |
| DE LSQ32 | -0.00096 / 0.36907 / 0.8691 | 0.00346 / 0.36907 / 0.8842 | 0.00379 / 0.50000 / 0.8783 |
| DE LSQ48 | 0.02250 / 0.56932 / 0.8691 | 0.00121 / 0.36907 / 0.8961 | 0.01135 / 0.50000 / 0.9053 |
| DE PLSQ4 | -0.00055 / 0.36907 / 0.8836 | 0.00248 / 0.50000 / 0.8914 | 0.00339 / 0.36907 / 0.8947 |
| DE PLSQ6 | 0.00179 / 0.18559 / 0.9020 | -0.00920 / 0.30657 / 0.9158 | -0.00397 / 0.38685 / 0.9059 |

For DE LSQ48 most of the apparent difference is already present
**without refitting**. For Cranfield LSQ32 the new books help both
mean and maximum, but ArguAna LSQ32 gains .0664 overlap while its
maximum gets worse. No fitted model fixes ArguAna at the existing
.25 limit. Neither changing the book nor raising THQ depth is a
general solution. Retain the old gates and the per-query controls.

## Which requests fail, and why?

The [#829 replay](../../tools/agent-memory-bench/r4_match_replay.py)
agrees on all 22,275 Cranfield and 138,699 ArguAna nDCG values for
11 shared arms × 3 routes × 3 depths. This checks relevance arithmetic,
not every latent ordering. For the direct and R4→128 counterexamples
it also compares the order on the union of both returned top tens
using an independent inverse. The following are zero-based **document
ordinals**; ranks are one-based.

- ArguAna `test-law-hrpepthwuto-con03a`. Direct, no ANN, no THQ:
  1540 beats 6775 by .00011762 (.86820259 vs .86808497). INT8
  cosine gives .86821093 vs .86822138. Top-ten membership is unchanged
  but the single positive moves from first to second. Loss .369070.
  Same inversion on flat→128 and R4→128. No router fix can recover
  that order when both documents already survive.
- `test-society-mmcpsgfhbf-con02a`, flat→128. Even FP16 cosine puts
  2650 ahead of 2653. FP32 was .89645418 vs .89644938 for 2653 vs
  2650; now .89644692 vs .89644934. The same .369070 loss with a
  teacher margin under five millionths. The loss is not proportional
  to coordinate error.
- `test-digital-freedoms-efsappgdfp-con03a`. Direct PQ lowers 2406
  from .88517796 to .87558548 and raises 8305 from .88198963 to
  .88690616. The positive drops 1→7; loss .666667, also seen after
  R4→128 and flat→128. The latter mean loss of .001061 does not
  communicate that failure.
- `test-culture-mmctghwbsa-pro03a`. LSQ32 moves 2230 from rank 2
  (.85678915) to **11** (.84912194) on flat→128. Loss .630930;
  it leaves the direct top ten too. A rule looking only at FP32
  10/11 swaps misses displacement from higher ranks.
- Cranfield query 119. With and without R4→128, document 925 drops
  2→7 under PQ. Loss .297596. On query 95 one of two positives (661)
  drops 1→4 under direct LSQ32. nDCG changes from .613147 to .264068.

### Paying for precision

Fixed rule from the protocol: if any adjacent estimated gap through
10/11 is ≤ .001, rerank only the leading 20. On ArguAna flat→128
PQ this triggered 1,390/1,401 times. Even spending 42,700,800 total
FP32 bytes (20 × 1536 per triggered request) left five regressions
and a .386853 maximum. The corresponding FP16 payload was 21,350,400
bytes for six regressions and the same maximum. The heuristic tests
nearby **estimated** scores only. It cannot guarantee that an exact
winner is inside those 20 or identify every incorrect order.

The separate [interval experiment](../../tools/agent-memory-bench/r4_match_bounds.py)
deliberately allows refusal. Use a rounded-up FP16 L2 residual norm
per row (2 extra bytes), the actual query norm and an arithmetic margin
for bounded, finite 384-D inputs; compare each leading lower bound
against every remaining upper bound with ordinal tie handling.
Read the original FP32 row on unresolved overlap, at most 20 times.
The offline oracle checks all intervals and every complete order,
even where no higher-precision access was charged.

| Initial code | Refusals / 7,112 | Total FP32 reads incl. failures | Max reads | Mean reads at 128: Arg / Cran / DE |
| --- | ---: | ---: | ---: | --- |
| FP16 | 0 | 22,660 | 12 | 3.318 / 3.253 / 2.020 |
| INT16 | 0 | 4,480 | 8 | .692 / .484 / .289 |
| INT8 | 1,655 | 115,912 | 20 | 16.381 / 17.520 / 14.145 |
| TQ1+PQ8 | 7,112 | 142,240 | 20 | 20 / 20 / 20 |
| LSQ32 | 7,112 | 142,240 | 20 | 20 / 20 / 20 |

Four windows per query on flat (DE: legacy). Zero incorrect returned
orders. INT8 at 128 refused 335, 82 and 10 respectively. This bound is
too loose for both residual codecs. A refusal is **not** a match. Both
16-bit arms require access to exact originals, roughly tripling their
standalone vector payload if those originals are co-resident. No claim
about bitwise re-embedding, interval arithmetic on other platforms,
reader latency, or certification of the upstream shortlist.

## Role decision

A cell saying **not tested** is not a failure or a suggested capability.
A candidate is an internal research option, not a passed release gate.
The [address comparison](2026-12-15-r4-matched-routing.md) uses K1 over
raw representative means and FF over at most 32 shared rows per cell.
Its arithmetic is not interchangeable with final cosine scoring.

| Representation | Coarse K1 | Fine FF | Document filter | Final |
| --- | --- | --- | --- | --- |
| FP32 | Reference | Reference | Exhaustive teacher | Exact on supplied rows, still needs complete route and source evidence |
| THQ interval, 96 B | Candidate, measure extra FF rows | Not tested in paired FF | Useful at 128; test depth per corpus | Not a final cosine score; centroid dot is a separate weak control |
| TQ1+PQ8 | Candidate with restored magnitude | Not tested in paired FF | Not tested in this comparison | Native parity; average gains do not certify worst-case order |
| INT8 | Historical address arithmetic only | Candidate on shared documents | Not tested here | Paired flips even without ANN; interval rescue often refuses |
| FP16 | Not tested | Candidate on shared documents | Not tested here | Near ties remain; bounded interval check worked with originals |
| INT16 | Not tested | Not tested | Not tested | Bounded refinement control, not a compact-only guarantee |
| LSQ32 / LSQ48 | Not tested | Not tested | Not tested | Book and encoder dependent; no general replacement for FP32 |
| PLSQ4 / PLSQ6 | Not tested | Not tested | Not tested | Smaller tables; reassess tail on each collection |
| TQ1 / RSLM1 | Not tested | Not tested | Not tested | Inverse controls; no new native or persisted profile |

Keep TQ1+PQ8 and LSQ32 as independently reviewable scorers. Do not
ship them as a universal fidelity profile. K1 compression, full-vector
retention, mandatory access checks and exact ordering are separate
choices. Do not silently charge zero for originals when a rescue reads
them. No gate change or claim of generalization to new traffic.

## Reproduce the final comparison

First follow the [routing commands](2026-12-15-r4-matched-routing.md)
through verification of W/windows-1, W/codes-1, W/prototype-1,
and replay of the supplied windows. Use the same input roots A, S, R
and binary B/r4_screen. R includes the previous native runs and
layers-1. Use four numeric threads and Faiss 1.15.0. C is a corpus
key; run the first recode line **once each** for cran, arg and de.
Do not place large outputs under version control. The historical
archive command requires a fresh destination. Only resume a stopped
recode with the same recipe; an incomplete block is not a cache hit.

```text
gh release download evidence/fresh-packed-quality-v9 --repo LimiNode/agent-memory-cpp --pattern fresh-packed-quality-v9.zip --dir W/old467
python T/r4_match_archive.py A W B/r4_screen W/archive-2
python T/r4_match_codec_fit.py A S W/fit-v1
python T/r4_match_recode.py A S W/windows-1 W/codes-1 W/fit-v1 W/fit-codes-1 C
python T/r4_match_recode.py A S W/windows-1 W/codes-1 R/layers-1 W/transfer-3 de --transfer
python T/r4_match_quality.py A S R W/windows-1 W/codes-1 W/quality-3 --fit W/fit-v1 --refitted W/fit-codes-1 --transfer W/transfer-3
python T/r4_match_replay.py A S R W/quality-3 W/cases-1.json
python T/r4_match_bounds.py A S R W/windows-1 W/codes-1 W/intervals-1.json
python T/r4_match_summary.py W quality W/quality16.json --excerpt W/quality16-sample.json
python T/test_r4_matched_controls.py
```

Compare W/archive-2/archive.json and W/quality16-sample.json as parsed
JSON against their receipts. Keep full precision before rounding for
display. The [summarizer](../../tools/agent-memory-bench/r4_match_summary.py)
checks the query arrays, rerank charges, worst case and completeness of
the combinations. It cannot certify relevance judgments, independently
reproduce timings, or bless a new encoder. This is diagnostic work.
Leave the two locked collections unopened until independently qualified
profiles and evaluation code are frozen.
