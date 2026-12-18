# Small-corpus R4: what is lost, and when?

Part of the [matched research protocol](2026-12-15-reconstruction-controls.md).
This is a diagnostic on already-seen queries, not a promotion or a
generalization claim. In the 8-bit ArguAna control, **more document anchors
did not fix retrieval**. Spherical partitioning preserved more neighbors
even with a hard read cap. The cost of duplication changes the size of
its lead. This is the three-stream surrogate, not prototype PR-IVF.

## Method and results

Use the original 1,400 Cranfield and 8,674 ArguAna vectors, 225 and 1,401
queries respectively. The 8-bit screen keeps three training seeds and
all other recipe settings fixed, changes document pseudo-query spacing
(16/4/1), and includes spherical 256-cell assignment. Coarse: dot against
mean of up to 16, select up to 64 cells per stream. Fine: max dot over up
to 32 representatives (no K1 compression). Merge streams stably, expand
whole postings, suppress self IDs where required, deduplicate. FP32 corpus
and query coordinates, independent dot in FP64 for the full top-10 teacher.
Dense score matrices here are an offline simulation, not latency evidence.

| Corpus / spacing | Occupied per seed | Cell range | CV | Within cosine | Seed ARI | Mean / max abs bit correlation |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| ArguAna 16 | 256/256/256 | 8–95 | .401 | .82163 | .02862 | .021/.084 |
| ArguAna 4 | 256/256/256 | 8–89 | .375 | .82168 | .02737 | .018/.090 |
| ArguAna 1 | 256/256/256 | 7–107 | .370 | .82114 | .02744 | .018/.058 |
| ArguAna spherical | 256/256/256 | 1–133 | .633 | .85058 | .39105 | — |
| Cranfield 16 | 251/256/255 | 1–20 | .518 | .85506 | .01102 | .029/.086 |
| Cranfield 4 | 254/256/251 | 1–16 | .477 | .85507 | .01081 | .023/.083 |
| Cranfield 1 | 253/256/253 | 1–17 | .494 | .85454 | .00941 | .029/.109 |
| Cranfield spherical | 256/256/256 | 1–28 | .779 | .88691 | .21600 | — |

CV is population standard deviation over occupied sizes divided by mean.
Within-cell cosine uses unordered distinct document pairs weighted by
pair count (the corpus inputs are normalized). ARI is adjusted Rand index
averaged across the three seed pairs. Average seed statistics except
for extrema. Small pairwise bit correlations did not imply semantic
cohesion. Here the more uneven spherical cells have larger within-pair
similarity but disagree less between seeds, causing more duplicate reads.

Fraction of the teacher ten present after **whole** posting expansion.
An asterisk means **zero** queries reached that target; numbers show the
exhausted union only. Unmarked targets were reached for every query.

| Corpus / spacing | 128 | 256 | 512 | 1024 | 2048 | 5000 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| ArguAna 16 | .4238 | .6772 | .9367 | .9704 | .9764 | .9792 \* |
| ArguAna 4 | .4248 | .6787 | .9338 | .9705 | .9756 | .9782 \* |
| ArguAna 1 | .4079 | .6585 | .9261 | .9702 | .9758 | .9781 \* |
| ArguAna spherical | .8450 | .9420 | .9852 | .9911 | .9949 | .9965 \* |
| Cranfield 16 | .9524 | .9947 | .9947 | .9947 \* | .9947 \* | .9947 \* |
| Cranfield 4 | .9556 | .9916 | .9916 | .9916 \* | .9916 \* | .9916 \* |
| Cranfield 1 | .9560 | .9907 | .9907 | .9907 \* | .9907 \* | .9907 \* |
| Cranfield spherical | .9733 | .9978 | .9978 | .9978 \* | .9978 \* | .9978 \* |

At nominal target 5000 only 3828/3896/3888/3412 unique IDs were emitted
on average on ArguAna and 638/652/644/618 on Cranfield. These also give
the coarse reach ceiling. At target 512, original learned ArguAna loses
2.08 percentage points before fine ordering, another 4.25 to the posting
cut. The spherical surrogate loses 0.35 and 1.13 points. This test cannot
attribute any of those losses to a compressed coarse representation.

## Equal reads, separate cost counters

Post-hoc: count every repeated and suppressed ID against 512 raw
postings, even when stopping **inside** a cell. In the complete-cell
alternative stop before crossing the same cap. Matched route inputs;
the control recomputed all eight original sweeps unchanged.

| ArguAna | Fine dots | Actual visits for 512 unique | Unique at 512 reads | Recall at 512 reads | Whole cells only |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16 | 5095 | 593.6 | 460.7 | .9002 | .8899 |
| 4 | 5207 | 593.6 | 459.9 | .8964 | .8856 |
| 1 | 5212 | 591.7 | 461.5 | .8879 | .8767 |
| Spherical | 4773 | 808.4 | 341.2 | .9697 | .9672 |
Cranfield at 512 reads already reaches the coarse ceiling in all four
arms. ArguAna has **more** duplicates with the surrogate; equalizing
raw visits does not remove its advantage on these short budgets. The
surrogate spends fewer fine dots on ArguAna but more on Cranfield.
Neither corpus establishes a universal routing choice. Recreating the
snapshot's topology from more pseudo-queries was not sufficient.

## Reproduction

Use a fresh output directory (WORK) and the frozen collection and
training inputs cited by the [R4 protocol](2026-12-15-reconstruction-controls.md).
SOURCE contains the pinned corpus vectors and metadata; PREVIOUS is
the #829 `training-1` directory, not the parent workspace. Use Python
3.11 in the benchmark environment, four numeric threads. The training
invocation only reads documents; run the second step separately.

```text
python -B tools/agent-memory-bench/r4_anchor_sensitivity.py SOURCE PREVIOUS WORK --train-only
python -B tools/agent-memory-bench/r4_anchor_sensitivity.py SOURCE PREVIOUS WORK
```

Check `geometry-work.json` against the [captured summary](r4-anchor-work.receipt.json).
Use the recorded assignment digests for identity, not just occupied
counts. Results apply only to the same input IDs, orders and numeric
recipes. No automatic split, reassignment, or independent acceptance.
