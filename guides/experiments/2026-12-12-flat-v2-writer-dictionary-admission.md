# Flat-v2 writer dictionary admission: Audit B replay

Recorded against Audit B's immutable implementation-B tree
[`ab55a79d`](https://github.com/LimiNode/agent-memory-cpp/blob/ab55a79d39c3c92d1b4709c93db06b50cd25d553/guides/audits/2026-12-11-implementation-b/search/writer.cpp).
Hypothesis: a single order check and binary search bound the cost of validating
repeated late terms without changing allocator state or publishing identical
upserts. The same change may cost more when the term is first.

## Setup

- Baseline `f2045ba62a22bf5edb85a2e023d72f954190eae1`, writer blob
  `4cb62f7231ce522bf57e853b7b29b57f5683990c`. Fixed implementation:
  `27a799794b50d7a2ca581878c3a07ac977790040`, writer blob
  `c372e949a5ed003b18f83a7095ee1c7faf6d5824`, unchanged since the
  original measurement branch `bb7f526b6e3c9bf371cf4f3c61375aeb23c720a5`.
- Unchanged audit `writer.cpp` fixture (Git blob
  `886be7adbd8906d234f24a3bbcc673451733a767`): 4,096 historical terms,
  two active units, 2,048 occurrences of the first or the last term.
- Windows 11 build 26100, Xeon E5-2696 v3, GNU/MinGW GCC 15.2,
  C++17 Release `-O3 -DNDEBUG`, MDBX on, JSON and Zstd off.
  Libmdbx `fc8b8e4` and mdbx-containers `b28ce3a`.
  Same CMake static library and pinned MDBX archive for both arms; for the
  baseline, link the original writer translation unit before the archive
  to substitute only that unit. Compile the audit fixture with the same
  flags and source/include roots. Invoke each executable as
  `writer.exe <fresh-file.mdbx>`. No compiler/build processes were seen
  at start or finish; this was not continuous isolation.
- Timing used uninstrumented executables. Run order was baseline, fixed,
  fixed, baseline, baseline, fixed, with a fresh file each time. The fixture
  alternates the per-query operation order and discards its first pair
  (11 timed samples per term per run).
- A separate instrumented pass counted dictionary-admission term comparisons
  (including the fixed order check) and intercepted C++ `operator new` from
  writer entry to exit. Comparison counts exclude decode, replay and other
  validation; allocation counts include C++ replay but exclude caller-side
  input copies, C allocation and native MDBX mapping. Both binaries exited
  zero; the timings below do not use their instrumented data.

## Result

Each timing cell shows the median of the three run medians and their range
in milliseconds. Counts were constant across all 11 instrumented samples
per arm.

| Term | Baseline comparisons | Fixed comparisons (lookup + order) | Baseline ms (range) | Fixed ms (range) |
| --- | ---: | ---: | ---: | ---: |
| First | 2,048 | 28,672 + 4,095 | 7.126 (6.958–7.253) | 7.921 (7.870–8.001) |
| Last | 8,388,608 | 26,624 + 4,095 | 45.479 (44.641–46.233) | 7.979 (7.956–8.336) |

Both paths requested 16,428 C++ allocations and 2,263,248 allocation bytes
per timed upsert in this all-known-term fixture. All six timing executions
exited zero with unchanged publication sequence. Writer and candidate adapter
CTest checks also passed; the writer regression separately covers new terms,
repeated TF, retired IDs, reuse/reopen, limits and out-of-order stored terms.

The late-term penalty fell substantially on this fixture, while the
first-term case was about 11% slower. No allocation saving was measured
for this all-known-term input. Cost still includes complete decoding and
replay, and real changes can rewrite the full value. This is a local,
synthetic comparison, not a workload-wide speedup, an I/O measurement, or an
incremental-writer claim. A subsequent scaling check should vary dictionary
size, locality and distinct incoming terms independently and include new
terms and changing writes before generalizing the result.
