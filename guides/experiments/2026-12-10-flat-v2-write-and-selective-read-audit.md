# Flat-v2 write cost and selective-read boundary

Date: 2026-12-10. Source audit at
`main@07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`. **GO** for write
instrumentation and a bounded read prototype; **HOLD** for a production
reader, a physically selective flat-v2 read, or a layout decision. The
initial audit was source-only. The [write-phase pilot](#follow-up-write-phase-pilot)
below adds measurements without changing production code, layout, or defaults.

## What the actual mutation does

- [Flat-v2 writer](https://github.com/LimiNode/agent-memory-cpp/blob/07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5/src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.cpp#L616-L715):
  one `upsert` or `erase` opens a write transaction, copies and validates
  the old scope/projection value, then rebuilds the whole `FlatLexicalIndex`
  from the historical dictionary and all stored unit inputs. A changed
  operation exports the dictionary, validates the post-state, serializes the
  whole replacement and commits it. Identical upsert and missing erase avoid
  the write but still pay read, validation and rebuild; `clear` skips rebuild
  but reads the old value and retains the dictionary.
- [Flat-v2 limits and replay](https://github.com/LimiNode/agent-memory-cpp/blob/07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5/src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.cpp#L400-L413):
  this is at least one full-value pass plus full replay per mutation, not
  constant-size update work. Replay allocates ordered index structures.
  `validate_input_limits()` also linearly looks up each incoming token in
  the historical dictionary (worst-case dictionary comparisons:
  incoming token occurrences × dictionary entries; see lines 531–575).
  Fixed-shape single inserts write quadratically growing cumulative logical
  bytes as the scope grows. This does not predict physical media writes or
  which phase dominates wall time.
- [Raw Markdown import](https://github.com/LimiNode/agent-memory-cpp/blob/07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5/src/agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.cpp#L122-L236)
  calls the resource importer, retains bytes in the artifact catalog and
  publishes the resource/artifact join before a final observation. Its
  retrieval entry uses `MdbxSnapshotRevisionBoundRetriever` (lines 249–264),
  not this persistent BM25 index. Separate
  [canonical unit](https://github.com/LimiNode/agent-memory-cpp/blob/07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5/src/agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.cpp#L708-L716),
  [projection](https://github.com/LimiNode/agent-memory-cpp/blob/07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5/src/agent_memory/infrastructure/mdbx/MdbxProjectionStore.cpp#L204-L218)
  and [manifest](https://github.com/LimiNode/agent-memory-cpp/blob/07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5/src/agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.cpp#L449-L507)
  writes do not advance the flat-v2 sequence. That sequence is not an
  application-wide publication witness, and one indexed-unit insertion is not
  one source import, replacement or erase.

The existing [incremental seg-v2 writer](https://github.com/LimiNode/agent-memory-cpp/blob/07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5/src/agent_memory/infrastructure/mdbx/MdbxSegmentedLexicalIndex.cpp#L1457-L1495)
rewrites touched term partitions rather than replaying the whole scope on
every upsert. Its cost still depends on the number of postings of those terms.
Its public `read_snapshot()` still rebuilds and cross-checks the whole state
(lines 1893–1906). Neither fact proves a generic locality win.

## Historical measurement, not write attribution

[#713's measured run](https://github.com/LimiNode/agent-memory-cpp/blob/09aacb2ec33ed75a55f4d4e43f973f7085950dbb/guides/experiments/2026-12-06-persistent-bm25-reconstruction.md)
used baseline `459244a44775453c73842c03fbe57db192a02b84` and runner
`f1bca7752ee634d09a552c4fbf4c43c13a0ab6c5`. The flat writer/codec,
in-memory replay, candidate scorer, seg-v2 and both MDBX gitlinks are unchanged
between that main baseline and the audited main. This is a source comparison,
not a rerun or timing transfer.

The [historical receipt](https://github.com/LimiNode/agent-memory-cpp/blob/09aacb2ec33ed75a55f4d4e43f973f7085950dbb/guides/experiments/2026-12-06-persistent-bm25-reconstruction.result.json)
binds the synthetic 128/512/2,048-unit results, raw receipts, and binary.
At 2,048, B0 recorded **20.368 s** for all initial single-unit upserts,
**18.783 ms** for one replacement and **23.171 ms** for one erase. The
separately instrumented rare-term **read** saw 367,913 logical value bytes
and 10.939 ms replay in one 16.202 ms sample. There are no write-stage timings
in these records. The 304 MiB B0 file length (256-byte database pages) and
17,731 session CoW pages are geometry and page-operation observations, not
live data size or measured physical write amplification.

Verified against retained data under
`persistent-bm25-reconstruction-v1/size-2048/` in the research workspace:

| Artifact | SHA-256 |
| --- | --- |
| `receipt.json` | `66817893d9267bbe93e21bf6182bba4ce4865473acd656425fec6abb0899ccfe` |
| `2048-prepare.tsv` (write wall time/geometry) | `eab54d574081e897fd81cad2b0bb6e5d58507b70b9f5e3b93b12a8d066d1c37a` |
| `2048-warm.tsv` (reads and phase diagnostics) | `2692d8559786ffe45ad789d3c44fa6f3e6d7f148a99f74f3b5971848c5eb0212` |

## Two small next checks

**Write attribution.** Use the uninstrumented indexed adapter as the control;
instrument a separate build of the same code. At 512 and 2,048 units, run
fixed versus growing vocabulary, with identical durability and geometry.
Separate initial insert, replacement, erase, identical upsert, missing
erase and injected post-put rollback. Record writer acquisition, read/copy,
decode/admission (including dictionary preflight), replay, mutation,
serialization, put and commit wall-time distributions. Count logical bytes
in/out, units, tokens, dictionary entries and lookups; use MDBX page-operation
deltas in one isolated session, live/overflow pages, file length and peak
memory as separate signals. Check model/results, expected-revision failure,
no generation advance on no-op/rollback, dictionary IDs across erase/reopen,
and unchanged previous state on fault. Compare a rare- versus frequent-term
replacement in the existing seg-v2 writer only at matched semantics.

**Selective materialization, not selective I/O.** Keep one flat-v2 parser
and its whole-value admission in the same read transaction. Reuse the
replay-equivalent row identity checks; compute whole-scope unit count and
length, and build only requested-term DF/CF/postings plus matching unit
evidence. The smallest version can retain the existing full
`deserialize_state()` as-is and avoid only the full postings replay.
The [current replay](https://github.com/LimiNode/agent-memory-cpp/blob/07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5/src/agent_memory/lexical/FlatLexicalIndex.cpp#L476-L513)
counts byte-equivalent token sequences with identical unit/resource/projection
identity once but rejects conflicting duplicates or replacements without
expected state. Validate the entire dictionary (bijection/order/high-water),
descriptor/layout/epoch, all unit identities/token membership, framing and
limits before emitting a result. Never equate serialized row count with
`N` or skip malformed off-query rows.

Gate the prototype against full replay and the independent BM25 oracle:
IDs/revisions/order/scores and completion/visited counts for rare/common,
mixed/repeated, tied and absent terms; preserve the current distinction
between an unknown token (skip) and a historical dictionary token with no
active statistics (`InconsistentSnapshot`). Add independent
term/posting/candidate budget boundaries, identical and conflicting off-query
duplicates, malformed tail, dictionary/epoch mismatches, and update/delete/
reopen. Count all bytes/rows inspected and postings actually built. Advance
only if every integrity/completeness check matches and the smaller materialized
state shows a reproducible work or memory reduction. A transaction-bound native
MDBX view could remove the copy, not the full validation scan. This experiment
cannot upgrade the lexical-only frontier to a product `Exact` result.
Reading only requested seg-v2 partitions has a different off-query fault
boundary and remains on hold until that boundary is explicitly reviewed.

## Follow-up: write-phase pilot

**Result:** full replay was the largest measured phase of replacement in
all four pilot cells. Identical upsert and missing erase still paid that
cost without doing a put or commit. This supports investigating replay
elimination first; it does not select a storage layout or justify changing
durability settings.

The [source-bound runner](../../tools/flat-v2-write-phases/run.py) compared
the unchanged writer against a [generated instrumented copy](../../tools/flat-v2-write-phases/generate.py)
at `72bae6c040ba6507588316b9a1d39b0c0b2ba476` (Windows, MinGW GCC 15.2.0,
Ninja Release, C++17, pinned MDBX dependencies). Both arms started from
copies of the same prepared scope database. Arm order was counterbalanced
across corpora. Each cell has 12 repetitions of replacement, identical
upsert, insertion into the populated scope, erase, missing erase, post-put
rollback, and stale expected revision. The fixed vocabulary is shared across
units; the growing vocabulary gives each unit distinct terms. The insertion
uses the same transient unit across repeats, so the first insert introduces
its terms and subsequent ones reuse the retained dictionary entries.

Replacement medians, milliseconds (wall for each arm; phases from the
instrumented arm):

| Units / vocabulary | Control wall | Profile wall | Replay | Decode | Serialize | Commit |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 128 / fixed | 3.501 | 3.566 | 2.102 | 0.179 | 0.167 | 0.555 |
| 128 / growing | 6.587 | 6.357 | 3.543 | 1.063 | 0.298 | 0.648 |
| 512 / fixed | 12.422 | 12.344 | 8.605 | 0.669 | 0.609 | 0.924 |
| 512 / growing | 24.594 | 25.473 | 14.972 | 4.373 | 1.123 | 1.450 |

In the 512-growing cell, median fetch/copy was 0.089 ms, put was 0.047 ms
and uncontended writer-open was 0.013 ms. Writer-open measures the wrapper
and MDBX begin together; a separate 30 ms held-writer control observed
34.804 ms in that bracket. Decode includes the decoder's admission checks;
the post-decode state and input validations are distinct phases. Brackets
do not overlap within an operation, but omit unbracketed work (including
cleanup). Do not sum medians or use the wall-time difference between arms
as a calibrated instrumentation overhead.

The 512-growing replacement consumed and committed a median 202,818
logical bytes with 5,133 dictionary entries (512-fixed: 85,096 bytes and
13 entries). Its identical upsert and missing erase took 22.373 and
22.228 ms of profiled wall time, respectively, and committed zero logical
bytes. Post-put rollback serialized 202,818 bytes but committed zero.
For 512-growing, 793 overflow pages at 256 bytes per page, 16 MiB file
length, and trial deltas of 331 CoW pages and 909 MDBX write operations
are separate observations; none measures physical bytes or write
amplification. The profile process peaked at 14,872,576 bytes of resident
memory, not heap usage attributed to a particular phase.

**Controls:** all 336 pairs (672 operation observations) matched on
persisted payload SHA-256, sequence, and logical input/committed bytes.
Eight fresh-process reopens verified final payload/sequence, active unit
state, independent DF/CF/posting counts, and absence of the erased unit.
Historical token IDs were checked across erase/reinsert. The standalone
CTest `flat_v2_write_phase_controls` passed (1/1). This checks transaction
rollback and reopen, not crash or power-loss durability.

**Bounds:** one synthetic writer with warm/prefetched payloads (a raw read
before each timed operation); 12 repeated samples per operation and arm,
not independent requests or a p99 bound. Fixed versus growing changes
both the payload size and term/posting topology. Seed preparation is
untimed, and the 2,048-unit scale and seg-v2 comparison proposed above
remain unmeasured by this pilot. No production import, access-control or
product retrieval guarantees were tested. The selective-read prototype
remains separate from these write observations.

**Reproduction:** build from the clean measured commit in an isolated
worktree with the pinned MDBX submodules populated and MinGW on `PATH`.
Choose a fresh output directory with an existing parent outside the
worktree. The runner checks source/binary identity and a 14 GiB reserve
plus 500 MiB output budget before running.

```powershell
cmake -S tools/flat-v2-write-phases -B ../flat-v2-write-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ../flat-v2-write-build --target flat-v2-write-phases --parallel 2
ctest --test-dir ../flat-v2-write-build --output-on-failure
python tools/flat-v2-write-phases/run.py --binary ../flat-v2-write-build/bin/flat-v2-write-phases.exe --output ../flat-v2-write-phases-run
```

The [result receipt](2026-12-10-flat-v2-write-phases.result.json) binds the
measured source and local archive. Its raw `receipt.json` lists the per-cell
phase and page observations, raw TSVs, logs, fixtures and build inputs.
