# Current: compact temporary occurrence state

2026-12-15. **HOLD** for unconditional performance parity and the 100 ms
first-page gate. This change targets allocation count in strict
reconstruction, not the integrity policy, a new index or cache activation.

## Scope and invariants

Follow the [managed storage protocol](2026-12-15-managed-storage-qualification.md)
for toolchain, drivers, hashes, commands and input. A is the native #831
control `8de3c9e203ca4f19d391bfaa8320ff6b30a664e3`; B is the
original managed #839 implementation `ae2edf30a84695215718fe8af25e56ea9f66873a`.
C is `c7da95a326558630922abdc33ff742443569a8cf` on the refreshed
#839 `2fa6187e4c89b2931dec89f60757069e0fe07e10`. The intervening
controls concern the historical package audit and documentation, not the
timed adapter. B and C use mdbx-containers `0ce676430043b8a41845fb2ea2495a1463faf8d8`.
Same SYSTEM libmdbx, static C++17 MinGW Release, sync OFF. All timing
here is local on a shared Windows host, not portable latency bounds.

- [Current](../../src/agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.cpp) visits
  a dense prefix from entry 1. Index only earlier admitted occurrences
  by checked ID minus one, not by an unchecked frontier or header count.
  Keep ordered roots and all canonical decoding, digest, scope and
  branch checks. Store exact content coordinates across a chain of
  restores; never use the most recent correction as a replacement.
- Grow only on admission. The existing logical charge of 512 bytes
  plus namespace accounting is unchanged. For the tested libraries the
  previous and doubled requested buffers fit within three slots per
  admitted row (32-byte slots on MinGW x64). Release the temporary
  capacity before subtracting its charge on promotion. Logical budget
  and cumulative requested bytes are not RSS.
- [Regression](../../tests/infrastructure/mdbx/current_cache_test.cpp) case
  `growth`: two restores through 60 intervening roots, correction of
  the referenced edit, a pinned cursor, one fewer admitted record,
  exact fit and a cache hit. The prior implementation also passes;
  this guards semantics while changing the temporary representation.

## Repeat on the ordinary archive

Use the same 2,048-root × 8 edits copy, page size 32, extended limits,
32 MiB opt-in cache. Fresh process per trial, warm OS file cache, no
in-process warmup or phase clocks. Alternate `ACCACAAC` ten times
per metric (40 processes each). Nearest ranks; add open and sequence
**within** each process before ranking. Exclude process launch.

| Milliseconds | A median | C median | A p95 | C p95 |
| --- | ---: | ---: | ---: | ---: |
| Open (first-page trial) | 9.45 | 9.53 | 14.56 | 11.15 |
| First page | 190.21 | 205.51 | 216.27 | 227.39 |
| Open + first page | 201.36 | 214.68 | 228.47 | 237.87 |
| First 64 pages | 191.54 | 208.85 | 204.69 | 227.67 |
| Open + 64 pages | 200.93 | 218.21 | 215.06 | 237.16 |

Independent verification: 18,432 canonical rows, 8,192 messages on
256 pages over four pinned frontiers. First page: 36,866 physical
rows, 18,432 decodes, 6,513,897 decoded bytes, zero refusals. The
first complete walk adds 63 cache hits. First-page allocations fell
from 20,494 to 2,073; requested bytes 4,774,352 to 4,624,416; same
15,282,152 logical peak. This is **not** a tenfold memory reduction.

Repeat all six orders of A/B/C (`ABC CBA BCA ACB CAB BAC`) six
times, 36 fresh first-page trials each. Median / p95 in ms:
A 190.06 / 222.93, B 207.43 / 246.98, C 207.72 / 276.51.
B made 20,489 allocations for 4,739,136 requested bytes. There is
no reproducible latency win over B on the regular link. Do not select
the best run or infer a tail bound from a shared machine.

### Small matched screen

