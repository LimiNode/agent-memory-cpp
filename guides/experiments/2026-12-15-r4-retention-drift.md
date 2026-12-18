# Retention, reindexing and long-stream visibility

Companion to the [frozen controls](2026-12-15-reconstruction-controls.md).
These are separate measurements: whole-population reindexing from compact
codes, regeneration from retained text, and a synthetic **FP32** mutation
stream with independent code checks. None authorizes a live cut-over.

## Reindex without retaining FP32

The [reindexer](../../tools/agent-memory-bench/r4_reindex.py) prepares
the whole population, reopens just the chosen bytes to build one
document-only 256-cell spherical table (12 iterations, seed 2026082701),
then evaluates separately. Neither query vectors nor original document
floats participate in a compact arm's build. Its transient decoded matrix
**is** FP32; measured savings are persistent bytes, not peak memory. A
standalone negative control even builds with no other data present.
Sixteen probes, no candidate cap, score all supplied documents exactly
for the teacher, exclude suppressed IDs, no test query training.
Changing cells doesn't rewrite centroid-independent codes. Never infer
in-place address equivalence from similar mean survival.

C = 1,400 Cranfield documents / 225 queries; A = 8,674 ArguAna documents /
1,401 evaluable queries. "Hit" is the fraction of exhaustive FP32 top ten
in emitted IDs. J is mean Jaccard of candidate sets vs the FP build,
ARI corrects assignment agreement for chance. Times in seconds on the
shared Windows host, four math threads, one run. Decode includes row reads
after hash checks. Build includes training, assignment and ordering, not
persisting or verifying the layout.

| Source | B/row | Model B | C decode / build | C hit / J | A decode / build | A hit / J | A ARI |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| FP32 | 1536 | 0 | .003 / .285 | .86089 / 1 | .011 / .544 | .93340 / 1 | 1 |
| FP16 | 768 | 0 | .013 / .318 | .86000 / .990 | .074 / .615 | .93383 / .955 | .987 |
| INT8 + norm | 388 | 0 | .019 / .394 | .85867 / .906 | .069 / .679 | .93362 / .826 | .918 |
| THQ centroid | 96 | 6144 | .044 / .359 | .84311 / .434 | .127 / .610 | .92634 / .456 | .569 |
| TQ1+PQ8 | 160 | 399360 | .080 / .298 | .85556 / .543 | .270 / .568 | .93283 / .597 | .716 |
| LSQ32 | 132 | 12589056 | .110 / .263 | .84978 / .503 | .595 / .590 | .92941 / .527 | .655 |

Payload counts include the shared 96 bytes only once per compact
configuration. Add 399,840 / 428,936 B respectively for the one route
table (256 FP32 centres, members and ends, not filesystem overhead).
Thresholds for **new encoding**, IDs, metadata and access records are
not decode dependencies. For A, TQ1+PQ8 retains 1,787,200 B before
routing vs 13,323,264 FP32; LSQ32 with its book takes 13,734,024 B.
Equal numeric cell count across runs is not equal candidate work: A
means 852.25 FP vs 823.18 PQ; PQ changes 1,606 addresses. Worst PQ query
survival .2 C / .4 A. This is a feasibility demonstration, not a basis
for silently regenerating published vectors or replacing exact search.

## Re-embed or cache?

[Local E5 experiment](../../tools/agent-memory-bench/r4_retention.py):
multilingual-e5-small at `614241f622f53c4eeff9890bdc4f31cfecc418b3`,
CPU FP32, Torch 2.8, Transformers 4.57.3, ten threads, 512 tokens,
same passage recipe. Eight original 16-document batches per corpus,
spaced over length order (including both ends). Original batches
reproduced 128/128 + 128/128 vectors byte-for-byte, 81.8/79.2 ms per
row on average. Single-document calls reproduced only 17/128 and
16/128, at 167.6/224.4 ms per row. Maximum L2 error 6.24e-7 / 4.03e-7.
These are samples, not a universal exact reconstruction guarantee.
Keep durable exact vectors if exact identity is required and the complete
encoder, preprocessing, grouping and numeric recipe cannot be replayed.

