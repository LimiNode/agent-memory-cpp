# Where Modern R4 loses candidates (2026-12-18)

Unsealed #830 follow-up to the [frozen replay](2026-12-15-r4-retention-drift.md)
at `e6e195cc`. Question: can we spend already computed prefix scores
more effectively without raising the candidate budget? Expect improvements
before the last scorer, not necessarily after it. This is a diagnostic
on reused development data, not a held-out result or a proposed default.

## Attribute once

Use the original query exclusions and FP32 vectors with binary64 reductions,
ties by ID. Count a teacher Top-10 member at the **first** stage where it
disappears. K1 means unreachable in the union of the chosen cells (64 per
seed, three seeds). Selection ranks those cells by their best FP32 prefix
score (first 32 rows), merges the streams, removes excluded and duplicate
IDs, and emits **whole** cells until at least 512 unique IDs. Then THQ4
interval ADC keeps at most 128, and reconstructed TQ1+PQ8 cosine returns
ten. Skip no refusals. Check against the frozen ordered native windows,
posting counts and previous totals; the extra K1 variants replace **only**
the coarse scorer. IVF below is the spherical surrogate, not a production
IVF implementation.

| ArguAna: 14,010 slots | K1 | Selection | THQ | Final PQ | Retained |
| --- | ---: | ---: | ---: | ---: | ---: |
| R4 FP32 | 292 | 595 | 1 | 1,312 | 11,810 |
| R4 K1 PQ | 388 | 517 | 1 | 1,327 | 11,777 |
| R4 K1 THQ | 223 | 689 | 1 | 1,249 | 11,848 |
| IVF FP32 | 49 | 159 | 3 | 1,988 | 11,811 |

The original FP32 gap of 679 slots is **243 at K1 and 436 at
selection**. Of the 595 selection misses, 357 were in prefixes already
scored (IVF: 7/159). K1 THQ actually reaches more leaders than FP32 but
loses more of them at emission. On Cranfield R4 loses 12, 0, 6 and
391 of 2,250 respectively. Do not charge unavailable IDs to THQ128.

Labels answer a different question. On ArguAna R4 reaches 1,358 of
1,401 judged positives, emits 1,173, filters to 1,157 and returns 871;
IVF: 1,399 → 1,391 → 1,337 → 883. Cranfield R4: 1,480 of 1,612 →
1,423 → 1,138 → 529. Neither pipeline is a relevance oracle. The frozen
static topology can use a suppressed row for ranking influence, not for
emission. It is not a test of authorization. The live replay below
removes skipped UIDs before recomputing coarse means.

## Equal limits, not equal realized cost

Use at most 512 unique IDs and 640 posting visits (including rejected
rows), **not** the prior whole-cell stopping rule. Keep the same K1 and
prefix allocation per paired query. Scan starts at row zero. Rescue
first reserves up to 64 highest eligible unique prefix scores, then
scans. Tails reserves those same scores and visits only the unexamined
suffix of each probed list. Never pad; short windows remain visible.
Neither the teacher set nor labels are inputs to selection. Compare the
same shortlist under four final scorers, each against independently
decoded scores. Count teacher hits **after** THQ128.

| ArguAna, 64 probes/seed, 32 prefix rows | Mean visits | Mean IDs | Short of 512 | FP32 | INT8 | PQ | LSQ32 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| R4 scan | 574.12 | 511.94 | 15 | 13,040 | 12,983 | 11,796 | 11,462 |
| R4 tails | 515.19 | 511.99 | 1 | 13,691 | 13,586 | 11,673 | 11,179 |
| IVF tails | 598.74 | 507.15 | 309 | 13,897 | 13,782 | 11,782 | 11,295 |

R4 rescue alone reaches 13,447 FP32 hits. Tails recovers all 429
discarded prefix leaders vs scan and 223 more non-prefix leaders
(672 → 895 of 920) **before** THQ. After THQ, FP32 improves on 473
queries, ties on 928, loses on zero. For INT8 455 improve and 15
regress. PQ loses more at the last stage (1,244 → 2,018), erasing
the gain. With scan → tails, binary nDCG@10 changes .38932 → .39205
(FP32), .38974 → .39266 (INT8), .38827 → .38976 (PQ) and .38458 →
.38393 (LSQ32). A change in overlap is not necessarily a change in
judged quality.

