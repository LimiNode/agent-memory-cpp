# Managed storage: qualification and persistence controls

2026-12-15. **Review only.** Replace direct MDBX access while retaining the
same profiles, budgets, refusal rules and hash inputs. This is a comparison
against the integrated implementation, not a release or activation decision.

## Exact cuts

- A: [#831](https://github.com/LimiNode/agent-memory-cpp/pull/831)
  `8de3c9e203ca4f19d391bfaa8320ff6b30a664e3` on main `3a24d614`,
  mdbx-containers `b28ce3a969ccde427e699cbb3ece74d35acc08c5`.
- [#838](https://github.com/LimiNode/agent-memory-cpp/pull/838)
  `52a47c3653c047627ecd10aaa655a4e708f1674b` is the separate gitlink change:
  [upstream #348](https://github.com/LimiNode/mdbx-containers/pull/348)
  `0ce676430043b8a41845fb2ea2495a1463faf8d8`. This is a qualification point, not a
  released dependency or a vehicle for merging its evidence stack.
- Both use flat libmdbx `fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`
  for the matched comparison. Agent Memory stays **sync OFF**. Do not mix
  these results with the separate upstream bundled 0.13.12 checks.
- Intermediate `c33e1e4a` passed two 34-case Windows scopes but failed
  the diagnostic counter in the full Linux suite (130/131): a metadata
  digest was attributed to event reconstruction. `b555d9f6` preserves
  validation and the original miss assertion and adds a hit assertion:
  two physical rows, no event digest. Linux 131/131, MinGW/MSVC 35/35
  per compiler after including that case. Its initial matched screen
  motivated a narrower allocation and hash-prefix comparison below.

## What changed

| Slice | Managed boundary | Preserved checks |
| --- | --- | --- |
| Conversation | Transaction-scoped bytewise tables, exact mapped point reads, reverse seek and bounded iteration | Declared host peak and reserve, scope/policy, witness2, collision keys, history order and frontier. Check the generation after releasing the borrowed frame, including on decode-budget refusal. No native handle or borrowed value survives its callback. |
| R2 | Strict multi-table setup in one writer, byte views, separate receipt lookup after visiting a record | AMDR0002, immutable row and guard-only receipts, exact keys, chain digests, guard budgets, append/rollback and indeterminate outcome. Only admitted payloads materialize. |
| Destination, mapping and catalog | Transaction activation, existing-table inspection and mapped visitors, preserving bytewise and native UInt64 order | Reject wrong environment, inactive snapshot, oversize or malformed input; validate counts against remaining encoded bytes before reserve. No new API or DBI. |
| Other drafts | Artifact metadata, recovery Holds and Compact Generation are not in this implementation diff | Separate owners and gates. A transaction activation is local, not a persisted identity, lease or fencing token. |

The initial #831 inventory drops from 322 to 161 to 49 to 0 references
(including types and flags). The strict gate and negative controls are
independent of the source diff. Do not waive sync admission simply
because the native inventory is empty.

## Method

The standalone drivers in [Conversation](../../tools/agent-memory-bench/conversation_durable_current_screen.cpp)
and [R2](../../tools/agent-memory-bench/durable_record_adapter_screen.cpp) are
compiled from the same source for A and B against each revision's own
headers and static archive. Windows x64, MinGW GCC 15.2, C++17 Release
`-O3 -DNDEBUG`, MDBX ON, JSON and Zstd OFF. Use the same SYSTEM libmdbx.
Enable the driver's read metrics, cache and phase support macros
(`AGENT_MEMORY_QUALIFICATION_READ_METRICS`,
`AGENT_MEMORY_QUALIFICATION_CURRENT_CACHE` and
`AGENT_MEMORY_QUALIFICATION_CURRENT_PHASES`). Timed runs do not enable
diagnostic phase clocks. No parallel builds by this qualification during comparison; shared host,
not an isolated CPU or storage device.

Use fresh paths only. Run ABBA then BAAB, each letter a separate
process for each command. For each group read the first writer's file with
both adapters. The history screen warms once; exact reads check 128 spread
references per sample, history enumerates all records with pages of 32.
`first` is a complete uncached fold for the first page with one warmup, not
a fresh-process or cold-device claim. `query` walks all eight pages with a
32 MiB cache after one warmup. The R2 driver checks 96 single appends,
two expected heads (one guard-only), 256-byte payloads, then 101 samples
each of exact-last, pinned first 32 and head on that same stream.

```text
conv-screen build <fresh-file> 256 edit8 32
conv-screen history <group-file> 256 edit8 51
conv-screen first <group-file> 256 32 1 51 1 0
conv-screen query <group-file> 256 32 1 51 1 32
r2-screen <fresh-directory>
```

All Conversation runs must agree on 2,304 admissions, 809,966 canonical
bytes, refusal count zero and identical input work. Compare per-process
percentiles, then take the median across four processes per variant. These
are single-host screening results; a difference in p95 is not a confidence
interval. The 2,048-root state-heavy first-open gate remains separate and
unchanged.

## Matched screen

B: `ae2edf30a84695215718fe8af25e56ea9f66873a`, tree
`71faf1e7afb5212e5d86bc76a85c4027bae2d029`.
Only the documentation follows this measurement.

| Operation | Unit | A median | B median | Change | A p95 | B p95 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Conversation admission | ms | 2.190 | 2.164 | -1.2% | 2.795 | 2.808 |
| Exact (128) | ms | 3.731 | 3.972 | 6.5% | 4.212 | 4.626 |
| History (all pages) | ms | 23.084 | 22.134 | -4.1% | 29.843 | 27.160 |
| First (uncached) | ms | 18.642 | 21.331 | 14.4% | 20.437 | 30.393 |
| Full traversal (warm) | ms | 0.731 | 0.450 | -38.5% | 1.030 | 0.505 |
| R2 append | us | 967.000 | 985.050 | 1.9% | 1366.600 | 1412.850 |
| R2 exact | us | 873.300 | 832.600 | -4.7% | 1088.650 | 1100.250 |
| R2 pinned 32 | us | 317.850 | 308.800 | -2.8% | 396.000 | 408.450 |
| R2 head | us | 869.000 | 825.350 | -5.0% | 1014.700 | 1182.600 |

For every 51-sample uncached process: 117,504 complete decodes, 235,110
physical rows, 60,954,078 raw bytes. Warm: 408 page hits, 816 rows,
181,152 bytes, zero event re-decodes. Page admission before reserve reduces
cumulative warm allocations from 5,253 to 3,213, requested bytes from
29,343,360 to 14,975,232. Exact, one byte short and exact remaining tail
are checked separately. R2 reuses immutable table names and the initial
SHA state bound to the descriptor. It still seals and verifies every
family, key and body. SHA-256 of local per-process screen summaries:
`a5d3730897472796f098271ce2f0e284c5d5b147d78a6f3842c9043cb28afe6a`.

## First process, state-heavy history

Reuse an isolated copy of the archived 2,048-root `edit8` input
(SHA-256 `c35223ea03040163f551497f8f570c4b8aac21e0018b737aa658dd08edc10807`).
Warm OS file cache, fresh process, one sequence, no in-process warmup.
Repeat ABBABAAB ten times **per command** (40 processes per adapter per
metric). Report nearest ranks across processes, not the median of process
p95s used in the small screen. Opening the store is separate. The sum
uses paired open + sequence in each process, excluding process launch.

```text
conv-screen first <copy> 2048 32 0 1 1 32
conv-screen query <copy> 2048 32 0 1 1 32
conv-screen verify <copy> 2048 edit8 32 1 32 0
```

| Milliseconds | A median | B median | A p95 | B p95 |
| --- | ---: | ---: | ---: | ---: |
| Open, first-page trial | 9.15 | 9.25 | 10.39 | 12.92 |
| First page | 185.53 | 207.00 | 200.23 | 222.11 |
| Open plus first page | 194.76 | 216.49 | 213.06 | 231.46 |
| All 64 pages on first access | 189.50 | 209.29 | 220.82 | 236.83 |
| Open plus all 64 pages | 198.54 | 219.02 | 230.20 | 246.40 |

Both: 18,432 decodes, 6,513,897 decoded bytes, zero refusals, 36,866
physical rows on first page; 63 subsequent cache hits on the first full
walk. The independent, untimed oracle confirmed 18,432 canonical rows,
256 pages and 8,192 messages across frontiers 4,608 / 9,216 / 13,824 /
18,433 for each reader. Local fresh-process receipt SHA-256:
`d282cbdcbdc4332e1d139ccccbac832b1e1705296f4515fa571cefd77336e08a`.

**HOLD for unconditional performance parity and the 100 ms serving gate.**
The cache and some R2 reads improved, but exact, first fold and R2 tails
need review. The previous native adapter reused a cursor; each managed
latest-revision reverse seek currently opens one. Diagnostic timing also
shows more time in generation lookup; the observations do not attribute
all of the difference to one cause. An isolated descriptor comparison
changed exact and first-fold medians by less than 1%; it and a separate
in-place callback trial were not retained. Keep all canonical checks and
the managed lifetime contract. Do not silently substitute a projection.

## Controls on B

- Linux GCC Release (WSL), flat gitlinks: 131/131 CTests. Windows
  Release: MinGW SYSTEM 35/35 and MSVC with the flat sources 35/35
  (Conversation, R2, catalog, canonical, destination, projection and
  episode tests). Includes rollback, process reopen, map/reader limits,
  missing generation versus decoder refusal, oversized mandatory rows,
  wrong host/activation, manifest count and exact/one-short quotas.
  No power-loss, #691 root-cause or private hosted D1 claim.
- `python -B tools/validate-mdbx-substrate.py` with `--self-test`,
  `--base 52a47c3653c047627ecd10aaa655a4e708f1674b` and `--release`
  separately: PASS. Zero on B, **not** on the unported main.
- Separate MinGW writers/readers: seed and reopen the same Conversation
  profile in both directions. Run [the R2 control](../../tests/infrastructure/mdbx/check_record_profile_versions.py)
  with `--same-profile` and the A and B executables; the empty and
  populated fingerprints agree across all three tables after replay,
  conflict and fault controls. Populated AMDR0002 fingerprint:
  `bb95089c6fe0023642030b9595980b40440c5d93b1ba436cdd722a96296e2779`.
- The [#832 harness](https://github.com/LimiNode/agent-memory-cpp/blob/0b434484d2079fb8f5acd2d6a6d6e85d434f76bf/tests/infrastructure/mdbx/mdbx_conversation_episode_memory_test.cpp)
  linked against B and the retained older executable reproduce all six
  ConversationEpisode table inventories in both directions. A separate
  pre-v3 executable and B agree on nine mixed v1/v2/v3 row hashes.
  No physical conversion, new witness or cross-architecture claim.
- Physically relocate the MinGW package; reject private include or build
  paths in the C++17 consumers. Seven installed programs passed:
  ConversationEpisode, R2, durable Conversation, MDBX, exact semantic
  restart, destination-copy refusal and trusted host. The public
  representation experiment [#836](https://github.com/LimiNode/agent-memory-cpp/pull/836)
  and its three unchanged controls also passed against this installation.
  Static archive SHA-256:
  `286757dac8c57500bb0dd014a559e08d9701868be1fee12604165963d78084fa`.