Use the 256-root controls from the linked protocol (ACCA then CAAC,
median of four process statistics per arm). These use warmups; they
are **not** the fresh-process measurements above.

| Operation | Unit | A median | C median | A p95 | C p95 |
| --- | --- | ---: | ---: | ---: | ---: |
| Admission | ms | 2.194 | 2.219 | 2.925 | 2.948 |
| Exact 128 | ms | 3.704 | 3.981 | 4.270 | 4.488 |
| History | ms | 22.903 | 22.271 | 29.886 | 28.675 |
| Uncached first | ms | 18.677 | 19.837 | 19.906 | 24.089 |
| Warm walk | ms | 0.704 | 0.705 | 1.007 | 0.804 |
| R2 append | us | 940.45 | 1018.40 | 1708.00 | 1614.45 |
| R2 exact | us | 866.20 | 816.80 | 1183.20 | 1224.30 |
| R2 pinned 32 | us | 315.60 | 301.15 | 489.95 | 515.15 |
| R2 head | us | 866.35 | 804.40 | 1141.70 | 1214.45 |

Each full uncached series: 117,504 decodes, 235,110 rows, 60,954,078
raw bytes. Warm series: 408 page hits, 816 rows, zero re-decodes.
Exact reads remain slower than A. R2 is an unchanged negative control,
not a new optimization. Its tails and the variation in warm walk time
also argue against accepting parity from a single series.

## Why the exploratory speedup is not a release result

An initial isolated translation-unit screen (32 fresh processes per
arm) suggested medians of 185.32 / 206.05 / 195.45 / 187.96 ms for
native, port, deque and compact vector respectively. The prototype
objects were linked ahead of the archive. A new controlled trial used
the actual CMake object from C in both link orders, unchanged compiler
flags and identical input. Six permutation orders repeated four times,
24 processes each, no phase clocks:

| Link | Median ms | p95 ms |
| --- | ---: | ---: |
| Ordinary C archive | 210.03 | 230.87 |
| Prototype object before archive | 194.43 | 229.93 |
| C object before same archive | 195.09 | 223.93 |

The two objects have identical `objdump -d -j .text` output after
omitting the file header. This isolates sensitivity to link order,
not the underlying CPU mechanism. With phase clocks enabled separately
(12 per arm), ordinary versus direct C object frame decode medians
were 53.16 / 47.02 ms and generation lookup 40.70 / 36.96 ms. These
are instrumented diagnostics only. No link-order tuning, borrowed-view
lifetime change, direct native fallback or integrity shortcut.

## Controls on C

- WSL Linux GCC Release 131/131 and separate ASan/UBSan 131/131;
  Windows MinGW SYSTEM and MSVC Release 35/35 scoped tests each.
  Negative substrate controls, comparison with #839 and strict release
  scan passed (zero on C, not on main).
- Repeat the paired Conversation, R2 and Episode controls from the
  protocol. Reopen in both directions, unchanged AMDR0002 fingerprints,
  all six old/new episode table inventories and nine mixed v1/v2/v3
  hashes agree. No format, migration or device-durability claim.
- Relocated installed package: seven external C++17 programs and four
  public retrieval probes passed. No source or private build headers
  required. Archive SHA-256 `c562dc8879f3e20eee8932ceb6021da89799212e8a1fd5dd7dd38021eb6bf6fc`.

Local receipts (SHA-256):

| Series | Digest |
| --- | --- |
| 256 roots | `01309b2d63b2d40cd081de8b7c7b9df0f8983798e864e0783a2017998b29580f` |
| 2,048 roots A/C | `8cbdd727ad3fdf57e461e6dcab7ed11cbfc7704e91996113c7aa4bfd3e58c8fa` |
| Direct A/B/C | `74d95756417b79145f44f302b6c37ee71eb898efe33c31e707a5ffd593962623` |
| Link controls | `5a13d7200b1a0a0cb4d94b28c2ced93b677defcff3152d4b49850e43fdc98d31` |
