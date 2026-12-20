# Codec evaluation report

This document is the consolidated navigation report for codec research. It
separates algorithmic quality, native compressed retrieval, full-corpus flat
serving, and persistent MDBX layout. A check mark means that the cited receipt
contains that measurement; `pending` means that no result is inferred from a
different representation.

The serving comparison has three canonical modes: full-flat packed 1M,
Prototype-IVF/balanced routed cascade, and Modern R4 cascade. Their exact
contracts and planned matched matrix are in
[`2026-10-02-serving-mode-bakeoff.md`](2026-10-02-serving-mode-bakeoff.md).
The fixed-top128 candidate-local scorer is diagnostic only and is not a fourth
production mode.

## Status matrix

| Arm | Algorithmic quality | Native compressed cascade | Full 1M flat | MDBX persistence |
| --- | --- | --- | --- | --- |
| LSQ32 | measured | **packed 3-mode matrix** | **measured (1M packed flat)** | [side only](#which-persistence-measurements-exist) |
| LSQ48 | measured | **packed 3-mode matrix** | **measured (1M packed flat)** | pending |
| PLSQ8x6x8 | measured | **packed 3-mode matrix** | **measured (1M packed flat)** | pending |
| PLSQ8x4x8 | measured | candidate-local packed diagnostic | **measured (1M packed flat)** | pending |
| TQ1 | measured | **packed 3-mode matrix (exact reconstructed norm)** | **measured (1M packed flat)** | [side only](#which-persistence-measurements-exist) |
| TQ1+PQ8 | [matched diagnostics](#matched-final-scorers-2026-12-20); no new blind split | **packed 3-mode matrix** | **measured (1M packed flat)** | [side only](#which-persistence-measurements-exist) |
| RSLM1 | measured | **packed 3-mode matrix** | **measured (1M packed flat)** | pending |
| INT8 reference | exact reconstructed-cosine control | exact reconstructed-cosine control | measured | measured |
| INT8 matched R4 control | control | **measured (matched R4)** | n/a | n/a |

The quality rows are the historical qrels study in
[`2026-09-22-faithful-binary-followups.md`](2026-09-22-faithful-binary-followups.md).
They are not interchangeable with latency rows: quality uses qrels and
candidate-overlap diagnostics, while serving rows require the same native
packed scorer and candidate topology.

The canonical three-mode downstream completion receipt is
[`2026-10-02-three-mode-bakeoff.completion.json`](2026-10-02-three-mode-bakeoff.completion.json);
it currently validates `21/21` packed serving rows, including mode/family/codec
identity, raw/audit hashes, independent scorer receipts, and the Modern-R4
semantic candidate identity. Prototype-IVF receipts are bound to the selected
calibrated route; this remains a checkpoint until fresh qrels and
finalist-specific MDBX persistence are complete.

## Row and query accounting (384 dimensions)

These are logical bytes of the **named scorer**, not MDBX file sizes. Full
means all per-document inputs required by that path. Increment assumes that
the exact same 96-byte packed ordinal THQ row is already retained, with
identical coordinate order, thresholds, transform, document revision and
model provenance. A 144-byte thermometer, a different transform or a
different generation does not qualify. A split read may still fetch both
buffers; a combined row may still duplicate the base. Neither is free I/O.

| Scorer | Full B/row | Increment B/row | Shared model B | Query LUT B | Per-row work and access |
| --- | ---: | ---: | ---: | ---: | --- |
| FP32 exact | 1,536 | 1,536 | none | none | 384 coordinates, dot and norm; no THQ reuse |
| INT8 symmetric #789 | 384 | 384 | none | none | 384 signed coordinates, derive norm; zero point 0, positive scale cancels |
| Historical INT8 cosine | 392 | 392 | none | none | Code + scale + inverse norm; 388 B scale-only is a distinct layout |
| THQ4 interval #771 / byte LUT #817 | 96 | 0 | 4,608 thresholds | 12,288 / 98,304 | 384 binary64 or 96 binary32 lookups, different reductions |
| LSQ32 #823 | **132** | **36** | **12,589,056** | **262,144** | 96 THQ + 32 codes + 4 norm; 128 binary64 lookups |
| LSQ48 historical | 148 | 52 | 18,880,512 | 294,912 | 96 + 48 + 4; 144 binary64 lookups (full stage LUT) |
| PLSQ8x4x8 flat | 132 | 36 | 1,579,008 | 131,072 | 96 + 32 + 4; 128 binary32 lookups |
| PLSQ8x6x8 flat | 148 | 52 | 2,365,440 | 147,456 | 96 + 48 + 4; 144 binary32 lookups |
| TQ1 flat | 148 persisted; 156 resident | 52; 60 | 6,144 + fixed transform | 147,456 | 96 + 48 signs + 4 scale; norm² side array adds 8 at runtime, 144 lookups |
| TQ1+PQ8 #819 | 160 | 64 | 399,360 + fixed transform | 311,296 | 96 + 48 signs + 4 scale + 8 PQ + 4 final norm; 152 binary64 lookups |
| RSLM1 flat | 152 | 56 | 6,144 + fixed C4/transform | 208,896 | 96 + 48 symbols + two 2-byte scales + 4 final norm; 96 base + 96 residual lookups |

LUT sizes are logical prepared tables, **not** peak RSS: add the input query
(1,536 B), norm/identity, any transformed query and per-thread scratch.
FP32/INT8 do not need learned codebooks. Model figures include THQ centroids
(384 × 4 × 4 B) where used; encoding thresholds and routing models are
separate. LSQ stages have 256 × 384 FP32 coefficients each; PLSQ uses
48-dimensional subspaces. RSLM1's built-in C4 adds 256 B plus the fixed
permutation/sign map. Its direct transform path can recompute the norm
(148 B total) instead of retaining the flat norm. The optional intermediate
TQ norm in the two-stage TQ1+PQ8 layout makes 164/68 B, not 160/64.
For one million LSQ32 rows the row term is **125.89 MiB**, or **34.33 MiB**
extra over shared THQ, plus the shared model and concurrent query state.
Model and LUT equality must be established separately from THQ row reuse:
an interval distance table is not a centroid dot-product table.

Sources: [LSQ32](../../src/agent_memory/index/PackedLsq32ScorerInternal.hpp),
[TQ1+PQ8](../../src/agent_memory/index/PackedTq1Pq8ScorerInternal.hpp),
[LSQ48 and INT8](../../tools/agent-memory-bench/native-full-corpus-codec-benchmark.cpp),
[PLSQ](../../tools/agent-memory-bench/native-plsq-benchmark.cpp),
[TQ1](../../tools/agent-memory-bench/native-tq1-full-benchmark.cpp) and
[RSLM1](../../tools/agent-memory-bench/native-rslm1-benchmark.cpp).
The [evidence index snapshot](https://github.com/LimiNode/agent-memory-cpp/blob/45fcd1d7fc4c53b84fbe3367855ef66f487cdea9/guides/experiments/evidence-index.md)
is a Draft navigation aid, not new qualification. For timing, distinguish
direct packed computation from full/partial LUT preparation. Charge gathering,
IDs, offsets, keys, revision checks, pages/cache misses and physical reads
separately. They are **unmeasured** by these byte counts.

## Matched final scorers (2026-12-20)

**Question.** On identical eligible documents, does replacing FP32 by a
smaller final scorer damage relevance, and what must actually be stored and
read? We expected some teacher displacement even at unchanged nDCG.
[Input and result pins](r4-matched-pools.receipt.json) ·
[route and transfer controls](r4-routing-evidence-ledger.md#transfer-and-fusion-controls-2026-12-20).

The [live DE route](r4-routing-evidence-ledger.md#live-replay-and-matched-routing-frontier-2026-12-20)
uses the refit width-16 heads, A8192, three seeds, whole last posting
(762,082 entries, not 760,000). #817's binary32 interval LUT selected the
historical **ordered** 152 × 128 IDs exactly; 18,362 unique. Every finalist
uses that same shortlist. Of 1,520 exact Top-10 positions, 11 are lost on
routing and **zero more** to THQ128. Exact full nDCG@10 / MRR@10:
0.65403 / 0.67784. No new blind set: 76 configuration + 76 internal.
The two rightmost columns use separate, already exposed native #829
streams: ArguAna (A, 1,401) and Cranfield (C, 225), frozen screen route,
THQ128. They are **not** runs of the DE route on those collections.

Absolute retention divides by 1,520; conditional by 1,509 surviving
teachers, not by the overlap with a new local top ten. Relevance uses
graded gain (2^grade − 1), binary on A/C, and the first positive for MRR.
All drops are per-query nDCG@10 vs FP32 **on that shortlist**; large
means at least 0.10 absolute. No selection margin was refit.

| Final | DE teacher hits (absolute / conditional) | DE nDCG / MRR | DE worse / large | A / C nDCG | A / C large |
| --- | ---: | ---: | ---: | ---: | ---: |
| `fp` | 1509 (99.28% / 100.00%) | 0.65420 / 0.67784 | 0 / 0 | 0.39047 / 0.41669 | 0 / 0 |
| `pq` | 1373 (90.33% / 90.99%) | 0.66053 / 0.69638 | 40 / 9 | 0.38936 / 0.39878 | 106 / 29 |
| `tq` | 1367 (89.93% / 90.59%) | 0.65918 / 0.69315 | 39 / 12 | 0.38751 / 0.39784 | 118 / 36 |
| `lsq32` | 1316 (86.58% / 87.21%) | 0.65516 / 0.68226 | 48 / 12 | 0.38572 / 0.40236 | 149 / 31 |
| `lsq48` | 1317 (86.64% / 87.28%) | 0.63170 / 0.65927 | 58 / 19 | 0.38620 / 0.40417 | 123 / 26 |
| `plsq4` | 1335 (87.83% / 88.47%) | 0.65475 / 0.67674 | 44 / 13 | 0.38396 / 0.39070 | 138 / 37 |
| `plsq6` | 1365 (89.80% / 90.46%) | 0.65241 / 0.67733 | 43 / 6 | 0.38792 / 0.39919 | 116 / 27 |
| `direct384` | 1504 (98.95% / 99.67%) | 0.65699 / 0.68198 | 3 / 0 | 0.39067 / 0.41791 | 3 / 0 |
| `historical392` | 1504 (98.95% / 99.67%) | 0.65699 / 0.68198 | 3 / 0 | 0.39067 / 0.41791 | 3 / 0 |
| `int8` | 1504 (98.95% / 99.67%) | 0.65699 / 0.68198 | 3 / 0 | 0.39067 / 0.41791 | 3 / 0 |
| `ip8` | 1500 (98.68% / 99.40%) | 0.65618 / 0.68155 | 10 / 1 | 0.38992 / 0.41626 | 12 / 1 |
| `rslm1` | 1358 (89.34% / 89.99%) | 0.65740 / 0.68204 | 51 / 7 | 0.38392 / 0.40113 | 139 / 35 |
| `rslm1cos` | 1358 (89.34% / 89.99%) | 0.65822 / 0.68500 | 49 / 6 | 0.38312 / 0.40164 | 133 / 30 |
| `thq` | 1236 (81.32% / 81.91%) | 0.63797 / 0.67253 | 62 / 26 | 0.38058 / 0.37627 | 214 / 55 |

### What the averages miss

On ArguAna the exact teacher loses 887 positions in routing and one at
THQ128. TQ1+PQ8 then loses **1,312** of the remaining 13,122: 11,810
of 14,010 overall (84.30%; conditional 90.00%). Yet mean nDCG changes from
0.39046694 to 0.38935802 (−0.28% relative) and MRR from 0.31908387 to
0.31766794. Counts for 0/1/2/3/4/5 *final* losses are
491/593/247/58/9/3. Of 1,111 queries with changed Top-10 membership,
795 have both metrics unchanged (within 1e-12). Across **all** queries,
including order-only changes, nDCG is worse on 205 and better on 194;
p05 delta −0.20025, worst −0.66667 at zero-based query 93 (MRR −0.85714).
On Cranfield losses are 12 / 6 / 391; MRR falls from 0.62798 to 0.59370
and nDCG is worse on 96, better on 51. A small mean change is neither a
bound on an individual query nor a cross-corpus guarantee.

Even on DE, TQ1+PQ8 improves the mean while hurting 40 queries
(p05 −0.11087, worst −0.33333). LSQ32 has p05 −0.14253 and worst
−0.36907. Split means for PQ are 0.65998 / 0.66107 vs 0.64822 / 0.66211
for LSQ32. Comparing only the combined means conceals the reversal.
All arms retain per-query rankings, stage hits, nDCG and MRR offline.

Of the other 290 ArguAna queries with the **same local Top-10 set**,
44 lose nDCG and 39 gain. Sixteen of the 106 large drops are thus
**order only**; 90 accompany a membership change. Zero final teacher
loss is different again: 491 such queries, 26 large drops. One can
replace a non-teacher without losing another teacher position.

Descriptive paired sensitivity (10,000 resamples of whole queries per
collection with replacement, NumPy default RNG reset to 20261220,
2.5/97.5 percentiles of mean TQ1+PQ8 minus local FP32, absolute):

| Split | nDCG@10 range | MRR@10 range |
| --- | ---: | ---: |
| DE (76 + 76) | −.00720 to +.02037 | −.00044 to +.03869 |
| ArguAna | −.00754 to +.00507 | −.00853 to +.00550 |
| Cranfield | −.02750 to −.00839 | −.05959 to −.01102 |

This reweights the observed queries, not corpus construction, training,
selection or dependencies among topics. It does not show equivalence
on ArguAna or guarantee a DE improvement.

### Costs on the same DE shortlists

Release, GNU 15.2 (no contraction) / MSVC 19.44 (strict), Xeon E5-2696 v3.
Compute columns in **microseconds**: p50 one-time LUT preparation / p50
gather, score and Top-10 / p95 per-query sum. One warm pass and eight
rotating timed passes per query, using each query's median; preparation
once, fixed order. Common initial query copy and norms, side encoding,
model construction, routing, I/O and instrumentation outside the scoring
call are excluded. Zero preparation means no extra LUT. Research process
holds several model/table alternatives at once. The upstream A8192 filter
itself cost p50 148 + 1,168 µs GNU, 182 + 1,279 µs MSVC (prepare + gather,
ADC and Top-128). Reusing its results avoids a second THQ pass.

| Final | Full / extra B | GNU µs | MSVC µs | Pages / KiB | Read p50 / p95 ms | 1M pages¹ |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `fp` | 1536 / 1536 | 0.0 / 60.9 / 66.9 | 0.0 / 68.3 / 79.2 | 146.0 / 583.8 | 437.6 / 696.7 | 150.7 |
| `pq` | 160 / 64 | 571.1 / 40.8 / 686.5 | 659.2 / 38.7 / 767.7 | 90.7 / 362.6 | 15.8 / 20.4 | 113.8 |
| `tq` | 156 / 60 | 285.1 / 37.1 / 382.5 | 349.4 / 33.7 / 446.0 | 90.8 / 363.0 | 16.3 / 19.2 | 115.4 |
| `lsq32` | 132 / 36 | 5841.1 / 32.7 / 6408.6 | 5807.0 / 30.3 / 6430.0 | 78.9 / 315.4 | 13.7 / 17.1 | 113.8 |
| `lsq48` | 148 / 52 | 6032.8 / 37.0 / 6513.7 | 6183.0 / 34.9 / 6692.8 | 87.6 / 350.2 | 15.1 / 17.4 | 114.9 |
| `plsq4` | 132 / 36 | 650.8 / 30.8 / 788.6 | 780.0 / 29.4 / 919.3 | 78.9 / 315.4 | 13.0 / 20.5 | 113.8 |
| `plsq6` | 148 / 52 | 915.5 / 35.6 / 1103.7 | 1079.0 / 33.6 / 1288.3 | 87.6 / 350.2 | 14.4 / 20.6 | 114.9 |
| `direct384` | 384 / 384 | 0.0 / 126.5 / 136.3 | 0.0 / 126.7 / 133.3 | 116.7 / 466.8 | 220.2 / 320.3 | 123.3 |
| `historical392` | 392 / 392 | 0.0 / 53.8 / 57.2 | 0.0 / 56.5 / 59.1 | 120.3 / 481.1 | 208.3 / 292.3 | 126.8 |
| `int8` | 388 / 388 | 0.0 / 55.8 / 59.9 | 0.0 / 58.4 / 60.8 | 120.1 / 480.5 | 232.8 / 460.1 | 127.3 |
| `ip8` | 388 / 388 | 0.0 / 55.1 / 56.7 | 0.0 / 57.5 / 59.5 | 120.1 / 480.5 | 201.1 / 302.7 | 127.3 |
| `rslm1` | 148 / 52 | 111.7 / 99.0 / 250.1 | 168.2 / 98.8 / 306.0 | 87.6 / 350.2 | 16.4 / 33.0 | 114.9 |
| `rslm1cos` | 148 / 52 | 6.2 / 739.5 / 803.7 | 6.4 / 839.9 / 883.6 | 87.6 / 350.2 | 16.4 / 33.0 | 114.9 |
| `thq` | 96 / 0 | 133.9 / 14.5 / 168.0 | 207.3 / 16.8 / 315.9 | 98.8 / 395.0 | 17.4 / 48.7 | 116.0 |

**Separate access control.** The last three columns refer to the extra
stream **alone** (THQ row shows the base). On a Windows HDD, 128 rows
per query from the sorted union of 18,362, one synchronous unbuffered
request per distinct 4 KiB page. Mean pages and actual KiB returned,
including short last pages; p50 and p95 of read loop only. 13 physical
layers × 152, 824,121,776 bytes, all gathers compared byte-for-byte.
Both RSLM methods read the same layer. Repeated with the committed
page helper after its digest changed; all 1,976 byte/page counts and
input hashes agreed. Timings shown are from the pinned run.

¹ Mean **projected**, not measured, pages at original 1M row ordinals.
These are not MDBX, cold-device or end-to-end times. The packed files
differ in size, locality and cache exposure; grouped layer order, device
caching and concurrent host work confound times. If base rows were not
retained, charge them again: 78.9 + 98.8 pages for split LSQ32 can exceed
146.0 for FP32 even with far fewer logical bytes. Keeping the 128 selected
bases costs 12,288 bytes per query before IDs. A contiguous 132-byte row
would have a different access pattern; do not sum p95s.

**Exact implementations.** [The private screen](../../tools/r4-composition-screen/main.cpp)
uses FP32 input / binary64 dot (`fp`), symmetric signed INT8 cosine
(#789 `direct384`, including identity checks), FP32-order inverse-norm
cosine (`historical392`), binary64 dot divided by the query and stored
FP32 code norms (`int8`), or scaled dot (`ip8`, not cosine). The latter
two require one different FP32 scalar each. INT8 sides are generated
from the selected rows, not read from an original 1M sidecar.

`thq` ranks by negative squared distance to ordinal intervals. The
other shared-base methods use centroid reconstruction. For this screen
LSQ/PLSQ use additive cosine with packed final norms; PLSQ uses binary64
LUTs (262,144 / 294,912 B), not the flat binary32 sizes above.
`tq` is Walsh sign-residual cosine with an 8-byte norm and two binary64
tables (294,912 B). `pq` is **TQ1+PQ8** with its own corrected norm,
not generic PQ. `rslm1` uses an outer-scaled dot with a 196,608 B base
table; `rslm1cos` directly computes the reconstructed norm without that
table. Both retain two 16-bit scales and a 1,536 B rotated query.
The table reports each logically required row, not the combined resident
buffers used to benchmark several alternatives.

### Which profiles survive different constraints?

The [two-report check](../../tools/agent-memory-bench/r4_matched_fronts.py)
takes the frozen GNU and MSVC `matched.json` in that order. On the 14
DE rows above, keep a point unless another is no worse on **all** named
axes and strictly better on at least one. Maximize quality and retained
teachers; minimize everything else. Cost is per query including preparation
and selection, not the sum of quantiles, an isolated dot, or file I/O.

| Axes | Non-dominated final scorers |
| --- | --- |
| Resident bytes, teacher hits | thq, plsq4, plsq6, tq, pq, direct384, fp |
| Resident bytes, nDCG, MRR | thq, lsq32, rslm1cos, tq, pq |
| Resident bytes, ≥0.10 nDCG losses | thq, lsq32, plsq6, rslm1cos, direct384 |
| GNU and MSVC p95, teacher hits | ip8, historical392, fp |
| GNU and MSVC p95, nDCG, ≥0.10 losses | ip8, historical392, rslm1, rslm1cos, tq, pq |

**Use by stage.** Keep K8/FF and IVF centroids in routing, not in this
final-score comparison. Prefer retained FP32 as the reference; symmetric
INT8 is a high-retention control when row bytes matter. THQ as a shared
preselector and THQ as a final are different trades. LSQ32 offers a
36-byte increment and good judged means but its tables are expensive to
build per request. TQ and TQ1+PQ8 warrant separate tests where an extra
4 bytes resident or a larger table matters. These are empirical slices
of the same exposed sample, not significance tests. A small timing change
can exchange neighbors. None accounts for fetching the base, loading the
model from cold storage or maintaining a third representation. The table
does not qualify generic PQ, a different LSQ assignment, or a release
default.

### Equivalence and non-equivalence

- All 272,384 final binary64 scores (14 × 19,456) were byte-identical
  across compilers. An [independent decoder](../../tools/agent-memory-bench/r4_matched_oracle.py)
  agreed on every ordered Top-10, without a rank tolerance. Absolute
  score maxima: 0 for byte ADC and the FP32-order INT8 control,
  ≤2.34e-15 for other FP/INT8/additive methods and ≤7.76e-9 for the
  Walsh and RSLM methods. Numerical agreement is not a reviewer sign-off.
- #827 supplies the TQ side encoder, not a released API. Against the
  archived 64-byte sides all IDs, signs and PQ indices match. Scales
  differ by one FP32 ULP on 3,743 rows, final norms on 4,166. Through
  the same kernel only ranks 76/77 swap at query 147 (zero-based query,
  one-based ranks), maximum score change 1.073e-7, no Top-10 change.
- **Rejected setup:** the first local staging mixed flat LSQ side rows
  with same-width screen tables. The corrected DE run extracts tables,
  codes and norms from the same pinned flat payload. Substituting
  the screen books in an independent reconstruction breaks the stored
  norm by >1e-6 for 18,361/18,362 LSQ32 rows and every LSQ48 row. With
  matching tables the maximum is <6.5e-8. Both PLSQ tables and the PQ
  residual table are identical across those two sources. Model identity
  must be checked before scoring; a norm check alone can miss a swap.

### Same lists, same LSQ tables, different codes

The name "strong" covers several experiments. Match by **model,
assignment and denominator**, not by width. On the same 18,362
documents the flat 1M experiment and the 25 September candidate
experiment share one model file (`0f8fc9d3…`, distinct books per
width). After joining by document ID, all repeated IDs have consistent
codes and norms within each experiment. **Zero** full codes agree
across those two experiments, at either width.

The [25 September producer](https://github.com/LimiNode/agent-memory-cpp/blob/348efbd24e088e2e59728df622750f89fad7c8eb/tools/agent-memory-bench/run-thq-faiss-lsq-replay.py#L143-L146)
used 25,000 training rows, 25 train iterations, 8 train ILS steps and
effective seed 20260925 **plus width**. It encoded the sorted union
with 16 ILS steps, 4 ICM iterations and 4 perturbations. The old
receipt's single seed is not the effective per-width seed. Replacing
just the LSQ sides and norms in the matched screen reproduced its
152/152 ordered tens per width. The GNU and MSVC score streams agree
bitwise; all 12 non-LSQ streams are unchanged. Independent binary64
reconstruction differs by ≤2.34e-15. Timings above apply to flat.

[Controlled re-encoding](../../tools/agent-memory-bench/r4_matched_books.py)
uses the same 18,362 rows and 16/4/4 assignment settings for *both*
book sets, seed 20260921, one CPU thread, no fitting. Only compare
the two "new" rows within a width to isolate the books. Scores there
are decoded for ranking; they are **not** native timings. "Changed"
counts ordered tens vs the flat baseline, and "large" is vs matched
FP32 as above.

| Width | Stored or new assignments / books | Teacher hits | nDCG / MRR | Changed / large |
| --- | --- | ---: | ---: | ---: |
| 32 | 1M flat / 25 Sep | 1316 | .65516 / .68226 | 0 / 12 |
| 32 | 25 Sep saved / 25 Sep | 1354 | .66021 / .69700 | 152 / 8 |
| 32 | 22 Sep saved / 22 Sep | 1348 | .65726 / .68222 | 152 / 9 |
| 32 | 26 Sep saved / screen | 1356 | .65934 / .68528 | 152 / 7 |
| 32 | new / 25 Sep | 1353 | .65286 / .68150 | 151 / 8 |
| 32 | new / screen | 1357 | .65035 / .68271 | 150 / 10 |
| 48 | 1M flat / 25 Sep | 1317 | .63170 / .65927 | 0 / 19 |
| 48 | 25 Sep saved / 25 Sep | 1370 | .64423 / .66986 | 152 / 14 |
| 48 | 22 Sep saved / screen | 1359 | .66151 / .68585 | 152 / 8 |
| 48 | new / 25 Sep | 1367 | .64522 / .67796 | 151 / 14 |
| 48 | new / screen | 1369 | .66736 / .70146 | 152 / 6 |

"Screen" is **not** a matched pair trained with one seed. LSQ48
uses the [22 September books](2026-09-23-native-compressed-lsq.receipt.json)
([producer](https://github.com/LimiNode/agent-memory-cpp/blob/b1c05cbfa26a5b27a4d79bdaea5491015c20bdbd/tools/agent-memory-bench/run-thq-faiss-lsq-replay.py),
effective seeds 20260954/20260970). LSQ32 instead uses the
[26 September fit](2026-09-24-source-bound-residual-replay.md)
([producer](https://github.com/LimiNode/agent-memory-cpp/blob/8a16203bfc34aaeb23af13779221773da7ee19f8/tools/agent-memory-bench/run-thq-faiss-lsq-replay.py),
seed 20260926). The dates label the outer seeds. The older 32/48 and
later 32 payloads all reproduced 152/152 native ordered tens using
the current GNU packed path (independent decode, max error <2.23e-15).
Their native shortlists differ from #817 at query 37, ranks 89/90,
not in membership. Both candidate ID sequences match A8192 including
the last posting; do not compare a bare ID hash to an ID+THQ hash.

**Failed equality check, explained:** the 26 September LSQ32 source
saves FP32 norms after a binary64 reduction. The [packed writer](../../tools/agent-memory-bench/materialize-native-lsq-payload.py)
recomputes them in FP32, not by copying that column. Both reductions
of the same FP32 reconstruction reproduce their own bytes exactly.
3,973 unique rows (4,182 occurrences) differ by up to two ULPs;
the denominator change in isolation moves no rank there. Applying
the same control to the older two payloads swaps one pair each
below rank 10. Neither check relaxes the comparison for stored bytes.

Replacing just the books in the **new** comparison changes 151/150
ordered tens (32/48). No complete codeword is shared between the
flat and screen books at either width. LSQ48 gains 0.02214 nDCG but
only two teacher hits; LSQ32 gains four hits while nDCG falls 0.00251.
A candidate-union fit or assignment is not a full-corpus benchmark.
These are observed differences on an exposed split, not a selection.

#### Recomputing the 1M flat streams

For both flat streams all **2,000,000** archived norms agree exactly
with FP32 base + Faiss-decoded FP32 residual, norm in binary64 rounded
to binary32. This checks stored data independently of the search for codes.
The old flat materializer SHA (`a2ca5b92…`) has not been recovered.
The [byte check](../../tools/agent-memory-bench/r4_lsq_flat_replay.py)
uses the later [materializer](../../tools/agent-memory-bench/materialize-native-flat-finalists.py)
in memory: same two books, Faiss CPU 1.15.0, seed 74565,
ILS/ICM/perturbations = 1/1/1, contiguous ID batches of 65,536,
internal chunk 10,000. A 4,096-row call on the same initial input
matches only 76 / 48 complete codes; batch boundaries matter.

With unmodified worker pools on this Windows host (36 OpenMP,
OpenBLAS 0.3.30 at 36 for Faiss and 0.3.31.188.0 at 24 for NumPy),
both widths matched **1,000,000/1,000,000 codes and norms**, including
the hashes of all four streams. This is a byte replay, not proof of
the original generator, thread settings or portability.

**Two refused controls.** Six OpenMP workers and six BLAS workers
first failed at the block starting at 196,608. The diagnostic runner
now checks all batches before returning failure. LSQ32 remained
exact. LSQ48 failed for IDs 228245, 291069, 374254 with six BLAS
workers, and 38735, 374254, 775103, 818973 with one. Even the isolated
196,608 block changed when varying BLAS alone. Across the six unique
IDs there are six A8192 and five A16384 occurrences, **zero** in
the matched THQ128 and exact Top-10s. No effect on these lists
does not establish equivalence for a full scan. Reproduce with
`--blas-threads 6` and `--blas-threads 1` on the byte check below.
The comparison accepts no differing symbol or norm bit.

#### PLSQ: shared books, different assignments

The [2 October candidate-local PLSQ gate](2026-10-02-native-plsq-packed-cascade.result.json)
binds both `AMPLSQ01` payloads and their expected IDs. On the same held
lists (align by ID at query 105), the current GNU packed path
reproduces both 152/152 ordered tens. Independent additive decode
agrees to 2.00e-15. PLSQ8×4 / 8×6 respectively: **1,364 / 1,382**
teacher hits, .64913 / .65644 nDCG, .67184 / .68343 MRR and 11 / 10
large drops vs local FP32. Relative to the 1M flat rows, the books are
byte-identical but **no** full code agrees among 18,362 documents;
150 / 149 final orders change. This comparison varies assignment, not
just the arithmetic of the scorer.

The [candidate producer](../../tools/agent-memory-bench/run-thq-faiss-plsq-replay.py)
used 16/4/4 on the union. The flat generators for [8×4](https://github.com/LimiNode/agent-memory-cpp/blob/28184ce4c86c3fec82171f18cc0bfdb8fa9cbfd1/tools/agent-memory-bench/materialize-native-flat-finalists.py)
and [8×6](https://github.com/LimiNode/agent-memory-cpp/blob/3f48a2510ed2395325d217475aad90064093aaec/tools/agent-memory-bench/materialize-native-flat-finalists.py)
are identified by their source hashes. Using the later writer's
`make_plsq` with 1/1/1, seed 74565 per split, four OpenMP workers and
one BLAS worker, the 65,536-row calls reproduce **all** 1M codes and
norms at each width. With only 4,096 rows in the first call, just
243 / 112 codes agree. Reuse the exact row stream, not just its model.

### Historical payload checks

The [earlier matched wave](../../tools/agent-memory-bench/run-native-finalist-serving-wave.py)
used **predecoded** rows. All 152 ordered shortlists match; re-evaluating
its preserved final rankings against the same labels gives these results.
The separate packed checks above reproduce the candidate-local LSQ and
PLSQ8×6 rankings. Do **not** transfer the older wave's timings or infer
total row size from its code-byte column.

| Archived scorer | Teacher hits | nDCG / MRR | Large drops vs local FP32 |
| --- | ---: | ---: | ---: |
| LSQ32 / LSQ48 | 1,354 / 1,370 | 0.66021 / 0.69700 · 0.64423 / 0.66986 | 8 / 14 |
| PLSQ8×6 | 1,382 | 0.65644 / 0.68343 | 10 |
| TQ1 / TQ2 | 1,367 / 1,431 | 0.65918 / 0.69315 · 0.65625 / 0.67707 | 12 / 4 |
| RSLM1 | 1,358 | 0.65822 / 0.68500 | 6 |
| RSLM3 / RSLM4 | 1,464 / 1,461 | 0.65672 / 0.68148 · 0.65548 / 0.68573 | 2 / 4 |

TQ1 and RSLM1 cosine reproduce all 152 ordered final tens; the additive
families have different payloads. TQ2 and RSLM3/4 warrant consideration
but their matched native **packed** cost is not established by this check.

The [separate historical TQ1+PQ8 gate](https://github.com/LimiNode/agent-memory-cpp/blob/5891487ba276ded7a8d7b220c35f4acdabdd7e68/tools/agent-memory-bench/native-tq1-pq-direct-benchmark.cpp)
used binary64 interval LUTs. Rebuilt that exact source and reproduced
all 152 non-timing rows, including the final scores. Its THQ128 sets
match #817 but only 151 orders match: at query 105, positions 121/122,
#817's four-way FP32 reduction ties IDs 615897 and 868921 at
0.1960043311 and orders by ID. The double path prefers 868921.
Before comparing scores align **by ID**; after alignment the original
sides give 19,456 exact #819 matches. This is separate from the
query-147 encoder difference above.

### Prepared ADC cost and rank sensitivity

Separate **local** arithmetic check on the clean #795 and #817 builds
in the [installation receipt](2026-12-18-search-continuity-audit.md#clean-install-cross-check-2026-12-20).
All 762,082 A8192 interval distances: both bound binary64 scans match
their scalar oracles and each other bitwise. Against that stream the
#817 routed binary32 LUT has maximum absolute difference 6.97e-8
(max relative 2.52e-7). Sorting by distance then ID independently
confirms the same Top-128 **sets** for all 152 queries. Bound matches
all historical double orders; routed matches all screen orders, with
only the query-105 difference above. This is not a bound for other
profiles. A single-accumulator binary32 loop is not interchangeable.

MSVC Release, same #817 binary for paired times. One warm pass and
seven rotated passes on fixed prefixes. Median over queries of the
per-query median of preparation + input assembly + scoring, in µs.
Includes building the query profile and copying into a reused dense
buffer (bound) vs building borrowed views (routed). Excludes file I/O,
caller-side provenance checks, Top-K and diagnostics. Shared host under
load; read these as directional, not a threshold for dispatch.

| Rows | Bound p50 / p95 | Routed p50 / p95 | Routed faster / 152 |
| ---: | ---: | ---: | ---: |
| 128 | 118 / 176 | 174 / 491 | 0 |
| 256 | 177 / 248 | 182 / 493 | 10 |
| 512 | 285 / 355 | 229 / 540 | 133 |
| 1,024 | 525 / 652 | 286 / 650 | 144 |
| 2,048 | 998 / 1,153 | 495 / 885 | 152 |
| 5,000 | 2,420 / 2,829 | 1,080 / 1,804 | 152 |

At 512 rows the median improves but p95 worsens. At 128, scoring alone
took median 54.1 vs 15.7 µs, while preparation took 62.0 vs 157.8 µs.
This is the interval filter, not the centroid LUT for a residual codec.

### Reproduction and bounded conclusions

Use the [screen CMake project](../../tools/r4-composition-screen/CMakeLists.txt)
in Release with explicit checkouts `PACKED_SOURCE=e715b727` (#827),
`LSQ_SOURCE=1682c0be` (includes #823), `ADC_SOURCE=34d39cb2` (#817).
The private ADC headers must agree. From the
[bench directory](../../tools/agent-memory-bench/) using Python 3.11,
NumPy 2.4.6, Faiss CPU 1.15.0, threadpoolctl, the original offline
artifact tree A, refit `candidates.npz` C, #829 payload S, audit18
native result folder R, screen layers L and training folder T:

```text
python r4_matched_de.py --artifacts A --candidates C --exe EXE --out M
python r4_matched_controls.py C M --books A L
python r4_matched_reads.py M P
python r4_matched_books.py --artifacts A --matched M --candidates C --layers L --out B
python r4_lsq_flat_replay.py A
python r4_matched_tails.py S R Q
python r4_transfer_controls.py --source S --width W --reference R --training T --out U
python r4_matched_fusion.py S R F
```

W = original #203 width folder. Use fresh outputs. Run the first two
commands per compiler, direct reads on Windows. The last three commands
use the SHA-pinned pre-existing native logs, not a second fitted model.
Compare scores, rankings, pool identities and work counts; do not
require equal wall times or ZIP/container hashes on a new run.

**Profiles worth testing, not shipping:** retain an FP32 reference.
For strong teacher fidelity compare 384-byte direct INT8 with the
392-byte inverse-norm variant; account for ID validation, not just
the numeric loop. For compact sides compare TQ1+PQ8 and PLSQ8×6 at
64 / 52 additional bytes; use PLSQ8×4 and LSQ32 as the 36-byte pair.
The latter have very different table costs even with identical row
width. Preparation dominates short lists: require genuine repeated
use or lower setup cost before promoting a large-LUT cascade. Confirm
tails and end-to-end costs on fresh data and actual storage; none of
these diagnostics establishes a Product default.


## Algorithmic quality

Historical labels below quote **side payloads or code bytes** as published;
they are not comparable total storage costs. Use the accounting above for
the corresponding implementation.

| Arm | Side bytes | mean nDCG@10 | FP32 candidate overlap | Status |
| --- | ---: | ---: | ---: | --- |
| LSQ32 strong | 32 | 0.657264 | 0.890132 | measured |
| LSQ48 strong | 48 | 0.661515 | source note | measured |
| TQ1 | 52 | 0.659176 | source note | measured |
| TQ1+PQ8 | 64 | — | source note | serving measured; comparable historical qrels unavailable |
| RSLM1 cosine | 52 | 0.658220 | source note | measured |
| PLSQ8x6x8 | 52 | 0.656438 | source note | measured; packed native candidate gate |
| PLSQ8x4x8 | 36 | 0.649133 | source note | measured; packed native candidate gate |
| TQ+ direct | 56 | 0.657829 | source note | measured; native TQ/PQ gate |

These values are historical research evidence, not acceptance thresholds or a
codec winner. See the source note for p05/worst-query and teacher-overlap
columns.

## Algorithmic research history (algorithm zoo)

The table below is an inventory of the investigated families, including arms
that were rejected or deferred. A dash means that the cited experiment did not
publish a comparable value; it is not a zero. Training cost and model bytes
are likewise left unreported when the source receipt did not bind them.

| Family / variant | Code bytes | Quality / overlap evidence | Training cost | Model / decode bytes | Status | Decision and evidence |
| --- | ---: | --- | --- | ---: | --- | --- |
| LSQ32 / LSQ48 | 32 / 48 | nDCG .657264 / .661515 | measured; budget-sensitive | — | FINALIST | native packed cascade exists; [LSQ note](2026-09-23-native-compressed-lsq-result.md) |
| PLSQ8x4x8 / PLSQ8x6x8 | 36 / 52 | nDCG .649133 / .656438 | measured | — | CONTROL | packed candidate-local scorer measured; [packed PLSQ gate](2026-10-02-native-plsq-packed-cascade.md) |
| TQ1 | 52 | nDCG .659176 | measured | — | CONTROL | packed TQ1/PQ8 scorer and parity gate measured; [TQ wave](2026-09-26-packed-tq1-pq8-serving-closure.md) |
| TQ2 | — | [matched predecoded](#historical-payload-checks) nDCG .65625 | — | — | DEFERRED | no matched packed cost; [TQ wave](2026-09-24-thq-tq1-residual-correction-next-wave.md) |
| TQ+ | 56 | nDCG .657829 | measured | — | DEFERRED | quality control only until native TQ+ scorer exists; [follow-up](2026-09-22-faithful-binary-followups.md) |
| RSLM1 / RSLM2 / RSLM3 / RSLM4 | 52 / 96 / 144 / 192 | RSLM1 nDCG .658220; later rows use separate persistable-gate metrics | measured / — | — | CONTROL | faithful RSLM1 packed candidate scorer measured; [packed RSLM1 gate](2026-10-02-native-rslm1-packed-cascade.md) |
| RQ32 / RQ48 | 32 / 48 | nDCG range .651069–.659922 across seeds | measured | shared codebooks; sizes bound in source | CONTROL | additive-quantizer control, not a native winner; [RQ replay](2026-09-20-thq-faiss-additive-acceleration.md) |
| RaBitQ references | 16–52 | candidate-overlap only in the cited local replay | measured | per-variant metadata | CONTROL | useful filter reference; not an official binary-compatible implementation; [family matrix](2026-09-04-binary-code-family-matrix.md) |
| BBQ / BBQ-like references | 32–80 | candidate-overlap only in the cited local replay | measured | per-variant metadata | CONTROL | explicitly BBQ-like, not an official replay; [family matrix](2026-09-04-binary-code-family-matrix.md) |
| OPQ/PQ4/PQ8 | 16–32 | nDCG and coverage reported for the full grid | measured | codebooks/rotation measured in source | CONTROL | second-stage quality baseline; no codec selection claim; [OPQ study](2026-07-31-multilingual-autoencoder-study.md) |
| QINCo2 | — | convergence/occupancy replay recorded separately | bounded replay | — | CONTROL | paper-faithful reference, not yet a native serving arm; [corrective replay](2026-09-26-qinco2-corrective-replay.md) |
| Joint-conditioned residuals | 32–128 | bounded shell metrics; no matched native latency | measured | — | NEGATIVE | did not displace direct INT8/RSLM controls on the tested shell; [joint gate](2026-09-19-thq-joint-conditional-gate.md) |
| Learned ADC variants | 32–240 | bounded score/overlap diagnostics | measured / budget-limited | — | DEFERRED | requires a genuine packed learned-ADC scorer, not another FP32 decoder; [ADC gate](2026-09-18-thq-learned-adc-gate.md) |
| Score-weighted PQ-like ADC | 32–240 | bounded reconstruction/score metrics | measured | — | NEGATIVE | diagnostic mechanism only; not promoted to a codec; [score codec gate](2026-09-18-thq-score-codec-gate.md) |
| INT8 / THQ controls | 384 / 96 | native parity and full 1M serving measured | low / fixed control | fixed control | CONTROL | establishes the production-shaped reference path; [native control](2026-09-30-native-mdbx-segment-sweep.md) |

This inventory is deliberately broader than the serving matrix. `FINALIST`
means that both quality and native packed timing are available; `CONTROL`
means a comparison/reference arm; `NEGATIVE` records a bounded rejection on
the stated shell; `DEFERRED` means that the next required experiment is still
explicit. No row promotes an algorithm solely because its decoded FP32 path
was fast.

## Native compressed retrieval

### Three-mode status

| Codec | Full-flat packed 1M | Prototype-IVF / balanced | Modern R4 | Interpretation |
| --- | --- | --- | --- | --- |
| INT8 | measured control | **measured packed** | **measured packed** | control |
| LSQ32 | measured packed | **measured packed** | **measured packed** | finalist |
| LSQ48 | measured packed | **measured packed** | **measured packed** | finalist |
| TQ1 | measured reconstructed-cosine packed | **measured packed (exact TQ norm)** | **measured packed (exact TQ norm)** | [prototype quality](2026-10-03-fresh-packed-quality-and-layouts.md) |
| TQ1+PQ8 | measured reconstructed-cosine packed | **measured packed** | **measured packed** | [prototype quality](2026-10-03-fresh-packed-quality-and-layouts.md) |
| PLSQ8x6x8 | measured + independent replay | **measured packed** | **measured packed** | finalist |
| RSLM1 | measured faithful packed | **measured packed** | **measured packed** | finalist |

No final speed ranking is inferred from this mixed-generation table. A valid
ranking requires one harness, one warmup/repeat contract and one audit across
the same mode.

### Matched R4 final-reranker corrective control

The corrective rows below use the same frozen candidate stream and THQ
top-128 stage with one warmup and five measured repeats. The INT8 row is a
packed control; the PLSQ/RSLM rows are explicitly predecoded FP32 downstream
controls. Decode, MDBX I/O and fresh qrels are outside scope, and these
diagnostic rows are not promoted to the mandatory packed matrix.

| Final reranker | Side bytes/doc | rerank p50 ms | total p50 ms | total p95/p99 ms | audit |
| --- | ---: | ---: | ---: | ---: | --- |
| INT8 historical matched control | 388 | 0.0609 | 0.1627 | 0.2030 / 0.2592 | superseded shell; retained for provenance |
| PLSQ8x6x8 | 52 | 0.6996* | **0.6996** | 0.7810 / 0.8465 | predecoded FP32 control; not packed evidence |
| RSLM1 | 52 | 0.8891* | **0.8891** | 1.0032 / 1.0696 | predecoded FP32 control; not packed evidence |

`*` The PLSQ/RSLM runner reports a combined matched stage in this corrective
receipt; the separate codec-only scorer timings remain in their dedicated
candidate-local receipts. The complete source/hash binding is in
[`2026-10-01-native-matched-r4-final-reranker-control.result.json`](2026-10-01-native-matched-r4-final-reranker-control.result.json).

The measurements below separate the selected Prototype-IVF full-cascade
topology from candidate-local packed decode-and-score fixtures. Candidate-local
rows do not include THQ-routing latency and must not be compared as if they
were the LSQ cascade. The canonical Modern-R4 rows are in the three-mode
serving table.

| Arm | Payload | THQ p50 ms | codec p50 ms | total p50 ms | parity | Status |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| LSQ32 | 36 B | 1.224 | 2.160 | **3.386** | 152/152 | sparse-LUT selected; measured |
| LSQ48 | 52 B | 1.243 | 3.239 | **4.482** | 152/152 | sparse-LUT selected; measured |
| TQ1 | 68 | 2.272 | 0.075 | 2.775 | 152/152 | packed THQ→TQ intermediate gate, 68 B layout; [TQ gate](2026-09-26-packed-tq1-pq8-serving-closure.md) |
| TQ1+PQ8 | 64/68 | 2.251 | 0.072 | 2.813 | 152/152 | packed THQ→TQ1+PQ8 gate, 64 B final-only layout; [TQ gate](2026-09-26-packed-tq1-pq8-serving-closure.md) |
| PLSQ8x6x8 | 52 B | matched THQ top-128 | packed | **0.6996** | 152/152 | frozen R4 candidate stream → native packed scorer; [wave note](2026-10-03-native-flat-and-r4-finalist-wave.md) |
| PLSQ8x4x8 | 36 B | matched THQ top-128 | packed | **3.3612** | 152/152 | frozen R4 candidate stream → native packed scorer; [wave note](2026-10-03-native-flat-and-r4-finalist-wave.md) |
| RSLM1 | 52 B | matched THQ top-128 | packed | **0.8891** | structural audit | canonical R4 candidate stream → native packed scorer; packed reference parity remains separate; [wave note](2026-10-03-native-flat-and-r4-finalist-wave.md) |

Source: [`2026-09-23-native-compressed-lsq-result.md`](2026-09-23-native-compressed-lsq-result.md).

The LSQ routed rows use the selected sparse-LUT production scorer. Gather and
full-LUT parity implementations run only outside the timed interval; the
scorer-equity receipt is [`artifacts/lsq-scorer-bakeoff.json`](../../artifacts/lsq-scorer-bakeoff.json),
and the implementation-path contract is
[`artifacts/three-mode-performance-paths.json`](../../artifacts/three-mode-performance-paths.json).

The candidate-local packed decode-and-score gates measure the codec stage
without persisted predecoded FP32 payloads. They are not full-cascade rows:

| Arm | Payload | codec-only p50 (ms) | p95 (ms) | p99 (ms) | ordered parity | Scope |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| PLSQ8x4x8 | 36 B | 0.3801 | 0.4538 | 0.5166 | 152/152 | direct packed dot, candidate-local shell |
| PLSQ8x6x8 | 52 B | 0.5377 | 0.6136 | 0.7252 | 152/152 | direct packed dot, candidate-local shell |
| RSLM1 | 52 B | 0.8042 | 1.1402 | 1.2950 | 152/152 | direct transform-domain score, candidate-local shell |

These are candidate-local packed decode-and-score timings: candidate IDs are
already fixed by the frozen shell, so they are not end-to-end THQ-routing
latency or a direct-compressed production scorer claim. See
[`2026-10-02-native-plsq-packed-cascade.result.json`](2026-10-02-native-plsq-packed-cascade.result.json).

## Full 1M flat serving

The accepted normalized 1M receipt is an exact reconstructed-cosine INT8
control and THQ→INT8 cascade;
its payload is not a product winner or a fresh quality result. The former
scaled-dot timing remains a control-only row.

| Path | p50 ms | Interpretation |
| --- | ---: | --- |
| Direct INT8 flat exact reconstructed cosine | **407.166** | canonical 1+5 packed run; p95 417.831, p99 428.745; independent ordered top-10 replay 152/152 |
| THQ → INT8 | 83.672 | native THQ routing plus INT8 rerank |
| LSQ32 | **178.670** | 1M packed LSQ32 scan; p95 188.975, p99 209.586; one warmup + five repeats; independent ordered top-10 replay **152/152** |
| LSQ48 | **228.908** | 1M packed LSQ48 scan; p95 241.341, p99 254.029; one warmup + five repeats; independent ordered top-10 replay **152/152** |
| LSQ48 (directional historical row) | **252.526** | retained historical row; canonical receipt is the 3-mode matrix |
| PLSQ8x6x8 | **177.5215** | 1M packed PLSQ scan; p95 199.7548, p99 218.1127; one warmup + five measured repeats; independent ordered top-10 replay **152/152** |
| PLSQ8x4x8 | **148.6951** | optional 1M packed low-byte control; p95 162.0236, p99 178.5959; structural audit PASS, independent 8x4 reference replay pending |
| TQ1 | **238.600** | 1M packed TQ1 reconstructed-cosine scan; p95 246.370, p99 258.653; one warmup + five repeats; independent ordered top-10 replay **152/152** |
| TQ1+PQ8 | **289.122** | 1M packed TQ1+PQ8 scan; p95 302.801, p99 323.720; 64 B/doc persisted final norm; one warmup + five repeats; independent ordered top-10 replay **152/152** |
| RSLM1 | **245.586** | 1M faithful RSLM1 packed scan; p95 261.116, p99 272.168; 56 B/doc including final norm sidecar; one warmup + five repeats; independent ordered top-10 replay **152/152** |

The production receipt explicitly remains normalized in-memory kernel evidence;
it does not select a codec or establish an MDBX serving winner.

The refreshed PLSQ8x6x8 row is bound to the raw/audit receipt
[`2026-10-02-plsq8x6-flat-replay.result.json`](2026-10-02-plsq8x6-flat-replay.result.json);
its independent packed replay reports ordered top-10 parity for 152/152
queries. Other rows retain their documented provenance and are not silently
reinterpreted as this newer contract.

### INT8 metric correction and optimization equity

The canonical INT8 representation is packed signed codes plus scale and an
inverse code-norm sidecar (392 bytes per document including the sidecar). Its
metric is exact reconstructed cosine, not scaled dot:

`dot(code, query) / (||code|| * ||query||)`.

The sidecar norm distribution is min 0.998447, max 1.001533, mean 1.000018,
with p95 absolute deviation 0.000601 from unit norm. Exact dense and fused
native paths have ordered parity 760/760; the old scaled-dot control has only
435/760 parity against exact cosine and is therefore not used as a canonical
row. The evidence is recorded in
[`artifacts/int8-cosine-equity.audit.json`](../../artifacts/int8-cosine-equity.audit.json)
and the strict validator requires `metric=reconstructed_cosine_exact` for all
three INT8 modes.

## Persistent MDBX layout

### Corrective scorer and identity evidence (2026-10-02)

The TQ1 and TQ1+PQ8 routed rows were regenerated in separate native
invocations. TQ1 uses the persisted analytical reconstructed norm; TQ1+PQ8 uses
its own PQ-corrected final norm. Both Prototype-IVF and Modern-R4 audits report
ordered top-10 parity 152/152. RSLM1 now has an independent transform-domain
replay with the same parity. The Modern-R4 fused physical stream is bound to
the canonical candidate identity by
`artifacts/modern-r4-packed/candidate-identity.audit.json` (152/152 set and
ordered identity). These receipts are packed scorer evidence, not fresh qrels
or MDBX persistence evidence.

The completed segment sweep uses a split final-code projection (INT8 plus scale,
388 bytes per logical row), fixed bounded top-k workspaces, raw timing samples,
and independent percentile/checksum replay. The row and segment profiles now
share this compact final-code representation. The sweep varies segment size;
the bounded durable-batch sweep separately varies commit granularity.

| Gate | Result |
| --- | --- |
| Segment-size sweep | measured, 16–4096 rows, 152/152 parity |
| Durable batch sweep | measured, 1,024–1,000,000 documents per batch |
| Concurrent generation publication | pending |
| Cold OS-cache/restart/recovery | pending |
| Finalist-specific MDBX layouts | [Later side-payload study](#which-persistence-measurements-exist); no end-to-end claim |

See [`2026-09-30-native-mdbx-segment-sweep.md`](2026-09-30-native-mdbx-segment-sweep.md)
and [`2026-10-01-native-mdbx-batch-sweep.md`](2026-10-01-native-mdbx-batch-sweep.md).

### Fresh quality oracle and packed MDBX prototype (2026-10-03)

The historical canonical DE-1M qrels were opened after the serving freeze.
The exact FP32 reference covers all 305 queries and reports mean nDCG@10
`0.6723946081` and mean MRR `0.6938856135`; this is a teacher reference,
not an upper bound on judged quality. Separate the [later prototype
routes](#which-persistence-measurements-exist) from #407/#410. See
[`2026-10-03-fresh-qrels-exact.result.json`](2026-10-03-fresh-qrels-exact.result.json).

A separate prototype uses exact-oracle top-128 candidates to isolate MDBX
physical reads for a deterministic per-document INT8 proxy. Row KV measured
`0.2249 / 0.2840 / 0.3479 ms` p50/p95/p99 at 512 MiB; 4,096-row segment blobs
measured `116.8782 / 141.5308 / 151.5041 ms` at 384 MiB, with ordered parity
305/305 for both. These are not finalist-specific persistence or routed
latency evidence. See
[`2026-10-03-mdbx-packed-int8-prototype.result.json`](2026-10-03-mdbx-packed-int8-prototype.result.json).

### Which persistence measurements exist

The [305-query quality summary](2026-10-03-fresh-packed-quality.result.json)
and [later MDBX summary](2026-10-04-mdbx-finalist-storage-bakeoff.summary.json)
share route hashes `abbfb94b…` and `8cd858dc…`. The latter, labeled
`modern_r4`, is an [R4-shaped surrogate](2026-10-03-fresh-packed-quality-and-layouts.md),
**not** the live #407/#410 order. The 305 rows include the German
training and evaluation partitions; "fresh" is the historical name,
not a new holdout. Full-rank MRR there is not MRR@10 here.

The [MDBX bake-off](2026-10-04-mdbx-finalist-storage-bakeoff.md) stored
LSQ32, TQ1 and TQ1+PQ8 **sides only** (36/52/64 B) or an independent
392 B INT8 row. On the surrogate Top-128, median over three process
runs of per-query transaction p50 for LSQ32 was 0.106 ms row-KV vs
3.196 ms for 4,096-row segments. Median logical values returned:
4,608 vs 13,123,584 B. These are not physical reads or full scoring
costs. Reopening did not flush the OS cache. This updates the old
"pending" label for those prototypes only. No propagation to complete
generations, publication progress, crash recovery or the live route.

## Interpretation and next gates

The historical three-mode receipts, later side-payload study and present
fixed-list controls answer different questions. They do not establish an
end-to-end ordering. Before selecting a product profile:

1. bind all three serving modes (full-flat packed 1M, Prototype-IVF/balanced
   cascade and Modern R4) to a common corpus and measured workload;
2. freeze payloads, routes, scorer implementations, timing configuration and
   provenance manifests, then run independent audits over the raw evidence;
3. regenerate routed fresh-qrels candidates against the established exact
   oracle, reporting Recall@K, qrels-based nDCG@10/MRR and quality decomposition
   for each routed mode;
4. build the quality/latency/footprint/rebuild Pareto frontier and select only
   2–3 survivors for persistent MDBX layout, publication, cold/restart and
   recovery gates;
5. make no default or winner recommendation until those gates are complete.

Candidate-local top-128 scorer measurements remain diagnostic components, not a
fourth serving mode. Any arm that cannot produce a faithful packed payload or
independent parity receipt remains explicitly pending or blocked rather than
being filled with decoded-FP32 or legacy-contract numbers.
