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

The parent must exist; use a fresh output directory. Smoke: replace 1m
with smoke (8192 live slots). No user database argument. Each run removes
only its own scratch database. The retained local 1M measurements.csv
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
