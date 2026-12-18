# Population evidence: what must be proved, and at what cost?

2026-12-18. Private, disabled research. **Do not integrate #843 or #844.**
This is an audit input, not a proposed change to the Product gate.

## What generated this requirement?

The [strict path and scope rules](2026-12-15-scoped-population.md)
require that a selected result not silently omit a changed or unindexed
active Chunk. A reader that sees a valid version of every **winner**
still cannot establish that the **unseen** part of the selected population
is complete. The [publication protocol](2026-10-24-mdbx-publication-coordinator-protocol.md)
addresses atomic, version-bound publication. The
[resource frontier](../root-resource-frontier-conformance.md) concerns
the source, not completeness of a score index.

**Coverage** is the obligation to show that the promised population is
accounted for at the selected version. The **Population Witness** here
implements one narrow form: compare independently derived active M0
Chunk roots for canonical and covering Original rows under one managed
read, with an incarnation, scope, origin, counts, contiguous sequences
and index generation. Authenticate selected paths and compare primary
bytes. A new search representation still needs its own row coverage,
source-to-ordinal binding and assessment of retrieval loss. Two equal
counts, a physical transaction ID or a pinned reader do not prove this.
Neither does a digest over a caller-supplied list.

MDBX supplies atomic commit/rollback for one writer transaction,
snapshot visibility and the selected durability policy. It cannot infer
who should have participated, whether the producer indexed all eligible
revisions, which external CAS bytes were authorized or whether a whole
database was restored. Assume cooperative covered writers, independent
bootstrap input, no forgery of proof and fence together, and a trusted
external high-water mark. No claim about exhaustive ANN, current access,
all owners, imported projections or history restored without a new
incarnation. Keep admission, authorization, CAS-before-K, budgets and
the strict Product census unchanged.

## Failure controls and alternatives

In `mdbx_population_test.cpp`, `population_first()` is a one-unit
**ordering counterexample**, not a new layout. It requires both
experimental flags. Bootstrap then stage: interrupted activation refuses
a pair. A certificate cannot cross an opening. A second-layer failure
leaves no first-layer edit. After a mutable edit and catch-up, a new
population stamp and an old compact code are individually readable on
one snapshot but fail the digest binding. Republishing the directory
can then invalidate the population fence. Neither order establishes a
joint protocol. The 1M result below measures the unchanged population
representation, not one million paired compact codes.

| Candidate | What it can establish | Counterexample or remaining obligation |
| --- | --- | --- |
| Counts and transactional metadata | Covered writes update metadata and rows together, or neither. | Replacing an unselected active unit in place preserved ID, revision, count and encoded size. The selected row still matched. |
| Generations and table epochs | Detect a change on the same live named table. Foreign commits can leave all relevant epochs unchanged. | Two fresh stores had the same counters but different content. Equal roots after an ABA also need a monotone sequence. |
| Current witness | Refuses lag, unknown commits, bad selected paths, old stamps and stale input. | False refusals across unrelated owners. Rebuilds and a duplicate covering payload are expensive. |
| Full independent audit | Enumerates and verifies actual input and persisted rows at a cut; catches an omitted or substituted row. | Linear work, stale immediately on a new untracked commit. Not authorization. |
| Combined model to test | Independent census on bootstrap or restore, transactionally maintained change evidence, per-owner fences, selective validation. | Needs owner closure, durable identity, gap handling, byte binding and comparisons inside the publishing writer. Not a qualified replacement. |

Private managed controls: initial (catalog, primary, proof, directory)
epochs were (21,14,21,17), unchanged after rollback and (22,14,21,17)
after a foreign write. A subsequent same-root directory refresh changed
only catalog and directory. A same-width replacement changed the primary
epoch; a later cooperative edit in the other scope could not heal the
gap. Stale input failed an independent census. An unselected damaged
compact leaf did not stop reading a different path but failed both direct
verification and full revalidation. A second valid history had the exact
initial epochs, scope count, incarnation, sequence and generation, yet
a different root. This is a counterexample to identifying content by
counters alone, not a physical rollback test.

## Storage at four cuts

