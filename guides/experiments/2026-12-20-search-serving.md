# Compact scans and routed search over managed MDBX

**2026-12-20 · exploratory · no activation.** The
[predeclared protocol](../../tools/search-serving-screen/PROTOCOL.md)
was committed as `2d7cf690` before scoring NFCorpus. The
[standalone runner](../../tools/search-serving-screen/README.md)
builds on `main@1682c0be`; `42302559` is the first runnable screen,
`ec2b0181` adds packed read grouping and operating-system controls,
`722ce9e4` binds the million-row inputs and adds pressure and parity
checks. `af09a3c4` interleaves FF at load. `b0d0562f` is the
measured sparse/dense gather and eligibility build; `8d2cbba4` adds
separate German transfer. See also the [profile proposal](2026-12-20-search-profile-proposal.md).
No change to the installed library, main dependency pin, formats, public
retrieval contracts, release or the disposition of #843 and #844.

## Reading this screen

- **Start with the eligible rows.** For [300 out of one million](#eligible-work-not-the-global-population)
  the exact lookup changed from 208 ms to 72 µs simply by scanning a
  known range instead of walking the table to evaluate the same 300 rows.
- **Test a compact scan before requiring an ANN index.** On
  [709 new questions](#new-german-topics-at-the-original-scale) INT8
  then FP32 at 128 reproduced 709/709 ordered lists. This is not a
  mathematical guarantee. The faster IVF and FF32 A8192 settings that
  met 99% teacher retention on [dev](#a-stricter-check-on-the-whole-de-split)
  missed it on these questions. No ANN default follows.
- **Different constraints select different paths.** Compare
  [optimization controls](#matched-optimization-controls) with
  [actual disk reads](#residency-and-geometry). For judged retrieval
  see [NFCorpus](#transfer-do-not-substitute-teacher-retention-for-relevance):
  hybrid improved the mean but hurt 77 of 323 topics.

## Question and evidence boundary

Can a full scan of a **small representation**, followed by bounded
reranking, beat both a full FP32 scan and an ANN route at comparable
quality? Expected sequential access to help on warm data, but expected
random reads to penalize any wider rerank when cold. Measure the
implementations, not a universal advantage of the algorithms.

This is [ladder](../evaluation-roadmap.md) 2–3 evidence with selected
4–5 controls. The measured interval starts with an **already embedded
query** and/or prepared term strings. It includes a read-only transaction,
fixture identity check, LUT/model preparation per query, routing, reading,
scoring, duplicate removal, reranking, ordered top-10 ID/score copy and
return from the transaction. Process and model opening, build and import
are separate. The screen does not time the text encoder/tokenizer, an
application grant, a complete authoritative census, concurrent edits to
the search population, source rehydration, answer generation, or context
rendering. Not the M0/M1a gate or a canonical three-mode codec bake-off.
The result is not proof of product readiness or downstream utility.

- Windows 11 Pro 26100, Xeon E5-2696 v3 (18 cores/36 logical, one
  NUMA node), about 128 GiB RAM, HDD. No affinity pin; default mask
  `0xfffffffff`. One synchronous reader, optionally one unrelated writer.
  MinGW GCC 15.2 Release, AVX2, contraction off, no fast math. Separate
  MSVC 19.44 Release strict-FP check; the library dot dispatch there is
  SSE2, not AVX2. See runner for exact checkout IDs and flags.
- BEIR NFCorpus: full 3,633-row collection and all 323 distinct judged
  test queries. Fixed multilingual E5-small, dimension 384, normalized,
  deterministic masked mean. All after-the-fact arms are exploratory.
  No identical query vectors vs 1,401 ArguAna, 225 Cranfield, 305 DE,
  1,252 RU and 7,988 additional queries. Normalized text checked for
  the first three only. This is not a pretraining leakage audit.
- DE: original document order, 16 prefixes, first 32 of the old held
  152 for timing; not a new held-out split. Below 1M the population and
  group means change. German THQ thresholds and LSQ parameters are from
  the full corpus, so a prefix is a scaling control, not a clean training
  split. Only 0, 1, 2, 6, 13 and 23 of the 32 topics have a positive present
  at ≤10k, 20k, 50k, 100k, 250k and 500k, respectively. Do not rank methods by
  differences in mean qrels metrics **between** prefixes. Unjudged
  results are not known negatives.
- Per-arm p50/p95/p99 in microseconds (NumPy linear percentiles).
  QPS uses the batch wall interval. Rotate arms each pass; offset
  query order by seven. The sizing sweep uses 1–8 warm queries and
  1–6 measured passes for the principal cells, not 152 fresh topics.
  The additional writer coverage and pressure controls have their own
  schedules. Samples share one host and cache. No claim that small
  differences or the p99 of a 32-query pass are stable.

## Transfer: do not substitute teacher retention for relevance

NFCorpus, Top-10, higher is better. The teacher is exhaustive FP32 in
the same space. nDCG uses exponential gain and MRR the first positive.
Drop means absolute nDCG change ≤ −0.10 from this query's teacher. p50
is warm managed view time in ms (`nf-view2`, plus the exploratory
INT8 shortlist from `nf-compact`). Candidate cap 528 for the routed rows.

| Ranking | Teacher /3230 | nDCG | MRR | Drops /323 | p50 |
| --- | ---: | ---: | ---: | ---: | ---: |
| FP32 | 3230 | .31245 | .50893 | 0 | .762 |
| INT8 | 3182 | .31287 | .50895 | 0 | .330 |
| INT8 → FP32 128 | 3230 | .31245 | .50893 | 0 | .487 |
| THQ → FP32 128 | 3103 | .31258 | .50900 | 1 | .532 |
| THQ → FP32 256 | 3188 | .31188 | .50848 | 1 | .713 |
| IVF256 | 2465 | .28752 | .47853 | 36 | .353 |
| Bank8 | 1980 | .27634 | .47406 | 58 | .835 |
| FF16 depth 64 | 3016 | .30525 | .49807 | 13 | 1.228 |
| FF32 depth 64 | 3056 | .30606 | .50159 | 11 | 1.322 |
| BM25 | 871 | .30731 | .51371 | 70 | .126 |
| RRF | 2011 | .33670 | .53908 | 32 | 1.041 |

INT8, THQ and ANN rows remain approximate even at 3230/3230. The INT8
top-128 path joins a different run (its own exact control .817 ms).
BM25 over case-folded word tokens uses k1=1.2, b=.75 and positive
scores. It returned fewer than ten rows on 79 queries (25 empty);
do not manufacture zero-score candidates. The hybrid sums reciprocal
ranks at offset 60, windows 128, ties by row, one row per document.

Mean paired RRF ΔnDCG +.02426 (query bootstrap 95% +.01055 to +.03798;
10,000 resamples, seed 20261220, descriptive, no multiplicity correction).
77 worse; worst −.4047 (ordinal 254). THQ128 +.00014 (−.00164 to
+.00215) despite changes to 78 Top-10 sets, worst −.1391 (212).
The full-depth FF32 control reaches 3230; **not** a refill for depth
64. Here FF32 beats FF16 at 528, unlike the DE million. New data can
reverse the effect. Do not select defaults on DE or this transfer alone.

The 42 × 323 grid matched RAM with the owning pin and both view builds.
An independent NumPy reconstruction (including the selection order,
ADC grouping and rank fusion) matched 13,566 ordered lists in the MSVC
check, and 2,907 more in the compact sweep. IDs exact, score comparison
rtol 2e−6 and atol 1e−8. No relevance labels in routing or scoring.

## Router audit

The [recovery ledger](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/r4-routing-evidence-ledger.md)
distinguishes centroid + up to seven exemplars (the K8 **bank**) from
R4's center-nearest real document, nested representatives, mean of the
first 16 and up to 32 rescored rows. Bank8 here uses K8 representatives
on the common three #203 heads, **not** a rerun of an old scheduler or
its old weights. DE uses 8 bits per head through 10k, then 16; the
switch at 20k can change both accuracy and cost. At 1M the packed
FF path loads the recovered K1 tiles, FF32 bytes and ordered postings.
At smaller sizes the FF means are FP32 and representatives come from
the source rows. Do not fit one continuous scaling law across these
layout changes. IVF names contain a 65536 **probe upper bound**, not
the number of centroids. Actual cells = clamp(floor(N/32), 8, 2048)
on DE. Spherical Faiss K-means, 12 iterations, seed 20261220, training
input the current prefix (Faiss can subsample internally), blocked
full assignment, row order within cells, probe to the hard cap. This
is not the calibrated Prototype-IVF cascade of the old codec study.

- **Scalar/reference vs optimized.** Re-merge the original orders,
  not just the saved teacher counts. A8192/A16384 × FF16/32 × 32 ×
  5,000 = 640,000 candidate IDs, same order as the independently
  merged hard prefixes and the direct loop. FF32 also agrees before
  trimming with the archived variable-length pools. A8192 FF32 went
  from 160,451 to 160,000; never credit an overrun. Same first 320
  teacher IDs and ranks as the old reference. The scalar checks
  preserve arithmetic, not an assertion of original executable timing.
- **Scans.** Contiguous row-major normalized FP32 with the existing
  dot backend; in RAM use batches of up to 128. Existing float-query
  AVX2 INT8 scorer, per-row norm stored once; the layout here is
  signed bytes plus inverse norm, neither #789's bare 384 B nor
  the historical 392 B. No reconstructed FP32 corpus. THQ per-query
  byte LUT in #817, LSQ32 per-query table in #823, both over packed
  bytes. Fixed-capacity heaps tie by ID; order only retained rows.
  BM25 uses a scratch map of matched IDs, **not** constant memory.
- **IVF / Bank8 / FF.** IVF and Bank8 use the dot backend over FP32
  centroids or all live prototypes. Pull from a heap of cells until
  enough IDs have been seen. For FF, AVX2 across addresses (32 per
  tile), select a bounded prefix per head with `nth_element`, rescore
  only that prefix, heap by refined score, deterministic head priority.
  Stop at the cap *while* consuming postings, bounded open-addressed
  dedup for overlapping streams. An exhausted stream can leave a
  short pool. The check is per query, not based on its mean size.
- **Access.** Memoize repeated FP32 representatives (including final
  hits) per query. Retain the selected order for the identity check,
  then sort the bounded gather IDs by key, not by score. Expose one
  block at a time, copy chosen THQ codes to 128-row scratch to use the
  original scorer. No callback nests a read. IDs, dedup and sorted
  gather take O(candidate cap); address order buffers O(occupied cells).
  These are not O(10) ANN working sets.
- **Allocation.** At 1M the primary view scans made 2 ordinary
  reader-thread C++ allocations (48 B) per exact/INT8 call; THQ128
  made 7,816 (4,098,352 B **cumulative**, mainly tile outputs, not
  peak); LSQ 3 (262,192 B). A caller-owned tile output is worth
  measuring before proposing a library change. Counts omit C,
  aligned and foreign-thread allocations. In the compact-only
  series, private bytes ~35 MB, working set ~2.73 GB. With all
  routers resident ~3.26 GB private and ~5.95 GB working set.
  These are process observations, not additive per-method peaks.

At NFCorpus 528, same outputs as reference. FF32 depth 64 in
`nf-view-ref` went 2.011 → 1.350 ms, IVF .349 → .345, Bank8 .815 →
.782, INT8 scalar 1.525 → .332. The heap wasn't faster everywhere
(IVF in RAM .105 → .116); the fixed quota, avoiding a full sort
of unused cells and grouped reads are separate considerations.
In the RAM-only scan, batching FP32 moved .448 → .270 ms in two
different grids (`nf-grid-ram` → `nf-ram2`).

### Where the R4 time went

DE-1M, 5k, warm managed view. First two columns are the direct scalar
control and optimized packed implementation from `historic-1m` (includes
the prior **untimed** ID check). Next three use the same dedicated schedule,
two warm queries then two passes of 32. No timing from the scalar
comparison substituted for a matched baseline.

| Refine / depth | Scalar ms | AVX2 ms | Paired original ms | Vector tail ms | Interleaved ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| FF16 / 8192 | 161.2 | 88.4 | 87.8 | 76.4 | 49.1 |
| FF16 / 16384 | 272.8 | 158.7 | 158.4 | 134.7 | 78.7 |
| FF32 / 8192 | 171.7 | 103.4 | 102.3 | 89.3 | 55.9 |
| FF32 / 16384 | 315.1 | 185.4 | 184.8 | 156.3 | 89.2 |

On the FF32 banks 632,509 of 2,666,557 rows are in tails after
full groups of eight. For 2–7 rows, replicate the last valid address
into unused lanes before taking the maximum. A singleton stays scalar.
At FF32 A8192 refinement took 80.3 → 66.9 ms. All ordered prefixes
and final results matched. That intermediate control is preserved at
`6966d521`, not another runtime choice.

The retained variant (`af09a3c4`) transposes groups of up to 16
**in place at load**, scales last. This avoids gathers, consumes the
same input file, adds no padding and preserves accumulation order.
FF32 A8192 refinement 33.9 ms, p99 **total** 67.9 ms vs 117.5 before;
FF32 A16384 total p50 89.2 vs 184.8. Each test had ~1,166 MB private
bytes. Load time 1.36 vs .74 s, one observation, not an amortization
guarantee. Every posting length 1–32 with each possible winning row
was checked against an inaccessible guard page. 640,000 candidate IDs
per optimized run matched, plus final IDs, scores and coverage. None
of the older grid numbers have been overwritten. Timings below use
`722ce9e4` unless explicitly labeled interleaved.

### Paired representation control

On the **same million**, use the same groups, representative IDs and
posting order; three FP32 mean hashes equal the recovered originals.
Use these means and read each distinct representative from the FP32
column rather than using resident packed arrays. This jointly varies
arithmetic and placement, not a pure estimate of K1 quantization loss.
32 queries × 2 widths × 2 depths, at 5k **all** final ID/score lists
agree. At 528, three lists differ (five ranks, three memberships);
FF32 A8192 retains 296/320 unpacked vs 297 packed. This is not a
claim that candidate streams are identical.

| Width / depth, 5k | Packed RAM / view ms | FP32 RAM / view ms | FP32 dots / memo hits per query, mean |
| --- | ---: | ---: | ---: |
| 16 / 8192 | 83.6 / 90.8 | 131.9 / 346.3 | 180798 / 63395 |
| 32 / 8192 | 96.3 / 102.0 | 143.1 / 384.2 | 203615 / 89150 |
| 16 / 16384 | 155.2 / 159.9 | 226.2 / 647.5 | 339163 / 162813 |
| 32 / 16384 | 180.3 / 185.1 | 251.5 / 694.6 | 379094 / 229240 |

FF32 A8192 unpacked exposes about 313.6 MB in MDBX plus 300.0 MB
of resident means per query. Packed accesses ~186.7 MB of model
payload plus 7.7 MB of MDBX values and keys for 5k finals. Grouping
THQ in blocks can **increase** exposure: FF32 A8192, 5k → THQ128 →
FP32 exposed 43.9 MB for the columns. For IVF at 5k the same change
was 7.7 → 40.4 MB, p50 10.1 → 4.1 ms. Do not equate fewer dots
with fewer reads.

## Same budget is not one comparison

DE-1M, 32 queries, original kernels. Same **unique candidates**, direct
FP32 final. Hit count out of 320; times in ms. FF at A8192. THQ128
before FP32 does not change hit counts at 5k here.

| Route | 528 hits / view p50 | 5000 hits / RAM p50 / view p50 | 5000 THQ view p50 |
| --- | ---: | ---: | ---: |
| IVF2048 | 93 / .9 | 231 / 2.1 / 10.1 | 4.1 |
| Bank8 | 171 / 182.0 | 264 / 191.4 / 206.4 | 192.6 |
| FF16 | 303 / 81.4 | 315 / 83.6 / 90.8 | 84.1 |
| FF32 | 297 / 93.9 | 318 / 96.3 / 102.0 | 95.9 |

**Why the small-cap reversal?** The
[prefix intervention](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/r4-routing-evidence-ledger.md)
holds the coarse set fixed. FF32 can promote large postings earlier.
On DE-152 at hard 528 it gained 21 and displaced 53 teacher positions
relative to FF16. Completing its last posting recovered only five of those 53.
A diagnostic 16-entry cap tied at 1,472; at 1,024 unmodified FF32
wins. This is neither a universal ordering nor grounds to truncate
postings in the product.

**Work and read envelopes.** Compare complete direct-final arms only.
A work unit here is a 384-D center, representative or final evaluation,
counting repeated FP32 rows only when actually rescored; a packed
representative still counts. Not equal cycles or actual instructions.
A read unit is a byte of scored model payload, visited posting IDs
(4 B per entry including duplicates), or column + key exposure, not
offsets, CPU cache lines, scratch or physical I/O. Use the maximum
per query for each arm separately, no interpolation. Best **hit count**
in that envelope, ties by measured p50. Blank means no qualifying
tested point. Bank8 needs >1.35M evaluations and >1.9 GiB, even for
few final candidates (298 hits at 16,384).

| Upper bound | IVF hits / ms | FF16 hits / ms | FF32 hits / ms |
| --- | ---: | ---: | ---: |
| 131072 evaluations | 306 / 74.7 | — | — |
| 262144 evaluations | 310 / 135.7 | 301 / 40.0 | 276 / 25.3 |
| 524288 evaluations | 318 / 385.3 | 315 / 90.8 | 318 / 102.0 |
| 32 MiB | 281 / 22.2 | — | — |
| 128 MiB | 306 / 74.7 | 301 / 40.0 | 305 / 40.3 |
| 512 MiB | 317 / 264.1 | 317 / 159.9 | 320 / 185.1 |

At 524,288 evaluations, IVF visits up to 582 MiB for the selected
318-hit point vs 193 MiB for FF32. Conversely, IVF + THQ128 →
FP32 at cap 262,144 reaches 317 hits in 46.3 ms vs 264.1 for direct
finals. The compact arm is excluded from that work table, **not**
from the matched-quality comparison. By 65,536 IDs the THQ path
already returns ~96 MB of column values and keys at this geometry:
a near-full column exposure even when few codes are scored.

## Scale and eligibility

Primary compact repeats `r2`, p50 **microseconds**, 32 queries. I128
and T128 scan all INT8 or THQ codes and rerank up to 128 originals;
T256 reranks up to 256. All I128 sets matched the teacher in these
prefixes. Entries after the slash are FP32 hits out of 320; matching
a set is not matching order and is not an exactness guarantee.

| Rows | RAM FP32 | RAM I128 | RAM T128 | View FP32 | View I128 | View T128 / hits | View T256 / hits |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 9 | 30 | 198 | 26 | 69 | 172 / 320 | 235 / 320 |
| 1000 | 75 | 141 | 240 | 219 | 209 | 367 / 320 | 463 / 320 |
| 1500 | 113 | 191 | 340 | 330 | 273 | 361 / 319 | 540 / 320 |
| 2000 | 148 | 243 | 324 | 432 | 318 | 411 / 316 | 546 / 320 |
| 2500 | 173 | 287 | 360 | 566 | 367 | 486 / 318 | 600 / 320 |
| 3000 | 225 | 336 | 412 | 655 | 423 | 505 / 317 | 654 / 320 |
| 3500 | 270 | 386 | 485 | 768 | 481 | 549 / 318 | 739 / 320 |
| 4000 | 289 | 426 | 500 | 856 | 515 | 598 / 316 | 726 / 319 |
| 5000 | 373 | 534 | 574 | 2208 | 650 | 675 / 320 | 873 / 320 |
| 10000 | 744 | 981 | 967 | 2641 | 1102 | 1085 / 319 | 1260 / 320 |
| 20000 | 2137 | 1874 | 1813 | 7843 | 2070 | 1939 / 316 | 2126 / 319 |
| 50000 | 6499 | 4732 | 3999 | 20295 | 5218 | 4215 / 317 | 4498 / 319 |
| 100000 | 13465 | 9588 | 7709 | 40607 | 10344 | 8169 / 315 | 8424 / 319 |
| 250000 | 33407 | 23853 | 18140 | 100458 | 25369 | 19533 / 319 | 19902 / 319 |
| 500000 | 65200 | 47522 | 34502 | 200059 | 50660 | 36574 / 319 | 37460 / 320 |
| 1000000 | 133895 | 95141 | 74300 | 425661 | 102270 | 77065 / 320 | 77966 / 320 |

The 5k exact view is noisy (1,047 µs in the earlier primary sweep vs
2,208 here); at 4k it was 1,562 vs 856. Keep both. Some older RAM
runs predate the FP32 batch optimization. At 1k and 1.5k view I128 vs
exact is 209 vs 219 and 273 vs 330. T128 crosses later and can miss
a teacher. In RAM even at 10k exact remains faster. Treat the observed
regions as local starting points for validation, not constants.

**Matched retention**, minimum 99% or 317/320. Lowest median among
the tested arms in a family, p50 / p99 ms on warm managed views.
Use dedicated repeated scans, otherwise the first scheduled cell for
each arm. No interpolation or refill. This is post-selection on a
small set, not a validation accuracy estimate. B = Bank8 never met
this floor here. A lower threshold or insisting on all 320 changes
both the feasible set and the observed crossings.

| N | Best compact | Best IVF | Best FF |
| ---: | --- | --- | --- |
| 50k | T128 4.22 / 6.94 | 32768 + T 5.58 / 6.15 | FF32 A512 528 14.27 / 15.56 |
| 100k | T256 8.42 / 10.29 | 32768 direct 30.46 / 34.23 | FF32 A2048 528 28.75 / 30.54 |
| 250k | T128 19.53 / 20.56 | 131072 + T 22.98 / 25.30 | FF16 A8192 528 106.41 / 115.77 |
| 500k | T128 36.57 / 39.03 | 196608 + T 34.69 / 42.97 | FF16 A8192 528 + T 185.45 / 203.62 |
| 1M | T128 → INT8 76.54 / 84.57 | 262144 + T 46.34 / 48.61 | FF32 A8192 5k + T 95.91 / 104.91 |

T here is THQ128 followed by FP32 unless indicated. At 95%, IVF + T
already costs 1.89 ms at 50k (306 hits). At 100%, even at one
million it took 78.41 ms for the 458,752 cap. FF reaches 320 at
A16384, 5k, not at every depth. A32 exhausted the pool before 528 in
26/32 topics, A128 before 5k in 30/32. All partial runs remain in
the raw and detailed screen table.

## Eligible work, not the global population

Hold the storage geometry, index inputs and underlying million rows
fixed. The first E rows model a **seekable** collection whose range
is known before scoring. A whole final block is charged even if only
some rows are admitted. This is a deterministic eligibility fixture,
not tenant isolation or a measured grant-check cost.

E=300, exact, identical hits, 300 calls to the 384-D dot and
460,800 B decoded in both managed cases:

| Path | Rows incl. meta | Exposed B | p50 / p95 / p99 µs |
| --- | ---: | ---: | --- |
| Contiguous RAM | 300 | 460800 | 24.5 / 37.7 / 51.0 |
| Read eligible range | 301 | 462101 | 72.1 / 128.0 / 146.6 |
| Walk all and filter before dot | 1000001 | 1540000101 | 208115 / 235535 / 256000 |

The last control includes two warm calls and 64 measured calls vs
32 and 160 for each ranged arm. A global ANN cut to K before an
eligibility check is **not** a substitute. The problem is inability
to enumerate the eligible set cheaply, not cost of computing 300 dots.

All 13 E controls, p50 µs rounded. Latency triplet = exact /
INT8 then FP32 at 128 / THQ then FP32 at 128. Overlap column = direct
INT8 / INT8 then FP32 / THQ128 / THQ256. Independently reconstructed
the seven arms at each E, including partial last blocks, record counts,
bytes and every hit (2,912 lists). The two extra measured arms are
INT8 then FP32 at 256 and THQ128 then INT8. No ANN index rebuilt to
pretend this is a smaller database.

| E | RAM | Managed view | Teacher /320 |
| ---: | --- | --- | --- |
| 300 | 24 / 64 / 166 | 72 / 142 / 271 | 314 / 320 / 320 / 320 |
| 750 | 58 / 116 / 231 | 169 / 196 / 304 | 318 / 320 / 320 / 320 |
| 1000 | 80 / 144 / 264 | 221 / 221 / 386 | 319 / 320 / 320 / 320 |
| 1250 | 94 / 171 / 273 | 278 / 249 / 357 | 317 / 320 / 319 / 320 |
| 1500 | 108 / 188 / 281 | 334 / 273 / 375 | 319 / 320 / 319 / 320 |
| 2000 | 144 / 238 / 324 | 436 / 328 / 415 | 313 / 320 / 316 / 320 |
| 3000 | 221 / 336 / 417 | 629 / 432 / 503 | 315 / 320 / 317 / 320 |
| 5000 | 364 / 516 / 568 | 1131 / 638 / 675 | 317 / 320 / 320 / 320 |
| 10000 | 890 / 988 / 971 | 3243 / 1114 / 1091 | 316 / 320 / 319 / 320 |
| 12500 | 1108 / 1202 / 1202 | 4184 / 1376 / 1305 | 316 / 320 / 319 / 320 |
| 15000 | 1390 / 1412 / 1368 | 5800 / 1606 / 1533 | 316 / 320 / 319 / 320 |
| 17500 | 1696 / 1630 / 1578 | 7031 / 1821 / 1716 | 314 / 320 / 317 / 320 |
| 20000 | 2104 / 1866 / 1780 | 7907 / 2070 / 1915 | 313 / 320 / 316 / 319 |

For **seekable warm** access, try L=1,000 as an *experiment* if
compact means INT8 → FP32 at 128. The ranged timings cross around
1,000–1,250 on this machine; preserving exact until 1,500 would also
be reasonable. The same choice is slower in RAM through 15,000,
so test ~15k–17.5k there instead. THQ128 is not interchangeable:
at E=2k and 20k it falls below 99%. THQ256 trades more reads for
less risk. This control says nothing about a sparse join, revoked
rows or an index whose partitions must be intersected at read time.

**How stable is L?** In each of the 32 topics take the median of
the five INT8→128 times minus the median of the five exact times.
Report the median paired change and a descriptive 95% query bootstrap
(10,000 resamples, seed 20261220); negative favors shortlisting. Pass
wins instead count passes with lower median across topics. p95 uses
all 160 calls. These slices are post hoc, not fresh measurements.
This is variability across topics, not a model of load on another host.

| Access | E | Paired delta us | Interval | Topic wins / 32 | Pass wins / 5 | FP32 / I128 p95 us |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| view | 750 | 25.3 | 18.7 to 28.7 | 0 | 0 | 222.3 / 246.7 |
| view | 1000 | -0.6 | -3.7 to 2.6 | 17 | 2 | 318.4 / 259.0 |
| view | 1250 | -28.5 | -32.1 to -27.1 | 32 | 5 | 362.5 / 286.0 |
| view | 1500 | -60.3 | -66.0 to -50.8 | 32 | 5 | 431.0 / 310.9 |
| ram | 12500 | 98.0 | 58.7 to 129.8 | 8 | 1 | 1634.6 / 1548.0 |
| ram | 15000 | 48.5 | -31.1 to 91.9 | 13 | 2 | 1947.5 / 1585.9 |
| ram | 17500 | -56.2 | -88.9 to -26.8 | 23 | 2 | 2089.7 / 2164.6 |
| ram | 20000 | -223.4 | -241.7 to -162.7 | 32 | 5 | 2505.8 / 2125.2 |

At 1k mapped the paired interval contains zero. At 1,250 every topic
and every pass favors I128. In RAM even 17.5k favors it in only two
passes despite the per-topic medians, with **higher** p95. Include
20k in calibration if repeatability matters. The 78-row
`eligible-crossing.csv` includes THQ128 and THQ256: in this mapped
range the first size at which all topics and passes beat exact is
3k and 5k respectively. Always pair latency with the retention rows
above; they do not justify switching an explicit exact request.

### Follow-up on the remaining 120 dev topics

[Design fixed before the extra calls](../../tools/search-serving-screen/SCOPE.md)
(`7c0f4773`); `b083bbd6` permits suite `scope` on all 152 dev queries.
The old 32 participate in warm-up and execution but **not** in the
following metrics. They check parity with the seven-arm sizing runs.
The 120 have been measured at full scale before, not used to locate
this eligible crossover. Same original database and managed headers,
GNU release. RAM then mapped at each size, four arms, five passes
after one discarded full pass. No use of test-b.

For signed INT8 → 128 originals, compare against the original metric.
Latencies in µs; pairs are exact / shortlist. Change is the median
of per-topic median differences with a 95% descriptive interval; wins
are by topic and by pass respectively. Kept = teacher positions out
of 1,200; worst = maximum lost by one topic. Require the interval
entirely below zero, every pass median faster, lower p95 over 600 calls,
and at least 1,188 retained positions. Show the planned neighborhood
in each mode; all 48 comparisons in `eligible-validation.csv`.

| Source | Eligible | FP32 / I128 p50 us | Paired delta [95%] | Topic wins / 120 | Pass wins / 5 | p95 | p99 | Kept / worst | Meets all |
| --- | ---: | ---: | --- | ---: | ---: | ---: | ---: | ---: | --- |
| view | 750 | 168.2 / 194.6 | 25.8 [24.5, 26.5] | 0 | 0 | 188.5 / 226.6 | 232.4 / 283.1 | 1200 / 0 | no |
| view | 1000 | 215.6 / 222.2 | 5.1 [3.9, 6.1] | 26 | 0 | 241.3 / 259.2 | 264.3 / 327.2 | 1200 / 0 | no |
| view | 1250 | 269.9 / 248.2 | -22.2 [-23.7, -20.7] | 120 | 5 | 300.2 / 274.8 | 317.7 / 313.7 | 1200 / 0 | yes |
| view | 1500 | 324.9 / 275.2 | -50.0 [-51.8, -48.0] | 120 | 5 | 375.1 / 316.6 | 425.6 / 364.6 | 1200 / 0 | yes |
| ram | 12500 | 976.6 / 1186.5 | 225.7 [215.7, 234.4] | 0 | 0 | 1134.7 / 1329.4 | 1186.6 / 1379.1 | 1200 / 0 | no |
| ram | 15000 | 1361.7 / 1426.3 | 67.9 [44.9, 92.6] | 35 | 2 | 1820.1 / 1716.8 | 2241.4 / 1990.7 | 1200 / 0 | no |
| ram | 17500 | 1703.5 / 1627.0 | -59.7 [-82.7, -30.5] | 93 | 4 | 2085.4 / 1825.1 | 2359.8 / 1983.1 | 1200 / 0 | no |
| ram | 20000 | 2176.9 / 1863.2 | -297.3 [-316.1, -265.0] | 120 | 5 | 2568.1 / 2098.1 | 2811.4 / 2338.0 | 1200 / 0 | yes |

The first passing tested E is **1,250 mapped** and **20,000
resident**. In RAM at 17,500 the p95 reversal from the first 32 no
longer occurs, but one pass still favors exhaustive scoring. All
16 I128 cells kept all 1,200 positions. The gap between tested sizes
is not a measured threshold, and the 120 are not a clean external
validation set. Neither the speed finding nor the absence of losses
generalizes to arbitrary populations.

THQ128 beat the timing criteria at 12.5k, 15k and 17.5k mapped but
retained only 1,186, 1,179 and 1,186 respectively. At 20k it passed
both modes with 1,189, including ten topics losing one or two
positions. THQ256 passed all four larger mapped cells and only the
20k resident cell. The smaller four sizes passed neither THQ option.
This non-monotone retention is another reason to qualify a **chosen
codec and shortlist**, not an abstract class of compact algorithms.

The 16 cells account for 48,640 timed calls including the parity
slice. Both compilers refused six bad requests each (short schedule,
both invalid E bounds, wrong query extent, mixed splits and test-b
in the scope suite), without writing a result. The first diagnostic
check was too strict about an extra provider readahead log; the
corrected check permits that line but still requires the specific
failure, exit code and absent output.

## A stricter check on the whole DE split

Now use **all 152** original DE queries over 1M documents, including
the earlier 32. Not a second blind sample. Each configuration: one
discarded pass, then five measured passes (760 calls, **152** quality
observations). Live exact re-created all 1,520 historical positions
in order. All 152 have positives. The 32-query prefix must match
exactly, including scores and incomplete flags. The nine IVF+THQ
caps were run separately from the mixed 15-arm batch; both use
`722ce9e4`. No drive cache eviction. Times include read pin and final
list; QPS includes loop overhead. Worse / large are counts of nDCG
drops (any / ≥0.10). All these arms filled their declared budgets.
Suffix thq means THQ128 then FP32. Shortened labels omit the 65,536
cell upper bound for IVF and Bank8.

| Arm | /1520 | p50 / p95 / p99 ms | QPS | nDCG | MRR | Worse / large |
| --- | ---: | --- | ---: | ---: | ---: | --- |
| exact | 1520 | 438.0 / 553.6 / 623.4 | 2.2 | 0.65403 | 0.67784 | 0 / 0 |
| int8 | 1515 | 104.0 / 122.1 / 136.5 | 9.4 | 0.65681 | 0.68198 | 3 / 0 |
| int8x128 | 1520 | 101.8 / 116.1 / 129.1 | 9.6 | 0.65403 | 0.67784 | 0 / 0 |
| lsq | 1324 | 222.0 / 277.2 / 342.2 | 4.3 | 0.65422 | 0.68214 | 48 / 13 |
| lsq128 | 1520 | 223.1 / 311.2 / 392.0 | 4.2 | 0.65403 | 0.67784 | 0 / 0 |
| thq128 | 1520 | 78.1 / 96.6 / 109.0 | 12.3 | 0.65403 | 0.67784 | 0 / 0 |
| thq256 | 1520 | 78.1 / 118.7 / 141.0 | 11.8 | 0.65403 | 0.67784 | 0 / 0 |
| bank8-5000 | 1270 | 193.9 / 270.0 / 310.0 | 4.9 | 0.62151 | 0.65837 | 21 / 18 |
| ff16-8192-528 | 1471 | 86.3 / 106.2 / 116.0 | 11.2 | 0.64940 | 0.67521 | 3 / 3 |
| ff32-8192-528 | 1439 | 97.9 / 116.2 / 136.3 | 10.0 | 0.64715 | 0.67645 | 6 / 6 |
| ff16-8192-5000 | 1495 | 89.6 / 127.1 / 137.6 | 10.5 | 0.65445 | 0.67850 | 1 / 1 |
| ff32-8192-5000 | 1509 | 102.4 / 155.3 / 170.3 | 9.1 | 0.65420 | 0.67784 | 0 / 0 |
| ff32-8192-5000-thq | 1509 | 98.9 / 123.4 / 138.7 | 9.7 | 0.65420 | 0.67784 | 0 / 0 |
| ivf-528 | 540 | 0.9 / 1.5 / 1.6 | 1012.4 | 0.35918 | 0.46964 | 97 / 95 |
| ivf-5000 | 1118 | 7.0 / 10.0 / 10.7 | 135.8 | 0.61998 | 0.67574 | 35 / 31 |
| ivf-65536-thq | 1439 | 16.1 / 21.7 / 24.9 | 59.0 | 0.65886 | 0.67768 | 5 / 3 |
| ivf-131072-thq | 1469 | 27.3 / 35.9 / 43.6 | 34.7 | 0.65677 | 0.67592 | 2 / 2 |
| ivf-196608-thq | 1486 | 38.5 / 49.5 / 56.0 | 24.7 | 0.65499 | 0.67537 | 2 / 2 |
| ivf-245760-thq | 1491 | 45.9 / 55.0 / 65.0 | 21.1 | 0.65484 | 0.67537 | 2 / 2 |
| ivf-262144-thq | 1493 | 48.7 / 57.6 / 65.6 | 19.9 | 0.65577 | 0.67537 | 1 / 1 |
| ivf-294912-thq | 1501 | 54.4 / 67.3 / 73.7 | 17.7 | 0.65665 | 0.67850 | 0 / 0 |
| ivf-393216-thq | 1508 | 73.8 / 95.5 / 104.5 | 13.1 | 0.65410 | 0.67784 | 0 / 0 |
| ivf-458752-thq | 1512 | 82.5 / 108.3 / 116.1 | 11.6 | 0.65410 | 0.67784 | 0 / 0 |
| ivf-524288-thq | 1512 | 89.0 / 103.4 / 115.5 | 10.9 | 0.65410 | 0.67784 | 0 / 0 |

The apparent 99% IVF+THQ point moved: 262,144 IDs retained 317/320
but only **1,493/1,520** across all topics. At least 1,505 are needed.
The first passing tested cap is **393,216**, not a theoretical minimum.
Even 524,288 does not recover the complete teacher. At 65,536, the
mean nDCG increase .00483 hides three large drops. At 262,144, ordinal
45 lost .27124. The 294,912 cap changes 15 sets with no measured
nDCG drops. Be careful interpreting a route picked on the same labels.

At 5k, FF32 A8192 drops one teacher each on 11 topics but has two
improvements and no decreases in nDCG. Mean .654201 is the route
plus FP32, not the exhaustive .654028. At cap 528 FF16 has a
drop **from 1 to 0** on ordinal 15, with 9 of 10 teachers retained.
FF32 keeps all ten on that topic despite lower overall overlap. Full LSQ32 changes the set 120 times: 39 better / 48 worse by
nDCG; paired mean change .000196 (descriptive 95% −.01529 to +.01609),
worst −.3691. Direct INT8 changed five sets and lost at most .01403
nDCG. Full-code scores here need not reproduce a measurement on
THQ-selected finalists.

The column figures distinguish exposure and arithmetic. E.g. FF32
A8192 exposes ~187 MB of resident model bytes plus 7.7 MB of mapped
rows for 5k direct vs **44.4 MB** of mapped data for 5k → THQ128.
Neither is a count of physical drive bytes.

To check selection sensitivity, separate the 32 used for sizing from
the **remaining 120**, not independent of past historical work. At
262,144 IDs IVF+THQ gets 317/320 vs **1,176/1,200**. At 393,216:
318/320 vs 1,190/1,200. FF32 A8192 5k: 318 vs 1,191. THQ128 full:
320 vs 1,200. INT8 direct: 320 vs 1,195. Mean LSQ32 ΔnDCG even
changes sign: +.02371 vs −.00608. Never promote the best screening
point to a policy default.

### Matched optimization controls

Identical query sequence for each arm, warm-up and pass counts as
above. Require identical ordered ID/score lists, coverage, candidate
count, exposed rows/bytes, duplicates, posting entries, probe count and
logical model and dot counts per call. Different processes and batch
mix, not an isolated CPU microbenchmark. QPS from measured batch wall
time, CPU = batch thread CPU time per call. Interleaved FF32 also
matched the separate **32-query** pool audit above; we do not claim a
second independent candidate-stream audit for all 152.

| A8192 | Old → tiled p50 ms | Tiled p95 / p99 | CPU ms old → tiled | Tiled QPS |
| --- | ---: | ---: | ---: | ---: |
| FF16 528 | 86.29 → 50.55 | 72.98 / 87.52 | 88.28 → 52.45 | 18.69 |
| FF32 528 | 97.95 → 53.50 | 72.90 / 77.04 | 99.30 → 55.65 | 17.78 |
| FF16 5k | 89.60 → 53.97 | 74.35 / 79.41 | 94.57 → 56.58 | 17.45 |
| FF32 5k | 102.45 → 57.51 | 83.90 / 92.25 | 107.98 → 62.07 | 15.93 |
| FF32 5k + THQ | 98.87 → 57.38 | 86.58 / 97.71 | 101.79 → 60.73 | 16.06 |

3,800 paired calls. At this layout the difference between FF32 5k
with vs without THQ is tiny in the median despite an important
difference in access shape.

**Depth at fixed 5,000.** Additional interleaved runs, separate
four-arm schedule, same 152 × 5 check. None of these arms ran short.

| Width / depth | Hits | p50 / p95 / p99 ms | QPS | nDCG / MRR | Drops ≥.10 |
| --- | ---: | ---: | ---: | ---: | ---: |
| FF16 / 2048 | 1436 | 27.5 / 35.6 / 39.7 | 34.76 | .64746 / .67478 | 5 |
| FF32 / 2048 | 1454 | 29.1 / 37.3 / 41.9 | 32.92 | .65513 / .68004 | 3 |
| FF16 / 16384 | 1501 | 81.0 / 98.7 / 112.3 | 11.97 | .65419 / .67850 | 1 |
| FF32 / 16384 | 1516 | 93.8 / 112.9 / 121.2 | 10.39 | .65420 / .67784 | 0 |

For FF32, lifting A8192 to A16384 recovered seven additional teachers
overall at +36.3 ms median, no measured mean nDCG or MRR improvement.
At A2048 the higher mean nDCG coexists with 66 missing teachers and
three large regressions. Use the paired distributions, not this small
difference in means, for risk decisions.

**IVF ordered gather.** For dense fixture IDs only, mark a bit per
row, then scan words in order, instead of sorting every ID by key.
Use the bitmap only when its byte count fits within that of one
auxiliary ID array; reuse buffers, retain the input list, reject
duplicates in the bitmap path. O(N/64 + C) for this step with C
candidates, 125,000 extra bytes at 1M; not a new resident index or
a proposed bitmap over arbitrary product keys. At low density retain
the original sort. All 6,840 paired calls agreed, including work counts.
No other IVF routing or scoring change is needed.

| IVF + THQ128 | Old → bitmap p50 ms | New p95 / p99 | CPU ms old → new | New QPS |
| ---: | ---: | ---: | ---: | ---: |
| 65536 | 16.14 → 13.59 | 18.98 / 21.82 | 16.86 → 14.21 | 69.81 |
| 131072 | 27.32 → 21.59 | 30.64 / 34.37 | 28.54 → 22.92 | 43.23 |
| 196608 | 38.49 → 28.46 | 37.26 / 43.75 | 40.05 → 29.71 | 33.43 |
| 245760 | 45.90 → 33.90 | 43.48 / 47.93 | 47.10 → 35.22 | 28.27 |
| 262144 | 48.67 → 35.21 | 45.34 / 50.81 | 49.88 → 36.76 | 27.10 |
| 294912 | 54.37 → 38.63 | 46.32 / 54.16 | 56.29 → 39.45 | 25.20 |
| 393216 | 73.78 → 47.61 | 55.85 / 62.95 | 76.09 → 48.64 | 20.49 |
| 458752 | 82.46 → 53.51 | 65.17 / 75.90 | 85.44 → 54.81 | 18.11 |
| 524288 | 89.02 → 59.63 | 73.42 / 87.80 | 90.89 → 61.62 | 16.12 |

On this *seen* split the 393,216-lookup IVF arm and 5,000-lookup
FF32 are close in retention (1508 vs 1509). IVF has the smaller
resident model and lower median here; packed FF32 has far lower
final-column exposure. Compact THQ128 has higher retention without
routing. None of these comparisons alone identifies a release winner.

Processes differed: load of routes 6.78 ms with optimized IVF only
vs 1,364.77 ms with the packed FF arrays only. Peak observed post-batch
private / working set ~56.5 / 267.4 MB and ~1,169.9 / 2,853.5 MB
respectively. Both still open the same four-column fixture. The second
also touched scattered FP32 rows for direct 5k scoring. Total physical
disk counter deltas *during* the five measured passes were 36,864 and
20,480 bytes across all arms in the respective processes. This is
overwhelmingly a warm-page comparison.

**Matched ceilings on the larger schedule.** Of 28 dev arms, replace
a superseded layout by its matched optimization as above. Maximize
retained positions out of 1,520 for each family; break ties by p95.
These are different constraints, not simultaneously imposed limits.
CPU is the **highest of five mean reader-thread times** over a pass,
not per-call extrema, wall time or a service bound. Mapped bytes are
the maximum per call of keys and values exposed. Total also charges
model scores and posting entries as defined above. MB here is decimal.
Blank = no measured point. The 108-row table also identifies the
configuration, nDCG, MRR and tail drops in each cell.

| Ceiling | FP32 | Compact | IVF | FF16 | FF32 | Bank8 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 50 ms CPU | — | — | 1508 | 1436 | 1454 | — |
| 80 ms CPU | — | — | 1512 | 1495 | 1509 | — |
| 120 ms CPU | — | 1520 | 1512 | 1501 | 1516 | — |
| 8 MB mapped | — | — | 1118 | 1501 | 1516 | 1270 |
| 100 MB total | — | 1520 | 1469 | — | — | — |
| 200 MB total | — | 1520 | 1512 | 1495 | 1454 | — |
| 400 MB total | — | 1520 | 1512 | 1501 | 1516 | — |

**Which constraint binds?** Keep the optimized implementation for
each arm where tested, not the faster of two observed implementations.
On these 152 topics at ≥99% overlap and zero nDCG drops ≥.10:

| Additional constraint | Lowest measured p95 in the tested set | p95 ms | Hits |
| --- | --- | ---: | ---: |
| No further limit | IVF 393216 + THQ | 55.85 | 1508 |
| At most 8 MB mapped per query | FF32 A8192 5k | 83.90 | 1509 |
| At most 100 MB *total* logical model, posting IDs and column bytes | THQ128 | 96.63 | 1520 |
| ≥99.5% and ≤8 MB mapped | FF32 A16384 5k | 112.91 | 1516 |
| No original FP32 column needed during scoring | INT8 | 122.12 | 1515 |
| Explicit exhaustive original-metric search | FP32 | 553.59 | 1520 |

Caps are decimal MB and applied to **maxima**, not averages. This
counts the critical scoring payload, not cache traffic or every
instruction. In particular IVF at 393,216 reached 100.93 MB including
the THQ blocks and visited postings; THQ128 stayed at 96.23 MB.
These illustrative screens come after seeing the measurements and
exclude index construction, source materialization and access control.
Do not generalize them to an unopened environment.

### Are fewer candidate IDs fewer reads?

The [independent block audit](../../tools/search-serving-screen/verify_blocks.py)
reconstructs the IVF lists from the 2,048 means, postings and 152 dev
vectors. Checks on all nine budgets: probe count, membership of the
returned ten, number of records and exact bytes over five passes.
For FF32 A8192 5k with THQ, use the retained direct ID pools for
the first 32 topics. These 1,400 lists are an access diagnostic,
not independent quality observations. It verifies the aggregate read
shape, not the identity of every unreturned candidate in the timed code.

The store packs 128 THQ rows per value in document order. Column MB
here include four-byte keys, not the separate identity or FP32 finals.
The alternative is **arithmetic only**: apply the inverse of the IVF
posting order to each candidate before dividing by 128. No DB rewrite,
timing or prediction of physical reads. Medians over topics:

| Route and cap | Actual THQ blocks | Hypothetical blocks in IVF order | Hypothetical THQ MB |
| --- | ---: | ---: | ---: |
| IVF 65536 | 7804 | 640 | 7.87 |
| IVF 131072 | 7812 | 1262 | 15.51 |
| IVF 196608 | 7812 | 1864 | 22.91 |
| IVF 245760 | 7812 | 2304 | 28.31 |
| IVF 262144 | 7812 | 2447 | 30.08 |
| IVF 294912 | 7812 | 2731 | 33.57 |
| IVF 393216 | 7812 | 3559 | 43.74 |
| IVF 458752 | 7812 | 4089 | 50.26 |
| IVF 524288 | 7812 | 4598 | 56.51 |
| FF32 5000 | 3583.5 | 1932.5 | 23.75 |

At cap 393,216 every IVF list visits exactly **7,812 of 7,813** blocks.
The exceptional zero-based block 4,934 is the only full one with all
128 rows in a single cell, 482. That cell ranks 1,281–2,048 of 2,048
(median 2,033), never reached within this budget. Do not expect this
exact count on a new population. In the 152-topic FF32 control the
median is 3,609 (range 2,877–3,694). A low cap still has high block
exposure if selected IDs are scattered.

A different packing needs a verified mapping from stable IDs to
locations, maintenance on changes and recovery, bounded memory and
its own evaluation of point/range access and updates. Compare these
costs with smaller blocks before considering a Storage change. The
calculation grants the alternative free permutation and no lookup cost.

### Same schedule with resident columns

After the managed measurements, independently prepare the million-row
layout from the same immutable models and inputs, four build threads,
without retraining. The preparation from `7593fcc9` reproduces **all
16** layout file digests from the original `722ce9e4` preparation,
including IVF and Bank8. The manifests themselves differ (paths,
timers and preparer version); reused FF files and immutable source
columns are distinct from these 16 checks.

Run the four original schedules again with their **original executables**
and an empty DB path. Each pair uses the same binary, arm order and
152 dev queries with one discarded and five measured passes. Verify
ordered IDs and exact scores, pool/coverage flags and counter equality
for probing, dot products, duplicates and reuse. **25,080 matched calls
per mode**: 33 pairs × 760 calls. Five tiled implementations repeat
existing arm identities, not five more quality observations. The
following subset is in milliseconds except QPS. CPU is mean reader
thread time per measured call. All 66 rows in `paired-resident.csv`.

| Paired implementation | RAM p50 / p95 / p99 ms | Mapped p50 / p95 / p99 ms | CPU ms RAM / mapped | QPS RAM / mapped |
| --- | ---: | ---: | ---: | ---: |
| exact main | 135.98 / 147.61 / 168.85 | 438.02 / 553.59 / 623.44 | 136.70 / 451.38 | 7.27 / 2.20 |
| int8 main | 94.85 / 105.73 / 111.20 | 103.98 / 122.12 / 136.48 | 96.24 / 106.09 | 10.35 / 9.35 |
| int8x128 main | 96.09 / 112.81 / 122.42 | 101.78 / 116.10 / 129.12 | 98.70 / 103.97 | 10.10 / 9.57 |
| thq128 main | 74.37 / 79.10 / 86.44 | 78.09 / 96.63 / 109.05 | 74.38 / 80.82 | 13.37 / 12.29 |
| thq256 main | 74.63 / 86.43 / 91.24 | 78.08 / 118.71 / 141.00 | 75.60 / 83.98 | 13.16 / 11.80 |
| lsq128 main | 217.66 / 256.06 / 337.16 | 223.12 / 311.21 / 392.03 | 221.61 / 235.71 | 4.47 / 4.21 |
| bank8-5000 main | 188.19 / 209.81 / 244.99 | 193.94 / 269.99 / 310.02 | 190.30 / 203.21 | 5.22 / 4.86 |
| ff32-8192-5000 main | 97.05 / 104.69 / 113.39 | 102.45 / 155.34 / 170.25 | 97.35 / 107.98 | 10.23 / 9.08 |
| ff16-8192-528 tiles | 41.87 / 45.51 / 48.67 | 50.55 / 72.98 / 87.52 | 42.00 / 52.45 | 23.69 / 18.69 |
| ff32-8192-5000 tiles | 49.32 / 53.74 / 59.40 | 57.51 / 83.90 / 92.25 | 49.73 / 62.07 | 19.99 / 15.93 |
| ff32-8192-5000-thq tiles | 48.59 / 52.55 / 57.87 | 57.38 / 86.58 / 97.71 | 48.73 / 60.73 | 20.41 / 16.06 |
| ff32-16384-5000 depth | 84.46 / 88.75 / 93.29 | 93.80 / 112.91 / 121.22 | 84.52 / 95.54 | 11.78 / 10.39 |
| ivf-393216-thq bitmap | 43.23 / 46.22 / 50.92 | 47.61 / 55.85 / 62.95 | 43.44 / 48.64 | 22.94 / 20.49 |
| ivf-458752-thq bitmap | 48.87 / 51.68 / 55.23 | 53.51 / 65.17 / 75.90 | 48.83 / 54.81 | 20.36 / 18.11 |

P50 in these separate process runs changes from 136 to 438 ms for
FP32 (one mapped row per vector) but only 74 to 78 ms for THQ128.
The large gap for FP32 is not an immutable cost of MDBX; see the
blocking control below. The newer tiled FF32 A8192 5k also reduces
RAM time from 97 to 49 ms. It is an implementation effect in both
modes. This is a paired workload, not interleaved timing or a causal
estimate for the difference between adjacent medians.

Resident mode deliberately materializes **all four columns** in the
process (3.74–3.78 s outside calls). For the mixed main run the peak
working set / maximum sampled private bytes in decimal MB were
5,422 / 5,425 resident vs 6,126 / 3,279 mapped. The larger mapped
working set includes file-backed pages. Do not equate it with a
private vector cache. For the bitmap-only route process: 2,280 /
2,203 vs 267 / 57. Use the paired totals to compare these processes,
not to price one column. The route load for main was 1.99 / 2.20 s
respectively; for bitmap about 7 ms either way. The HDD counter in
the **RAM** bitmap batches rose by 14.24 MB while the process was
not reading a DB. The machine was shared and other evidence files
were checked during this series. Whole-device counters do not
establish which task read a byte.

## New German topics at the original scale

[Frozen before retrieval](../../tools/search-serving-screen/TRANSFER.md):
MIRACL de test-b, 712 topics distinct by ID from all 305 dev topics,
709 after excluding one within-split repeat and two dev text overlaps
(NFKC, casefold, whitespace). Same encoder and **same 1M database**,
no model adjustment. Zero identical FP32 queries across 11,494 prior
rows including NFCorpus; this checks exact duplication, not absence
of similar meanings or encoder training leakage. After embedding but
before retrieval, pinned sensitivity masks (max cosine to dev <.95
and <.90; 699 and 678 topics). Public test-b topics but **no public
qrels** here. No leaderboard submission; the population explicitly
enriched with dev positives is not a judged test-b benchmark.

One pass on all 709, no warm-up. Evaluate retrieval **only**, not
latency. The [separate calculation](../../tools/search-serving-screen/verify_transfer.py)
does blocked FP64 matrix multiplication, retains ties including all
rows within 2e−5 of the tile's tenth score, then rechecks the global
fringe via explicit FP32 multiply, 48 additions in each of eight lanes
and a fixed lane reduction. For unit norms below 1.001, a simple
56-step FP32 rounding-error allowance is under 4e−6 per dot in
absolute terms; the fringe allows for movement on both sides. A
synthetic tie crossing the 16,384-row block boundary must also pass.

All 7,090 ordered IDs **and FP32 scores** matched the independent
calculation. Only 15 topics needed an eleventh row on the global
fringe. No change in membership or order vs the FP64 Top-10 here.
No short pools. Kept = positions retained out of 7,090 (unordered),
ordered = entire lists identical by ID. Any, ≥2 and worst count
topics with a loss, topics with multiple losses, and maximum positions
lost by one topic. Last two columns: positions / worst, out of 6,990
and 6,780. Intervals are descriptive 95% query bootstraps, 10,000
draws with seed 20261220. A degenerate interval is not a guarantee.

| Arm | Kept | % | 95% CI, % | Ordered | Any | ≥2 | Worst | <.95 | <.90 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| bank8-5000 | 4814 | 67.90 | 66.12–69.63 | 114 | 595 | 501 | 10 | 4717/10 | 4539/10 |
| exact | 7090 | 100.00 | 100.00–100.00 | 709 | 0 | 0 | 0 | 6990/0 | 6780/0 |
| ff16-8192-5000 | 6828 | 96.30 | 95.81–96.77 | 499 | 210 | 37 | 4 | 6729/4 | 6522/4 |
| ff16-8192-528 | 6737 | 95.02 | 94.46–95.57 | 436 | 273 | 55 | 5 | 6638/5 | 6435/5 |
| ff32-16384-5000 | 7046 | 99.38 | 99.18–99.56 | 667 | 42 | 2 | 2 | 6946/2 | 6737/2 |
| ff32-8192-5000 | 6981 | 98.46 | 98.12–98.77 | 617 | 92 | 13 | 4 | 6882/4 | 6673/4 |
| ff32-8192-5000-thq | 6975 | 98.38 | 98.04–98.70 | 612 | 97 | 14 | 4 | 6876/4 | 6667/4 |
| ff32-8192-528 | 6672 | 94.10 | 93.39–94.82 | 444 | 265 | 94 | 6 | 6580/6 | 6377/6 |
| int8 | 7025 | 99.08 | 98.87–99.29 | 439 | 65 | 0 | 1 | 6925/1 | 6715/1 |
| int8x128 | 7090 | 100.00 | 100.00–100.00 | 709 | 0 | 0 | 0 | 6990/0 | 6780/0 |
| ivf-262144-thq | 6835 | 96.40 | 95.88–96.90 | 523 | 186 | 49 | 4 | 6737/4 | 6533/4 |
| ivf-393216-thq | 6923 | 97.64 | 97.22–98.05 | 584 | 125 | 32 | 3 | 6823/3 | 6619/3 |
| ivf-458752-thq | 6949 | 98.01 | 97.62–98.38 | 603 | 106 | 28 | 3 | 6849/3 | 6643/3 |
| lsq | 5554 | 78.34 | 77.43–79.22 | 1 | 661 | 490 | 7 | 5464/7 | 5286/7 |
| lsq128 | 7089 | 99.99 | 99.96–100.00 | 708 | 1 | 0 | 1 | 6989/1 | 6779/1 |
| thq128 | 7037 | 99.25 | 99.00–99.49 | 669 | 40 | 10 | 3 | 6937/3 | 6728/3 |
| thq256 | 7074 | 99.77 | 99.65–99.89 | 694 | 15 | 1 | 2 | 6974/2 | 6765/2 |

**The operating point did not transfer.** At least 7,020 are needed
for the same 99% screen. FF32 A8192 5k and IVF 393,216 + THQ both
passed on dev; neither passed here. None of the three predeclared IVF
settings passed. Do not repair this with a retrospective budget sweep.
FF32 A16384 passed. The full THQ shortlist at 128 also passed, yet
40 topics lost teachers. Its lower interval endpoint before rounding
was 98.9986%. THQ256 reduced this to 15 topics. INT8 with FP32 at
128 matched **every** list; direct INT8 lost 65 positions and left
only 439 lists unchanged. LSQ32 at 128 missed one position. None is
a proof of exhaustive equivalence or of relevance on these questions.

**Why count both frequency and severity?** At 528 FF32 improves 134
topics vs FF16 and worsens 132, but gains 152 positions and loses
217 (net −65, paired interval −1.65 to −.21 percentage points). More
unchanged lists can coexist with lower overall overlap. At 5k FF32
wins 141 vs one (net +153, +1.82 to +2.51 pp). Adding THQ128 after
A8192 5k costs six more positions on six topics, unlike the zero
additional loss on dev. At fixed 5k increasing the depth to A16384
recovers a net 65 on 58 topics with no topic losing **count**. The
two similarity filters preserve the overall direction. See the
per-topic table for the distribution; counting losses alone does not
identify a unique failure cause.

**Post-screen rank check.** THQ128 and THQ256 preserve the FP32
leader on every topic. Direct INT8 changes four winners, but none
of those four originals leaves the ten. FF32 A16384 and IVF 393,216
lose the leader on four and eight topics respectively. Bank8 loses
all ten on three. The ranks of the missing originals are in
`test-b-loss.csv`, not just the total. Full THQ128 misses 53; two
are also absent after direct FF32 A8192 5k. Restricting THQ to that
pool recovers 45 of the other 51, leaving six additional losses.
Every teacher retained by both direct 5k and the full THQ128 scan
survived the combined path. Conversely, increasing the IVF budget
393,216 → 458,752 gained 27 positions and lost one, not a monotone
per-query improvement. A larger pool with a **fixed** second-stage
shortlist is not a superset guarantee.

## Residency and geometry

On the million, owning → managed view reduces FP32 scan p50 558.0 →
406.8 ms, INT8 135.8 → 100.2, THQ128 87.6 → 76.3 (different passes).
These are the two paths on the same **candidate substrate**; the
production pin was separately checked for correctness at NFCorpus scale.
The managed FP32 scan copies 96 bytes of identity via the owning lookup
instead of 1,540,000,096 bytes including keys. **Both** decode 1.536 GB
in aggregate to bounded, aligned typed scratch, not a second in-memory
collection. INT8 reads a stored inverse norm (388 B total); do not
substitute a 384-B payload in byte accounting. A callback can use byte
views directly for THQ and LSQ. No retained mapped pointer or additional
application cache. Index streams and codebooks are still resident.

Windows PDH, 10k prefix, HDD, 4 KiB pages, one vector per FP32 value.
Fresh unbuffered write-through copies of a closed test environment,
readahead off; no global eviction. Three different destinations per
arm × priming state, same first query then the same query again. Medians
below include the first **read transaction**, not copying the file,
opening the DB (~0.20 MB drive reads) or loading index arrays. Drive
counters are whole-device observations, not process-attributed bytes.
All 48 immediate repeats showed zero drive-read bytes. Enabling
readahead in a control instead moved about 27 MB to open. Reopening or
reporting only query I/O would have mislabeled it.

| Arm | First ms | Drive MB | After half prime ms | Immediate warm repeat ms (no prime) |
| --- | ---: | ---: | ---: | ---: |
| FP32 | 369 | 20.58 | 166 | 4.05 |
| INT8 | 96 | 5.13 | 41 | 1.11 |
| THQ128 | 356 | 7.60 | 373 | 1.38 |
| THQ256 | 380 | 10.81 | 391 | 1.53 |
| IVF528 | 360 | 12.10 | 162 | .61 |
| Bank8 | 346 | 13.07 | 165 | 1.51 |
| FF16 depth 64 | 3226 | 20.38 | 930 | 3.30 |
| FF32 depth 64 | 3900 | 20.47 | 938 | 4.82 |

**One million, first demand reads.** Same preselected first **dev**
query; not test-b timing. Same HDD procedure, three separate copies per
arm × priming state (54 copies, 108 calls). Six initial arms, then
three supplementary probes after observing test-b: I128, THQ256
and FF32 A16384. Each copy is streamed with unbuffered write-through;
all source digests agree. No whole-machine cache flush. Read MB, read
operations and immediate repeat latency are medians, the last column
using the unprimed series. First and half-prime columns retain all
three times sorted. These are **not** cross-topic latency percentiles.

Half-prime means reading the leading 500k rows in the selected column
before timing (500,096 with THQ block rounding); do not pre-touch
FP32 finalists for a compact arm. Direct R4 primes FP32. That work
alone reads about 1,030 MB for FP32, 261 MB for INT8 or 66 MB for THQ
at the drive. The recorded half-prime time excludes this work.

| 1M arm | First s: min / median / max | Drive MB / reads | Half-prime s: min / median / max | Drive MB | Repeat ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| exact | 34.88 / 36.14 / 38.42 | 2060.69 / 31711 | 17.36 / 17.44 / 17.74 | 1030.30 | 564.0 |
| int8 | 11.56 / 11.75 / 14.66 | 521.74 / 7991 | 6.18 / 6.19 / 6.21 | 261.11 | 115.9 |
| thq128 | 6.54 / 7.18 / 24.69 | 147.32 / 2274 | 4.74 / 4.75 / 4.82 | 81.30 | 98.7 |
| ivf-393216-thq | 6.07 / 6.96 / 22.03 | 147.32 / 2303 | 4.55 / 4.57 / 4.77 | 81.09 | 52.6 |
| ff32-8192-5000 | 32.17 / 33.93 / 34.87 | 360.77 / 5520 | 16.84 / 17.12 / 17.17 | 178.83 | 59.4 |
| ff32-8192-5000-thq | 6.41 / 6.59 / 6.75 | 117.86 / 1818 | 4.55 / 4.59 / 4.76 | 66.20 | 56.1 |
| int8x128 | 13.75 / 14.48 / 15.51 | 537.02 / 8229 | 8.52 / 8.60 / 8.89 | 276.38 | 101.8 |
| thq256 | 8.68 / 8.69 / 9.25 | 162.32 / 2505 | 7.49 / 7.62 / 7.62 | 96.31 | 79.9 |
| ff32-16384-5000 | 34.64 / 34.74 / 35.00 | 361.68 / 5530 | 17.58 / 17.65 / 21.08 | 177.79 | 140.0 |

Unprimed medians by stage. Exposed bytes include keys and fixture
identity; faults include soft faults. Stage medians need not sum
to the median latency. Times rounded to zero are below display
precision or an unused stage.

| First path | Exposed MB | Faults | Route / scan / final s | Open / load ms |
| --- | ---: | ---: | ---: | ---: |
| exact | 1540.00 | 502845 | 0.000 / 36.140 / 0.000 | 238.7 / 0.0 |
| int8 | 388.13 | 125507 | 0.000 / 11.747 / 0.000 | 241.1 / 0.0 |
| thq128 | 96.23 | 31882 | 0.000 / 4.142 / 3.039 | 357.2 / 0.0 |
| ivf-393216-thq | 96.22 | 27991 | 0.002 / 3.492 / 3.466 | 282.4 / 7.7 |
| ff32-8192-5000 | 7.70 | 8561 | 0.049 / 0.000 / 33.879 | 221.8 / 1432.3 |
| ff32-8192-5000-thq | 44.73 | 8222 | 0.062 / 3.696 / 2.870 | 221.1 / 1512.5 |
| int8x128 | 388.32 | 125893 | 0.000 / 11.547 / 2.759 | 196.0 / 0.0 |
| thq256 | 96.43 | 32243 | 0.000 / 3.301 / 5.392 | 214.1 / 0.0 |
| ff32-16384-5000 | 7.70 | 8560 | 0.103 / 0.000 / 34.638 | 217.4 / 1707.8 |

- Direct FF32 A8192 touches only 7.70 MB through the API yet its
  5,000 scattered reads take 33.88 s in the final stage. THQ first
  **increases** exposure to 44.73 MB but reduces median drive reads
  from 360.77 to 117.86 MB and total latency from 33.93 to 6.59 s
  here. The difference shrinks to 59.4 vs 56.1 ms on immediate reuse.
  FF index loading separately took about 1.4–1.7 s, largely from
  cached data. Across copies the median drive delta for open was
  196,608 B, for loading zero (maximum 36,352 B). Not a fully cold index.
- Full THQ128 and IVF at 393,216 reached almost all the same blocks.
  Their slowest trials were the **first** ones: 3,463 and 2,882 drive
  operations; do not throw these out as warm-up. The process did not
  control physical placement, other users or device caches. Only
  51/54 immediate repeats had zero drive-read bytes; three had 24,576,
  16,384 and 12,288. These counters cannot identify the reading process.

Geometry control, same 50k prefix, no LSQ in any of these four
fixtures. Page in bytes verified via the matching `mdbx_stat`, B is
FP32 rows per value. INT8 always 32/value, THQ always 128/value.
Active MB count index pages including overflow, not allocated file
extent. Timings are p50/p95 milliseconds.

| Page / B | FP32 MB | THQ MB | FP32 | THQ128 → FP32 | THQ128 exposed MB |
| --- | ---: | ---: | ---: | ---: | ---: |
| 256 / 1 | 90.65 | 4.91 | 15.89 / 18.97 | 4.30 / 5.90 | 5.00 |
| 256 / 16 | 77.67 | 4.91 | 11.14 / 13.35 | 4.23 / 4.66 | 7.64 |
| 4096 / 1 | 102.76 | 6.41 | 21.81 / 26.32 | 4.40 / 5.40 | 5.00 |
| 4096 / 16 | 89.66 | 6.41 | 10.93 / 13.03 | 4.25 / 5.26 | 7.64 |

A larger FP32 block amortized callback cost but increased the logical
final reads. At 10k, 4 KiB, the same change moves THQ128's exposed
bytes from 1.16 to 3.58 MB. A page-size experiment with four-byte keys
does not qualify real key limits, backup compatibility, update
amplification or a Storage default. The matrix treats working set,
owned buffers, decoded scratch, logical value exposure, drive reads
and file size as distinct quantities.

**Limited process working set.** 8 queries × two passes, readahead
off. Windows confirmed the per-process 128 MiB hard maximum. At
500k, FP32 p50 195.8 → 1,082.5 ms, INT8 49.5 → 283.2, THQ256
38.1 → 38.9. At 1M:

| Arm | Normal ms | 128 MiB ms | Capped p95 ms | Faults in capped batches | Drive read B |
| --- | ---: | ---: | ---: | ---: | ---: |
| FP32 | 411.8 | 2239.0 | 2314.1 | 8025367 | 0 |
| INT8 | 99.7 | 574.4 | 600.2 | 2004268 | 24576 |
| THQ128 | 77.4 | 82.5 | 200.1 | 73951 | 0 |
| THQ256 | 77.7 | 89.4 | 94.7 | 24057 | 0 |
| IVF528 | .9 | 3.6 | 8.9 | 11881 | 0 |

Counts span both batches. Order can strongly affect the tail, even
between two shortlists. Faults include soft faults; **not** a data set
larger than host RAM. The machine had tens of GB available to cache
the file and less free space on the permitted scratch volume than that.
Do not evict other workloads or extrapolate to multi-million scale.
Next check: isolated memory-limited host/guest, same binary and files,
verify effective OS memory and real reads over repeated passes, include
the route index, report any fit failure and rerun against the target
page/block sizes and device.

**Unrelated commits.** A background thread replaces one 64-byte
metadata value, commits, then pauses for 8 ms. At 1M its completion
counter advanced within 324/384 timed call windows, including 32/32
exact and only 2/32 IVF528. Window counters bracket the call, not the
precise lifetime of the read pin. Every arm saw some overlap across
the retained writer runs at each of the nine principal sizes.
At 100 the original 1/768 was not enough; added explicit long coverage
at 100 and 1k. Discarded one attempt without a writer flag, never
treated as a concurrency result. All retained writer rankings and
pool status matched RAM. At 1M exact p50/p99 406.8/454.3 ms without
writer vs 414.5/475.9 with; THQ128 76.3/87.0 vs 71.3/75.1.
Not evidence of acceleration by writes. An independent control
commits a changed identity and a short row during an open read and
checks the old pin, stale-input refusal and malformed-row refusal.
No search-population edit or crash recovery timing here.

**What the pin proves here.** One read transaction per call; one
fixed-size metadata lookup (64 B, 96 B with LSQ, plus its key),
then a shared managed limit on view ranges and lookups. The metadata
lookup and owning-control work are counted but not debited against
that managed budget. Rank buffers, postings, model reads, open,
lexical accumulation and rehydration do not acquire a production
resource bound from the view API. The metadata binds the closed input
manifest, page/block parameters and ADC and, if used, LSQ identity.
Test queries can change without rewriting that population. This is
**not** a census of rows absent from the returned keys, protection
against external replacement or a canonical Storage snapshot proof.

## Build, memory and mutation

For 1M, 2,048 IVF cells 3.15 MB of means and 4.01 MB of postings
with offsets. The three learned partitions share 12.78 MB of posting
IDs and offsets; Bank8 adds 2,086.82 MB with starts. FF32 adds 75.04
MB of tiled coarse data and 1,035.41 MB of fine data with starts.
FF16 addresses a prefix, **not** half the resident model in this
experiment. These counts omit allocator overhead, spare vector
capacity, unused helper offsets, the encoder, shared columns and
per-reader scratch.

| Stage | Seconds | Boundaries |
| --- | ---: | --- |
| IVF | 69.93 | Fit and assignment, excludes writing the table |
| Width-16 training | 193.91 | Sum of three recovered refit timers, not re-executed |
| FF construction | 385.02 | Three #818 inference, layout and verification intervals, excludes native queries |
| FF import | 4.35 | Current validated posting archive load, not a fit; separate FP32 mean control 21.35 s |
| Bank8 | 72.47 | Given the addresses; 96.34 including writing banks |
| Column import | 259.5 | Managed DB, four columns, 16,384-row chunks, separate commit per column/chunk and final fixture identity |

The [refit and bank receipt](https://github.com/LimiNode/agent-memory-cpp/blob/4810a84fd74bb343675a3bff6172a0a02cb47a68/guides/experiments/r4-live-replay.receipt.json)
binds the three training metadata files and `retrained-live/orders.json`.
Each K8 bank and posting order matched the original hashes. Timers
are in different processes and phases; do not sum into deployment
latency. At 1M, the allocated DB file was 2,868,903,936 B. Active
FP32 / INT8 / THQ / LSQ pages: 2,055.09 / 512.57 / 128.15 / 160.15
MB. LSQ here **duplicates** THQ, not a 36 B split. Originals remain
required for exact reranking.

**Fixed-parameter edits**, 32 evenly spaced ordinals, independent
coordinate rolls by one, CPU-side Python/NumPy, one BLAS thread.
Median ms for assignment + membership change (IVF) or membership +
three local group rebuilds per head family (Bank8 / FF): at 500k
.147 / 7.043 / 24.081; at 1M .158 / 7.779 / 26.148. 1M p95 .201 /
9.012 / 31.372; FF median 130 rows visited across heads. Includes
representative selection and local means/codes, **not** retuning,
global scale reconciliation, durable writes or transactional publish.
The profile assumes fixed heads, thresholds and cell IDs. Audit
before using a singleton edit as a substitute for batched inference.

**Reproduction failure retained.** A one-thread reconstruction of a
four-thread 250k partition did not match. In a 1/4/1/4 thread control,
two signs for seed 2026082703 (rows 73047, 180116) flip at a margin
of ±1.862645149e−9 from the median. Occupied addresses: 57,893 vs
57,892. The other seeds agree. Dense renumbering is not a change
to every subsequent document. Restore build threads and batch size
outside timing, verify every address before timing any edits, use
frozen addresses on the million. Also, the initial 1M import stopped
on a missing timer field before evaluation. Seven partial file hashes
matched the successful clean preparation; no partial trial scored.

## Portfolio, not a single winner

See the [codec registry at #829](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/codec-evaluation-report.md)
for full vs incremental bytes, working tables, preparation, native
scoring, quality and missing persistence cells. On identical THQ128
finalist lists the 14-way comparison had different Pareto sets for
five different objectives. Keep distinct options for investigation:

- **Accuracy:** exhaustive FP32 in a known metric, or explicit
  approximate shortlisting followed by original-score reranking if
  missing rows are permitted. A complete shortlist scan is not an
  exactness certificate.
- **Small incremental representation:** LSQ32 adds 36 B to compatible
  THQ4; PLSQ8×4 is a different assignment with smaller tables. Direct
  packed scores change individual results. Do not equate LSQ side-only
  research reads with this full-column scan. The matched final
  TQ1+PQ8 has a different quality/byte trade (64 B more than THQ)
  and is not qualified here as a live mapped route.
- **High retention with fewer bytes:** signed INT8 plus stored norm,
  no original required for its own approximate final. Do not use
  the timings of the older reconstructed 392 B row for this format.
- **Low delay:** optimize both the final gather and router under a
  recall floor. Losing a significant share of teachers for a fast
  small IVF pool is a different operating point. Re-measure with
  the actual memory and physical access constraints.

## What to try first

Keep [one request and result boundary](2026-12-20-search-profile-proposal.md).
Exact is mandatory when requested. For a known contiguous eligible range
test a warm crossover L around 1k–1.5k for signed INT8→128 originals.
In RAM include 15k, 17.5k and 20k: [only 20k passed all checks](#follow-up-on-the-remaining-120-dev-topics)
in that neighborhood. For larger sets compare THQ128/256 and
INT8→128 to the same teacher. Count the stored originals, table bytes
and cold reads, not only the 96-byte code or a warm-call median.

Do **not** set an automatic ANN crossover H. The dev performance and
transfer checks do not jointly establish one. FF32 A16384 retains a
role under a tight mapped-byte bound but needs a large resident bank.
IVF may exchange coverage for speed; the fastest dev points did not
meet the same test-b target. A low overlap with the vector teacher is
not itself a defect for BM25 or hybrid; both require relevance and
tail gates. Unsupported populations, stale models, incomplete coverage
and denied access remain explicit failures or bounded partial outcomes,
not reasons to train in a read or silently downgrade Exact.

### Compatibility check for the Storage owner

The performance results use the managed-view candidate
`9419c3291dc12cb9e4fbd9fbf9a039760bd85e78`, **not** a proposed
replacement of the production gitlink. As a separate correctness check
at [#838's head](https://github.com/LimiNode/agent-memory-cpp/commit/852202af53239287915b2fc663677dee78896df3)
we took the 144 include files of
`mdbx-containers@0ce676430043b8a41845fb2ea2495a1463faf8d8`,
verified their Git blobs and rebuilt the **same screen** with its
libmdbx 0.14.4 provider and #817. Seventeen files differ between the
header sets; the `KeyValueTable.hpp` blob itself is identical.

GNU (AVX2) and MSVC (SSE2 FP32 dispatch) each passed the control test
and matched **14,014** RAM lists on existing 4 KiB fixtures. Per build:
42 × 323 NFCorpus, 7 × 32 for the 300-eligible range and 7 × 32 for the
full million. Check ordered IDs and scores, pool/coverage and the same
probe, scoring, reuse and posting counters. No claim about performance
on the newer headers, activation of table binding tracking, use of
`TransactionTable`, #838 integration or publication safety.

### Connection mode is not the query transaction

**Correction after measuring.** Through `b083bbd6` every managed
query already took a read-only pin, but opening the experiment's
table handles on the default writable **connection** could commit
before the first query. In the managed provider the table constructor
uses one transaction per handle and removes the create flag only on
a read-only connection. Opening an invalid arm twice on a disposable
100-row fixture moved the last transaction from 236 to 241 to 246:
five tables per open. No search was executed. This is not a change
to the ranked population and it is not evidence that opening a
reader is free of side effects.

At 1M the 54 first-access source hashes agree. After the later reads
the file hash differed. There were 25 six-handle opens: four
compatibility runs, eight extended ranges, twelve refused requests
and one diagnostic refusal. For this closed fixture, subtracting 150
from the two recorded transaction fields on each of the first three
pages **in a memory copy for comparison only** recovers the earlier
whole-file digest, including all subsequent bytes. The last
transaction reported by the provider was 3307. No database byte
was edited to obtain this comparison. Never use this observation as
a file repair method, version-independent layout assumption, content
ID or publication witness.

[Correction `d1cb5031`](https://github.com/LimiNode/agent-memory-cpp/blob/d1cb50318f8899d20282c8fe575318b77bb29617/tools/search-serving-screen/storage.hpp):
open ordinary runs on an explicitly read-only managed connection.
Writable access remains explicit for import and the unrelated writer.
CTest checks an existing row and refusal to create a missing table.
The owning pin passed this test too. On **each** managed header
revision above and each compiler:

- Both deliberate refusals left the 100-row data file and last
  transaction unchanged at 236. No output file.
- Recheck 14,014 lists as above plus 32 dev questions each for Bank8
  5k, direct and THQ FF32 A8192 5k, LSQ128 and IVF 393216 with THQ.
  **14,174** ordered lists, scores and coverage matched the recorded
  controls per build. Both closed data files were byte identical
  before and after the entire series (transactions 88 and 3307).
  This does not claim that the provider never touches its lock file.

Separate 10k import/read/write/reopen controls on the original
managed revision (GNU and MSVC) and owning pin (GNU): only the
explicit writer run moved the transaction after import. All 64
outputs in each read condition matched the RAM reference.

The above timing tables and compact timing manifest remain pinned
to their **original** binaries. The connection correction has only
been tested for correctness; opening is outside the request timer
but can change cache state. The additional local `opening/open.json`
receipt SHA-256 is `d9c880306c4efc16c17b3fde602899b9108cce73158a02783f0305cbccac272f`.

## Verification and replay

[Manifest](2026-12-20-search-serving.manifest.json) and
[compact results](2026-12-20-search-serving.results.json). The latter
includes all 48 follow-up comparisons and 160 family/size/access
rows for the 99% sizing screen. Null means no feasible tested arm;
check the tested count to distinguish an empty family. Follow
[the reproduction steps](../../tools/search-serving-screen/README.md)
with the pinned external inputs. The local distribution contains
raw observations, the CSV tables, runner sources and the SHA-256
root for the complete matrix. `screen.csv` includes partial pools
and p50/95/99, stages, QPS, faults, overlap with writes and logical
and device bytes where sampled. Blank means not observed. The tables
for confirmed cohorts preserve per-query changes in set and order,
judgments and paired intervals. The raw per-pass times are not
independent relevance observations.

- C++ tests on both Windows toolchains: stable ties and prefix order,
  missing, stale and short input, pin lifetime across a commit, cumulative
  managed limits where supported, guard pages, stale strategy refusal,
  no implicit build or exact downgrade. These are control cases, not a
  proof of safe untrusted input handling. The positive fixtures are
  closed and built by the matching runner.
- Two 17-case Python mutation runs, including misbound seed order,
  removed and changed layout input, wrong queries, wrong lexical
  statistics or DE row order, repeated IDs, NaN, missing/duplicate
  batches, incorrect pool accounting and cross-run score drift. All
  rejected. Another 21 controls on archived observations reject six
  changed judgment summaries, a modified NFCorpus p95 and a per-topic
  teacher count, six block inconsistencies, four first-read mutations
  and three violations of shortlist containment. The latter
  controls need no original corpus. Rehashed all 16 DE prefixes from
  the same stream. The stricter held-ordinal check reproduced judgments
  across 55 DE files.
- A second implementation in the review package (`review_labels.py`)
  joins external query and document IDs with the supplied qrels and
  recomputes nDCG and MRR directly from saved lists. It uses natural
  logarithms in both numerator and denominator, compensated summation
  and only in-prefix grades for the ideal ranking. Checked 94,639
  NFCorpus, 16,160 DE prefix and 4,256 full dev arm/topic pairs;
  repeated arms are **not** independent observations. Maximum absolute
  difference 4.45e−16 or less for nDCG, zero for MRR. No test-b qrels.
- Recheck ordered outputs and coverage against matched runs before
  applying labels. Query identity is by digest, not a row count. The
  aggregate rechecks the input/output relationships and available
  executable receipts. Some older screening and 10k first-touch
  cells predate individual binary receipts. Preserve that distinction.

## Activation-bound serving and density

2026-12-20, local extension of #852 at `ab877bb2`, **not** a
replacement for the manifest above. [Build switches and controls](../../tools/search-serving-screen/README.md#optional-strict-reader-and-packing-follow-up-20-december-2026).
Question: can an existing dense interval use the managed activation
without changing retrieval, and does physical packing change the
crossover? Expect identical rankings, not identical timings.

Windows x64, C++17 Release, GNU 15.2 and MSVC 19.44, ADC #817;
mdbx-containers `4919b975` (tree `f0bb32a2`, #353–359) with SYSTEM
libmdbx 0.14.4. No pin change. Ordinary and strict readers matched all
13,566 NFCorpus lists per reader and compiler, and 224 DE-1M lists
each. A previous ordinary bind without tracking gave UnverifiedComparator
despite FlagsMatch. Track before first bind or use strict binds throughout.
The interval control tested bytewise BE32 and native UInt64 independently,
including a one-byte short budget. The stop after validating the final
expected key is not a completeness test for an arbitrary namespace.

### Hold work constant

4 KiB, one million rows, FP32 / INT8 / THQ4 groups 16 / 32 / 128.
Five alternating process pairs per compiler and comparison. Use the
original 32 for screening, report positions 32–151 of the same dev
schedule (600 measured calls per side; not blind). Include the read
pin, route and final FP32 but not open, model loading or embedding.
p50 below in ms. Work, order, scores and fill status matched; these
are different workloads, **not** a quality-matched speed leaderboard.

| Fixed route | Intervention | GNU before → after | MSVC before → after | Dev FP32 overlap / 1520 |
| --- | --- | ---: | ---: | ---: |
| FF32 A8192 5k | resident signed tiles | 55.11 → 53.69 | 58.09 → 56.20 | 1509 |
| FF32 A8192 5k THQ128 | resident signed tiles | 50.63 → 49.16 | 53.40 → 50.96 | 1509 |
| IVF 393216 THQ128 | sweep, consume selected lanes in view | 46.81 → 40.18 | 51.31 → 44.51 | 1508 |
| IVF 65536 THQ128 | sweep, stage 512 selected rows | 13.26 → 11.28 | 14.13 → 12.21 | 1439 |

All four won the median in 5/5 pairs per compiler. This is not a
uniform tail improvement: FF direct GNU p99 61.98 → 62.63 ms, FF THQ
MSVC 58.55 → 60.17. Centering cost another 211 / 236 ms at resident
layout load (median paired difference). The four FF16/32 × A8192/16384
candidate prefixes matched 640,000 historical IDs per compiler.
Reordering fine block visits alone was not a consistent win.

The IVF fixture has **2048** cells; the 65536 field inside the arm
name is an upper bound, not that cell count. At 393216, consuming
borrowed views avoids about 37.75 MB of copying but raises allocations
from 3076 to 7816; staging 512 or 2048 recovered allocation count but
lost time. At 65536, staging 512 cut allocations from 516 to 132
versus the original gather. Both sweeps expose the entire THQ column
and score only the fixed pool. Do not select the 65536 budget just
for speed: five worse dev nDCGs including three drops ≥0.10 despite
higher mean nDCG. See [the full dev comparison](#a-stricter-check-on-the-whole-de-split).

### Context and geometry

On the same 16 / 32 / 128 database, 30 fresh processes, one repeated
INT8→128 dev query: median connection **365 ms**, first **382 ms**,
median of per-process medians of the next eight **99.6 ms**. A separate
12×6 rotation distinguished opening, binding, page touch and the call.
Pre-binding the tables did not help. Touching the entire INT8 column
cost 257 ms then first 102 ms versus first 386 ms unaided. No physical
cold claim: median whole-drive read counters were zero. Holding a
separate connection in a second process was not the same as reusing
the host context here. Neither this control nor the readahead-off
diagnostic justifies an application-wide change.

Same GNU read executable; 32 dev queries × three rotated passes on
three-column databases without LSQ. At 1M / 4 KiB, grouping FP32 by
16 rather than one reduced its active bytes from 2055 to 1793 MB and
warm Exact p50 from 389 to 215 ms. INT8→128 stayed near 100 ms and
THQ128 near 75 ms. The same change raised FF32 direct exposure from
7.70 to 114.53 MB per query with little warm latency change. Charges
count keys and whole values, not physical disk reads. The imports used
the old and the activation-aware runners respectively for block 16
and 1, same ordered fixture; do not infer a causal write speedup.

At 50k, 4 KiB vs 256 B pages for 1 / 32 / 128 gave 134.80 vs
115.19 MB of active pages for the three columns. With 21 / 21 / 84
it was 102.52 vs 101.90 MB. Counts include branch, leaf and overflow
pages, not free pages, other DBIs or lock files. A multiple of the
page size in raw payload can require an extra page for headers.

On the matched million / 4 KiB, the 21 / 32 / 128 → 21 / 21 / 84
follow-up reduced active column bytes 2202 → 2050 MB. Warm THQ128
moved only 74.6 → 74.4 ms. Do not equate private memory with mapped
working set: ~15 MB private vs ~2069 MB peak working set for the dense
scan group. The mixed FF/IVF process used ~1153 MB private vs ~25 MB
for the IVF-only process. Residing router models cost real space.

The independent writer control updated **only** unrelated fixture
metadata, not vectors or membership. In the 21 / 21 / 84 case,
698/768 measured calls saw the commit counter advance, covering
every arm. These increments are observations around the call, not
proof of an exact commit instant inside a specific read activation.
All 768 writer outputs and 768 read-only results on reopen matched
the prior schedule. Transaction ID advanced 195 → 3470; the three
named column statistics did not change.

### Eligible interval, not authorization

Same contiguous addressable prefix of a million. Twelve sizes 750,
1000, 1250, 1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000 and
7500. RAM for parity, then 152 warm-ups and five rotated mapped
passes; exclude the first 32 for the paired decision as in
[the earlier screen](../../tools/search-serving-screen/SCOPE.md).
Require upper bootstrap endpoint below zero, five pass wins, lower
pooled p95 and ≥99% retention. First passing tested INT8→128 sizes:

| Groups FP / INT8 / THQ | Eligible | Median paired µs [95%] vs Exact | Topic wins | Kept |
| --- | ---: | --- | ---: | ---: |
| 1 / 32 / 128 | 1250 | −21.25 [−23.6, −18.3] | 114 | 1200/1200 |
| 16 / 32 / 128 | 3500 | −30.40 [−36.8, −24.4] | 104 | 1200/1200 |
| 21 / 21 / 84 | 3000 | −20.35 [−25.9, −17.6] | 106 | 1200/1200 |

The first two use the same binary; the third uses the packing
build. THQ128 passed first at 2500, 7500 and 7500 respectively.
THQ256 was non-monotone on the first and never passed on the third.
Screening intervals are descriptive. No constant for Auto: account
for physical layout, eligible extent, access shape and freshness.
Explicit Exact stays exact. Keep ANN budget, quality and algorithm
selection independent. No automatic index construction. No claims
about completeness under concurrent source mutation, larger-than-RAM
storage, release readiness or a reason to change a default.