On the fixed R4/THQ128 window, take 20 rows for refinement if **any**
adjacent pair among ranks 1..11 is separated by at most .001. This is
a measured post-hoc policy, not an upper bound or a certification of
rank 21+. Replay query order with an empty LRU per corpus and codec.
Rows below are **misses**, not milliseconds; 64 / 256 / 1024 / 4096
vectors cost up to 96 KiB / 384 KiB / 1.5 MiB / 6 MiB before keys.
A real cache must key space, source, grant, version and publication
too. No access churn is simulated. All misses still need a valid
higher-precision source, so no free fallback is assumed.

| Input | Calls | 0 | 64 | 256 | 1024 | 4096 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| C FP16 | 222 | 4440 | 3596 | 2664 | 1146 | 1128 |
| C INT8 | 222 | 4440 | 3598 | 2669 | 1145 | 1129 |
| C PQ | 224 | 4480 | 3619 | 2667 | 1155 | 1135 |
| C LSQ32 | 224 | 4480 | 3610 | 2647 | 1151 | 1133 |
| A FP16 | 1381 | 27620 | 14121 | 11700 | 9039 | 5444 |
| A INT8 | 1380 | 27600 | 14133 | 11716 | 9043 | 5454 |
| A PQ | 1386 | 27720 | 14348 | 11958 | 9200 | 5516 |
| A LSQ32 | 1389 | 27780 | 14422 | 12032 | 9297 | 5604 |

For A a retained secondary FP16 layer costs 6,661,632 bytes; INT8 plus
norm costs 3,365,512. Do not equate either to FP32 or assume that a warm
cache proves recovery. With just compact codes, accept approximation
explicitly or declare unavailable when the exact representation is needed.

## Frozen membership over 32,768 additional mutations