MSVC Release, SYSTEM libmdbx 0.14.4, WRITEMAP with durable sync, 256 B
pages. Population `6714a004` plus directory `8649f4dd`, joined tree
`903fe450188faeb4f9893bbd25153a3863e9de94`, reviewed managed provider
tree `64f99970d3109967d44fe8dc32eb4ec5d7777e06` (not stock or #348).
Use closed copies of the same primary for both arms. Four of five
IDs belong to alpha, multiples of five to beta. Submit by ID (A), or
by scope digest then numeric ID (B). B is a closed-form permutation
for this fixture; real sorting, spill and coordination are **not**
included. Same normalized row SHA-256 per pair (omit only the global
publication snapshot, checked separately). Time includes the independent
census, staging and activation on a shared HDD. No speed claim.

| N | Logical KV B | Table page B A / B | File MiB before / A / B | Bootstrap s A / B |
| ---: | ---: | ---: | ---: | ---: |
| 1,000 | 592,011 | 1,136,128 / 931,328 | 16 / 16 / 16 | 2.34 / 2.76 |
| 10,000 | 5,657,138 | 10,893,568 / 8,843,264 | 16 / 32 / 16 | 15.97 / 10.55 |
| 100,000 | 56,564,893 | 108,428,032 / 87,943,424 | 80 / 192 / 176 | 128.93 / 99.92 |
| 1,000,000 | 568,364,896 | 1,083,788,544 / 878,983,936 | 784 / 1808 / 1616 | 1349.46 / 657.32 |

At 1M the table contained 418,466,688 B of covering KV, 149,897,764 B of
radix KV and 444 B of descriptors. There were 2,000,003 primary rows,
266,722 nodes, 1,086 staged batches. A/B leaf pages: 955,573 / 422,244;
branch pages: 477,810 / 211,121; overflow pages: **2,800,166 in both**.
The saving is physical packing, not less logical evidence. Candidate
experiment: retain explicit identity and envelope hash but look up payload
in primary. It must still derive coverage from actual persisted rows and
reject the substitution, missing-path and rollback cases. It cannot
silently replace the covering-scan contract.

External `mdbx_stat -nef -a` on closed copies cross-checked managed
table statistics. File length = (used + GC + unallocated backed) × 256;
GC includes retained pages. This is datafile length, not filesystem
clusters, virtual map size, resident RAM or the lock file.

| N | Used pages before / A / B | GC pages before / A / B | Unallocated backed before / A / B |
| ---: | ---: | ---: | ---: |
| 1,000 | 3087 / 7525 / 6725 | 195 / 11 / 11 | 62254 / 58000 / 58800 |
| 10,000 | 30527 / 73080 / 65071 | 425 / 20 / 19 | 34584 / 57972 / 446 |
| 100,000 | 316560 / 740107 / 660089 | 585 / 26 / 24 | 10535 / 46299 / 60783 |
| 1,000,000 | 3151250 / 7384799 / 6584781 | 743 / 30 / 30 | 59271 / 20739 / 34325 |

At 1M, GC reclaimable / retained: 726 / 17 before, 29 / 1 after
either order. For each of the eight arms, 257 scope probes cost three
lookups and 234 bytes **each**. The 257 point claims at 1M separately
charged 5,654 probes and 2,574,945 bytes.

## Maintenance versus repair

Same executable, uninitialized proof table versus bootstrapped A. These
are **not** feature-off production measurements. After one committed edit
and a clean process exit, the next process must refuse lag, advance one
event, fold and check currency. Then 64 distinct edits, identical final
primary SHA-256 per pair. Nearest ranks in ms; total is the per-edit sum
of mutation, advance and fold, not a sum of percentiles. Competing IO,
one recovery observation per size, p99 of 64 is the maximum.

| N | Empty p50 write | Active p50 write / advance / fold | Active total p50 / p95 / p99 | One-event replay after open |
| ---: | ---: | ---: | ---: | ---: |
| 1,000 | 1.30 | 3.95 / 3.46 / 2.41 | 16.47 / 92.30 / 736.97 | 39.61 |
| 10,000 | 1.81 | 11.62 / 13.28 / 9.55 | 59.02 / 451.30 / 777.97 | 9.03 |
| 100,000 | 23.43 | 31.62 / 35.63 / 13.25 | 113.87 / 815.79 / 1973.86 | 1259.76 |
| 1,000,000 | 40.41 | 33.33 / 47.13 / 24.11 | 117.56 / 207.89 / 610.88 | 7.95 |

At 1M the covered open itself took 535 ms. A separate offline primary
decode/hash pass in that process took 12.83 s; adding independent base-row
identity and payload comparison plus final digest took 26.32 s total.
This oracle knows the dense fixture, holds per-ID hashes, and does not
recompute all tree nodes. It is not a trusted restore or a rebuild.
An unknown-writer gap requires fresh bootstrap, not the one-event retry.

Recheck fault boundaries separately. Both switches on, joined code tree
`cd338487133385ec2b5b85d3ba02a58b04ef8a33` with directory `faafa76e`:
six population/directory CTests including process reopen on each of
MinGW and MSVC, plus the separately built `agent_memory_population_rollback`
failure/retry test on each. No relaxation of durability settings. See
[#844](https://github.com/LimiNode/agent-memory-cpp/pull/844) for refresh
starvation, warm reads and the distinction between observational checks
and publication. Detailed fixture drivers, provider recipe, receipts and
validators are in the private audit handoff, not production targets.