Cell occupancy matters. ArguAna R4 / IVF: 768 cells each, max 95 / 133,
size CV .402 / .633, 4,710 / 7,248 of 26,022 **postings** beyond row
32. At a fixed 64 probes, shortening the R4 prefix to 16 drops mean
prefix work from 5,095 to 3,037 rows but raises tails selection losses
from 25 to 998. Halving probes with width 32 moves K1 losses from 292
to 1,218; selection misses are zero but 1,324 windows underfill. At
32/16 the losses are 1,218 and 780. Cranfield has no suffix at width
32 (max 20 / 28): every tails window contains only 64 IDs. High teacher
overlap there hides substantial loss of judged positives (R4 emits
989 instead of 1,423 in the original run). These are descriptive
strata, not a claim that occupancy alone causes the topology gap.

## What saved time?

The [native screen](../../tools/r4-composition-screen/main.cpp) rotates
eight arms per query (R4 / IVF × scan / tails × repeat / memo). Memo
computes each FP32 representative dot once within the request, without
changing charged prefix slots. It does not deduplicate across queries.
The [independent replay](../../tools/agent-memory-bench/r4_selection_audit.py)
checks visit and dot counts, every ordered candidate, shortlist and
all four Top-10s. No score or label from exhaustive evaluation is passed
to the native selector. Matrices and route geometry are frozen.

ArguAna, two serial runs per compiler (M,G,G,M), Release. Nearest-rank
median µs of the **sum per request** of rank and selection, excluding
common preparation, filter, final, output and post-call teardown.
Separate stage distributions in the private logs. No latency SLA.

| Route | FP prefix dots, mean | MinGW 15.2 | MSVC 19.44 |
| --- | ---: | ---: | ---: |
| R4 scan repeat | 5,094.91 | 3129 / 3097 | 3479 / 3492 |
| R4 tails repeat | 5,094.91 | 3169 / 3119 | 3572 / 3575 |
| R4 scan memo | 3,525.34 | 2452 / 2374 | 2806 / 2780 |
| R4 tails memo | 3,525.34 | 2501 / 2420 | 2890 / 2876 |
| IVF tails memo | 2,912.00 | 1985 / 1939 | 2280 / 2269 |

Memo eliminates redundant arithmetic; tails alone is not faster. IVF
has more duplicate representatives and is cheaper here. Both pay for
FP32 prefix access. Dense seen and memo arrays cost O(N) space and
initialization on these small corpora. Do not extrapolate to one million
rows, disk traffic or a compact-only system. On the original R4 shortlist
FP32 / INT8 / TQ-only / PQ / LSQ32 retain 13,122 / 13,059 / 11,740 /
11,810 / 11,471. INT8 costs more bytes than PQ; no single stage result
settles the storage trade-off.

## What if both arms pay for exactly the same number of dots?

Separate ArguAna control in the private evidence package:
`python -B equal.py T S A R [SOURCE]`. Same eligible teacher and
three 256-cell partitions. After the 768 coarse dots, stripe the best
64 cells per seed by coarse rank then seed, read one row per cell
at a time (depth ≤32), stop at exactly B distinct eligible FP32 dots.
Order cells by best paid score, ties by stripe order. Visit exactly
448 remaining postings. Take the new distinct eligible IDs and fill
the rest of 512 from the best already scored IDs. No uncharged refill:
reject insufficient work. All 1,401 requests per arm completed with
512 THQ scores and 128 final scores per method. The selector receives
only paid scores. The offline oracle computes whole matrices separately.

