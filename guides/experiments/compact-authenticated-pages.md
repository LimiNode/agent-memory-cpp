# Paged membership for reusable compact blocks

2026-12-14, isolated experiment on 5f868beba8dcfcced86146e4b04d7dcfc42e71b0.
Question: can sparse reads and a point change avoid the full digest vector
without dropping publication completeness? Expected a small fanout to save
bytes on spread ordinals, not necessarily on a scan.

## What was measured

[Source](../../tools/compact-generation-probe/main.cpp) uses standalone
C++17, project SHA-256 and real libmdbx fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f.
MinGW GCC 15.2 Release, Windows, Xeon E5-2696 v3, shared machine.

```powershell
git submodule update --init external/libmdbx
cmake -S tools/compact-generation-probe -B .build/probe -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build .build/probe
ctest --test-dir .build/probe --output-on-failure
.build/probe/compact_generation_probe.exe 1m .artifacts/compact-proof-1m-v2
python tools/compact-generation-probe/audit.py .artifacts/compact-proof-1m-v2
```

The parent must exist; use a fresh output directory. Commands above
refer to the initial run. See the receipt for v3–v5. Smoke: replace 1m
with smoke (8192 live slots). No user database argument. Each run removes
only its own scratch database. The original retained local 1M measurements.csv
SHA-256 is `42175b3782f42e84907fa477656371c855e6154a0c7c9a306f3c764c6bd366da`.
The [auditor](../../tools/compact-generation-probe/audit.py) recomputes
page extents, logical bytes, operation counts and sample coverage from
saved ordinal traces, checks equal readback checksums across layouts and
prints trace hashes. Times are not reproducible hashes.

One million live synthetic rows plus one reserved tombstone. Two independent
layers (96 and 64 bytes + 1 state byte each); no inference, relevance or
routing claims. Same sorted trace per arm, one sample per equal ordinal
stratum or centered contiguous window. Read values only, including 96-byte
selector, excluding key bytes, stats calls and B-tree internals. Batched
proofs share ancestors by range. Values below: **metadata bytes** per
two-layer query (payload 20,736 / 810,000 / 162,000,000 respectively).

| Fanout | Spread 128 | Local 128 | Spread 5000 | Local 5000 | Scan | File after stage (B) |
|---:|---:|---:|---:|---:|---:|---:|
| flat |72000168|72000168|72000168|72000168|72000168|327155712|
|8|312864|13632|6995904|415104|82286016|380633088|
|32|662496|16152|13801272|382488|74322744|348127232|
|128|1746384|32208|43287936|382416|72567168|416284672|
|512|4859664|74112|72141144|442752|72141144|361758720|

The flat arm is the #805 **shape**, not its wire format. The existing
32-byte digest list would itself need 32,000,000 bytes for a million
single-layer rows, beyond its 4096-record limit. Here each edge is
36 bytes including a 4-byte immutable physical epoch, even in the flat
control. At fanout 8 individual spread proofs cost 476880 / 18623112
metadata bytes for 128 / 5000; at 32 they cost 1168368 / 45625488.
A full scan shares all paths. The 512-way spread 5000 batch already reads
the entire directory. Fanout 8 read medians were 4.20 / 97.50 / 4258.74
ms for spread 128 / 5000 / dense vs 4.78 / 108.93 / 3646.45 at 32
and 387.74 / 410.96 / 3441.18 flat. Five repeats per sparse trace, two
dense; warm, fixed order, no tail or statistical claim. One-layer
directory bytes excluding selector are half the tabulated values.

## Publication and change

| Fanout | Stage s / longest batch ms | Full writer ms (abort) | Read certify ms | Activate ms | Edit KV bytes / puts | Insert / replace / tombstone ms |
|---:|---:|---:|---:|---:|---:|---:|
|flat|20.1 / 333|4102|3935|0.81|72000459 / 5|1537 / 1453 / 1501|
|8|28.2 / 212|4934|4649|0.89|2355 / 17|1.22 / 0.90 / 0.64|
|32|26.1 / 859|4381|4138|1.54|5475 / 11|2.48 / 0.81 / 1.00|
|128|26.4 / 2384|4207|4783|1.37|10019 / 9|3.11 / 1.49 / 1.46|
|512|22.9 / 873|4182|3990|1.15|35579 / 9|3.44 / 2.39 / 2.41|

