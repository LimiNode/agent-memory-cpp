# Modern R4: new membership, old arithmetic, matched costs

**Decision: keep the current release gate.** Learned addressing was
competitive at generous depth on this DE-1M control. It was not the
best shallow router. INT8 address arithmetic did not explain the gap.
The apparent THQ benefit at K1 comes with substantially more fine work.
These are retrospective component comparisons on live reconstructed
postings, not independent confirmation, Product, or a hot-path benchmark.

## What was recovered

See the [#385–410 ledger](r4-routing-evidence-ledger.md#causal-results)
for membership, representative, ordering, seed, page and layout controls.
Keep the [correction](r4-routing-evidence-ledger.md#historical-artifact-recovery-at-ef99257a):
the historically named K16 was mean of up to 16 for K1, but max of
**up to 32** for fine routing. New in this run: rebuilt the original
AVX2 C++ address executable from `880398e59ba636d7e8ded9c74b647779938a9739`,
blob `a832c5731252a1055305d49d97c803e8f6ca12e2`. Recomputed offsets,
counts, coordinates and scaled INT8 from the recovered representatives.
All three complete ordered CR01 files, IDs **and scores**, matched the
archived SHA-256 values on two runs (152 × 2 depths × 3 seeds per run).
This proves address replay, not posting reconstruction. The retained
760,000 fused rows omit 2,082 overshoot occurrences; none of those is
a teacher hit under the recorded survival metrics. All #410 comparisons below keep that distinction.

The historical posting manifest `95886a3b…c039c` was not among the checked
legacy files or the secondary cleanup archive (149 NPZ, 3 ZIP with 1,430
members, 11 inspected manifests). No complete membership offsets and
posting tails bound to that manifest were found. This is a bounded search,
not proof of destruction. We also loaded both triplets under
`pass2/worktrees/agent-memory-cpp-neuroute-wider-training-measurement/ignored/tmp/neuroute-wider-training/models`
read-only. Compare historical groups whose FF32 prefix contains at least
two distinct members: all those representatives must still co-locate
even if a successor renamed every bucket.

| Model | Occupied addresses by seed | Intact multi-member groups |
| --- | --- | --- |
| #407 reference | 65,108 / 65,039 / 65,191 | denominators 63,973 / 63,657 / 64,238 |
| Wider matched 25k | 65,383 / 65,314 / 65,363 | 1 / 0 / 3 |
| Wider expanded 100k | 65,047 / 64,745 / 64,920 | 3 / 1 / 4 |
| New width recipe at 16 bits | 65,171 / 65,221 / 65,065 | 6 / 2 / 3 |

None recovers the old addresses. Use **reconstructed-width-v1**. The
DE-25k materialization manifest is `34720383…b351`, not the original
training bytes. The training script reuses the mining treatment, exact
153 training query IDs, separate full-width models and three seeds.
The 152 excluded queries are already seen in historical comparisons.
Their vectors, IDs, 384 positives and 1,173 explicit negatives agree
with the canonical lineage. Fit median thresholds on documents only.

## Matched assignments and routing

Fit each spherical comparator to the **occupied** address count of its
learned partner, random document initialization without replacement, 12
updates with FP64 sums, reassignment by FP32 dot. These centres determine
membership only. In both families recompute FF32 by the same selection
rule and K1 by the same up-to-16 prefix mean. Keep the remaining posting
tail in stable document order. The fine scorer takes the maximum of
up to 32 actual representative dots per selected cell. Use ascending
numeric ordinal for ties within a stream, earlier stream across streams.
Complete the last posting even if it exceeds the goal; also measure
the exact unique prefix. Stream subsets are the first one, two or three
seeds in order, not best-of-three selection.

Teacher top-ten membership is a **fraction of 1,520 requested IDs**.
It is not human nDCG. Values below are aggregate survival with FP32
coordinates and complete final postings. At 16 bits, three streams,
target 5,000, the four levels of A do not imply equal compute:

| A per stream | Learned coarse / emitted | Spherical coarse / emitted | FF reads learned / spherical |
| ---: | ---: | ---: | ---: |
| 1,024 | .92368 / .91908 | .98882 / .98816 | 30,645 / 40,807 |
| 4,096 | .98947 / .98816 | .99737 / .99671 | 138,907 / 167,812 |
| 8,192 | .99934 / .99868 | .99737 / .99671 | 290,981 / 341,029 |
| 16,384 | .99934 / .99868 | .99934 / .99868 | 607,738 / 691,877 |

At A=8,192, target 5,000, growing the number of streams from one to
two to three yields .92500 / .99211 / .99868 learned and .98684 /
.99474 / .99671 spherical. Three streams require 195,457 K1 evaluations
total. Changing the **unique** target only, with the same coarse and
fine work, produces:

| Target | Learned prefix / whole | Spherical prefix / whole | Mean raw posting visits (whole) |
| ---: | ---: | ---: | ---: |
| 128 | .34605 / .36579 | .78684 / .80658 | 149 / 172 |
| 256 | .60395 / .61974 | .91776 / .92237 | 281 / 332 |
| 512 | .95855 / .96316 | .99342 / .99342 | 546 / 655 |
| 1,024 | .99803 / .99803 | .99605 / .99605 | 1,082 / 1,302 |
| 2,048 | .99803 / .99803 | .99605 / .99605 | 2,156 / 2,628 |
| 5,000 | .99868 / .99868 | .99671 / .99671 | 5,312 / 6,532 |

At a fixed cap of **65,536 FF rows per seed** and 5,000 **raw**
posting reads including duplicates: mean 4,723.70 / 3,873.67 unique;
.995395 / .996053 survival. Stopping before the last incomplete
posting gives the same two survival rates here, at 4,984 / 4,985 reads.
The sign of a very small advantage can change with the budget definition.
Do not declare a winner from a difference of one teacher occurrence.

### Address width is not just a compression knob

At the same requested A=8192 (capped by occupancy), three streams and
a 5000-unique goal, separate the first filter from the cost of ordering
and expanding the admitted cells. K1 and nonrepresentative tail rows
sum across seeds, occupancy percentiles describe **seed one** rounded
to whole rows, FF and visits are means per request. Hits are counts
out of 1520, not the number of perfect requests.

| Family / bits | K1 cells | p50 / p95 / p99 / max | Rows beyond FF32 | Coarse / whole hits | FF | Visits |
| --- | ---: | --- | ---: | --- | ---: | ---: |
| Learned 12 | 12,288 | 205 / 529 / 838 / 1,727 | 2,606,829 | 1520 / 769 | 393,171 | 5,207 |
| Learned 14 | 49,151 | 47 / 152 / 248 / 914 | 1,567,520 | 1519 / 1414 | 706,863 | 5,160 |
| Learned 16 | 195,457 | 11 / 41 / 73 / 541 | 325,483 | 1519 / 1518 | 290,981 | 5,312 |
| Learned 18 | 675,865 | 3 / 13 / 23 / 395 | 30,261 | 1507 / 1507 | 68,673 | 5,743 |
| Spherical 12 | 12,288 | 235 / 413 / 537 / 1,049 | 2,607,194 | 1520 / 1276 | 392,806 | 6,353 |
| Spherical 14 | 49,151 | 57 / 124 / 165 / 453 | 1,572,582 | 1519 / 1481 | 712,317 | 6,513 |
| Spherical 16 | 195,457 | 11 / 41 / 61 / 193 | 251,598 | 1516 / 1515 | 341,029 | 6,532 |
| Spherical 18 | 675,852 | 3 / 11 / 19 / 89 | 7,930 | 1520 / 1520 | 96,376 | 7,003 |

All 152 requests reached the target in each row. At 12 bits even
exhaustive K1 cannot recover what is lost to selecting a few large
postings after FF32. Conversely, at 18 bits the learned arm lost 13
occurrences **at K1**, not during expansion. The spherical fit asked
for the matching counts; it ended with 4, 3 and 6 empty centres
respectively. Charge the real 675,852, not the nominal 786,432.
Each of the 24 complete membership permutations was independently
checked against its assignments, means and stable posting tails. The
[ledger](r4-matched-routing.receipt.json) contains selected totals
and array digests. The full audit checks **103,968** per-request
observations (8 × 72 + 18 × 6 settings, each with 152 requests).
Raw per-request arrays and the full summary remain external. Neither
trained family is the lost membership.

## Isolating address precision

For the additional [native replay](../../tools/agent-memory-bench/r4_match_cr01.py)
require the old executable to reproduce the **original** scored orders
and the writer to reconstruct all three original AoSoA32 / scale hashes
before using them on new assignments. Same #407 INT8 arithmetic, 16-bit
new memberships, three streams. Against a full paired FP32 replay:

| A / target | Lost / gained teacher IDs, learned | Lost / gained, spherical | Common clipped IDs learned / spherical |
| --- | ---: | ---: | ---: |
| 8192 / 128 | 8 / 6 | 3 / 1 | 19,092 / 19,266 of 19,456 |
| 8192 / 512 | 3 / 3 | 0 / 1 | 76,725 / 76,854 of 77,824 |
| 8192 / 5000 | 0 / 0 | 0 / 0 | 747,729 / 748,813 of 760,000 |
| 16384 / 5000 | 0 / 0 | 0 / 0 | 748,950 / 748,747 of 760,000 |

Whole-posting teacher gains and losses count actual IDs per query.
The candidate lists are **not identical** even when the teacher IDs
agree. On the old membership the recorded #410 survival is .992763 /
.997368 at 8192 / 16384, not the new .998684 / .998684 learned result.

For the other K1 tests use the shared native THQ interval lookup or
TQ1+PQ8 on the same K1 raw means. THQ is negative interval cost, not
centroid dot. Undo cosine normalization on the packed mean score to
compare raw dots. Against the independent inverse, maximum observed
TQ1+PQ8 error below 1.45e-15 across the six matrices; the first run
checked interval costs for queries 0, 77 and 151. A second run with
the final executable verified **all 59,418,928** interval values exactly.
All six matrix digests and all 18 route-array digests agree across runs. FF32 dots use the
shared document vectors, **not** centroid residuals. FP16 rounds coordinates;
INT8 rounds per row with a maximum-absolute scale, restores scale before
the FP32 dot. No forced persistent FP32 duplicate. This is a matrix
simulation of numeric/work effects, not measured serving traffic.

| 16 bit, A=8192, three streams | Coarse survival | Whole survival | FF dots | Raw visits |
| --- | ---: | ---: | ---: | ---: |
| Learned FP32 | .99934 | .99868 | 290,981 | 5,312 |
| Learned THQ | 1 | .99934 | 407,616 | 5,303 |
| Learned TQ1+PQ8 | .99803 | .99737 | 292,944 | 5,311 |
| Spherical FP32 | .99737 | .99671 | 341,029 | 6,532 |
| Spherical THQ | .99868 | .99803 | 410,399 | 6,521 |
| Spherical TQ1+PQ8 | .99737 | .99671 | 342,856 | 6,535 |

Target 5,000. The last two columns use FP32 FF. All three FF variants
agree in **aggregate** whole survival for each row, not necessarily
in order, clipped survival or work. Learned THQ spends 40.1% more fine
dots than FP32. Charging only K1 bytes would miss this cost.

## A different baseline, and what survived final scoring

PR-IVF here means the separate prototype with 256 lists, 32 probes,
25,000 training rows, FP-scored admitted postings and retained top
5,000. It is not the three-stream spherical FF32 comparison, and
its training and work are **not matched** to either new family.
The 8,192 parameter is a retained candidate configuration, **not**
the posting or scoring cap. Charge actual visits/scores: mean 120,845
for all 305 queries, 122,343 for the matched 152, maximum 149,995
(262,144 limit). Recomputed a full FP32-coordinate, FP64-accumulated
top 128 across every document and every query, treating tied cutoffs
by lower ordinal. On 305 / 152 requests, mean teacher top-ten retention
.92230 / .92697, top-128-overlap .86127 / .86601. The reproduced order
file differs from the older archive; do not substitute its hash.

At the same 152 controls compare real C++ THQ, TQ1+PQ8 and LSQ32 over
the frozen route outputs. No codec scores generate their own route.
An offline deduplicated union avoids rescoring; use **only** the actual
route and shortlist per arm. Each of the 20 routes has direct, THQ64,
128, 256, 512 × three final scorers = 45,600 top-ten rankings. Inverse
checked 2,673,986 unique query/document pairs against both native
final scores (max absolute error below 2.5e-15), exact interval costs.
Against direct scoring on the **same route and codec** the ordered
top ten changed this often among the 3,040 route/query combinations:

| Filter | FP32 | TQ1+PQ8 | LSQ32 |
| --- | ---: | ---: | ---: |
| 64 | 33 | 43 | 35 |
| 128 | 1 | 11 | 0 |
| 256 | 1 | 1 | 0 |
| 512 | 0 | 0 | 0 |

At THQ128, list each triplet as **FP32, TQ1+PQ8, LSQ32**. Survival
is again fraction of full-corpus FP32 top ten; nDCG@10 uses binary
positives from the same judged pools. These are different questions.

| Input to final scoring | Teacher survival | nDCG@10 |
| --- | --- | --- |
| PR-IVF | .92697, .86382, .82632 | .64805, .65612, .64407 |
| #410 retained prefix | .99276, .90329, .86579 | .65420, .66053, .65516 |
| Learned FP32/FP32 | .99868, .90855, .87105 | .65456, .66099, .65475 |
| Learned THQ/INT8 | .99934, .90921, .87105 | .65456, .66099, .65475 |
| Learned TQ1+PQ8/FP16 | .99737, .90724, .86974 | .65456, .66099, .65475 |
| Spherical FP32/FP32 | .99671, .90724, .86842 | .65527, .66167, .65557 |

Changing the router does not erase the final score error. On the learned
FP32/FP32 route both compact arms slightly improve **mean** nDCG but
lose .33333 / .36907 on their worst paired requests. Neither passes
the previously stated .25 maximum. See the [paired precision report](2026-12-15-r4-matched-precision.md)
for query examples, recalibration and the cost of refinement.

## Wider K1: saturation is not free

This [sensitivity](2026-12-15-reconstruction-controls.md#wider-k1-sensitivity)
was specified after seeing the 18-bit FP32 result. Same 152 queries,
3 seeds and A=8192 per stream. The [wide receipt](r4-matched-wide.receipt.json)
summarizes 38,304 observations, including two repeated FP32 width controls
(21,888 already counted above). Check both complete runs of 24 stripes,
including short last stripes. Concatenate scores **before** top-A.
All 205,460,984 THQ interval values per run matched exactly, max absolute
TQ1+PQ8 raw-dot error <1.7e-15. All address matrix and 18 route hashes
agreed. This is a compute comparison, not a deployment choice.

| Family / K1 | Coarse, prefix, whole and raw hits / 1520 | FF dots | Raw visits for 5000 unique | Unique at 5000 raw |
| --- | ---: | ---: | ---: | ---: |
| Learned FP32 | 1507 | 68,673 | 5,743 | 4,376 |
| Learned THQ | 1519 | 190,576 | 5,651 | 4,442 |
| Learned TQ1+PQ8 | 1509 | 73,737 | 5,733 | 4,382 |
| Spherical FP32 | 1520 | 96,376 | 7,003 | 3,627 |
| Spherical THQ | 1520 | 166,733 | 6,901 | 3,671 |
| Spherical TQ1+PQ8 | 1520 | 100,570 | 6,995 | 3,631 |

FP32 FF above; visits include completing the last posting. The four
hit counts happen to agree at this depth **for each** FF precision,
including INT8 and FP16. Shallower budgets need not agree. THQ buys
12 additional occurrences on learned addresses at **2.78×** the FF
work. The spherical arm saturates this metric even with compressed
K1. It still inspects 3.46× as many means as at 16 bits.

For 675,865 / 675,852 occupied learned / spherical addresses the
packed K1 arrays alone require 1,038,128,640 / 1,038,108,672 bytes FP32,
64,883,040 / 64,881,792 THQ, 108,138,400 / 108,136,320 THQ+TQ1+PQ8.
Use one common 96-byte layer, not two. Exclude books and membership.
FF is gathered from document rows: 388 bytes INT8 with scale, 768 FP16
or 1536 FP32 per row before caching. The Python control expands those
rows for matrix evaluation; these are payload costs, not measured I/O.

The new paired final pass checked 2,779,952 unique scores per codec
(max error <2.5e-15), 45,600 rankings, unchanged legacy and PR-IVF
controls. On spherical FP32/FP32 after THQ128, teacher retention falls
from 1 to .90921 (PQ) and .87105 (LSQ32); corresponding mean nDCG
.65403, .66046 and .65422. Paired maximum losses .33333 / .36907,
**even with perfect top-ten routing**. Against matched direct orders
across the 20 inputs, changed requests at 64 / 128 / 256 / 512 were
42 / 1 / 1 / 0 for FP32, 43 / 20 / 1 / 0 for PQ and 77 / 0 / 0 / 0
for LSQ32. Filtering to 512 did not cure numerical error.

## Reproduction

Use the [frozen controls](2026-12-15-reconstruction-controls.md) and
the input roots A, S, R, B in the [ledger](r4-routing-evidence-ledger.md#reproduction-and-audit-trail).
T = tools/agent-memory-bench, W = fresh private workspace. D and L =
A/legacy-tmp/native-ann-confirmation-v1/{de-25k,de-1m}/e5 respectively.
ALT = the optional wider models directory above. H = extracted #407
checkout at the commit above. HEADER = include directory containing
nlohmann/json.hpp. Use the same toolchain for address replay and
validate the orders before using it. Commands use placeholder paths,
not literal shell variables.

Use four numeric threads. Build `r4_screen` from this branch with
the CMake command in the ledger, substituting #827 `e715b727` and
#823 `07320ab5` for PACK and LSQ respectively (same kernel sources). The optional helper is a Windows lab DLL
built with CUDA + cuBLAS pedantic FP32. An exhaustive NumPy fallback
is not a byte-level substitute. Pinned K1 input, assignment, joint
ranking and complete scored-layout hashes are available with the
[route totals](r4-matched-routing.receipt.json). FF is an evaluation
recipe, not a released file format. Run each F line twice, once per
family (rebuilt and spherical). Do not rerun an overwrite-capable
writer in an evidence directory.

```text
g++ -std=c++17 -O3 -mavx2 -DAGENT_MEMORY_NEUROUTE_K1_AOSOA_HAS_AVX2=1 -DNDEBUG -IHEADER H/tools/agent-memory-bench/neuroute_r4_k1_coarse_refine.cpp -o B/legacy407
python T/audit-r4-historical-recovery.py --artifacts A --replay-binary B/legacy407 --scratch W/replay407-2
python T/r4_reconstruct_heads.py --small D --large L --reference A/legacy-tmp --alternate ALT --output W/rebuilt
nvcc -O3 -shared tools/r4-composition-screen/assign.cu -lcublas -o B/assign.dll
python T/r4_matched_spherical.py --source L --work W/rebuilt --cuda B/assign.dll
python T/r4_matched_layouts.py --source L --work W/rebuilt --family F
python T/r4_matched_sweep.py --root A --work W/rebuilt --family F
python T/r4_match_population.py A W/rebuilt W/verified-population.json
python T/r4_match_visits.py A W/rebuilt W/paired-visits-1.json
python T/r4_match_cr01.py A W/rebuilt W/replay407-2 B/legacy407 W/address-1
python T/r4_matched_k1.py --root A --work W/rebuilt --family F --binary B/r4_screen --tag k1
python T/r4_matched_k1.py --root A --work W/rebuilt --family F --binary B/r4_screen --tag k2 --all-costs
```

Next regenerate the paired shortlist, document rows and final comparisons.
W/full-side-1 is also the input to the managed #844 cascade. The common
96-byte codes agree with the historical THQ table for all 1M documents.
The 64-byte side agrees on 135,946 ordinals with a **separate encoding
of the window union** using the historical books, not an archived
million-row side file. Python 3.11, NumPy 2.4.6, torch 2.8 CPU,
Faiss 1.15.0. PR-IVF uses seed 20261002, 20 spherical iterations.
If numeric libraries change membership, stop at the input pin and
publish a fresh identity instead of borrowing this comparison.

```text
python T/run-prototype-ivf-route.py --documents L/evaluation-document-vectors.f32 --train-vectors L/train-vectors.f32 --queries L/evaluation-query-vectors.f32 --output W/prototype-1/candidate.bin --manifest W/prototype-1/manifest.json --nlist 256 --nprobe 32 --train-rows 25000 --query-count 305 --candidate-k 5000 --max-postings-visited 262144 --max-candidates-scored 262144
python T/r4_match_prototype.py A W/prototype-1
python T/r4_match_windows.py A S R W/rebuilt W/windows-1
python T/r4_match_codes.py A S R W/windows-1 B/r4_screen W/codes-1
python T/r4_match_full_rows.py A B/r4_screen W/windows-1 W/codes-1 W/full-side-1
python T/r4_match_cascade.py A W B/r4_screen W/joint-1
```

First replay the supplied windows using both MinGW and MSVC. Use the
separate CMake builds of #819 / #823 with tests enabled, optional providers
off. Target names are `agent_memory_packed_tq1_pq8_replay` (TQ),
`agent_memory_packed_lsq32_replay` (ADD), and
`agent_memory_packed_lsq32_native_control` (OLD). C1 and C2 are their
respective CMakeCache.txt files. For each compiler run these two commands
with U = W/frozen-cpp-gnu or W/frozen-cpp-ms. G = A/legacy, P =
G/codec-serving-closure-output, Q = G/fidelity-heavy-batch-v1.

```text
python PACK1/tools/agent-memory-bench/replay-library-tq1-pq8.py --thq G/canonical-thq4-table-v1/thq4-document-codes.u8 --queries Q/inputs/queries.f32 --payload P/tq1-pq8-64.payload.bin --native-reference P/tq1-pq8-64.native.jsonl --output-dir U/tq --executable TQ --build-cache C1
python PACK2/tools/agent-memory-bench/replay-library-lsq32.py --thq G/canonical-thq4-table-v1/thq4-document-codes.u8 --queries Q/inputs/queries.f32 --payload G/flat-finalist-materialization-v2/lsq32.payload.bin --shortlists Q/native-matched-finalist-serving-v2/lsq32.native.jsonl --workspace U/lsq --output-dir U/lsq/check --library ADD --native OLD --build-cache C2
```

With those score files (PACK1 = #819, PACK2 = #823), complete the audit:

```text
python T/r4_match_old_windows.py A W B/r4_screen W/oldwindows-1
python T/r4_match_summary.py W routing W/routing16.json --raw A --excerpt W/routing16-sample.json
python T/r4_matched_k1.py --root A --work W/rebuilt --family F --binary B/r4_screen --tag k1 --bits 18 --all-costs
python T/r4_matched_k1.py --root A --work W/rebuilt --family F --binary B/r4_screen --tag k2 --bits 18 --all-costs
python T/r4_match_cascade.py A W B/r4_screen W/joint-18 --bits 18
python T/r4_match_summary.py W wide W/wide16.json --raw A --excerpt W/wide16-sample.json
```

Compare the two sample files as parsed JSON with the two receipts.
Keep the complete summaries, score arrays and ranked lists outside Git.
All comparisons use one runner per treatment. A package upgrade can
change the binary and input digests, including compressed array files;
check numeric results **and** input identities before claiming replay.