| Route / B | Mean prefix reads | FP32 hits | INT8 | PQ | LSQ32 | FP32 nDCG@10 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| R4 / 1,024 | 1,146 | 9,905 | 9,894 | 9,287 | 9,041 | .32230 |
| IVF / 1,024 | 1,325 | 12,727 | 12,665 | 11,271 | 10,871 | .39046 |
| R4 / 2,048 | 2,485 | 11,873 | 11,845 | 10,694 | 10,302 | .36716 |
| IVF / 2,048 | 3,002 | 13,417 | 13,336 | 11,608 | 11,147 | .39330 |

IVF retains more at both dot counts; it also needs more prefix reads
to find unique representatives. At B=2,048, selection drops 1,840
leaders on R4 and 526 on IVF, before ADC drops 5 and 18. This is a
different allocation experiment, not a rescaling of the native times.
No padding, refusal, latency equivalence or unseen-data claim.

## All 129 live cuts

Re-encode **33,792** non-delete rows across prefix and extension with
each native encoder, verify every row hash, and decode independently.
Rebuild from the last visible version per UID at each cut. The
[rolling check](../../tools/agent-memory-bench/r4_rolling_selection.py)
compares the old whole-cell route IDs and visits for every request,
not just the last snapshot. THQ128 uses the verified ordinals; INT8
is a recomputed control. Use one Python numerical implementation for
both encoders. No query timing or qrels for synthetic changes.

8,256 requests, 82,560 teacher slots. K1, emission and THQ are first
losses. Final columns are **alternative** retained counts.

| Route | K1 | Emission | THQ | FP32 | INT8 | PQ | Visits |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Whole | 4,610 | 6,830 | 22 | 71,098 | 70,735 | 61,478 | 4,786,819 |
| Scan | 4,610 | 7,502 | 13 | 70,435 | 70,111 | 61,310 | 4,562,182 |
| Tails | 4,610 | 1,277 | 89 | 76,584 | 75,896 | 61,207 | 4,071,865 |

Tails improves FP32 and INT8 on all 129 **aggregate cuts**, using
fewer posting visits on each. It emits 4,226,824 IDs vs scan's
4,227,072 (11 short requests). PQ wins on 66 cuts, loses on 56 and
ties on seven; its final losses grow from 9,125 to 15,377. Final cut
whole / scan / tails: 555 / 549 / 611 FP32 hits out of 640. Keep the
live proof separate from the static screen. The rolling SHA covers
ordered physical IDs, a separate digest binds every cut's work and
outcomes; neither is a claim of independent native online serving.

## Reproduce

Use the frozen replay layout and contents linked at the top. T =
`tools/agent-memory-bench`, S = numerical source, R = replay inputs,
A = codec artifacts, W = extension workspace. Build Release from
`tools/r4-composition-screen` with PACKED_SOURCE at
`e715b7279a5713ed21c9c4fbe59e588ce3c8cb21`, LSQ_SOURCE at
`eb0a8b0744119016020950d69b80331386f82298`. For NAME = cran, arg,
use a fresh OUT per invocation. THRESHOLDS and CENTROIDS are
`A/legacy-tmp/thq-full-scan-v1/thq4-quantile-thresholds.f32` and
`A/legacy/rslm1-faithful-closure-v1/thq4-centroids.f32`.

```text
python -B T/test_r4_matched_controls.py
python -B T/test_r4_selection_audit.py
B/r4_screen S R/layers-1 NAME R/routes-1/NAME.routes THRESHOLDS CENTROIDS OUT --selection-audit
python -B T/r4_selection_audit.py S A R NAME --measured OUT/selection.txt
python -B T/r4_drift_replay.py S R/training-1 R/edits-1 R/journal-8 A B/r4_screen W/long-2 25cb56de211864859813ee73aefb6574108a115c301a3de477b790d12984945a --full-pass R/routes-1/arg.routes --all-routes
```

Repeat `--measured` for additional logs. Only add `--judgments SOURCE`
to the static audit with the original digest-checked data. Both ID
paths work without text or labels. Next: test lower FP32 access budgets,
account for deduplication work, and recheck relevance and underfill on
fresh distributions before any default or architecture decision.