[Long stream](../../tools/agent-memory-bench/r4_drift_stream.py), after
the [earlier journal](r4-routing-evidence-ledger.md#physical-visibility-and-recovery).
Keep its 9,487 event records including assignments. Start/end at 8,403
live UIDs. Each of 128 flushes has 64 new UIDs, 128 replacements, 64
deletions; no UID recycling. The middle 64 concentrate vectors near the
first document. Only new versions invoke the frozen three prefix models
and 64-centre IVF. Check all 24,576 emitted THQ/TQ1+PQ8 rows with the
native encoder; prior models/addresses remain unchanged. No updated
relevance labels. Teacher = top ten exact live FP32 vectors, binary64
reduction, first 64 A queries with self-suppression. This is not a
long-term semantic quality estimate.

| Flush | R4 + delta | R4 repaired | IVF + delta | IVF repaired | IVF refusals (+delta / repaired) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 0.86562 | 0.84688 | 0.62187 | 0.59219 | 0 / 0 |
| 16 | 0.86875 | 0.85625 | 0.66094 | 0.64687 | 0 / 0 |
| 32 | 0.81875 | 0.80781 | 0.66250 | 0.65156 | 0 / 0 |
| 33 | 0.83125 | 0.82031 | 0.65469 | 0.63906 | 0 / 0 |
| 48 | 0.88594 | 0.87656 | 0.65625 | 0.64531 | 0 / 0 |
| 64 | 0.91094 | 0.89531 | 0.57500 | 0.57188 | 6 / 6 |
| 80 | 0.85938 | 0.88125 | 0.56094 | 0.55781 | 8 / 7 |
| 96 | 0.87656 | 0.86094 | 0.52500 | 0.50469 | 8 / 9 |
| 97 | 0.88750 | 0.87031 | 0.54375 | 0.52031 | 9 / 9 |
| 112 | 0.88594 | 0.88438 | 0.60156 | 0.58594 | 6 / 6 |
| 128 | 0.88594 | 0.86719 | 0.68281 | 0.66875 | 3 / 3 |

Mean survival above includes zero credit for each budget refusal; the
unchanged strict control still aborts. The additional diagnostic records
only the two explicit budget failures; integrity failures always abort.
R4 has zero refusals; each IVF arm has 40/704. Initial R4 .83750 vs
IVF .58594. The base obeys 512 soft / 1,024 hard and 4,096 posting
visits. Delta masks replaced and deleted revisions **before** scoring
and adds up to 192 live versions outside that base. A mean advantage
is not an equal-cost improvement. At flush 128 this costs 728.83 vs
534.61 R4 candidates. Reported work on refused queries is not the
cost to discover the refusal; they are scored as zero, not successful
zero-work completions.

- The first frozen review alarms were flushes 46 (IVF total variation)
  and 42, 45, 44 (R4 cell-load ratios). Peak cells 1,357 / 535 / 449 /
  612; corresponding maximum ratios to the initial maximum 4.01 / 5.94 /
  5.22 / 5.83. At flush 96 the biggest IVF cell alone exceeds the hard
  window. The .05 mean-drop review rule fires for IVF at 96 and 97, not
  for R4. These are review signals; none automatically trigger repair.
- In-memory FF32 repair median: 498 dirty cells, 19,970.5 previous
  memberships and 19,970.5 rebuilt of 25,209, 377.2 ms (p95 order
  statistic 467.9 ms). Dirty work can approach a full rebuild; do not
  infer cheap compaction from bounded delta. Timers omit full live-mask
  and membership audits, teacher computation and storage. Visibility
  was checked for every flush and stream, apart from scored winners.
- Final hypothetical rollover: IVF refit 275.1 ms, 8,349 numeric labels
  changed. R4 median reassignment 141.5 ms, 4,346 / 4,004 / 3,334
  moved; FF rebuild 583.1 ms. Four stale-membership substitutions failed.
  Fresh R4 .89844, worst .4, vs .86719, worst .5; fresh IVF .60938.
  These policies fail .95. The code hashes below did not change.
  Do not auto-rebalance, reassign old versions in place, or treat a
  centroid-relative residual as an independent document code.

## Replay

T = tools/agent-memory-bench; A, S, R and B as in the
[original screen](r4-routing-evidence-ledger.md#reproduction-and-audit-trail).
Use its native-*-3 byte-identical repeats, journal-8 for the same approved
prefix or an independently verified equivalent, W = fresh experiment
directory containing the matched windows and codes. E = local pinned
encoder snapshot. Use Python 3.11, NumPy 2.4.6 and the original dependencies.
New files must go into empty destinations. See
[summary and digests](r4-retention-drift.receipt.json).

```text
python T/r4_retention.py A S R W/windows-1 W/codes-1 E W/retention-1.json
python T/r4_reindex.py W/reindex-1 prepare A S R W/codes-1
python T/r4_reindex.py W/reindex-1 build
python T/r4_reindex.py W/reindex-1 evaluate S
python T/r4_drift_stream.py S R/training-1 R/edits-1 R/journal-8 A B/r4_screen W/long-2
python T/r4_drift_replay.py S R/training-1 R/edits-1 R/journal-8 A B/r4_screen W/long-2 25cb56de211864859813ee73aefb6574108a115c301a3de477b790d12984945a
python T/test_r4_matched_controls.py
```

[Recovery](../../tools/agent-memory-bench/r4_drift_replay.py) is an
independent process for a pinned, closed **file extension**, not a
second durability claim for MDBX. It verifies the old physical dump,
regenerates synthetic updates, reconstructs the latest version in reverse
order per flush, checks all histograms and frozen new assignments, then
re-encodes in blocks of 4,095 without a query argument. All 24,576 row
hashes and the complete ordered live digest matched. The first native
run used the earlier scoring binary for the extra codec tests (maximum
absolute PQ error 1.34e-15, rounded up), the second used the current
row-only command. No document codes were written back. An altered
extension, unknown transition, reused UID, changed or missing row,
stale overlay or partial population is not a successful recovery.

### Frozen stage attribution and exhaustive post-edit control (2026-12-17)

Question: does K1 compression explain the gap to the three-stream
surrogate, and how much is left for the filter and last scorer?
This is a replay of development queries, **not** a qualification of
Product or evidence on a new split. Keep the
[quality gates](2026-12-15-reconstruction-controls.md) unchanged.

[Stage replay](../../tools/agent-memory-bench/r4_stage_losses.py)
uses the saved native windows from the
[recomposition receipt](r4-routing-recomposition.receipt.json).
Freeze E5-small revision `614241f622f53c4eeff9890bdc4f31cfecc418b3`,
document and query matrices, suppressions, assignments, FF32, three
seeds, 64 cells/seed, 4,096 posting visits, 512 unique target, 1,024
cap and whole last posting. Keep the original route as the paired
control. Change **only** the cell-mean score (K1): FP32, TQ1+PQ8
dot or negative THQ interval cost. Neither fully compact two-stage
route is a K1-only substitution. The IVF surrogate changes topology,
not just the mean scorer. A common cap does not imply equal work.

For each actual pool, run direct FP32 and PQ cosine, then apply
**one** THQ128 ordering and compare FP32 and PQ cosine on those same
128 IDs. Resolve ties by lower ordinal. Native direct leaders are
checked for all arms; native shortlists and filtered leaders for the
FP32 R4 route. The other filtered arms are independent reconstruction
diagnostics, not native timing. Count disjoint losses of exhaustive
FP32 top-ten **IDs**, not grade changes. Each row partitions 14,010
ArguAna or 2,250 Cranfield slots. Last column is a separate control
(no THQ). No refusals on these four arms.

| Input | Route | Missed at route | Lost at THQ128 | Lost at PQ | Retained | Direct PQ |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| arg | IVF surrogate | 208 | 3 | 1988 | 11811 | 11811 |
| arg | R4 FP32 | 887 | 1 | 1312 | 11810 | 11810 |
| arg | R4 K1 TQ1+PQ8 | 905 | 1 | 1327 | 11777 | 11777 |
| arg | R4 K1 THQ | 912 | 1 | 1249 | 11848 | 11848 |
| cran | IVF surrogate | 5 | 7 | 395 | 1843 | 1845 |
| cran | R4 FP32 | 12 | 6 | 391 | 1841 | 1843 |
| cran | R4 K1 TQ1+PQ8 | 23 | 6 | 382 | 1839 | 1841 |
| cran | R4 K1 THQ | 16 | 6 | 388 | 1840 | 1841 |

ArguAna: FP32 R4 loses 679 more slots than the surrogate before the
filter (4.85 pp); K1 alone adds 18 or 25 losses (0.13 or 0.18 pp).
The surrogate also visits 1,132,604 postings vs 831,671, and loses
more to the last scorer. Do not equate nearly equal final overlap with
equal relevance: FP32 R4 nDCG@10 goes from .390467 to .389358 after
THQ128 + PQ, the surrogate from .394436 to .394072. The learned
route and final reconstruction need separate work. There is no
justification for raising the budget or changing a default.

[Exhaustive replay](../../tools/agent-memory-bench/r4_drift_full_pass.py)
starts from the 9,487-event prefix and audits all 128 further flushes.
Check persisted versions in reverse ordinal order independently of
the incremental map. At **each** snapshot score all 8,403 live FP32
vectors with binary64 reductions for the first 64 original ArguAna
queries; remove suppressed IDs before Top-10. Cross-check a stable
score sort of UID-ordered rows against explicit (score, UID) order.
This is visibility and ranking, not qrels for synthetic edits.

129 snapshots, 8,256 query/snapshot pairs and 69,370,127 eligible
scores. On the last snapshot rebuild FF32 from the latest versions
only. With the original route limits: 555/640 exact leaders retained,
534.609 candidates on average, 631 peak visits, 0/64 refusals. Match
the frozen report and preserve the physical ordinals of every top
ten, not just its aggregate recall. This is a read-only file replay;
neither rebuilding on a query nor automatically repairing a live index
is part of the proposal.

Reproduce with Python 3.11, NumPy, SciPy and threadpoolctl. Use the
same T, S, R, A, W and B as above. The numerical replay needs no
source text or labels; add `--with-qrels` to the two stage commands
only with the original development inputs for nDCG and the independent
exclusion check.

```text
python -B T/test_r4_matched_controls.py
python -B T/r4_stage_losses.py S A R cran
python -B T/r4_stage_losses.py S A R arg
python -B T/r4_drift_replay.py S R/training-1 R/edits-1 R/journal-8 A B/r4_screen W/long-2 25cb56de211864859813ee73aefb6574108a115c301a3de477b790d12984945a --full-pass R/routes-1/arg.routes
```

[Counts, input and ordering digests](r4-frozen-stage.receipt.json).
Hash little-endian uint32: for each request and each of pool, THQ128,
direct FP, direct PQ, filtered FP and filtered PQ append request index,
length and IDs. For the stream hash the ten physical leaders in snapshot
then query order; hash query index and ten physical leaders per accepted
final R4 request separately. Recheck all 24,576 non-delete codes using
the MinGW and MSVC encoders. Both agree on the live digest. Python
replay is shared, not two independent native retrieval implementations.

[Selection follow-up](2026-12-18-r4-selection.md): separate probing
from emission, verify the live routes at **every** cut, and test
representative reuse with the same candidate and visit ceilings.
