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

## Compact-only follow-up

Research only, extending the [chain359 comparison](#activation-bound-serving-and-density).
The [question and control ledger](../../tools/search-serving-screen/compact/PROTOCOL.md),
[runner and reproduction notes](../../tools/search-serving-screen/compact/README.md)
and [parameter and representation matrix](2026-12-20-search-profile-proposal.md#algorithm-inventory-for-the-configuration-owner)
belong together. These results do not authorize a new API, storage
format, dependency pin, merge, activation, policy threshold or release.

- Historical runner at `ab877bb2`; port of `search-chain359.patch` at
  `ecca052d`. Preserve both. The comparisons below use **batched,
  optimized FP32** on the **same managed MDBX** path, not the original
  one-key-per-row baseline. Compare both 21- and 128-row blocks.
- Separate a complete scan of the population, a complete pass over
  an ANN pool, a shortlist cut and the final ten. A zero cut in
  the raw data means direct final scoring, not zero candidates.
  Residuals still read the base even when not using ADC. An INT8-only
  database does not magically supply an FP32 final. No original
  document vectors are passed to compact-only serving processes.
- Decimal MB, elapsed milliseconds unless specified. The inputs are
  **not** bigger than physical RAM. Isolated processes separate open,
  load, first search and later calls. First use is not a cache flush.
  Windows x64, AVX2/F16C, one query at a time, synchronous disposable
  data on the same local HDD. Time excludes offline encoding, access
  checks, document reads, federation and embedding. No security,
  concurrent currentness or durability claim.

### Where the routing bytes went

One fresh process per condition on DE-1M. Sizes below are **router
only**, without the serving column. `routes-full-m2.json` reports GNU
post-load private bytes (not RSS); warm route p50 after call one.
The isolated ranking control stops at **5,000** distinct documents,
not 393,216. K1 retrieves 8,192 addresses per seed for fine scoring.
Timing includes candidate enumeration, not final scoring.

| Variant | Input read MB | Private MB | Load ms | First ms | Warm p50 / p95 / p99 | Teacher positions in pool / 1520 |
| --- | ---: | ---: | ---: | ---: | --- | ---: |
| Idle | 0 | 1.17 | — | — | — | — |
| IVF2048 | 7.15 | 8.52 | 6.9 | 0.27 | 0.19 / 0.41 / 0.60 | 1118 |
| R4 FF32 | 1122.44 | 1130.60 | 1581 | 48.15 | 45.00 / 47.71 / 49.78 | 1509 |
| FF32 with IVF loaded | 1129.59 | 1137.80 | 1537 | 47.70 | 45.42 / 49.28 / 52.07 | 1509 |
| FF32 shared INT8 tiles | 476.46 | 483.39 | 687 | 82.16 | 78.44 / 83.82 / 88.51 | 1509 |
| FF16 from FF32 bank | 1122.44 | 1130.59 | 1581 | 41.66 | 40.31 / 44.38 / 47.59 | 1495 |
| FF16 expanded on load | 457.13 | 912.23 | 1589 | 43.16 | 40.31 / 42.21 / 45.03 | 1495 |
| FF16 shared INT8 tiles | 457.13 | 464.21 | 649 | 70.21 | 67.45 / 72.29 / 76.45 | 1495 |
| Bank8 FP32 | 2098.82 | 2108.86 | 1465 | 191.52 | 182.55 / 195.32 / 203.70 | 1270 |

Subtract idle: the incremental private costs were 7.35 MB (IVF),
1129.44 MB (FF) and 1136.64 MB (both). This accounts for essentially
the **difference** between 25 and 1153 MB in the older whole-process
observation, not all its bytes. The two absolute measurements use
different harnesses. A single observed open or load is not an estimate
of the distribution. Sharing the model across searches matters.

The fine bank dominates. FF32 has 2,666,557 occurrences × 388 B
(1034.6 MB), 991,442 unique rows, 736,272 present in all three seeds.
FF16 has 2,104,812 occurrences, 942,121 unique. Centroids, IDs, scales,
ordering, postings and counts still matter. The shared representation
uses independent fine INT8 rows and address indirection; these are not
the cosine INT8 document bytes. Deduplication preserved **all 760,000
positions** per depth. On GNU the first scalar shared FF32 took
235.6 ms median, on-demand tiling 78.4 vs prepacked 45.0; on MSVC
98.0 vs 46.7. Reducing memory did not reduce latency. In the first
run, replacing fine INT8 by shared binary16 raised FF32 private bytes
to 861 MB vs 483 MB shared INT8 and took 133 ms; all 152 ordered pools
changed even with the same aggregate teacher count (1509). FF16 and
FP16 are unrelated. Bank8 needs 195,338 FP32 means and 1,162,761
exemplar occurrences (692,212 unique documents). It is not a cheap FF8
and is not a compact-only router if FP32 exemplars are forbidden.

### What must survive deletion of originals

1. **Read**: complete matching codes and side information, compatible
   query, model, route bytes and generation suffice for the measured
   compact finals. Distinguish original *document* vectors from fitted
   FP32 centroids and books, incoming embeddings and query scratch.
2. **Maintain**: an incoming original and a frozen descriptor can
   produce a new slot. Remove old membership by the authoritative
   reverse mapping, not by reassigning a lossy reconstruction.
   Deletion or a byte-identical update need not recover the old
   embedding. Discarding a representation may make re-entry impossible
   without new input. Maintaining an IVF posting and selecting a new
   exemplar for a changed R4 bank are different operations.
3. **Rebuild**: fixed IVF2048 on 65,536 DE rows changed assignments
   for 0 / 7 / 178 / 7738 rows using FP32 / binary16 / normalized INT8 /
   normalized THQ centers. With a 16,384-row training sample and 256
   new centers, training and assigning on the same representation kept
   1217 / 1225 / 1218 / 1194 teacher positions out of 1520 at budget
   5000. At 512 the counts were 585 / 577 / 576 / 530. This supports
   an experiment with a *new* generation, not exact restoration.
4. **R4**: with the three fixed heads and historical medians the same
   input sequence changed at least one address in 0 / 4533 / 124196 /
   989500 of 1M documents. Even the FP32 positive control first failed
   (six differing assignments with one BLAS thread). Only interpret the
   lossy comparisons after exact reference recovery on this host
   (NumPy 2.4.6, 24 OpenBLAS threads). The thread count is not a
   portable recipe or a runtime setting.

Retain source bytes or reproducible original embeddings externally when
the promised migration requires them. Otherwise explicitly require
re-embedding or refuse. Do not silently substitute a lossy decoder,
publish a stale route or introduce a generic recovery subsystem.

### Matched finals and judged transfer

MIRACL DE-1M dev (152 exposed queries, first 32 development only),
SciFact (5183 docs, 300 judged questions, **new transfer**) and
NFCorpus (3633 docs, 323 previously seen). Same E5 revision, no
fit or cutoff selection on transfer labels. Ship neither text nor
encoders. Test-b remains the **previously used** unlabeled control;
the old report of 709 matched INT8→FP32 outputs was not treated as
new validation. No classifier, automatic fallback or production tuning.

Each cell: FP32 top-ten **members retained**, nDCG@10, MRR@10 and
number of queries losing ≥0.10 nDCG against exhaustive FP32. Count
membership, exact **ordered** tens and label changes separately.
After the three direct controls and INT8→FP32, every row uses the
same THQ4 interval ADC shortlist of 128, including those with no
FP32 final. THQ left 1520 / 2978 / 3132 teacher positions; further
loss is in the final, not routing. A larger cascade can lose relevant
documents even when all reference neighbors survive preselection.

| Ranking | DE / 1520 | SciFact / 3000 | NFCorpus / 3230 |
| --- | --- | --- | --- |
| FP32 | 1520 · 0.6540 · 0.6778 · 0 | 3000 · 0.6770 · 0.6451 · 0 | 3230 · 0.3124 · 0.5089 · 0 |
| FP16 | 1518 · 0.6540 · 0.6778 · 0 | 2997 · 0.6770 · 0.6452 · 0 | 3230 · 0.3125 · 0.5090 · 0 |
| INT8 | 1515 · 0.6568 · 0.6820 · 0 | 2976 · 0.6777 · 0.6460 · 0 | 3182 · 0.3129 · 0.5090 · 0 |
| INT8→FP32 (128) | 1520 · 0.6540 · 0.6778 · 0 | 3000 · 0.6770 · 0.6451 · 0 | 3230 · 0.3124 · 0.5089 · 0 |
| → FP32 | 1520 · 0.6540 · 0.6778 · 0 | 2978 · 0.6770 · 0.6452 · 0 | 3132 · 0.3132 · 0.5114 · 0 |
| → FP16 | 1518 · 0.6540 · 0.6778 · 0 | 2975 · 0.6771 · 0.6453 · 0 | 3132 · 0.3133 · 0.5114 · 0 |
| → INT8 | 1515 · 0.6568 · 0.6820 · 0 | 2956 · 0.6778 · 0.6461 · 0 | 3099 · 0.3136 · 0.5113 · 0 |
| → TQ1 cosine | 1376 · 0.6584 · 0.6931 · 13 | 2329 · 0.6568 · 0.6305 · 30 | 2415 · 0.3011 · 0.4948 · 21 |
| → TQ1+PQ8 | 1383 · 0.6605 · 0.6964 · 9 | 2373 · 0.6634 · 0.6372 · 28 | 2460 · 0.3019 · 0.4967 · 22 |
| → LSQ32 | 1324 · 0.6542 · 0.6821 · 13 | 2246 · 0.6600 · 0.6314 · 30 | 2326 · 0.3003 · 0.4982 · 25 |
| → PLSQ8×4 | 1342 · 0.6544 · 0.6765 · 13 | 2287 · 0.6605 · 0.6291 · 28 | 2366 · 0.3004 · 0.4994 · 24 |
| → PLSQ8×6 | 1371 · 0.6507 · 0.6761 · 8 | 2418 · 0.6722 · 0.6425 · 20 | 2512 · 0.3051 · 0.5023 · 14 |
| → RSLM1 | 1365 · 0.6572 · 0.6820 · 7 | 2311 · 0.6582 · 0.6262 · 32 | 2444 · 0.3053 · 0.5015 · 21 |
| → TQ1 dot | 1271 · 0.6293 · 0.6689 · 30 | 1922 · 0.6138 · 0.5827 · 61 | 1963 · 0.2830 · 0.4622 · 51 |

- Direct FP16 retained the complete order on 150/152, 280/300 and
  306/323 queries. On NFCorpus it preserved **every member** yet changed
  17 orders. F16C conversion, FP32 accumulation, exact half encoding
  checks, tie order, tails and malformed inputs are in the standalone
  controls. Direct INT8 retained 115, 156 and 170 orders. Reranking 128
  INT8 candidates on originals gave all 775 orders back in this screen;
  it requires **both** columns, not a compact-only store.
- TQ1+PQ8 on DE at 128: 40 nDCG losses, 36 wins; mean change
  +0.00643, paired topic bootstrap interval [−0.0065, +0.0212],
  worst −0.3333 (`de:10570817#0`). On SciFact −0.01360
  [−0.0267, −0.0004], worst −0.5 (`1107`); on NFCorpus −0.01056
  [−0.0198, −0.0022], worst −1.0 (`PLAIN-3026`). The intervals
  summarize sampling of these topics, not a test of equivalence or
  multiple-comparison-adjusted inference. There is no single winner
  across domains, tails, semantic metrics, model size and teacher overlap.
- Compare to **matched** FP32 to isolate final changes. For example
  TQ1+PQ8 on NFCorpus lost 672 additional teacher positions after
  preselection (3132→2460), not 770 from the final alone. The raw
  report records both comparisons, separate MRR changes and worst
  query IDs. Flat LSQ/PLSQ assignments are bound separately from the
  historical subset; this run did not refit them on relevance labels.

### Route cap, intermediate limit and final K

The following are **diagnostics, not optima**. For each family take
the smallest cut maximizing total teacher positions on the original
32 exposed DE queries. Score the next 120 separately. Use the same
route IDs per cell. Do not select a width on transfer qrels. Direct
rescoring of every routed member is an additional comparator.

| Source | FP32 / FP16 / INT8 | TQ1 cosine | TQ1+PQ8 | LSQ32 | PLSQ8×4 | PLSQ8×6 | RSLM1 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Full scan | 128 | 64 | 128 | 128 | 64 | 128 | 128 |
| FF32 A8192 or A16384, FF16 A8192 | 64 | 32 | 64 | 64 | 32 | 64 | 64 |
| IVF393216 | 128 | 32 | 128 | 32 | 64 | 128 | 128 |
| IVF5000 | 32 | 32 | 32 | 32 | 32 | 32 | 32 |

The last row reflects a **routing ceiling**, not evidence for a tiny
high-quality shortlist: only 1118/1520 teachers in that IVF pool.
A change from 128 to 256 on NFCorpus scan + PQ made 12 queries worse
and 13 better in teacher hits; two worse and two better in nDCG.
More ADC survivors cannot restore missing routed rows. More survivors
can displace good results with a noisy final. The eight cuts (32, 64,
128, 256, 512, 1024, 2048, 5000) are not independent replications.

Continuation check against #829: all 9 × 152 ordered tens at A8192
and ADC128 matched, and all 18,362 distinct selected 64-byte PQ sides
matched byte for byte. The old group-complete pools exceeded 5000 on
145 queries; this comparison **does not** equate those pools with
today's hard cap. No substitution of older timings.

### Physical layout: the best scan is not the best update

A 52-cell probe on 65,537 DE rows (two page sizes, 101 probes,
60 mutations per cell) preceded the million-row fixtures. E.g. on
4 KiB, moving FP32 from individual rows to blocks of 21/128 reduced
the median payload traversal from 22.33 to 9.14/8.70 ms, but exposed
0.197→4.03/22.42 MB to get the same 128 random rows and raised
process writes from 20,704 to 49,376/217,312 B per update. Sorting
5,000 IDs inside the read reduced the 128-row gather from 2.65 to
1.25 ms including sort. This can save seeks without shrinking all
exposed blocks. The fixture scans the first plane for a checksum,
**not** a dot product or full device read. Each random probe consumes
both planes when present, preserving membership and checksum.

DE-1M follow-up, medians (first ordinary observation dropped);
file/active are **DB only**. A grouped read includes sorting. Exposed
bytes count key/value views, not bytes touched on the drive. The first
and final planes are co-located for the PQ 25-row block and separate
for the other cascades below.

| 4 KiB unless noted | File / active MB | Traverse ms | 128 grouped µs / MB | 5000 random → grouped ms | Edit / delete / reinsert µs | Edit process B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| FP32 ×21 | 1577.06 / 1561.26 | 143.18 | 180 / 4.13 | 4.58 → 4.00 | 896 / 895 / 913 | 49376 |
| FP32 ×128 | 1577.06 / 1568.15 | 133.35 | 138 / 24.97 | 3.82 → 3.19 | 2158 / 1996 / 2007 | 217312 |
| FP16 ×21 | 788.53 / 781.06 | 72.32 | 152 / 2.07 | 3.75 → 3.23 | 733 / 742 / 752 | 32992 |
| INT8 ×21 | 402.65 / 390.97 | 41.03 | 137 / 1.04 | 3.57 → 3.08 | 714 / 717 / 719 | 24800 |
| INT8 + FP32 21/21 | 1962.93 / 1952.22 | 40.31 | 405 / 5.17 | 11.86 → 10.24 | 1180 / 1158 / 1165 | 65760 |
| ADC + INT8 42/21 | 503.32 / 488.93 | 11.62 | 281 / 1.56 | 7.51 → 6.40 | 911 / 963 / 936 | 37088 |
| ADC + PQ 25 | 167.77 / 164.57 | 17.51 | 151 / 0.51 | 3.33 → 2.96 | 716 / 726 / 725 | 20704 |
| ADC + PQ 42/63 | 167.77 / 163.28 | 12.16 | 229 / 1.04 | 6.26 → 5.05 | 917 / 921 / 892 | 32992 |
| ADC + PQ 128/63 | 201.33 / 193.46 | 10.79 | 203 / 2.08 | 5.59 → 4.43 | 947 / 962 / 964 | 45280 |
| ADC + PQ 25, 256 B | 167.77 / 164.68 | 16.82 | 124 / 0.51 | 3.06 → 2.78 | 722 / 822 / 840 | 5856 |
| ADC + PQ 42/63, 256 B | 167.77 / 163.38 | 11.23 | 227 / 1.04 | 6.27 → 5.36 | 1115 / 1165 / 1444 | 11232 |

The values point to different choices for repeated scans, sparse
gathers and frequent writes. Size the first and final planes separately
if the workload warrants the extra lookup. Do not duplicate the base.
Single-slot changes are physical COW replacements, deletion and reuse
of a fixed slot, **not** payload reclamation, ANN posting updates,
model retraining or transactional publication. Median process write
bytes were the same for all three events in these rows. The probes
also checked live read pins across a concurrent change, the new snapshot
and later reopen. The packed directory test below is separate.

Two paired ABBA tests on 152 DE topics:

- Full scan: direct mapped ADC beat copying to a 512-row scratch
  buffer by median paired 6.59 ms [5.91,7.52] for split PQ 42/63,
  11.04 [10.45,11.57] for 128/63, 9.37 [8.86,10.12] for INT8
  42/21. The copy moves 96,000,000 extra bytes even though it
  reduces the number of arithmetic batches. No mapped view escapes.
- At IVF393216 a **sweep** with membership selection beat ordered
  points on all 151 paired topics for split 42/63, median paired
  −7.79 ms [−8.12,−7.46]. This is plausible: almost every group
  contains a hit (23,800 vs 23,811 median first-plane records).
  For 128/63 the gain fell to 2.96 ms. INT8 42/21
  gained 7.81 ms in the median but p99 got **worse**, 59→76 ms.
  Paired intervals resample topics after collapsing repeated costs,
  excluding topic zero on each pass. They do not measure host drift.

The separate, earlier 15-profile run capped each serving process
at **64 MiB** and timed 32 calls. FP32 ×21 had median 1471 ms,
FP16 776, INT8 451, INT8→FP32 565, ADC→INT8 220, split PQ 179 and
paired PQ 335. At the end of the limited split run 15,784 of 40,960
mapped pages were observed valid; 788,024 faults over the job and
zero bytes in the system drive-read counter. That is consistent with
working-set churn against cached data. Across these jobs other host
activity was present. A process fault is not a physical read. Drive
counters are whole-device observations, not process attribution.

### Opening and steady state are different costs

One observation per start (4 KiB). The last two columns amortize the
observed open, model load, first request and subsequent **mean** of
the first job to 10 or 1000 queries. These are projections, not extra
measurements. The IVF opening experiment runs ordered points first;
the faster sweep ran later on the same connection. Never splice a
prewarmed sweep into the first request.

| First job, DE-1M | Open | Load | First | Later mean | Projected /10 | Projected /1000 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| FP32 ×21 | 239.52 | 0.015 | 937.33 | 172.95 | 273.34 | 173.95 |
| FP16 ×21 | 135.26 | 0.015 | 504.85 | 120.82 | 172.75 | 121.34 |
| INT8 ×21 | 77.54 | 0.014 | 305.90 | 103.21 | 131.24 | 103.49 |
| INT8 → FP32 | 360.41 | 0.023 | 343.35 | 102.97 | 163.05 | 103.57 |
| THQ128 → PQ 42/63 | 39.80 | 4.24 | 143.00 | 80.07 | 90.76 | 80.17 |
| IVF393216 → THQ128 → PQ | 56.24 | 10.01 | 106.78 | 54.45 | 66.31 | 54.57 |
| FF32 A8192 → THQ128 → PQ | 47.62 | 1504.12 | 59.80 | 48.78 | 205.06 | 50.35 |

Use a long-lived context. Include expected session length and measured
access cost, not one full open per query. Do not hide startup when a
model is used once.

### Is the loss caused by preselection?

Removing ADC entirely and scoring all 1M documents with TQ1, PQ,
LSQ32, PLSQ8×4, PLSQ8×6 and RSLM1 retained respectively
1376, 1382, 1324, 1342, 1371 and 1365 teacher positions.
All six nDCG means were unchanged compared with ADC128; **not**
all ordered lists were identical (151/150/152/151/152/151 of
152 matched the corresponding direct final). On SciFact PQ lost
teacher hits on three questions but gained on three with ADC128,
with 284/300 ordered matches and no nDCG changes. On NFCorpus
the analogous counts were 16 down, 15 up, 273/323 orders and
two nDCG losses vs four gains; direct PQ nDCG 0.30249. The DE
deficit of these finals is not repaired by blindly widening the
shortlist. A genuine FP32 final on THQ128 did lose recall on the
other two corpora, unlike the DE screen.

GNU and MSVC matched all 588 × 152 DE, 174 × 300 SciFact and
174 × 323 NFCorpus ordered lists (**197,778 per compiler**) including
separate residual-only runs. The 152 DE original orders also matched
the prior screen. This checks the compared binaries, not equivalence
of different numerical contracts. The 1005 topic contrast rows are
descriptive; the repeated cases are not independent samples.

### Federated control, not a second API

Three real MDBX environments on NFCorpus, 2650/980/483 members
including overlap. Compare exact common FP32, mixed (IVF64→INT8,
IVF32→PQ, full FP32) and a deliberately incompatible third source
(first 96 dimensions normalized; a proxy **not** a second trained
model). The common rerank controls have explicit original and INT8
columns; do **not** credit compact-only storage with these results.
One local top 256 per topic, evaluate prefixes 10/16/32/64/128/256.
Every fifth query (65) fits regularized logistic calibration per
source, the other 258 evaluate. Depth does not change the measured
local work. Equal global tie order and no filters or late drops here.

With identical exact scores, merging ten per source by raw score
and canonical ID recovered all 323 full orders in both placements.
Local mixed top ten did **not** suffice: expanding to 128 changed
10/258 common FP32 orders on the overlap, four without overlap.

| Depth 128, nDCG / MRR | Overlap | Disjoint 2650/680/303 |
| --- | --- | --- |
| Exact raw | .3276 / .5230 | .3276 / .5230 |
| Mixed RRF, c=60 | .0871 / .2182 | .2372 / .3773 |
| Mixed, strongest replica vote only | .2437 / .3891 | .2372 / .3773 |
| Mixed calibrated | .2934 / .4805 | .2906 / .4744 |
| Mixed → common FP32 | .3002 / .4942 | .3035 / .5025 |
| Mixed → common INT8 | .3005 / .4944 | .3032 / .5025 |
| Heterogeneous RRF | .0876 / .2142 | .2198 / .3453 |
| Heterogeneous calibrated | .2786 / .4645 | .2779 / .4644 |

- Ten of ten mixed RRF results had replica votes on average at
  depth 128 with overlap. Canonicalizing an ID **after** it received
  two votes does not undo that advantage. In the disjoint diagnostic
  local ANN fitting can change too. Isolate the vote effect first
  on the **same lists**. One strongest vote is a post-hoc control,
  not a replacement federation rule for independent retrievers.
- Common reranking cannot find missing candidates. At depth 128 in
  the overlapping fixture the FP32 workspace averaged 350.2 members,
  538 kB of payload, 4.17 MB exposed and 210 µs median extra read.
  Limiting it to 64 after fusion reduced these to 98 kB, 1.54 MB
  and 33 µs. INT8 went from 136 to 25 kB, 1.24 to 0.54 MB and 61 to
  22 µs. Both preserved all 258 corresponding orders on both layouts.
  These are GNU read costs, not full fan-out latencies. The Python
  fusion timing and native workspace timing are not comparable.
- GNU/MSVC matched **41,280** evaluation tens and grades over both
  placements. Required/optional source failure, fan-out limit, stale
  generation, placement/retry and incompatible raw scores have fixture
  controls. No score comparison across incompatible spaces; no promise
  of consistent multi-environment snapshots or of production routing.
  See [placement and read ownership](2026-12-20-search-profile-proposal.md#publication-and-federation-handoff).

### Local publication probe and dependency handoff

A **disposable local copy** of [#844](https://github.com/LimiNode/agent-memory-cpp/blob/bf22fb04573414901238c68f3b182639e5ff2fe0/src/agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.cpp#L96)
was used, not a change to this repository's storage engine. Do not
apply the lab patch to the shared branch. Real THQ4 and PQ leaves
(32 and 16 slots), 257 explicit slots, GNU/MSVC × 4 KiB/256 B.
Treat neither this experiment nor [#843](https://github.com/LimiNode/agent-memory-cpp/blob/51b3ddd66ce4eadbb28846eb4349bba6c9a2159b/src/agent_memory/infrastructure/mdbx/MdbxPopulationInternal.cpp#L127)
as an approved publication design.

- The strict global successor control refused an unrelated commit.
  A second pitfall: libmdbx 0.14.4 on this x64 build with BIGFOOT
  can retire GC slices across transaction numbers. The original
  check stopped at the 29th layout. In the 52-layout run, **515/3120**
  physical mutations ended at a snapshot above the assigned writer,
  without a second writer. For 256 B pages and FP32 ×8: 56/60;
  ×21: 60/60. Keep the assigned writer, visible snapshot and changed
  table's modification ID separate. The next fresh writer followed
  the last **visible** snapshot; payload modification matched writer.
- #843 checks **catalog** equality instead. A separate two-table
  substrate test alternated 32 committed payload replacements, each
  followed by an abort. In all four builds/geometries 16/16 changes
  of the other table moved the catalog but not the owner table's
  stamp. For 256 B the snapshot exceeded the writer by 14 each time,
  for 4 KiB by zero. No attribution of the exact +1 issue to #843.
- One trusted test owner prepared a private stage outside the writer,
  checked the unchanged **dedicated staged table** before mutation,
  verified authoritative membership in chunks of ≤16, withheld
  activation for partial coverage and a changed slot, caught it up
  then checked the complete cut without rescanning the population
  in the last writer. This fixture has a single explicit gap. It is
  **not** a general backlog or proof of coverage for arbitrary owners.
- Patches read old codes from verified leaves, checked the exact
  source incarnation and revision, membership, model and prior receipt,
  amended the latest blocks, then reread selector, affected rows and
  neighbors in one writer. No old embedding for this step. The fixture
  still has originals for initial encoding, incoming values, a model
  change and offline audits. Appending used a reserved free slot.
  Scope exit is not in-place migration of an existing #843 scope.
- Four runs: **512/512** foreground publications while an unrelated
  writer completed 8591 writes. Independent edits and same-block
  siblings survived, 64 two-contender pairs each had one winner,
  24 fault injections rolled back, deletion/recreation, same bytes
  with a later revision, missing re-entry input, changed stage,
  changed population, model change and reopen passed their controls.
  Reopen is not crash qualification. No guarantee under continuous
  same-slot conflicts. Storage owns coverage/delta maintenance,
  retention, restore identity, the DTO and any integration sequence.

### Timing the unfiltered compact finals

A separate physical DE run on GNU: 32 queries, one at startup,
31 later, co-located base + residual without interval thresholds
or original documents. The tiny samples make the p99 column little
more than a view of the maximum. Corresponding quality above uses
**all** 152 questions, not just this subset. Sizes in decimal MB.

| Direct final | Rows/block | Active | File + model | p50 / p95 / p99 ms | Teacher hits | nDCG / MRR |
| --- | ---: | ---: | ---: | --- | ---: | --- |
| TQ1 | 26 | 158.25 | 167.78 | 246.5 / 257.6 / 258.2 | 1376 | .6584 / .6931 |
| TQ1+PQ8 | 25 | 164.57 | 168.17 | 269.9 / 284.9 / 307.3 | 1382 | .6605 / .6964 |
| LSQ32 | 30 | 137.15 | 163.58 | 240.9 / 250.7 / 257.8 | 1324 | .6542 / .6821 |
| PLSQ8×4 | 30 | 137.15 | 152.57 | 202.9 / 208.5 / 219.4 | 1342 | .6544 / .6765 |
| PLSQ8×6 | 27 | 152.38 | 170.14 | 249.4 / 265.1 / 265.9 | 1371 | .6507 / .6761 |
| RSLM1 | 27 | 152.38 | 167.78 | 652.0 / 678.9 / 697.2 | 1365 | .6572 / .6820 |

All 192 physical orders matched the resident reference. A separate
MSVC SciFact control matched 192/192 too. PQ uses the packed batch
scorer; these timings reflect the actual different kernel maturity.
Even with far fewer bytes the direct finals did not beat the optimized
FP32 median here. The cheap front end matters.

### Varying the physical population, not just a loop bound

On GNU 42 **new physical DBs** supplied 147 jobs and 22,344
ordered results on the 152 DE topics. The first 32 no-route orders
of each case matched the same prefix on a million-row DB. FP32 ×21
and ×128 agreed on all 1064 tens. Reused the earlier population-specific
IVF and three-seed lists, verified every K1 mean and regenerated INT8
coarse/fine rows. Address width changes from 8 to 16 bits at 20k;
the jump in R4 cost is not a scaling law. No qrels attribution to
changing prefixes. The teacher is recomputed **within** each one.

Medians (ms); last three columns use the same ordinal ADC128 → INT8
plan, with no route, with IVF sweep at floor(N × .393216), or with
FF32 A8192 and hard 5000. Suffix = teacher members / 1520.

| N | FP32 ×21 / ×128 | Direct INT8 | ADC alone → INT8 | IVF → ADC → INT8 | R4 → ADC → INT8 |
| ---: | --- | --- | --- | --- | --- |
| 5000 | .39 / .34 | .48 · 1501 | .71 · 1493 | .54 · 1425 | 2.16 · 1493 |
| 10000 | .74 / .76 | .95 · 1496 | 1.13 · 1489 | .84 · 1439 | 2.43 · 1488 |
| 20000 | 1.83 / 1.58 | 1.67 · 1500 | 1.77 · 1485 | 1.20 · 1450 | 21.91 · 1485 |
| 50000 | 8.58 / 7.87 | 4.98 · 1505 | 4.37 · 1495 | 2.74 · 1470 | 26.39 · 1496 |
| 100000 | 16.90 / 15.86 | 9.85 · 1511 | 8.00 · 1493 | 4.64 · 1481 | 30.73 · 1499 |
| 250000 | 42.66 / 39.57 | 25.31 · 1511 | 19.32 · 1502 | 11.20 · 1485 | 35.46 · 1504 |
| 500000 | 85.19 / 79.12 | 50.17 · 1511 | 37.86 · 1506 | 21.55 · 1495 | 39.06 · 1508 |

Screen for faster p50 **and** p95 than both exact widths, direct
INT8 and the corresponding un-routed cascade. With ≥99% retention
**no** routed entry passed on this grid. At ≥95% the first was IVF
at 20k for both FP32 and INT8 finals. At 500k, reducing IVF to N/8
took INT8 sweep to 9.18/10.87/11.19 ms but just 1446/1520 hits.
FF32 at 500k gained two positions over its un-routed cascade at
the cost of 644 MB of extra input and a 786 ms load, without a
median win. Such a screen excludes worker initialization, new ANN
construction and changes in residency. It is not a switch rule.

### Ordinal vs thermometer is a scoring decision

THQ3 here has three levels, THQ4 four. With identity transform on
normalized E5 and marginal quantiles fitted on the first 100k DE
documents, the THQ4 thresholds reproduced the frozen bytes. Shortlist
128, teacher positions **before** final scoring:

| Codes and comparison | Stored B | DE | SciFact | NFCorpus |
| --- | ---: | ---: | ---: | ---: |
| 3-level thermometer XOR/popcount | 96 | 1506 | 2722 | 2836 |
| 3-level ordinal interval ADC | 96 | 1514 | 2911 | 3047 |
| 4-level thermometer XOR/popcount | 144 | 1513 | 2876 | 3004 |
| 4-level ordinal interval ADC | 96 | 1520 | 2978 | 3132 |

A second fit on DE-25k changed 3-level DE to 1504/1516. Four-level
prefixes were held fixed. Thermometer Hamming gives ordinal L1,
not Hamming on raw ordinal symbols: the latter disagreed in all
77,824 sampled DE THQ4 comparisons. No authorization to silently
convert, assume a new rotation, or add another permanent column.
A narrower representation is not necessarily faster: the resident
DE thermometer-4 control took 30.4 ms median vs 139.4 for the
interval control. These are **different** arithmetic, selection and
data paths, not a paired comparison to optimized mapped ADC. Both
need qualification against the same final and deployment before
selection.

### Do not charge a routed copy as a second resident model

For the common DE-1M ADC128 → INT8 42/21 plan, first 4 KiB
confirmation, samples after startup. Peak WS is the process high
water mark; private is the maximum of the sampled private values
within that job. Neither is a trace of allocation sites. The sweep
job runs after the first IVF gather in the same process.

| Method | Private / peak WS MB | Key/value views MB | Copied MB | Listed buffers B | LUT B |
| --- | ---: | ---: | ---: | ---: | ---: |
| Mapped scan | 11.89 / 206.78 | 97.19 | 0 | 2560 | 98304 |
| IVF393216 sweep | 20.88 / 217.86 | 97.19 | 37.75 | 1749576 | 98304 |
| FF32 A8192 | 1141.81 / 1334.54 | 18.76 | .48 | 71712 | 98304 |

Views and copies are **medians**, not device I/O; no drive read
reported in these jobs. Routed ADC stages bounded tiles, reusing
the buffer. A 37.75 MB **cumulative** copy does not need 37.75 MB
of scratch. The listed buffers cover selected heaps, gather order
and staging; the LUT is additional. The PQ final on the split
layout increases the total LUT to 409,600 B and needs an extra
12,288 B at 128 to join base and side rows.

Outside those buffer counters [the router](../../tools/search-serving-screen/routed.cpp)
retains its own work arrays. With 16 B per Hit and four per ID/float,
a lower bound on reserved order, score, selected and seen capacities
is 1,679,360 B for IVF (three 2048-entry order reservations, 2048
scores, 393216 selected), 3,446,176 B for FF (65,108 + 65,039 +
65,191 orders, 65,191 scores, 5000 selected and 10001 seen).
Do not add this estimate to sampled process memory or treat it as
an exact allocation peak. Book and router residency, private
usage, page residency, scratch and cumulative movement are different
quantities.

### Which results survived a different host interval?

The first 17-fixture confirmation recorded 47,384 searches, the repeat
34,280 on the 11 shared 4 KiB geometries. **All 34,280** paired outputs
agreed in ordered IDs, records, exposed bytes, list visits and probes,
including the shorter prefixes. The corresponding 11,752 full orders
on the repeat also matched the resident reference. The second run
reversed the order of the exact widths and added host counters, not a
new model. Host busy fractions at the first no-route jobs ranged
12–19%; CPU/elapsed was .992–1.003 (granularity). Some earlier jobs
were much more disturbed: .89 on ADC→FP32 42/21 direct, .90 with IVF
sweep. CPU ratio is a symptom, not a correction factor. No trimming
by speed and no claim that contention explains the entire difference.

Warm p50 / p95 / p99 ms on DE-1M; sizes in decimal MB for the whole
serving artifact (DB file + required model + binary index). The job
start observation is separate. Scan-only finals use three passes;
mapped ADC and IVF sweep each use two passes in ABBA. Routed R4
uses one pass for the displayed condition. The candidate cap is 5000
for FF32 A8192 or 393216 for IVF. ADC listings use 128 survivors.

| Path | File + inputs | First series | Repeat | DE hits | Full-order matches | Write B |
| --- | ---: | --- | --- | ---: | ---: | ---: |
| FP32 ×21 | 1577.06 | 171.97 / 179.28 / 187.58 | 170.96 / 178.53 / 183.95 | 1520 | 152 | 49376 |
| FP32 ×128 | 1577.06 | 188.33 / 236.88 / 247.35 | 158.42 / 165.33 / 171.35 | 1520 | 152 | 217312 |
| FP16 ×21 | 788.53 | 120.29 / 126.23 / 129.61 | 117.98 / 122.89 / 127.74 | 1518 | 150 | 32992 |
| INT8 ×21 | 402.65 | 102.22 / 107.87 / 119.69 | 101.24 / 105.06 / 108.91 | 1515 | 115 | 24800 |
| INT8→FP32 | 1962.93 | 102.54 / 105.83 / 112.87 | 100.92 / 105.40 / 109.57 | 1520 | 152 | 65760 |
| ADC→FP32 42/21 | 1660.95 | 142.78 / 211.30 / 257.93 | 73.85 / 79.85 / 84.74 | 1520 | 152 | 61664 |
| IVF→ADC→FP32 42/21 | 1668.10 | 77.87 / 102.92 / 143.10 | 44.14 / 47.11 / 50.72 | 1508 | 141 | 61664 |
| FF32→ADC→FP32 42/21 | 2783.39 | 76.60 / 86.97 / 100.38 | 47.41 / 51.19 / 54.67 | 1509 | 141 | 61664 |
| ADC→FP32 128/21 | 1694.50 | 78.12 / 85.53 / 107.63 | 70.12 / 76.88 / 78.71 | 1520 | 152 | 73952 |
| IVF→ADC→FP32 128/21 | 1701.66 | 47.10 / 55.73 / 60.76 | 43.36 / 46.35 / 54.33 | 1508 | 141 | 73952 |
| FF32→ADC→FP32 128/21 | 2816.94 | 52.98 / 61.67 / 67.04 | 47.92 / 51.46 / 56.18 | 1509 | 141 | 73952 |
| ADC→INT8 42/21 | 503.32 | 79.02 / 81.80 / 83.86 | 72.02 / 79.45 / 81.54 | 1515 | 115 | 37088 |
| IVF→ADC→INT8 42/21 | 510.48 | 46.26 / 50.76 / 76.24 | 42.97 / 46.57 / 47.16 | 1504 | 108 | 37088 |
| FF32→ADC→INT8 42/21 | 1625.76 | 48.47 / 53.49 / 61.00 | 47.45 / 51.32 / 54.50 | 1504 | 108 | 37088 |
| ADC→INT8 128/21 | 520.10 | 76.97 / 82.89 / 101.33 | 72.51 / 77.74 / 81.03 | 1515 | 115 | 49376 |
| IVF→ADC→INT8 128/21 | 527.25 | 44.18 / 46.51 / 49.04 | 42.63 / 45.62 / 46.90 | 1504 | 108 | 49376 |
| FF32→ADC→INT8 128/21 | 1642.54 | 48.62 / 52.07 / 54.00 | 47.81 / 50.87 / 53.54 | 1504 | 108 | 49376 |
| ADC→PQ 42/63 | 168.18 | 79.13 / 83.43 / 111.08 | 73.71 / 81.04 / 85.08 | 1383 | 1 | 32992 |
| IVF→ADC→PQ 42/63 | 175.33 | 45.83 / 48.31 / 49.88 | 44.31 / 47.98 / 53.03 | 1374 | 1 | 32992 |
| FF32→ADC→PQ 42/63 | 1290.62 | 48.62 / 52.09 / 54.69 | 48.34 / 52.40 / 54.77 | 1373 | 1 | 32992 |
| ADC→PQ 128/63 | 201.73 | 74.58 / 79.13 / 81.19 | 70.38 / 76.75 / 79.37 | 1383 | 1 | 45280 |
| IVF→ADC→PQ 128/63 | 208.88 | 45.43 / 48.25 / 52.14 | 43.98 / 46.85 / 49.73 | 1374 | 1 | 45280 |
| FF32→ADC→PQ 128/63 | 1324.17 | 49.43 / 54.07 / 69.34 | 47.85 / 51.79 / 53.76 | 1373 | 1 | 45280 |

Write B = larger median process bytes for the same **one-slot DB
edit**, not the cost of updating ANN membership. The 41-plan comparison
(including copied, ordered gather and ADC bypass controls) uses
the larger observed percentiles, not the faster run, for a second
descriptive Pareto check. Even the relative ordering of FP32 widths
changes. At INT8 42/21 the rapid sweep no longer had a worse p99
than point gather in the repeat; the earlier tail is still relevant.

#### Directly accessible prefixes

Against **each** optimized FP32 layout, require lower median and p95
and a negative upper bound on the paired median difference. Compare
the same 32 topics per prefix in **both** series. Report the first
point and the beginning of a passing suffix, without interpolating.
The final column also requires lower p99, especially noisy with just
31 samples after the first at large N.

| Candidate | Earliest in both | Every tested point from | Also requiring p99, from |
| --- | ---: | ---: | ---: |
| FP16 | 100 | 25000 | 1000000 only |
| INT8, ADC→INT8 (both widths) | 25000 | 25000 | 25000 |
| INT8→FP32, ADC→PQ (both widths) | 50000 | 50000 | 50000 |
| ADC→FP32 128/21 | 50000 | 50000 | 50000 |
| ADC→FP32 42/21 | 50000 | none | none |

The earlier **1,250** figure no longer holds: at 1250 rows
INT8→FP32 took 223/232 µs vs 103–109 µs for FP32. At 25k the
cascade beat FP32 ×128 in the first run (2.60 vs 2.83 ms) but
lost in the repeat (2.72 vs 2.39). The 42-row FP32 cascade failed
p95 in the first 1M prefix test. A single observed win is insufficient.
Do not infer any crossover for a sparse eligible set that must be
found by scanning a much larger corpus. The later L1 control has its
own prefix comparison; it cannot inherit ADC's observed crossover.

### Separate working-set sensitivity

Another 32 DE queries per case, 128 rows per first-plane block.
The OS process limit was 64 MiB, not a machine memory limit. Use
the 31 later samples for percentiles. With 393216 IVF candidates we
read the first plane sequentially with a membership filter. At 5000
we read ranked points in physical order and ran an unfiltered job
before the shortlist job in the same process. Do **not** substitute
the latter for a fresh first search. No drive reads were counted in
these limited jobs.

| Layout | No ANN p50 / p95 / p99 | IVF393216 → ADC128 | IVF5000 → ADC128 |
| --- | --- | --- | --- |
| Full FP32 | 1391.1 / 1470.1 / 1477.9 | — | — |
| ADC → FP32 | 188.6 / 215.0 / 219.1 | 145.5 / 153.3 / 173.2 | 13.7 / 19.3 / 21.6 |
| ADC → PQ | 192.2 / 201.2 / 206.9 | 144.1 / 151.7 / 155.8 | 11.4 / 12.7 / 13.0 |
| ADC → INT8 | 174.9 / 191.9 / 193.1 | 137.9 / 147.3 / 148.4 | 13.2 / 17.5 / 19.6 |

Full FP32 reported 12,262,695 process faults and 15,915/385,024
mapped pages valid at exit. ADC→FP32 reported 1,024,969 faults.
This is pressure on an individual process **with** OS caching. The
fast 5000-point route does not meet the same quality objective: even
FP32 on the entire routed pool retained only 1118/1520 DE positions
and had 31 large nDCG regressions on all 152 queries. With IVF393216,
1508 survived routing, 1508 survived ADC128, and 1504 survived INT8.
FF32 A8192 at cap 5000 had 1509, 1509 and 1504 respectively. Identical
aggregate final overlap does not imply the same documents or costs.

### Same stored ordinals, two different shortlists

On each mapped database, keep the exact 96-byte THQ4 row and
the model fixed. Compare interval ADC and thermometer Hamming without
writing a 144-byte thermometer column: the popcount of the XOR of
two unary strings is the absolute difference of their levels. Sum
these differences across the 384 coordinates (L1), **not** XOR of
the two-bit levels. The AVX2 loop extracts four two-bit lanes per
byte from three 32-byte loads and sums unsigned byte differences
with `_mm256_sad_epu8` (maximum 384 × 3). This changes the ranking rule. It is not a
faster implementation of ADC. The query thresholds and layout binding
are still required. Use the same physical blocks, cap 128, K=10,
no ANN, and one long-lived context per layout, ADC/L1/L1/ADC.

Warm wall time on DE-1M in ms, p50 / p95 / p99. Exclude the first
topic of **each** pass (302 remaining samples per cell). No admission
or dataset selection by timing. The two sides read the same first
plane, but not generally the same finalists.

| Final | GNU ADC | GNU L1 | MSVC ADC | MSVC L1 |
| --- | --- | --- | --- | --- |
| FP32 | 72.63 / 80.54 / 83.76 | 20.26 / 22.32 / 26.03 | 81.47 / 89.11 / 92.26 | 21.69 / 23.50 / 24.96 |
| INT8 | 71.66 / 79.39 / 80.93 | 20.05 / 21.61 / 23.61 | 81.39 / 89.41 / 103.73 | 22.12 / 24.71 / 26.77 |
| TQ1+PQ8 | 72.65 / 80.53 / 82.50 | 21.09 / 22.44 / 23.14 | 83.11 / 90.77 / 100.77 | 24.04 / 26.55 / 27.15 |

For INT8 the paired differences favored L1 on 151/151 DE topics
per build (bootstrap median 95% interval, GNU −52.68 to −51.58 ms,
MSVC −60.09 to −58.84). The GNU median first-stage time fell from
71.39 to 19.77 ms; query preparation from 129.5 to 5.8 µs; there is
no 98,304-byte ADC table. The residual PQ scorer still needs its own
311,296-byte query tables. INT8 warm medians in **µs**, ADC vs L1:
624 vs 243 on SciFact and 488 vs 187 on NFCorpus (GNU).

Teacher positions / nDCG / MRR / drops ≥0.10 from full FP32. Count
all topics, including the first; compare with the ADC table above.

| L1 → | DE /1520 | SciFact /3000 | NFCorpus /3230 |
| --- | --- | --- | --- |
| FP32 | 1513 / .6541 / .6779 / 0 | 2876 / .6780 / .6455 / 1 | 3004 / .3128 / .5092 / 3 |
| INT8 | 1508 / .6569 / .6820 / 0 | 2863 / .6787 / .6464 / 1 | 2979 / .3129 / .5088 / 3 |
| TQ1+PQ8 | 1382 / .6605 / .6964 / 9 | 2367 / .6637 / .6374 / 27 | 2438 / .3046 / .4967 / 22 |

L1→INT8 and ADC→INT8 had identical final orders on 144/152, 210/300
and 199/323 topics. The paired change in nDCG vs ADC is small on
average (95% interval −.0022 to .0042 on SciFact and −.0033 to
.0015 on NFCorpus) but reached −.3155 on topic 1140 and −.2471 on
PLAIN-3141. On DE the PQ **mean** was identical for the two filters
even though six ordered tens differed.

Check: 18,600 ordered shortlists and final tens (two passes per
method and toolchain). Independently score 4,650 unique topic ×
stage × final cases, 595,200 scores. Use actual thermometer XOR
and popcount for the L1 reference, the independently materialized
interval lists for ADC, NumPy with FP32 reduction order for the FP32
and INT8 finals, and a dense double-precision reconstruction using
the reference inverse rotation for PQ. No final order
discrepancies, including zero gaps resolved by ID. The archive can
rerank these saved scores; regenerating them needs the inputs.
This post-hoc measurement does not turn the three already-inspected
topic sets into new holdouts.

### How much extra INT8 work is useful?

Post-hoc control of the **same** L1→INT8 pair, no refit or route.
Ascending and descending passes, all topics, first topic of each pass
excluded for warm measurements only. Width is the output of the
distance filter before INT8, not the ANN cap or final K. Cap 5000 at
3633 on NFCorpus. Check against separately packed 144-byte thermometer
rankings and NumPy INT8 scores, not the serving kernel's own output.
The reference has 3,510,387 scores including the shorter DE prefixes.

Table: DE warm ms; teacher hits / nDCG drops ≥0.10 from FP32
for all three corpora. All 33,120 outputs matched the references:
24,800 full-population measurements and 8,320 on prefixes (including
the two fresh exact controls). Eleven negative checks on the analyzer
rejected missing passes, wrong scorer/work counters, bad output order,
invalid IDs or invalid pools.

| Width | GNU p50 / p95 / p99 | MSVC p50 / p95 / p99 | DE hits / drops | SciFact hits / drops | NFCorpus hits / drops |
| ---: | --- | --- | --- | --- | --- |
| 32 | 20.77 / 21.93 / 23.30 | 21.16 / 24.48 / 26.80 | 1459 / 1 | 2354 / 12 | 2412 / 13 |
| 64 | 20.71 / 22.16 / 23.38 | 22.88 / 24.32 / 25.32 | 1500 / 1 | 2680 / 4 | 2742 / 9 |
| 128 | 21.05 / 22.24 / 22.92 | 22.62 / 24.47 / 28.38 | 1508 / 0 | 2863 / 1 | 2979 / 3 |
| 256 | 21.63 / 23.44 / 25.10 | 22.48 / 24.88 / 26.30 | 1514 / 0 | 2937 / 0 | 3108 / 2 |
| 512 | 22.11 / 23.52 / 24.55 | 23.50 / 25.57 / 27.40 | 1515 / 0 | 2962 / 0 | 3161 / 1 |
| 1024 | 23.28 / 24.96 / 28.04 | 24.23 / 26.40 / 27.28 | 1515 / 0 | 2974 / 0 | 3179 / 1 |
| 2048 | 25.32 / 26.43 / 27.36 | 25.30 / 27.47 / 28.27 | 1515 / 0 | 2976 / 0 | 3182 / 0 |
| 5000 | 29.90 / 31.44 / 32.89 | 31.36 / 33.43 / 34.60 | 1515 / 0 | 2976 / 0 | 3182 / 0 |

Check actual orders, not just totals. At width 128, exact matches
to **direct INT8** were 144/152, 217/300 and 198/323. At 512 the
same counts were 152, 283 and 302. At 2048 all 775 matched, including
the order, as at 5000. This is not a guarantee or agreement with FP32.
At 2048 the three nDCG/MRR pairs were .6568/.6820, .6777/.6460 and
.3129/.5089. DE had a **higher** average nDCG at 32 (.6583) but
one large drop and 56 fewer teacher hits. All three corpora had
perfect preselection of FP32 positions by 2048; remaining losses
of 5/24/48 were at INT8.

On DE the GNU median time spent in the final increased from
0.26 ms at 128 to 0.79 at 512, 2.13 at 2048 and 4.48 at 5000.
The median mapped key/value bytes grew from 97.20 to 100.14,
111.62 and 132.59 MB; enumerated buffers grew from 2,944 to
10,624, 41,344 and 100,384 B. On the smaller populations the
relative cost was larger: 128→2048 from 250 to 865 µs on SciFact,
185 to 724 µs on NFCorpus. Consider 512 as a DE **candidate**,
not a new default. Test against the direct scan first on small
collections and fresh judged topics before committing a width.

At width **128** on directly enumerable prefixes the first
point beating a fresh exact ×21 control plus both earlier GNU
widths in both intervals was **5000**, and all larger tested
sizes passed, on both compilers. This includes p50, p95, negative
upper paired bound and even p99. At 2000, L1 medians beat each
fresh ×21, but the prior ×128 repeat was faster on the median.
At 5000 GNU/MSVC medians were 234/270 µs vs fresh 384/414 µs;
only 313/320 teacher hits, 13/32 exact orders. This is a timing
observation, **not** an accuracy-qualified crossover. Only 128
has this prefix grid. Do not assign the same threshold to 512 or
2048. The 25k and 50k findings above are for different plans.

### Four review profiles, not defaults

For orientation, DE-1M, 4 KiB pages, warm GNU wall ms. For the two
direct scans use the **larger** per-percentile observation from the
two host intervals above; for L1 use the fixed 128 control, not the
best time chosen from a width sweep. These are independent timings,
not paired speedups. Bytes for updates are median **process writes**
for changing one slot under the same geometry in the repeat; the
preceding columns separate active pages, pre-edit file and extra
served model bytes (decimal MB, B). No route index in any of these
four rows. The query embedding model is outside the measurement.

| Priority and path | Active / DB MB | Model B | p50 / p95 / p99 | Edit µs / B | DE hits / nDCG | Large drops DE / SciFact / NF |
| --- | --- | ---: | --- | --- | --- | --- |
| Preserve the FP32 order: exact ×21 | 1561.26 / 1577.06 | 0 | 171.97 / 179.28 / 187.58 | 900 / 49376 | 1520 / .6540 | 0 / 0 / 0 |
| Storage: L1→TQ1+PQ8 42/63 | 163.28 / 167.77 | 403968 | 21.09 / 22.44 / 23.14 | 936 / 32992 | 1382 / .6605 | 9 / 27 / 22 |
| Low latency: L1→INT8 42/21 | 488.93 / 503.32 | 4608 | 20.05 / 21.61 / 23.61 | 989 / 37088 | 1508 / .6569 | 0 / 1 / 3 |
| One column: direct INT8 ×21 | 390.97 / 402.65 | 0 | 102.22 / 107.87 / 119.69 | 726 / 24800 | 1515 / .6568 | 0 / 0 / 0 |

Exact means no approximation to this FP32 scoring contract. It
does **not** maximize relevance by definition. Direct INT8 saves a
column, has the smallest edit here and had no such large drops; FP16
is a legitimate alternative for closer order at about twice the
file. L1→INT8 is an alternative for high-throughput full scans that
can afford a base and side column. PQ can trade substantially more
tail risk for space. The table is not a global Pareto proof: very
small routed pools can be faster still at lower recall; a different
quality floor, working set or write rate changes the choice. Compare
any new ANN against these optimized scans, including L1, and its own
load/storage/update cost. No mandatory ANN or automatic index build.

### Provenance of timings and cross-checks

Windows standalone, Release. Source snapshots in the #852 history:
the old runner at `ab877bb2`, the chain359 port at `ecca052d`,
the original compact protocol at `4594881a`, the first compact
measurements at `504460c2`, bounded tile and session checks at
`a9ba4b72` and the prefix, direct residual and host-activity controls
at `20d6bddb`. The two Hamming controls used `631344a1` (128) and
`933a5978` (widths) with their own binaries. No old
time has been overwritten. Each script, evidence and tool hash
identifies its own trial. Fresh executable files are not guaranteed
to hash identically. Rebuild and compare results, not timestamps.
Separate GNU/MSVC CTest and physical controls were run locally; a
successful repository CI lane does **not** certify these experiments.

## 2026-12-21 — compact continuity, transfer and bounded memory

[Premeasurement plan](../../tools/search-serving-screen/compact/next/PROTOCOL.md)
at `70d60115` on #852 `644aacf4` ·
[commands, inputs and audit](../../tools/search-serving-screen/compact/next/README.md).
Research only. The physical screen combines **private** headers from
#817 and #854 with the old and optimized controls, not a change to the
library, public surface, production defaults, storage pins or release.

### Same documents, different questions

The 775 earlier exposed topics had no L1-2048→INT8 order failure.
Would that persist? Use the first 256 distinct non-overlapping GermanQuAD
test questions by normalized text hash on the same MIRACL DE million
(zero exact matches to DE dev/test-b), and **all** 648 FiQA test
topics on 57,638 passages (1,706 judgments). Same E5 revision, prefixes,
transforms, DE thresholds and residual books. These are new queries for
this experiment, not evidence about encoder pretraining. GermanQuAD
answers do not identify MIRACL passages; do not score relevance there.

Ordered tens identical to direct INT8 (L1 / ADC). Both compilers
agreed on all 31,640 result rows including tie flags and all 3,702,784
filter trace IDs. The two selectors on the same bytes are not equivalent.

| Population | 128 | 512 | 1024 | 2048 |
| --- | ---: | ---: | ---: | ---: |
| DE-1M, 256 | 182 / 239 | 243 / 255 | 251 / 256 | 255 / 256 |
| FiQA, 648 | 347 / 539 | 584 / 622 | 620 / 638 | 637 / 642 |

Counterexample: DE question `41362`, source row 923671, seventh in
direct INT8, L1 distance 408 vs 403 cutoff, position 3898. This is
not an ID tie. On FiQA, 30 of the 35 direct INT8 positions missed by
L1-2048 were blank passages. None was tied at the cutoff. Excluding all
38 blank texts in a **post hoc** diagnostic (same queries, still count
the unavailable positive for topic `5206`) gives 641/648 L1 and
647/648 ADC. Do not select a default or silently suppress blanks based
on this. Even FP64 cosine reorders near-identical blank embeddings
relative to the optimized FP32 teacher.

The first two columns below count **missing FP32 positions**, split
as filter + final for cascades. FP32 uses the same fixed reduction
for the teacher and the rerank. Relevance is **only FiQA**; large
drops count topics losing at least .10 nDCG@10 vs FP32.

| Path | DE / 2560 | FiQA / 6480 | nDCG@10 | MRR@10 | Large drops |
| --- | ---: | ---: | ---: | ---: | ---: |
| Direct FP32 | 0 | 0 | .33298 | .40858 | 0 |
| Direct FP16 | 1 | 24 | .33300 | .40866 | 0 |
| Direct INT8 | 38 | 101 | .33169 | .40799 | 4 |
| L1-2048 → FP16 | 1+1 | 35+23 | .33333 | .40891 | 0 |
| ADC-2048 → FP16 | 0+1 | 25+23 | .33333 | .40891 | 0 |
| L1-2048 → INT8 | 1+38 | 35+99 | .33203 | .40825 | 4 |
| ADC-2048 → INT8 | 0+38 | 25+98 | .33203 | .40825 | 4 |
| L1-2048 → TQ1+PQ8 | 1+416 | 35+1650 | .31529 | .39813 | 68 |
| ADC-2048 → TQ1+PQ8 | 0+417 | 25+1659 | .31529 | .39813 | 68 |

The FiQA L1-2048 → INT8 nDCG delta was −.00095 (paired topic
bootstrap 95% interval [−.00293, +.00081]; 11 down, 13 up, worst
−.3691). For TQ1+PQ8 it was −.01769 [−.02626, −.00917], 145 down,
74 up, worst −.6667. An interval crossing zero is **not** equivalence.
The apparent improvement in label metrics of a subset over exhaustive
search need not imply better teacher retention.

A post hoc necessity check on the **exposed** 775 topics only:
with a common INT8 final, marginal quantiles from the same first 100k
DE rows and genuine thermometer bits, three/four/five levels matched
direct INT8 order 683/737/752 times at 512, 774/775/775 at 2048.
Three levels need to reject ordinal 3; five do not fit two bits.
The larger thermometer (192 vs 144 bytes) was an in-memory control,
not a new stored projection or a timing. No reason here to expand the
narrow #854 transfer beyond four levels; recheck if a narrow-pool
requirement justifies fitting and validating another model.

The [#854 test](https://github.com/LimiNode/agent-memory-cpp/blob/aa8c885a3d9e36953c810c42708a72555bffef87/tests/index/thq4_ordinal_hamming_test.cpp)
also ran from a single static Linux GNU x86-64 baseline image in
diskless QEMU TCG boots. Actual reported AVX / AVX2 bits and chosen
wide path: Nehalem 0/0 scalar, SandyBridge 1/0 scalar, Haswell 1/1
AVX2. All three passed, including explicit unsupported requests,
scalar and unary oracles. This is a dispatch check under CPU emulation,
not latency evidence or a test of the separate MSVC CPUID path.

### Why the historical answers differ

Restore **the same** 152 DE dev queries, million-row teacher, frozen
bytes and relevance labels. Earlier routed A8192 supplied 5,000–5,099
IDs before the ADC-128 selection, not the entire collection. The old
and scan ADC-128 ordered lists agreed on just one topic, averaging
89.76 shared rows. FP32 after filtering hit 1,509/1,520 old vs 1,520
new. Position overlap with the full FP32 teacher:

| Final | Saved, old pool | Flat assignments, old | Flat, scan-128 | Flat, exhaustive | Unnormalized dot, scan-128 |
| --- | ---: | ---: | ---: | ---: | ---: |
| TQ1+PQ8 | 1373 | 1373 | 1383 | 1382 | 1274 |
| LSQ32 | 1354 | 1316 | 1324 | 1324 | 1181 |
| PLSQ8×4 | 1364 | 1335 | 1342 | 1342 | 1189 |
| PLSQ8×6 | 1382 | 1365 | 1371 | 1371 | 1238 |
| RSLM1 | 1358 | 1358 | 1365 | 1365 | 1276 |
| TQ1 | — | 1367 | 1376 | 1376 | 1271 |

All four stored PQ/LSQ/PLSQ ranking sequences decoded exactly; the
native scorers and reconstructed norm-aware controls agree on the new
scan. PQ assignments agreed on 18,362/18,362 unique finalists; RSLM1
matched all 463,258 candidates byte-for-byte, including both scales,
and the archived cosine and stored inverse-norm rankings. Recomputing
rather than storing the RSLM1 norm gains one position on scan-128.
Dropping the norm is a **different** scoring rule. The earlier
[152/152 backend parity](2026-10-02-native-plsq-packed-cascade.md)
is not full-teacher retention. Likewise the frozen ArguAna nDCG change
.390467 → .389358 (about −0.28%) and 1,312 final teacher losses have
a different population and denominator; neither is a DE target.

For LSQ/PLSQ, none of the old finalist codes matched the cheap flat
assignments (1/1/1 encoding ILS/ICM/perturbations vs 16/4/4).
Strong assignment on the sorted original unique union restored all
18,362 codes of both PLSQs with seed 74565. LSQ32 with the archived
CLI seed 20260925 restored **zero**; [v4](https://github.com/LimiNode/agent-memory-cpp/blob/348efbd24e088e2e59728df622750f89fad7c8eb/tools/agent-memory-bench/run-thq-faiss-lsq-replay.py)
added the width. The effective 20260957 restored all 18,362 and 152
ordered tens. Preserve implementation, batch partition, row order,
effort, book and effective seed. A correct decoder does not establish
assignment equivalence.

As a second intervention, fix one assignment on the **combined**
23,664-document union before switching pools. For PLSQ8×6 strong vs
flat gives 1,400 vs 1,365 old and 1,403 vs 1,371 new. Yet on the old
pool nDCG changes from .65241 (flat) to .64674 (strong), and large
losses from 6 to 12. Do not select by teacher overlap or code equality
alone. Changing the union changes the stochastic input too; it is not
the original assignment replay.

### Separating corpus transfer from scoring

Exposed small-corpus diagnostic: refit only THQ centers, then both cuts
and centers, using a fixed random half of each document population;
keep DE residual books. TQ1+PQ8 teacher hits on the old ADC-128 IDs:
NFCorpus 2,460 → 2,581 → 2,653 / 3,230 and SciFact 2,373 → 2,447 →
2,546 / 3,000. Rebuilding the filter with the new cuts then gives
2,640 and 2,543, respectively. Filter coverage itself **drops**
3,132 → 3,103 and 2,978 → 2,972. Gains are primarily on the final
representation in this experiment, not evidence that a locally fitted
prefilter always wins.

FiQA transfer LSQ32 checks: the standalone subquantizer and the matched
wrapper with seed 20260921 produced the same 57,638 codes. Only 88
matched the effective v4 seed; hit counts were 4,449 vs 4,501 of 6,480.
At the latter seed, keeping the book and corpus fixed but reducing
effort from 16/4/4 to 1/1/1 changed hits 4,501 → 4,207, nDCG .31856 →
.30702 and large drops 77 → 104. The observed encoding times (about
1,509 vs 31 seconds with four Faiss threads **under concurrent fits**)
are not isolated throughput estimates or per-query costs. Trade
assignment quality against ingestion and rebuild budgets explicitly.

### Shrinking the R4 fine bank without changing its numerical policy

Post hoc, independent of codec fitting. Use the same 256 GermanQuAD
questions on the fixed DE million, three K1 coarse streams, the same
historical ordered postings and an INT8 final. A8192 / A16384 set the
coarse depth **per stream**. FF16 / FF32 are **prefix counts** of fine
representatives per posting, not floating-point widths. A hard cap of
5,000 **unique** documents precedes the final, unlike historical
whole-posting overshoot. This is a serving comparison, not a second
historical replay. Hits against full FP32, out of 2,560:

| First representatives (document INT8) | A8192 | A16384 |
| --- | ---: | ---: |
| Coarse only | 1428 | 1428 |
| 1 | 1013 | 1020 |
| 2 | 1312 | 1331 |
| 4 | 1730 | 1766 |
| 8 | 2207 | 2245 |
| 16 | 2430 | 2451 |
| 32 | 2496 | 2509 |

Just retaining fewer fine examples is costly. An IVF2048 prefix of
5,000 reached 1,626. With **one** IVF-permuted THQ column, visit
65,536 / 196,608 / 393,216 / all one million rows, run L1-2048, then
the same document-order INT8: 2,349 / 2,466 / 2,502 / 2,521. The
all-lists control reproduced every unindexed L1-2048 ranking. Keep
the IVF order binding; this is not a request for a second THQ column.

FF32 has 2,666,557 occurrences but 991,442 unique IDs. Changing the scale or reduction
can change the routing scores even when sharing is lossless. In this **specific** pair of fixtures,
after subtracting 127 all 380,713,728 historical coordinate bytes
equaled their signed document counterparts. However, the historical
multiplier is the original quantization step, not an inverse norm;
991,309 of 991,442 float multipliers differed. Their ratio ranged
from 0.998447 to 1.001533. A four-byte sidecar indexed by document
preserves the former. It cannot be inferred exactly from INT8 and its
inverse norm alone. Reject other columns unless identity, compatible
coordinates, versions and the scale witness are established.

| FF32 arrangement | Router payload, MB | Changed pools A8192 / A16384 | Changed tens | Hits |
| --- | ---: | ---: | ---: | ---: |
| Original per occurrence | 1124.00 | reference | reference | 2496 / 2509 |
| Shared INT8 representatives, original arithmetic | 476.50 | 0 / 0 | 0 / 0 | 2496 / 2509 |
| Shared INT8, different reduction | 476.50 | 1 / 1 | 0 / 0 | 2496 / 2509 |
| Shared 15-level fine codes (`q4`) | 286.14 | 256 / 256 | 4 / 6 | 2494 / 2505 |
| Reuse normalized document INT8 | 87.82 | 244 / 244 | 0 / 0 | 2496 / 2509 |
| Reuse + historical scale (`step8`) | 91.82 | 1 / 1 | 0 / 0 | 2496 / 2509 |
| Reuse + scale + coordinate order (`step`) | 91.82 | 0 / 0 | 0 / 0 | 2496 / 2509 |

Decimal MB of active arrays, **not** peak process RAM. All require
another 388 MB of document INT8 in this comparison. Add 4.125 MB of
query-local score table and bitmap in the memoized / address-ordered
variants, plus ordinary routing scratch. The FF16 original harness
retains a full FF32 bank in memory. Loading / converting archived
representatives is not per-query work. No memory admission follows
without accounting for all of these.

The new exact-order control gathers selected rows by increasing ID,
transposes groups of eight in registers, multiplies by the original
step then by the query coordinate and accumulates in dimension order.
The other reduction (`step8`) changed the pools for zero-based topics
66 at A8192 and 236 at A16384. Both compilers reproduced these two
exceptions. The exact-order path matched **all 1,024 sorted pool SHA-256
values** and ordered tens in fresh comparisons to the occurrence bank.
This is equality with the matched **router**, not equality with exact
FP32 search. An independent synthetic scalar check covers partial groups
and untouched lanes. No claim of byte compatibility on other inputs.

For FF32, query-local memoization cuts 74,652,945 / 154,900,000
fine visits to 52,375,070 / 96,193,698 evaluations. Marking the whole
union first and visiting in address order preserved pools, top tens,
work counts and scratch in all 2,048 comparisons against on-demand
memoization (normalized INT8 and Q4, two depths and compilers).
The full quality grid contains 63 method/depth cells on GNU; the
33-cell MSVC subset agreed on all 8,448 pool checks and rankings.
Initial cells have a rolling ID check, later ones a sorted SHA-256.
Do not use the quality runs, concurrent with training, as timings.

### A copy of a source is not an independent vote

Replay the earlier **mixed** NFCorpus three-MDBX-store rankings and
their workspace checks at depths 16, 64 and 256. The same 65 topics
fit the per-source calibrators; evaluate 258. Duplicate source A, B,
or C with its original logical group and generation, and reverse
fan-out order. Recompute common INT8 and FP32 rankings independently
over the union. This is a new perturbation of recorded physical reads,
not a new distributed transaction or four simultaneous live stores.

For overlapping stores at depth 64, one exact replica changes ordinary
RRF order on 253–258/258 topics. Truncating by unprotected RRF to
64 unique candidates **before** common INT8 still changes 247–258/258.
For disjoint partitions the ranges are 258/258 and 217–258/258.
Grouping replicas before votes and before truncation gave zero changes.
Group protection alone cannot remove the bias of **overlap across
distinct groups**. At 256 per source on the original overlap:
nDCG@10 raw / group RRF .08715, strongest vote per document .24374,
calibrated .29341, common INT8 .30046 and common FP32 .30017.
The previous "strongest replica vote" row is a maximum per document,
not proof that source replicas and overlapping documents are equivalent.

Against that common FP32 order, INT8 preserved 2,556/2,580 positions
but just 144/258 exact tens. Mean paired nDCG change +.00029
[−.00096,+.00191], 10 down / 12 up, no drops of .10 or more;
calibration instead had 61 down / 52 up and 15 such drops. This is
a comparison within the union, **not** to the global FP32 scan.

[Handoff to development](https://github.com/LimiNode/agent-memory-cpp/pull/838#issuecomment-7899831318):
bind authority, logical namespace + document incarnation and revision,
source, replica group and valid generation separately. Verify visibility
and representation before voting and again before materialization.
Common INT8 requires a compatible space, preprocessing, quantization,
normalization and metric, not just 384 bytes of matching shape.
Persist authorized placement for writes, deletes and idempotent retries;
a read fan-out is not a write plan. Do not infer publication validity
from global MDBX transaction arithmetic.

### Source-domain refits and paired FiQA transfer controls

The original DE cut population was the **first 100,000 corpus rows**.
It reproduces all 1,152 threshold words. The separate archived
25,000 training rows yield different cuts in all coordinates, but
with the archived cuts reproduce all 1,536 centroid words. Starting
from this latter residual matrix and the archived knobs reproduces
the PQ8 book word-for-word. The other refits are not identical model
artifacts, even when they reproduce every answer:

| DE refit | Changed book words | Max absolute change | Original codes after reassignment | Exact old top-10 order |
| --- | ---: | ---: | ---: | ---: |
| PQ8 | 0 / 98,304 | 0 | Same book | Same book |
| LSQ32 | 185 / 3,145,728 | 2.33e−10 | 18,362 / 18,362 | 152 / 152 |
| PLSQ8×4 | 38 / 393,216 | 9.31e−10 | 18,362 / 18,362 | 152 / 152 |
| PLSQ8×6 | 73,746 / 589,824 | 0.006397 | 178 / 18,362 | 24 / 152 |

PLSQ8×6's material drift is isolated to the sixth 48-coordinate split:
all 73,728 words there differ, while the largest error in any other
split is below 8e−12. Using saved assignments with the different book
gives 54/152 identical order, versus 24/152 after reassignment. The
latter retains 1,378/1,520 FP32 positions versus 1,382/1,520 for the
saved model. This does not make the models interchangeable, and does
not isolate the cause of the one-split training divergence. The exact
archived book and settings still reproduce the original codes.

A subsequent controlled single-split experiment varies **only the BLAS
thread limit** (Faiss OMP remains eight) in separate processes, holding
the residual SHA, seed, tuning, binary and library fixed. With BLAS=1
all 73,728 words match the new sixth split; with BLAS=36 all match the
archived split. Both cross-comparisons differ in every word with the
same max error .0063970564. Thus the split is sensitive to the
BLAS execution policy, and this control reproduces each endpoint
without changing the algorithm. The archived full wrapper did not
record its BLAS policy, and the isolated split does not repeat its
allocation history: do not claim historical process reconstruction
from this control. Record the native Faiss and OpenBLAS digests and
thread policies in future fits. These fit times were not measured in
isolation and are not compared as throughput.

On FiQA (648 judged queries) hold IDs, metric, transforms and evaluation
fixed. Five fit variants separate the original DE model, new residual
books only, a base refit with prior cuts, a new base with target cuts,
and a joint refit. Only the 25,000 sampled FiQA **documents** enter the
target fits. These exhaustive decoded-cosine results report FP32 overlap
and judged quality separately (direct FP32 nDCG@10 .332975):

| Final | DE transported: hits / nDCG | FiQA joint: hits / nDCG | Queries losing ≥.10 nDCG vs FP32, before → after |
| --- | ---: | ---: | ---: |
| TQ1+PQ8 | 4,793 / .315289 | 5,373 / .324197 | 68 → 43 |
| LSQ32 | 4,501 / .318563 | 5,055 / .324998 | 77 → 51 |
| PLSQ8×4 | 4,564 / .312708 | 5,191 / .324735 | 83 → 46 |
| PLSQ8×6 | 4,863 / .324022 | 5,347 / .328092 | 62 → 34 |
| RSLM1 | 4,609 / .315523 | 5,371 / .328532 | 81 → 38 |

The maximum overlap denominator is 6,480. Refit is useful on this
panel, not a proof of transfer or a ranking of production codecs. RSLM1
has no residual dictionary to fit; its base changes. Holding the DE
base fixed and fitting only PQ moves the full result to 4,847/.317466;
changing the base and keeping the DE PQ book moves it to 5,358/.319730.
The recorded contrasts also hold the **same candidates** at widths 128
and 2048 to isolate final scoring, and record dot-vs-cosine, rotation,
MRR, per-topic losses and fit membership in separate columns.

An additional post hoc control rebuilds both THQ filtering and PQ8.
First 25k DE cuts, followed by fitting centers/PQ on the same separate DE
training rows, produce Hamming-2048→PQ8 4,738 hits vs 4,795 with the
original configuration, but nDCG changes by +.01060 [.00402,.01744], with
114 improving, 78 degrading and 32 losing at least .10 against the
original model. Changing to cuts from those separate 25k DE training
rows gives +.00161 [−.00557,.00865]. These are related contrasts on
the same FiQA labels, not new independent confirmation. Using FiQA
cuts, centers and books gives 5,356 hits and .324197 for both filters
at 2048. Against direct INT8, order agreement rises from 637 to
646/648 for Hamming and from 642 to 648/648 for ADC. Keep the primary
transported-model results; never choose cut populations on query
judgments. No codec is promoted or excluded by this experiment.

### Isolated resident serving measurements

Two full, opposite-order passes on the same host, 64 of the frozen
GermanQuAD queries, no concurrent training/builds. Report medians of
queries 1–63; record query 0, column loading and model conversion
separately. This is RAM serving, not an MDBX timing or a p99 guarantee.

| Method | GNU p50 ms, forward / reverse | MSVC p50 ms, forward / reverse | Full 256-query FP32 hits |
| --- | ---: | ---: | ---: |
| Optimized FP32 | 156.92 / 147.03 | 168.86 / 156.65 | 2,560 |
| Direct INT8 | 92.21 / 91.05 | 106.02 / 103.98 | 2,522 |
| Hamming-512 → INT8 | 16.25 / 16.06 | 19.43 / 19.79 | 2,510 |
| Hamming-1024 → INT8 | 16.86 / 16.82 | 20.20 / 20.61 | 2,517 |
| Hamming-2048 → INT8 | 18.20 / 18.24 | 21.16 / 20.86 | 2,521 |
| IVF393216 → Hamming2048 → INT8 | 9.50 / 9.45 | 11.10 / 10.35 | 2,502 |
| R4 FF32 A16384 native → INT8 | 78.04 / 80.32 | 81.01 / 81.20 | 2,509 |
| R4 FF32 A16384 step → INT8 | 68.49 / 67.56 | 73.80 / 73.88 | 2,509 |

R4 step uses 91.82 MB of router data plus 4.125 MB query scratch,
against 1,124.00 MB native; both use the same 388 MB INT8 document
column. It preserves current native candidate pools and answers, not
just approximate recall. FF32 remains a fine-representative count,
not floating-point bit width. Under these RAM conditions, reducing the
bank does not make R4 faster than the unindexed compact cascade. The
IVF screen is faster but has a distinct routing-loss tail; it is not a
quality-equivalent substitute. All p95/p99, first-use and load figures,
both turns and compiler-specific series remain in `ram.csv`.

### ADC corrective verification, not integration

The bound query copy failure on #795 was reproduced: after allocation
failure, old costs could be accepted under the replacement profile.
The fix `6defc29d` makes copy assignment all-or-nothing. Its isolated
allocation test fails on the previous source and passes on corrected
GCC and MSVC Debug/Release. This does not make concurrent mutation safe.

For #817, Haswell with contraction enabled made the independent byte
oracle fuse a multiply-add that the historical materialized-loss LUT
does not fuse. Scoped strict flags in `e3c72478` preserve the stated
policy; the actual GitHub candidate `085938fb` has tree
`b1633c04750cad485ca1e150f1fdf24479039544`. A CMake build of the exact
committed source slice with upstream `-ffp-contract=fast` confirms
`-fno-fast-math -ffp-contract=off` last for ADC and its test. Both
CTest cases pass. New source-slice review checks pass GCC ASan+UBSan
for seeds 123 and 456. These are author tests, not GitHub APPROVED.

Existing search measurements still identify #817 `34d39cb2` and
the separately scoped #854 source. Their standalone CMake already
used strict arithmetic. Do not retroactively label those binaries
as the corrective candidate. The new #817 CI first failed only after
two macOS jobs received no hosted runner; its gate correctly refused.
Retain attempt one and report the single infrastructure retry
separately. Attempt two also failed to acquire the core macOS runner:
30 successful jobs, one cancelled and the gate failed; packaging is
8/8 successful. No further retries or gate changes were made. A fresh
source-only review of the exact #795 and effective #817 candidate found
no blockers, but is not a GitHub APPROVED review or CI replacement.
The subsequent #854 `315c39f2` only moves a CMake registration line;
its GNU/MSVC Hamming CTest passes and the corrected combined tree is
`144938d34901acc5a62067a469f4567ec16b8b97`. It does not relabel old
timings as measurements of a new source. No merge or product/default
admission is made here.

### Whole-machine pressure and physical I/O (primary 28 cells)

One vCPU, 368 MiB including kernel and cache, no swap, measured
MemTotal about 335,100 KiB. INT8 is 388 MB, FP32 1,536 MB.
All 28 canonical cells pass resident-pool, answer, memory, swap and
launcher checks. These are **raw virtio columns, not MDBX timings**.
R4 Q4 here is four-bit representative quantization; it is not the
two-bit packed ordinal representation of four-level THQ4.

Median elapsed ms for topics 1–31 (writeback) and 1–7 (none):
query zero and model loading stay separate. Use the same first eight
topics in `vm-matched-eight.csv` for direct cache-policy comparisons.

| Method | Host-cache-eligible p50 ms | Unbuffered p50 ms | Unbuffered model/map setup ms |
| --- | ---: | ---: | ---: |
| FP32 | 3,763 | 23,846 | 3 |
| Direct INT8 | 781 | 9,413 | 2 |
| Hamming-512 → INT8 | 158 | 5,086 | 6 |
| Hamming-1024 → INT8 | 274 | 7,272 | 4 |
| Hamming-2048 → INT8 | 441 | 8,557 | 5 |
| IVF5000 → INT8 | 681 | 11,169 | 227 |
| IVF393216 → Hamming2048 → INT8 | 421 | 9,177 | 251 |
| R4 Q4 FF32 A16384 → INT8 | 1,541 | 12,691 | 8,557 |
| R4 step FF32 A16384 → INT8 | 1,748 | 15,996 | 2,585 |

Direct INT8 reads 2,997,694,976 physical-drive bytes in the unbuffered
boot versus zero observed in writeback; FP32 12,187,881,984 versus
44,544. These are whole-boot, whole-drive counters, not per-query or
per-process media reads. Other host activity and hardware disk cache
are not controlled. File placement differs too: disposable FP32 has
**18** NTFS extents, the original INT8 **998**, with 4 KiB clusters.
Do not assign every latency difference to codec arithmetic.

Page-aligned controls preserve all answers and pool digests.
Hamming-2048 changes 8,557 → 7,962 ms while median issued bytes rise
7.91 → 8.53 MB. R4 Q4 A8192 changes 12,704 → 8,182 ms, with nearly
unchanged 21.42 / 21.45 MB, and whole-boot host read operations
343,274 → 49,284. Reading once per page changes both request size
and guest cache reuse, not just seek cost. This is not a new MDBX reader.

The reduced R4 bank makes the route feasible, not the fastest here.
Step depends on the shared INT8 column, which is not free for another
compact-only final. The 96 MB THQ column can still fit under this
guest cap. Report the lower-RAM check separately; this is not evidence
for multi-gigabyte cold code columns.

### Strict lower-RAM boundary control

Post hoc, same first eight topics, binary and candidate pools. The
initial 128 MiB attempt measured 94,008–94,032 KiB MemTotal: just
**above** the 96,000,000-byte THQ column. Its strict qualification
failed and is preserved, including the unchanged launcher, six raw
cases and failure log. The condition was not weakened.

The distinct 120 MiB screen has about 87.88–87.90 MB visible RAM,
zero swap, and checks the same pool/answer digests in all six cases.
Here THQ exceeds **total** visible RAM, not merely available cache.
The INT8 file stays the same; regenerated THQ/list copies can change
physical allocation between the primary and this extra screen.

| Strategy | Writeback p50 ms | Unbuffered p50 ms | Whole unbuffered boot reads |
| --- | ---: | ---: | ---: |
| Direct INT8 | 1,097 | 9,925 | 2,997,672,448 B |
| Hamming-2048 → INT8 | 697 | 10,475 | 730,123,264 B |
| IVF393216 → Hamming2048 → INT8 | 685 | 10,449 | 518,479,872 B |

These are medians of seven warmed topics, not a significance claim.
Both compact variants issue fewer bytes but do **not** show a latency
advantage in this HDD screen over sequential INT8. R4 step's 91.82 MB
router alone exceeds this visible memory; it is not measured here.
Memory residency, physical access and I/O shape belong in the policy
decision, not just collection size. This does not select defaults.

### Completed physical Auto panels

Seven disposable million-row MDBX layouts per compiler, 20 directly
accessible population prefixes, MIRACL dev and GermanQuAD, four shortlist
widths and both filters. All 232,960 timed-panel rankings match their
separate oracle. Both optimized FP32 block widths (21 and 128) and
direct INT8 are mandatory competitors. These are native MDBX results,
unlike the raw-column VM screen above. First use, environment opening,
model loading, p50/p95/p99 and physical update probes are separate in
`startup.csv`, `auto.csv` and `fixtures.csv`.

The following are observed grid points, not defaults or interpolated
crossovers. Each entry is **first pass / first uninterrupted suffix**.
The speed gate requires lower p50 and p95 plus a negative paired upper
bound against all three controls on all four compiler/query panels.
Quality is checked on all 152 + 256 topics, not only the timed first 32;
its gate below is at least 99% aggregate Top-10 overlap with **direct
INT8**, not with original FP32.

| Filter → INT8 | Speed | Speed + ≥99% INT8 overlap | Speed + identical INT8 order |
| --- | ---: | ---: | ---: |
| Hamming-512 | 12,500 / 12,500 | 12,500 / 500,000 | none |
| Hamming-1024 | 17,500 / 17,500 | 17,500 / 17,500 | none |
| Hamming-2048 | 100,000 / 100,000 | 100,000 / 100,000 | 250,000 / none |
| ADC-512 | 100,000 / 100,000 | 100,000 / 100,000 | none |
| ADC-1024 | 100,000 / 100,000 | 100,000 / 100,000 | 100,000 / 500,000 |
| ADC-2048 | 250,000 / 250,000 | 250,000 / 250,000 | 250,000 / 250,000 |

The full-prefix check removes all perfect passes of Hamming-1024 and
ADC-512 that the first 32 topics suggested. Hamming-2048 has only the
250k perfect pass; the new million-row query failure is retained.
Shortlist 128 is fast earlier but never passes the perfect gate, and
Hamming-128 never passes the 99% overlap gate. `thresholds.csv` keeps
every pass, failure, first point and suffix, including p99 separately.

The secondary `frontier.csv` does not replace these primary gates.
Against FP32 itself, Hamming-512/1024/2048 → FP16 first passes the 99%
gate at 12,500/17,500/25,000, with the same suffix points; none preserves
every FP32 order. Hamming-2048 → INT8 passes that FP32 gate at 100k only,
without a suffix. The TQ1+PQ8 cascade has no FP32-99% passing point in
this transported-model screen. Different teachers must not be collapsed
into one quality-equivalent strategy.

The process-ABBA inline/kernel control preserves every output but does
**not** show an end-to-end speed improvement from the checked #854
interface over the existing local inline ordinal implementation.
Kernel/local p50 ratios are 1.027–1.081 on GNU and 1.085–1.174 on MSVC;
all 16 paired median differences are positive. The kernel provides
checked reuse and scalar/runtime dispatch, not a measured serving win
over the already optimized inline control. No causal overhead breakdown
was measured. Startup query sizes differ by design (GNU starts at 100,
MSVC at one million); `first_plan` accompanies every first-use latency.
