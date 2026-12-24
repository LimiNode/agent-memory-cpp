# Current: selected roots and open-instance qualification

Date: 2026-12-24. Decision: **review #870 for bounded output, continue
qualification of F for selected work, no production activation**. The
[original plan](2026-11-24-conversation-durable-current-plan.md) (#699)
remains a separate acceptance criterion. No changes to its limits.

## Which implementation?

All rows start from main `1682c0be6d183244401bb4eb4c32e19796cb8b0d`.
C++17, GCC 15.2 MinGW, Ninja Release, Windows, Xeon E5-2696 v3, libmdbx
0.14.4 (`a032e40c`). No changes to the production dependency pair.

| Experiment | Commit / tree | Meaning |
|---|---|---|
| [#870](2026-12-24-pm1-current-qualification.md) | `a61b0e06` / `6b294ccf` | Select output in one Current snapshot. Pinned containers `b28ce3a9`. Cold history still folded. |
| [#894](https://github.com/LimiNode/agent-memory-cpp/pull/894) | `d2051039` / `d5b5d9a6` | Standalone C++17 driver for the public fold above, not the private projection. |
| Early point control | `83abaa488fa745a38de7f5a689dcf6555f84c02e` / `b0ab502b8879478cad794c3afd76726ab135dea0` | Global generation. Not the final C1+. |
| F with selected roots | `7c7afc9b47f6545f2705af18e179f7d71dca0387` / `fc3a52782b54c40946515554cde2179577f9b955` | Local conversation generation, explicit progress/stop, both directions, separately versioned latest refs, strict historical oracle. |
| Generation placement | `215955c586ad4b566ed918da26082452bfdc4c3b` / `2f1968bd20bd08d471161a85ccad47c903b2c448` | Physical split of revision/generation records. Not the alternate latest-ref placement in the point screen. |

The last three are local qualification trees only, with the managed port
and a source override to [containers #361](https://github.com/LimiNode/mdbx-containers/pull/361)
`a3a3a469c4b318e3dcb6e31f937d92746bcbe0d6`. The point API was brought
forward onto the recovered 20 December F behavior; these are not the
P4-4 fold or the earlier latest-reference prototypes. F passed 5 focused
tests within 140/140 Release CTests. For two roots among 16,384 originals
the functional control decoded two vs 16,385 events with the extra restore
in the strict oracle. Counts are not latency.

## Small-message screen: actual first and last roots

The dated review package's `current-final/screen.py` checks 57,593 rows
in 895 groups: 64/65/341/342/512/1024/2048/4096, two conversations,
five configurations. Disk-backed NTFS D:, OS cache uncontrolled. Unless
noted, nearest-rank p95 of 30 samples, milliseconds. The following
2048-root results are separate calls, **not** additive quantiles.

| Call | #870 uncached | #870 optional 16 MiB | F without application cache |
|---|---:|---:|---:|
| Open environment only | 65.4690 | 56.3236 | 109.9153 |
| First pair, instance already open | 13.6634 | 13.5440 | 0.1689 |
| Repeat before a complete fold | 12.1043 | 12.3013 | 0.0741 |
| Pair after a complete fold | 12.3857 | 0.0366 | 0.0800 |
| First ordinary page of 32 after fold | 15.3584 | 0.0648 | 0.4448 |
| Next ordinary page | 15.2628 | 0.0653 | 0.4024 |
| First reverse page | not available | not available | 0.4247 |
| Pair after switching away and back | 12.3182 | 12.0811 | 0.0657 |

A first pair visited 2048 events / 4098 physical rows on #870 versus
2 / 8 on F. At 4096 the untouched episode allowance (64 results,
512 KiB output, 2048 visits, 8 MiB decoded) refused the cold #870 pair
with no prefix. A separately completed, cached fold could serve it. F
took 0.1620 ms p95 without needing such a fold. The early global control
also passed this test; the discriminating case is the next page after
an append **elsewhere**. With 32 visits it refused in 240/240 attempts,
as did the uncached fold. Both F placements continued at the pinned
conversation generation in 240/240 each.

## Lifecycle comparison on the same binary

The long driver in `current-final/long` uses #699's authored generator and
full-field oracle. It runs strict fold, optional 16 MiB instance cache
and F using **one F executable**, not separate #870 and F binaries. Cold
means a new process on existing data, not a cold disk. Per variant: 30
fresh processes per action, 10 warm-up traversals then 100 traversals,
32 messages per page. The full sequence is the sum of timed calls,
excluding validation. 498 processes and 527 metric groups checked.
Here edit8 means eight subsequent **source edits per original**;
it is not a collateral correction.

| Origins, edits, mode | First call p95 | Open + attach + first p95 | Warm page p95 / p99 | Full forward p95 | Full reverse p95 |
|---|---:|---:|---:|---:|---:|
| 2048, 0, strict | 26.229 | 105.369 | 19.882 / 21.950 | 1217.738 | — |
| 2048, 0, cached | 24.791 | 73.752 | 0.100 / 0.122 | 5.194 | — |
| 2048, 0, F | 0.796 | 45.596 | 0.416 / 0.532 | 24.510 | 26.795 |
| 2048, 8, strict | 220.090 | 279.244 | 172.998 / 188.316 | 10773.867 | — |
| 2048, 8, cached | 224.539 | 277.619 | 0.076 / 0.115 | 3.906 | — |
| 2048, 8, F | 3.916 | **215.126** | 2.834 / 3.486 | 169.290 | 163.489 |
| 128, 64, F | 21.453 | 92.538 | 17.088 / 18.589 | 67.596 | 71.266 |
| 32768, 0, F | 0.764 | 90.981 | 0.443 / 0.702 | 405.065 | 391.161 |

On edit8 F decodes 288 events for 32 messages and 18 for a pair. Strict
and cold cache both refuse the selected pair at 2048 visits; do not rank
their refusal latencies as successful calls. F takes 0.581 ms for the
first pair on the open instance. At edit64 the pair costs 130 visits.
Work follows selected chains, not a constant and not unconditionally
bounded by the size of the selected output alone.

## Concurrent change and history

Two readers, one writer, 2048 × edit8, separate fixture on E:. The
`current-final/concurrent` run verified 726 selected pairs in three
states (304/294/128), 544 intersecting read/write call intervals, none
containing a whole write. The p95 times were 0.3217 ms for selected pairs,
0.9887 ms for the correction and 175.6484 ms for history. No inference
of fairness or scheduler guarantees.

In both directions, 64 continuations after a same-stream correction
exhausted 320 visits **without a page or new token**. Retrying the
**original input token** with adequate allowance recovered the pinned
generation 64/64 times and still visited 18,432 events. Do not retry
without that token: a fresh read is allowed to see the new generation.
A retained, completed cache can temporarily serve an old pin; after
eviction it is not a historical serving strategy. No new public format.

## Placement

Four balanced pairs, four conversations, 2048 roots each, three
subsequent corrections per root. The `current-final/layout` run made
262,144 synchronous writes in total. After reopen the split used 6730 vs
6573 journal pages (+2.39%), 8636 vs 8479 pages across named tables,
34 MiB files in both modes. Physical placement is distinct from generation
semantics. No evidence here to change the canonical layout. One pair
overlapped other functional I/O; no timing recommendation.

## Keep the two decisions separate

* **Preferred lifecycle:** reuse a long-lived `MdbxStorageContext`,
  keep strict history for audit, and report open, attach, first call,
  repeat, switched conversation, pinned retry and traversal separately.
  A completed cache is fastest on a repeated stable sequence here; it
  does not solve first access. No mandatory Current cache.
* **#699 remains open.** F met the 2048 warm-page 20/50 ms p95/p99
  observations and the 2× full-traversal comparison to strict in these
  two series, but missed the 100 ms open + first target on edit8
  (environment p95 211.508 ms). At 32768, repeated pages used at most
  100 rows and 10,272 decoded bytes and the observed warm p95 was below
  50 ms. Peak working set was 89.68 MiB, including mapped data; the
  82.49 MiB peak delta is **not** a measurement above mapped input.
  No 64 MiB attribution pass. File length and process transfers do
  not prove the 2× live-byte or 3× written-byte limits.
* In the primary edit8 run p95 for 18,432 synchronous admissions was
  20.6412 ms F vs 16.2342 ms strict (+27.15%); edits alone 21.7429 vs
  17.3871 (+25.05%). This crosses the 25% owner-review threshold.
  The dated **follow-up**, not a replacement, used the same executable
  and four independent pairs in AB/BA/BA/AB order. F vs strict p95:
  −3.08%, +14.54%, +11.00%, +2.30%; median +6.65%, 0/4 above 25%.
  Across 480 fresh processes (30 per action per database) edit8 F
  open + first page p95 was 74.023–81.454 ms; first call alone
  3.552–3.780 ms. The large open cost and >25% write delta did not
  repeat in these pairs. Host variance is plausible, not a proven cause.
  Keep the original miss visible; do not promote a favorable rerun.
* **HOLD** pending owner review, attributable memory and write costs,
  additional frontiers and workload qualification on the accepted base.
  No claim of historical random access, migration, production Current,
  Product Search, or release approval.
