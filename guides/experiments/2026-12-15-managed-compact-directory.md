# Managed compact directory: qualification contract

Internal, disabled by default; no stable format, dependency update, sync,
migration or Product activation. Requires managed transaction identity and
bounded KV views from mdbx-containers (#338/#340), not native MDBX calls.
No access decision follows from authenticating a code. The external owner
pins an exact approved seal, corpus order, profile, incarnation, layer
geometry and representation recipes. A restore requires a trusted new
incarnation or independent approval of the restored snapshot. No automatic
trust on reopen.

* One experimental DBI; bytewise keys. One or two distinct physical layers.
  Initial candidate: fanout 8, two rows per leaf. Grouping and width are
  layer properties. Keys and hashes bind geometry, layer and block version.
  Build postorder, with staging transactions bounded at 4096 records and
  512 KiB of key/value bytes. Validate against an **independent** ordered
  reference, not a copied manifest. Reject missing, unexpected, substituted,
  malformed or corrupted rows. No selector is published during staging.
* Certify in a committed read guard. Only an immediately following writer
  on the same connection can activate. Require expected non-reused write
  number and old selector before path copying. Reject even unrelated writes
  between certification and activation; not a DBI stamp optimization.
  A reader holds one transaction, checks the selector and verifies every
  fetched payload before releasing a complete batch. Directory-only caching
  binds an exact approved root; never skip leaf verification on a cache hit.
* No pruning of shared blocks or whole-generation GC in this first profile.
  Keep all versions within an explicit publication ceiling, refuse the next
  change at the ceiling. Restart incomplete builds in a fresh namespace.
  Cover abort, interruption and recovery before and after the visibility
  point, old readers and stale edits, and reopening with the approved seal.
* At 1M evaluate THQ 5000 plus final 64/128/256, direct side and a sequential
  scan. Compare sorted batch proofs, cached immutable directory and adjacent
  versus dispersed IDs, without claiming physical I/O from logical bytes.
  Charge actual verification, scoring, sorting, cache memory and cold setup.
  Before measuring: target <3 MiB mapped values and <52 ms warm median
  for 5000 + 128 on this host (previous two full layers: 7.81 MB / 104 ms,
  different work). Report misses, tails and hardware contention. Exact row
  equality and authentication are mandatory, not performance tradeoffs.

## Implemented boundary

A private static-library component, not a deployable profile. One table per
test prefix. The singleton key is `selector`; immutable block keys start
with the 32-byte layout digest, then layer, block epoch, postorder subtree
end, level and index (five big-endian uint32 fields). Parent references
commit to the child's epoch and SHA-256 of key + payload. Layer identities
must be distinct. One or two layers, at most 2^24 slots, 1..64 rows per
leaf, fixed widths 1..4096. The externally trusted seal pins both roots
and the version. An authentic code is not evidence that the route was
complete, that current source bytes exist, or that access was granted.

`stage` streams postorder with a bounded pending batch and traversal
stack. The producer runs outside writers. `certify` takes a **copy** of
the staged seal before invoking an independent source. It reads the
committed extent, checks exact count, every path, and every ordinal. The
test mutates the caller's root from a callback; the old reference-taking
variant admitted the mutation. Publication uses a non-serializable
certificate bound to a live connection, table, selector identity and
snapshot. A competing write invalidates the certificate.

A point edit supplies all layer rows in one call. It path-copies changed
paths only and publishes both roots in the same transaction. An unchanged
layer keeps its original epoch. Stale seals, foreign transactions, writes
through a reader, retention overflow and partial multi-layer edits fail
closed. Updates require a consecutive write ID; if the provider consumes
extra IDs (including GC) this can **conservatively reject** a healthy
edit. Explicit revalidation walks the entire live tree before re-fencing.
It is not a cheap retry or permission to skip integrity checks. Cost and
frequency of these false refusals remain a promotion gate.

Reads take one caller-owned guard. Within each sorted batch of up to
65,536 distinct physical slots, shared ancestors and leaves are visited
once. The optional single-thread cache owns directory bytes verified
against one complete approved selector. Leaf checks remain unconditional.
A damaged on-disk internal page can be bypassed by its valid cached copy;
a successful selective read is not a full offline scrub. The cache limit
is payload only, not allocator or hash-table RSS.

## Reproduction

Configure SYSTEM C++17 with `AGENT_MEMORY_ENABLE_MDBX`,
`AGENT_MEMORY_BUILD_TESTS`, `AGENT_MEMORY_BUILD_RESEARCH_TESTS`,
`AGENT_MEMORY_EXPERIMENTAL_MDBX_DIRECTORY` ON and an isolated
`AGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR` at
`0ce676430043b8a41845fb2ea2495a1463faf8d8` (upstream #348,
qualification only). Build `agent_memory_mdbx_compact_directory_test`.
Run CTest matching `^agent_memory_mdbx_compact_directory_`. No change
to the repository dependency pin. Reopen tests use child process exit
after stage, certification, activation and point commit, not power cuts.

The optional [consumer](../../tools/compact-cascade-qualification/main.cpp)
links the resulting static archive and **only the needed scorer objects**
from separate C++17 builds of #817 (`e5933644`) and #823 (`07320ab5`).
It is not enabled by a library build. On MinGW, with include roots for
these checkouts and matching SYSTEM provider (replace placeholders):

```text
g++ -O3 -std=c++17 -DNDEBUG -DAGENT_MEMORY_HAS_MDBX=1 -Isrc -I<817>/src -I<823>/src -I<348>/include -I<prefix>/include tools/compact-cascade-qualification/main.cpp -o cascade.exe <directory>/libagent_memory.a <817build>/libagent_memory.a <823build>/libagent_memory.a <prefix>/lib/libmdbx.a -lntdll
cascade.exe <artifact-root> <fresh-db> <paired|split|packed>
python tools/compact-cascade-qualification/check.py --paired paired.csv --split split.csv --packed packed.csv
```

Capture complete stdout for each layout as UTF-8 CSV; never reuse an
existing DB. The consumer size- and hash-checks the five inputs named in
its constructor. Paired = 2/2; split = 2/8; packed = 2/8 in decreasing
frequency order trained on queries 0..31 only. Original IDs break ties.
This is a calibration packing control, not a learned routing benchmark.
Queries 32..47 use the same archived 5000 slots. One THQ4 layer (96 B)
serves filter and final; each LSQ32 side row adds 36 B. Direct scores
all 5000 without filtering. Dense scores all 1M in batches for queries
32..34. Neither duplicates the common THQ4 representation.

The timer includes query setup, guard, addressing, reads, verification,
packing, scoring, sorting and guard release. Row comparisons to the
source run outside it. Sample zero primes subsequent cache repeats;
only the second pass contributes to warm/uncached summaries. Point reads
replay 5000+128 without batching. The [checker](../../tools/compact-cascade-qualification/check.py)
requires all 275 executions per layout and equal ordered final IDs per
query and arm across layouts and modes. This component benchmark does
not charge route construction, initial code training, access, source
hydration, or production workload scheduling.
