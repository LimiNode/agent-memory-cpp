# Revisable knowledge: native serving and proof lifetime

2026-12-23. **Candidate, not product qualification.** This is the opt-in
C++17 revision profile, not Conversation Current, the PM1 arm called R1,
or general Product Search. It follows the [attribution correction](2026-12-22-attribution.md#correction-and-decision-2026-12-23).
Do not transfer the Python timing ratios. [Checksums by arm](2026-12-23-revision-native-v1.receipt.json)
bind the runner, library versions, controls and saved observations separately.

## Scope of a missing premise

**Further correction on [#864](https://github.com/LimiNode/agent-memory-cpp/commit/47523a284e8b585b5e74a1f52e02049e161a77aa).**
A missing premise for author A must not invalidate an unrelated result
for B or turn a third person's empty answer into HistoryUnavailable.
An installed consumer exposed this over-refusal on `e3fba1aa`: the full
scan and index disagreed. A separate case also failed with the index
when the missing premise belonged to a **different role on B's own
message**. The scan now identifies possible observations independently
of the reverse index before admission. Both paths still check rivals,
overrides and access. If the role decision itself is missing, its old
target may not be recoverable. Do not guess it.

[Scope receipt](2026-12-23-revision-scope-v1.receipt.json), tree
`029973bc1851e465ec598903804d2067157bcdd7`. Both installed dependency
profiles passed the independent graph and missing-role controls.
118 fixture executions per mode, not 118 independent stories. An
additional truth table for (A and B) or (C and D) varies retained,
journal-only, revision-only and denied premises, in both support orders:
62 sufficient, 352 incomplete, 98 otherwise unavailable, 512 in total.
Rebuild and both read paths preserve these outcomes and exact citations.

The following **native-scope** data use this tree with the pinned provider.
Same method as below: nearest-rank p50 / p95 in milliseconds, 30 trials,
except byte counts. The three full scans per cell are exploratory and
not a tail estimate. `edit` is the first transaction on a copied fixture,
not steady-state writing. Advice affects guest IO, not necessarily
physical media. These are **complete** views, not timings of the refusal.

### 1,024 messages, native-scope

| Observation | 1 match | 512 matches |
| --- | ---: | ---: |
| warm-current | 0.0143 / 0.0267 | 2.5962 / 2.9844 |
| warm-history | 2.1061 / 2.4390 | 4.5645 / 5.4483 |
| split | 2.8539 / 5.2194 | 3.2885 / 6.5554 |
| join | 2.7301 / 5.0598 | 3.4414 / 7.5855 |
| rebuild | 2.7952 / 3.5264 | 3.1973 / 3.6968 |
| edit | 9.9121 / 11.3715 | 11.6083 / 14.7559 |
| cleanup | 2.7543 / 4.5442 | 7.0409 / 11.9271 |
| reopen | 12.7786 / 13.9720 | 14.1566 / 16.5746 |
| first-current | 0.0309 / 0.0553 | 2.7176 / 3.1316 |
| process-open | 14.7880 / 16.3957 | 14.4131 / 15.9810 |
| process-first-current | 0.0348 / 0.0502 | 3.9109 / 4.8474 |
| process-first-history | 2.6635 / 3.0749 | 5.2685 / 5.9027 |
| process-total | 21.8234 / 24.1775 | 27.7066 / 30.6870 |
| advised-process-open | 18.8316 / 21.3419 | 19.1527 / 20.6851 |
| advised-process-first-current | 0.0369 / 0.0604 | 3.8567 / 4.6071 |
| advised-process-first-history | 2.6316 / 3.1097 | 5.4337 / 6.3023 |
| advised-process-total | 25.7331 / 28.8196 | 32.7155 / 34.5221 |
| process-read-bytes | 0 | 0 |
| advised-process-read-bytes | 610,304 | 741,376 |
| live-bytes | 482,375 | 490,551 |
| cleaned-live-bytes | 471,083 | 407,208 |
| allocated-bytes | 16,777,216 | 16,777,216 |

### 8,192 messages, native-scope

| Observation | 1 match | 4,096 matches |
| --- | ---: | ---: |
| warm-current | 0.0170 / 0.0353 | 29.8694 / 33.2844 |
| warm-history | 23.2765 / 26.8398 | 52.6654 / 60.3213 |
| split | 3.4119 / 6.2359 | 3.6797 / 8.0377 |
| join | 3.4695 / 6.6432 | 3.9859 / 7.6231 |
| rebuild | 33.2071 / 37.4674 | 32.4523 / 36.6369 |
| edit | 18.0785 / 38.1365 | 27.4593 / 34.2365 |
| cleanup | 3.1933 / 4.0946 | 46.2626 / 58.6519 |
| reopen | 67.7611 / 78.0221 | 67.4088 / 75.5065 |
| first-current | 0.0557 / 0.0916 | 29.4605 / 36.7735 |
| process-open | 75.9668 / 89.6477 | 78.7789 / 88.7913 |
| process-first-current | 0.0539 / 0.0779 | 36.4828 / 41.2042 |
| process-first-history | 26.8203 / 30.7870 | 56.6814 / 62.2117 |
| process-total | 119.8379 / 137.9960 | 187.9865 / 209.7845 |
| advised-process-open | 95.9178 / 107.1943 | 100.7260 / 109.8174 |
| advised-process-first-current | 0.0520 / 0.0866 | 36.9017 / 41.4571 |
| advised-process-first-history | 27.4082 / 32.6352 | 58.8984 / 64.9550 |
| advised-process-total | 139.5794 / 152.8100 | 214.2204 / 229.9792 |
| process-read-bytes | 0 | 0 |
| advised-process-read-bytes | 4,681,728 | 5,730,304 |
| live-bytes | 3,786,823 | 3,852,343 |
| cleaned-live-bytes | 3,775,531 | 3,263,656 |
| allocated-bytes | 16,777,216 | 16,777,216 |

### Paired role query control

Three runs at 8,192 / 1 suggested that a scan could beat rebuilding
**historical** postings. Test this separately with eight independent
alias links sharing one premise, one new long-lived profile per size.
Withdraw all eight links, then reinstate, close and reopen. Check
the exact authorized hits, order, references (old link revision 1,
current 3), lack of continuations, split and denied-premise controls.
One warm-up and 30 measured pairs per cell; rotate match counts, vary
time order and alternate which algorithm runs first within a cell.
Time one call including the page, excluding validation and destruction.
This is the same synthetic distribution family, not a held-out workload.

Below: historical p50 / p95 in ms, wins by the scan overall and by
execution order, median of paired scan minus postings in ms. A negative
difference favors scanning. No ties. See the receipt's `role-density/`
protocol, C++ consumer, `density/*.csv` and per-order summaries.

#### 1,024 messages, historical

| Matches | Postings | Scan | Scan faster | Scan first | Postings first | Paired difference |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 2.1210 / 2.2982 | 1.4820 / 1.6268 | 30/30 | 15/15 | 15/15 | -0.6280 |
| 1 | 2.0769 / 2.2652 | 1.7027 / 1.8988 | 30/30 | 15/15 | 15/15 | -0.4038 |
| 2 | 2.1084 / 2.3713 | 1.9357 / 2.2466 | 22/30 | 10/15 | 12/15 | -0.2039 |
| 4 | 2.1503 / 2.4738 | 2.3820 / 2.6502 | 3/30 | 2/15 | 1/15 | 0.2351 |
| 8 | 2.1085 / 2.7883 | 3.1604 / 3.7940 | 0/30 | 0/15 | 0/15 | 0.9674 |
| 16 | 2.1934 / 3.0979 | 4.8054 / 5.4183 | 0/30 | 0/15 | 0/15 | 2.5669 |
| 32 | 2.2465 / 4.1464 | 8.1290 / 11.9992 | 0/30 | 0/15 | 0/15 | 5.9119 |
| 64 | 2.6328 / 2.8088 | 14.1973 / 17.6409 | 0/30 | 0/15 | 0/15 | 11.6041 |

#### 8,192 messages, historical

| Matches | Postings | Scan | Scan faster | Scan first | Postings first | Paired difference |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 23.1472 / 28.0007 | 15.0555 / 18.6292 | 30/30 | 15/15 | 15/15 | -8.2210 |
| 1 | 22.5408 / 28.0172 | 17.0391 / 20.6283 | 30/30 | 15/15 | 15/15 | -5.5701 |
| 2 | 23.0287 / 27.7220 | 18.9065 / 24.3139 | 29/30 | 14/15 | 15/15 | -3.7816 |
| 4 | 22.4546 / 27.1524 | 22.3668 / 27.9946 | 17/30 | 11/15 | 6/15 | -0.1140 |
| 8 | 23.1768 / 26.7154 | 29.5994 / 34.1799 | 1/30 | 1/15 | 0/15 | 7.1166 |
| 16 | 23.2047 / 26.3540 | 45.2534 / 52.5344 | 0/30 | 0/15 | 0/15 | 22.1779 |
| 32 | 22.4716 / 26.3182 | 72.4875 / 77.7655 | 0/30 | 0/15 | 0/15 | 49.7881 |
| 64 | 23.5469 / 28.2142 | 129.8017 / 143.9858 | 0/30 | 0/15 | 0/15 | 105.5992 |

The scan won 120/120 historical pairs at zero or one match, but only
1/240 at eight or more. At four matches the sizes disagree; even the
order matters at 8,192 (11/15 vs 6/15). **Current** postings won all
480 paired comparisons. For example, at 8,192 / 1 their p50 / p95
was 0.0405 / 0.0604 ms vs 15.2302 / 18.2724 ms for a scan.
These are repeated observations on two profiles. The match count is
unknown before the query and is not a routing rule. Do not select
an adaptive threshold on these results.

At 8,192 / 4,096 the `native-scope` versioned reference took a median
25,965 ms to re-check every candidate separately, including the same
shared proof. The 0.035 ms ID-only copy did not perform that work.
Neither represents an equivalent optimized versioned index. See the
earlier matched **cohort** control below for why this distinction matters.

## Lost historical support

**Correction after #861.** At cut 4 two exclusive claims supported by
different premises made a city disputed. After a later change demoted
one premise stored under Journal or RevisionOnly, reading cut 4 incorrectly
returned the second city as supported. Index and full scan made **the
same mistake**. A separate installed consumer checked both short modes
before and after rebuild and again in a new process. It returned exit 1
on `a069a303` and 0 on [#864](https://github.com/LimiNode/agent-memory-cpp/tree/e3fba1aa20acab3bb704a4cf569d258062d091a0)
with either provider. Given the same rights, a missing premise or rival
must not resolve a dispute. Return HistoryUnavailable without a partial
page or citation when the answer depends on it. A complete independent
proof still works; an inaccessible conjunction is not a gap signal.

[Follow-up receipt](2026-12-23-revision-history-v1.receipt.json) for
`native-gap`, tree `46bda5c6`: 114 fixture executions, both installed
provider checks, the same independent graph oracle, no layout change.
The oracle covers its authorized graph, not these two modes of lost
history. The sparse and dense synthetic benchmark still measures a
complete historical graph, not the cost of the new refusal. No 8,192
measurement for this correction. Source, earlier results and limitations
below remain scoped to their original trees.

## Question and prediction

Do we have to persist every inverse-index version to answer an authorized
question about the past? An ordinary rebuildable current index should avoid
most unrelated work for a rare author. Historical reads should pay to obtain
the requested view, not replay history on **every current read**. Conversely,
if historical reads are frequent, the cost of constructing their transient
postings could justify a specialized versioned representation. All variants
must still obtain the same ordered observations and honor current grants.

## Versions and controls

The base is `1682c0be`, mdbx-containers `b28ce3a9`, libmdbx v0.14.4
`a032e40c`. Sync off. No gitlink changes. The
[runner](https://github.com/LimiNode/agent-memory-cpp/tree/3d8598b50e7cd2114de55a1f3ea244c596c8349c/tools/revision-bench)
is byte-identical across the tested product revisions. **Directory names are
historical labels, not release status.**

| Arm | Library tree | Use |
| --- | --- | --- |
| native-final, native-scale | `34c63d05` | First installed #860, 94 fixture executions. Timings only for its simple graph. |
| native-b2a | `9a983271` | Same initial profile over an isolated #839 adaptation using prospective B2a tree `ae21fe9d` via a build override. Not acceptance of that upstream. |
| native-proof, first-edit, cohort | `eb468c0e` | #860 at `424045a1`; MSVC and tied proof fixes, 96 fixture executions. |
| native-edge | `b989917f` | Follow-up `a069a303` with proof depth and system transition controls, 104 fixture executions. |
| native-gap | `46bda5c6` | Historical dispute correction on #864, 114 fixture executions. |
| native-scope, density | `029973bc` | Scoped role filtering on #864, 118 fixture executions; paired density control on the same installed build. |

The first Windows SDK compilation failed because of a `small` macro;
the internal reader was renamed without changing any value bytes.
A diamond then exposed different citations at the same distance. The
new tie-break walks from the requested party in ascending local link ID
order. A separate installed C++17 control uses Boolean closure for
membership and Floyd–Warshall distances for shortest paths. Across
writer and fresh reader: 176 writes, 12,240 ordered result comparisons,
39,576 full proof paths and 936 contexts with 8,814 citations. It checks
**evidence**, not just document IDs. Repeated on both dependency profiles,
not an oracle for every semantic role.

The later boundary check contradicted two assumptions even on #860.
It accepted a 129th proof level that the reader could not use; after
deleting one support, an independent proof correctly survived but the
new revision was attributed to the old decision writer. The follow-up
rejects paths over 128 **including the proposed row** and distinguishes
a system-only proof reduction at a known cut from an authored edit.
Never substitute a zero timestamp for the absence of an edit clock.

## Method

WSL2 Linux 6.18.33.2 x86-64, GCC 15.2 Release, ext4 guest on a Xeon
E5-2696 v3 host. One long-lived context per attachment. Each fixture has
N synthetic messages, one accepted author each, an independent premise
and a single equivalence link: 2N+2 records. One shared premise supports
F=1 or N/2 attributions and the link. Verify **the entire ordered answer**
for both joined and split states and a denied evidence control. All
edits use synchronous individual commits. A correction touches F+2
records in the dependency closure; erasure removes F+1 dependent heads.
A split edits one link, invalidating a result for F messages; it is not F
persisted rewrites. The counters do not measure IOs.

All times are wall milliseconds, p50 / p95 by nearest rank on 30 trials
of each operation unless explicitly indicated. No invented tail estimate
from one or three samples. Shared host, no tuning for this task. The
additional 8,192-message **native-scale** series overlapped local builds.
In the matched **cohort** control some builds overlapped fixture creation;
the timing phase followed setup. These are synthetic controls, not SLAs.

## Serving measurements

The following three panels belong to **different trees**. Do not compare
their ratios as an isolated scale experiment. Byte rows are counts,
not timings. Live bytes count logical keys and values; allocation is
guest file blocks, not the space recoverable by deleting an item.
Reopen is in the same process, process-open starts with a new one.
First history follows first current. Process totals include startup
and both queries. Advised rows request file-local eviction of a closed
fixture with POSIX_FADV_DONTNEED after fsync; the guest read counter
confirms extra IO but **not** eviction from Windows or physical media.

### 1,024 messages, native-gap (after the history correction)

| Observation | 1 match | 512 matches |
| --- | ---: | ---: |
| warm-current | 0.0148 / 0.0297 | 3.3878 / 3.6781 |
| warm-history | 1.9836 / 2.3615 | 5.1680 / 5.7411 |
| split | 2.8100 / 4.9531 | 3.5543 / 12.8776 |
| join | 2.6973 / 4.7457 | 3.7816 / 8.8149 |
| rebuild | 2.6167 / 3.1108 | 3.1667 / 3.7755 |
| edit | 11.5115 / 20.0871 | 12.1224 / 16.5042 |
| cleanup | 2.9667 / 4.4174 | 7.5346 / 11.2784 |
| reopen | 12.1383 / 16.6667 | 12.9351 / 21.6999 |
| first-current | 0.0297 / 0.0554 | 3.4660 / 3.9213 |
| process-open | 14.1787 / 16.2393 | 14.8254 / 17.4414 |
| process-first-current | 0.0317 / 0.0401 | 4.6924 / 5.4900 |
| process-first-history | 2.5743 / 3.0506 | 6.3788 / 7.6876 |
| process-total | 20.9870 / 23.1603 | 30.8758 / 36.1681 |
| advised-process-open | 18.7441 / 20.6335 | 19.6558 / 23.8545 |
| advised-process-first-current | 0.0346 / 0.0866 | 4.7459 / 5.0335 |
| advised-process-first-history | 2.4594 / 2.8729 | 6.5250 / 8.4509 |
| advised-process-total | 25.3632 / 27.5748 | 36.2990 / 41.9027 |
| process-read-bytes | 0 | 0 |
| advised-process-read-bytes | 610,304 | 741,376 |
| live-bytes | 482,375 | 490,551 |
| cleaned-live-bytes | 471,083 | 407,208 |
| allocated-bytes | 16,777,216 | 16,777,216 |

### 1,024 messages, native-edge

| Observation | 1 match | 512 matches |
| --- | ---: | ---: |
| warm-current | 0.0161 / 0.0213 | 3.1495 / 3.8582 |
| warm-history | 2.1332 / 2.3678 | 5.2166 / 5.7819 |
| split | 3.3934 / 58.8851 | 3.0238 / 5.2295 |
| join | 3.3357 / 56.2824 | 3.0663 / 4.6167 |
| rebuild | 3.0176 / 3.7663 | 2.9334 / 3.5948 |
| edit | 113.7485 / 126.1386 | 11.8201 / 15.9746 |
| cleanup | 3.4929 / 4.5101 | 6.4952 / 7.1730 |
| reopen | 13.4383 / 70.0109 | 12.5706 / 14.4210 |
| first-current | 0.0363 / 0.0693 | 3.4036 / 3.9193 |
| process-open | 14.7726 / 70.6643 | 14.7530 / 16.1869 |
| process-first-current | 0.0346 / 0.0786 | 4.5942 / 5.6082 |
| process-first-history | 2.6094 / 3.3758 | 6.2362 / 6.9044 |
| process-total | 21.4429 / 77.1961 | 30.7851 / 33.6283 |
| advised-process-open | 18.8640 / 74.8995 | 20.5478 / 22.3488 |
| advised-process-first-current | 0.0382 / 0.1017 | 4.6809 / 7.3307 |
| advised-process-first-history | 2.6427 / 3.4046 | 6.5413 / 7.3660 |
| advised-process-total | 25.7935 / 82.2795 | 36.8524 / 40.8712 |
| process-read-bytes | 0 | 0 |
| advised-process-read-bytes | 610,304 | 741,376 |
| live-bytes | 482,375 | 490,551 |
| cleaned-live-bytes | 471,083 | 407,208 |
| allocated-bytes | 16,777,216 | 16,777,216 |

### 8,192 messages, earlier native-scale

| Observation | 1 match | 4,096 matches |
| --- | ---: | ---: |
| warm-current | 0.0185 / 0.0458 | 35.0079 / 48.9765 |
| warm-history | 25.3538 / 27.6745 | 58.7570 / 67.7700 |
| split | 28.4230 / 141.4472 | 27.9971 / 94.2522 |
| join | 57.2697 / 85.8306 | 46.4332 / 525.3130 |
| rebuild | 33.5332 / 37.3741 | 33.6855 / 38.8653 |
| edit | 239.7610 / 554.9024 | 280.6110 / 537.0054 |
| cleanup | 6.7317 / 75.0821 | 172.5733 / 394.9999 |
| reopen | 118.6439 / 236.4944 | 124.0147 / 254.5392 |
| first-current | 0.0618 / 0.0836 | 35.7605 / 59.0243 |
| process-open | 132.6309 / 199.4595 | 136.1955 / 215.3084 |
| process-first-current | 0.0582 / 0.0964 | 43.4253 / 61.1049 |
| process-first-history | 29.7066 / 32.7556 | 66.7973 / 81.8873 |
| process-total | 178.8678 / 246.0261 | 264.1015 / 369.5251 |
| advised-process-open | 166.1945 / 184.2993 | 158.6420 / 333.0651 |
| advised-process-first-current | 0.0568 / 0.0807 | 42.5020 / 63.7477 |
| advised-process-first-history | 30.2747 / 38.1978 | 68.2488 / 83.5236 |
| advised-process-total | 212.8452 / 247.9536 | 299.7926 / 499.3043 |
| process-read-bytes | 0 | 0 |
| advised-process-read-bytes | 4,681,728 | 5,730,304 |
| live-bytes | 3,786,823 | 3,852,343 |
| cleaned-live-bytes | 3,775,531 | 3,263,656 |
| allocated-bytes | 16,777,216 | 16,777,216 |

The full scan is sampled only three times on native-edge and once on
native-scale. The small-run edit inversion (3 records taking longer
than 514) warrants a matched warm-write control, not a conclusion that
the cost falls with fanout. See the first-write experiment below.

## Why versioned readmission looked so expensive

The control retains both full joined and split ID postings at every
sample. It is an upper-cost **snapshot strategy**, not a claim about all
persistent data structures. Copying candidate IDs does not produce an
authorized answer. The first implementation re-read the exact same
historical equivalence edge for each member. Checking a historical
edge directly examines candidate incidents without the per-query
historical postings used by ordinary search.

Intervention on `eb468c0e`, isolated installed control in
`readmit-probe/` of the review bundle. Fix the reader, cut and ordering.
Rotate five timed arms. Re-read the shared edge once per 32 entries or
once for the **whole request**, never across requests. Still admit every
source and claim. Also scan authorized roles once and resolve the sources
instead of nesting a lookup of all decisions in a loop over messages.
Check withdrawal, hidden premise, hidden link and one hidden source.
For this synthetic graph only, the resulting ordered IDs coincide. No
generalized join, historical rights cache or full-hydration speedup is
claimed. The single-edge and grouped timings are separate measurements.

| N / matches | One edge | Original per item* | Every 32 | Once per request | Ordinary history | Role pass |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1,024 / 1 | 0.505 / 0.614 | 0.462 | 0.480 / 0.647 | 0.487 / 0.648 | 2.181 / 2.477 | 6.699 / 7.388 |
| 1,024 / 512 | 0.486 / 0.605 | 255.395 | 10.997 / 11.953 | 3.664 / 4.015 | 5.592 / 6.209 | 8.185 / 9.496 |
| 8,192 / 4,096 | 4.635 / 6.482 | 18,301.357 | 590.442 / 750.851 | 32.506 / 35.309 | 56.843 / 65.589 | 85.045 / 92.732 |

\* Median of three trials only, not a p95. The other cells are median /
p95. At 4,096 matches, 4,096 × 4.635 ms is approximately 19.0 s. The
18.3 s observed median, the intermediate result in batches of 32 and
the negligible effect at one match support this explanation: much of
the earlier penalty was repeated validation, not versioning itself.

The corrected control may win on repeated queries at one historical
cut, but has already paid to produce the postings. At N=1,024 and
F=512 the separate snapshot measurements on this tree took a median
7.099 ms for a joined materialization, 5.903 ms for a split one. After
30 join/split pairs the raw vector elements alone cost 3,686,400 bytes
vs 73,728 for one comparable joined set, excluding keys, allocator and
indexes. This is **not** the size of the real current in-memory index
and **not** an MDBX file size. No historical inverse index is written
by the library. A persistent delta index need not have this multiplier.

The slow nested full scan is a correctness arm, **not** the best
possible alternative. The role pass (85.045 ms at 8,192 / 4,096) also
fetches the authorized source for each matched claim. Using the full
scan alone as a performance baseline would grossly overstate the
index advantage.

## The first-write confound

The original `edit` sample is the first synchronous transaction on a
copy of a closed fixture. Copy time is excluded, dirty pages are not.
Paired control on `eb468c0e`, 30 copies of each kind per fanout.
Alternate copy order; compare a regular copy, a copy with file-local
fsync, the next edit, and 30 consecutive edits on an open attachment.
Verify actual values and loss of admission after every edit.

| Matches | First on copy | Second | Synced first alone | fsync + first | Long-lived | Memory |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 15.56 / 144.88 | 3.97 / 56.04 | 4.45 / 51.62 | 17.63 / 197.13 | 5.72 / 60.60 | 0.010 / 0.041 |
| 512 | 101.46 / 136.93 | 4.93 / 68.96 | 46.68 / 67.89 | 147.73 / 219.30 | 5.49 / 70.51 | 0.298 / 0.376 |

The ordinary first edit was slower than both its own second edit and
the matched first edit after fsync on all 60 pairs. Accounting for the
fsync itself removes that apparent benefit. Later edits extend history
and do not invalidate a previously valid response a second time. This
is a diagnostic control, not a pure measurement of storage latency or
a reason to weaken commit semantics.

## Recommendation

Keep the rebuildable **current** reverse index and request-local historical
postings in this draft. Account separately for the linear opening cost
and retained-row rewrites; keep attachments open. The next question is the
measured historical query-to-change ratio and breadth of joins in the
application, not whether an ID array can be copied quickly. If past-cut
queries dominate, compare an incremental versioned posting strategy to
this control with equivalent proof checks, including access changes and
cleanup. No cross-query cache, additional graph store, new replication
metadata or general search activation is justified by these data.

**Not measured:** host-independent cold media, sustained mixed writers and
readers, production payload distributions, power failures, external CAS
deletion, backup-owner erasure or end-to-end ADELIA quality. Recovery from
a declared restore requires host reconciliation. These timings do not
qualify ordinary Product Search, Conversation Current or release.