Single observations. Writer intervals include acquisition and completion.
8192 records per staging transaction is not a suitable byte/time bound.
The first full verification holds the writer through a selector put and
abort; the second reads the identical population then commits only the
selector in a fresh writer. Edit times include a fresh read of both
changed values, at the reserved **right edge** (partial pages), not an
average edit. Logical bytes include keys and selector. File lengths are
not device writes. No reclamation, crash/power-loss testing, unbounded
inserts or production format.

## Decision and limits

Start with **8-way batched proofs** for sparse point mutation and spread
access. Retain 32 as the denser throughput and footprint control. Neither
is a production default: even 8-way metadata exceeds the 128-row payload
by 15x. Test mixed-leaf blocking, byte-bounded stage chunks, cold random
access and GC under pinned readers before choosing a persisted layout.

As in [dm-verity](https://docs.kernel.org/admin-guide/device-mapper/verity.html)
and [fs-verity](https://www.kernel.org/doc/html/latest/filesystems/fsverity.html),
a trusted root and position-sensitive proof are different from trusting
a digest next to a block. No kernel dependency. The approved selector
commits to schema, incarnation, profile, capacity, fanout, logical
generation and exact per-layer roots. Hash input includes the fixed-width
block key (incarnation/profile/schema/physical epoch/family/layer/level/
ordinal) and exact bounded value. Parent edges retain old physical epochs.
A newer selector therefore authenticates shared content without relabeling
or rehashing every immutable block.

Initial certification enumerates every required key against a deterministic
external row oracle and exact dedicated-DBI cardinality. A one-operation
read certificate checks that root and DBI modification stamp before
activation. Publication and edits assume one trusted process, one DBI,
closed write paths, and no transaction bypass. No reuse of an activation
certificate after environment teardown. Edits compare the prior selector
and latest committed DBI modification stamp, copy only authenticated paths
and publish together. This does **not** detect bit rot on untouched rows
until read or scrub; the DBI stamp is not a general writer fence. After
reopen this probe verifies reads against the retained approval; restarting
edits would need reacquisition of independent authority and a verified
checkpoint. External trust, exact index profile, canonical coverage,
resource authorization and CAS provenance remain separate concerns.

Controls cover missing, extra, same-count substitution, malformed page,
foreign incarnation/profile, forged/mixed roots, ABA, interrupted staging,
activation rollback, aborted edit, stale writer, unexpected unrelated
DBI write, corrupted data/page/selector, exact/minus-one budget, concurrent
old snapshot, replacement, tombstone, reinsertion and reopen. Only
inclusion paths are checked on sparse reads. A unit here is a physical
row slot, not a proof of complete application-level membership.

## Byte-limited staging and interior edits (2026-12-14)

[Follow-up receipt](compact-authenticated-pages.receipt.json). Same source
generator, host, layers, populations and four trace hashes. Use fresh
directories in the listed workspace. Earlier staging and right-edge results
above describe `4b95096c`; the current probe caps each writer at **4096
puts and 512 KiB of key + value bytes**. This is not a wall-clock, total
scratch or dirty-page limit. The only declared exceptions are two
indivisible 1M flat digest values. The control explicitly fails a
512 KiB admission check on such a root. The current auditor also accepts
the original v2 measurements, not mixed or incomplete sets.

| Fanout | Batches | Peak KV B | Stage s / longest batch ms | Interior KV B/edit | Replace / delete / reinsert ms |
| ---: | ---: | ---: | ---: | ---: | ---: |
| flat | 494 | 36000068 | 20.27 / 330.50 | 72000459 | 1493.685 / 1541.185 / 1687.955 |
| 8 | 678 | 524256 | 28.70 / 72.56 | 4227–4515 | 0.750 / 0.780 / 0.858 |
| 32 | 644 | 524256 | 26.29 / 66.16 | 8643–9723 | 0.961 / 1.259 / 1.189 |
| 128 | 636 | 524256 | 26.48 / 64.81 | 23411 | 2.789 / 2.918 / 2.750 |
| 512 | 636 | 524256 | 23.52 / 60.89 | 67763–74531 | 2.933 / 3.016 / 2.896 |

Timing medians for the **same four** interior slots, one
replace → tombstone → reinsert sequence per slot; as before, include
commit and fresh verified read-back. The KV ranges cover four flat and
32 paged slots. Use indices `2 + 4*((9*r) mod 32)` of the saved 128 spread
trace. More flat edits would exceed the probe's non-reclaiming map.
For eight-way pages the full 32-slot medians were 0.783 / 0.788 / 0.736 ms.
The old 2,355 B right-edge cost is **not** representative. Staging
needed 678 eight-way transactions; the longest observed dropped from
212 ms to 73 ms, not an upper bound or a controlled throughput speedup.

After all edits a full authenticated pass verified every byte of both
layers including the spare slot. Operation, extent and sample accounting
passed on both sizes and the archived 1M result. Six in-memory mutations
of the measurement stream (missing post-edit pass, exception count, slot,
peak size, write and read bytes) were rejected. In the CSV, the final
field is a checksum for reads, peak logical KV for stage, count exceeding
the 512 KiB ceiling for chunks, and ordinal for the three interior
operations. The chunks n column is a transaction count.

## Streamed proof construction and key order (2026-12-14 UTC)

The v3 writer cap did **not** bound the builder: a single digest level
still needed 36,000,036 B per 1M layer. The staged builder now emits each
parent after its last child, retaining one partially filled page per
level. Full certification walks the authenticated shape without making
a million-element ordinal vector. It remains O(N) **once per initial
build**, not on an ordinary sparse read or a fenced one-slot mutation.

Streaming alone regressed space. With the old level-first keys (v4,
`6dbcf913`, also selectable with `--level-keys`) the 8/32 files after
stage grew to 584056832 / 631242752 B. The 1M run stopped at 128 with
`MDBX_MAP_FULL`; the incomplete CSV is deliberately rejected. Do not
estimate the last two arms from this run. V5 still uses the **same**
1500 MiB map, chunks and logical block identities. Within an epoch and
layer, keys sort by exclusive subtree end, then level and index. Ties
place parents after children, including the short right edge. Selector
schema changes from 1 to 2; neither the private physical keys nor an
approval can be exchanged between layouts.

| Fanout | Partial pages B | Batches | Peak KV B | File after stage B | Max stage writer ms | Full writer / certify / activate ms |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| flat | 36000036 | 494 | 36000068 | 327155712 | 314.02 | 4687 / 4156 / 0.91 |
| 8 | 1872 | 614 | 524285 | 356515840 | 56.94 | 5386 / 5158 / 4.75 |
| 32 | 4572 | 578 | 524283 | 351272960 | 97.52 | 4629 / 4399 / 0.82 |
| 128 | 11448 | 573 | 524285 | 384827392 | 211.93 | 4518 / 4273 / 0.86 |
| 512 | 37008 | 581 | 524266 | 335544320 | 45.32 | 4361 / 4209 / 0.90 |

The `postorder_space` checksum (or `digest_space` with level keys) is
the peak **sum of capacities of simultaneous digest buffers**, not RSS,
stack, keys, row buffers or MDBX memory. For fanout 8 it is six 288-byte
pages and one 144-byte root. Logical bytes/read counts stay as above.
Median v5 two-layer spread-128 / spread-5000 / scan times in ms:
flat 394.80 / 415.48 / 3704.76, 8-way 4.55 / 106.56 / 4741.62, 32-way
5.23 / 116.23 / 3950.99. The case for 8-way sparse and 32-way as a dense
control stands, **not** for a universal default. Writer limits still do
not bound elapsed time, retained versions or reclamation under readers.

The auditor independently reconstructs both initial roots level by
level, all batch boundaries via closing ordinal ranges, and each read
checksum from the generator (cross-layout agreement alone missed a
shared zero). All five smoke and three completed 1M v4 selectors equal
v5 except for the first four layout bytes. Both v5 sizes passed the
full matrix. Reproduce in new project-local directories per the
[receipt](compact-authenticated-pages.receipt.json); run
[ten in-memory mutations](../../tools/compact-generation-probe/test_audit.py)
with `python -B tools/compact-generation-probe/test_audit.py WORKSPACE/smoke`.
The Python oracle deliberately spends full-level memory off the data path.

### Commit boundaries and pinned readers

The [recovery test](../../tools/compact-generation-probe/test_recovery.py)
forces process exit without unwinding after the first staged layer and
on both sides of the actual selector and edit commits. A new process
inspects each interrupted DB read-only. For 67 slots and fanout 8:
79 keys after partial staging, 158 without a selector before activation,
159 after activation or an interrupted replacement, 167 after replacement.
The recovery check compares against a freshly built approval, including
all 67 states across both layers when active. Five wrong-state replays
must fail; the committed edit also rejects a different approved slot
with the same record count. CTest passed on MinGW Release and MSVC
Debug and Release. These are process cuts, not power-loss tests.

In another disposable tree, a second thread replaces one slot and
deletes the eight superseded path keys. A pinned reader still validates
the entire original, a fresh reader sees all 67 expected states, and
removing a shared sibling breaks its proof. This tests logical removal
under MVCC, **not** physical page reuse, cross-root garbage collection or
continued edits after pruning history. The append-only fence deliberately
does not resume after that out-of-band deletion.

The revised executable repeated both sizes. All 826 measurement rows
per size matched v5 outside time and file-length fields; initial
selectors and traces matched byte for byte. The preceding v5 table is
from the original timed executable, not an average of both runs.

## Packing sensitivity: protocol before the live run

Fanout and payload rows per leaf are separate choices. An analytical
pass on the *existing* 1M traces suggested that 2 rows might reduce
staging without materially increasing the sum of proof and payload
bytes. This is a follow-up on known traces, not a held-out workload.

Fix fanouts 4 and 8, group sizes 1 (control), 2, 4, 8 and 64 (the
existing Product row-block size). Use both populations, both layers,
the same traces and edit sequence as v5. No padding in the last leaf.
Check all initial roots independently, the ungrouped 8-way root against
v5, and the post-edit population. Charge every fetched payload byte
including siblings. A batch reads a touched group once per layer;
individual proofs pay again for every member. A change copies the leaf
and authenticated path per layer. Record stage file length, logical KV,
point updates, spread/local read bytes, get counts and scan times.

For a **sparse-first experiment**, compare to 8/1: require at most 5%
more total bytes and gets on *both* spread traces and at most 10% more
interior overwrite bytes (two layers, 1M); require a smaller staged
file and fewer bytes on each local trace. Choose the smallest staged
file among passing alternatives. These filters select a candidate for
further work, not a stable layout or a production latency threshold.

### Matched packing result

**Select 8 children and 2 rows per leaf for the next sparse prototype.**
Only 8/2 passed the criteria recorded in b4abd7fc. Below, fanout/rows,
staged MDBX length (MiB), staged and interior overwrite KV bytes, spread
(s) bytes / gets, local bytes, total scan bytes and median scan ms.
Last column gives one failed condition, not an exhaustive list. Read
totals here **include payload** and the selector. These 1M results are
two-layer batches; individual path costs and one-layer controls remain
in the raw output. No Product format or query gate changes.

| Shape | MiB | Stage B | Overwrite B | s128 | s5000 | Local 128 | Local 5000 | Scan B | Scan ms | Gate |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 4/1 | 368 | 343334466 | 3699–3843 | 264336 / 1949 | 6537336 / 49779 | 35520 | 1292496 | 258000360 | 5985.8 | s128 gets |
| 8/1 | 340 | 317429458 | 4227–4515 | 333600 / 1345 | 7805904 / 34297 | 34368 | 1225104 | 244286016 | 4814.3 | baseline |
| 4/2 | 262 | 252667754 | 3717–3861 | 267936 / 1831 | 6580248 / 44453 | 29040 | 1053312 | 210000408 | 3750.1 | s128 gets |
| 8/2 | 252 | 239715114 | 4173–4533 | 333384 / 1273 | 7811520 / 31505 | 29040 | 1019904 | 203143200 | 2965.6 | PASS |
| 4/4 | 215 | 207334330 | 3833–3977 | 289680 / 1693 | 7527336 / 39779 | 26304 | 932496 | 186000360 | 2239.7 | s128 gets |
| 8/4 | 213 | 200857874 | 4505–4649 | 344400 / 1165 | 8547144 / 28433 | 26592 | 916656 | 182571720 | 1884.1 | s5000 B |
| 4/8 | 207 | 184667618 | 4337–4481 | 355488 / 1575 | 10000248 / 34453 | 24432 | 874320 | 174000408 | 1555.1 | s128 B |
| 8/8 | 203 | 181429322 | 4721–5009 | 405024 / 1089 | 10595904 / 24297 | 25152 | 865824 | 172286016 | 1441.6 | s128 B |
| 4/64 | 248 | 164834058 | 12849–12993 | 1460112 / 1181 | 52371240 / 19785 | 33504 | 828384 | 163500360 | 985.8 | s128 B |
| 8/64 | 248 | 164429186 | 13153–13441 | 1492512 / 833 | 52224000 / 14297 | 33792 | 828096 | 163286016 | 947.1 | s128 B |

Relative to 8/1, 8/2 saved 88 MiB of staged length and 77,714,344
logical KV bytes. At spread 5000 it fetched 810,000 extra payload
bytes, but saved 804,384 proof bytes and 2,792 gets. At spread 128
the net change was −216 bytes. The largest increase on the **same**
one of 32 overwrite slots was 2.03% (rounded); median times including
read-back were 0.81 vs 0.78 ms. For 8/64 the smaller proof hides
50,937,984 payload bytes at spread 5000. Keep it as a scan control;
the old ungrouped 32-way directory is a separate arity control.

The choice is not a latency conclusion. For 8/2, spread 128 and 5000
medians were 4.39/103.82 ms vs 4.27/107.91 for 8/1 (five each).
The first maximum staging writer was **worse**, 91.97 vs 62.10 ms,
then 58.98 vs 61.52 on replay. The first 8/2 run used at most
524,274 staged KV bytes per transaction and 1,800 partial digest bytes.
In-writer certification took 3,811 ms vs 3,635 ms read-only followed
by 0.72 ms activation. No RSS, device-write or p99 bound follows.

The short right edge has no dummy bytes. An edit authenticates and
copies its whole leaf before modifying one slot; another member cannot
be spliced or skipped. The paired 67-slot cut test expects 40, 80, 81
or 87 keys, independently of the builder. It rejects a same-leaf
neighbour substituted for the replaced slot. An additional four-row
fixture changes the middle of a three-row tail under an old reader and
refuses corruption of an unrequested neighbour. Neither test qualifies
a production writer or garbage collection.

Run both sizes with `--group G` (see receipt; use G=1,2,4,8,64).
Pass the same option to audit.py and to test_audit.py on smoke.
The independent Python reconstruction checks the v5 traces, logical
checksums, roots, operation counts, bytes and post-edit coverage.
All 15 mutations per group were rejected, including a different ID in
the same stratum. After extending process cuts, all smoke configurations
and the 1M runs with G=1,2 were repeated. All 2,660 repeated rows match
outside timing and file length. In both sizes the 190 control rows for
8/1 match v5 on that basis; trace and selector bytes match exactly.

### Reopening and certification (2026-12-15)

A saved pointer to an environment and its DBI modification stamp were
insufficient. Two stores staged with different profiles at the **same**
owner address and stamp accepted the first certificate on the second
store. An edit also accepted its prior fence on an unchanged reopen.
Both counterexamples ran in rollback-only writers on the earlier probe.

Only a dedicated read transaction now issues a certificate. Both the
certificate and the edit fence refer weakly to one live environment
opening. A closed opening cannot be reused or kept alive by them.
The selector and modification checks still apply. The test reuses the
same owner storage, checks the stamps, rejects stale approvals and
edits before writing, and re-certifies the original stage. An aborted
activation yields no edit fence. This is not a transaction activation
identifier or permission to resume edits after restart.

The [receipt](compact-authenticated-pages.receipt.json) separates this
replay from the original timings. All five smoke groups and the 1M paired
group matched 2,280 logical rows and all ordinal files and selectors.
MinGW Release and MSVC Debug/Release passed both CTests; the MDBX
benchmark CI step runs the short controls, not the million-row experiment.
