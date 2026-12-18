# Persistent scope-local discovery membership

See the [independent cost and failure controls](2026-12-18-population-evidence.md)
for the population-first counterexample, file/page accounting and
alternatives under architectural review.

Disabled, private M0 Chunk qualification. Not an exemption from the strict
128-physical-row Product census, CAS-before-K, or access and hydration
checks. See the [publication protocol](2026-10-24-mdbx-publication-coordinator-protocol.md)
and [resource frontiers](../root-resource-frontier-conformance.md).

* Maintenance scans physical primary rows independently, not the scope
  secondary or the submitted list. Reject malformed, skipped, duplicate,
  extra or substituted records. Build separate canonical and index radix
  roots over active IDs, revisions, lifecycle, deterministic Original
  projection and revision-bound source bytes. Actual indexed rows, not
  supplied digest claims, determine the index root. The first discovery
  index is a covering Original scan, not ANN or production release.
* An explicit experimental build uses managed bounded readers and one
  independent DBI. Initial population and bounded proof construction
  require exclusive publication intervals. The host must allocate a
  never-reused incarnation for bootstrap/rebuild and retain its approval
  outside rollback. The same managed transaction as each canonical
  change updates the scope root, sequence and old/new journal. Indexing
  applies an exact contiguous suffix (including replacements and
  tombstones); a stale generation or gap is not searchable.
* A persistent global writer fence detects commits outside participating
  owners, even if subsequent in-scope commits follow. Untracked
  projection/manifest/binding/catalog changes, partial imports, sync,
  migration, physical restore and raw writes require independent audit,
  never a relaxed global-transaction comparison. A complete rollback
  including the fence requires host-side restore detection; it cannot be
  proved from rolled-back bytes alone. Other scopes can advance without
  invalidating the requested scope only through covered writers.
* Test T0/T1, omission, extra and duplicate IDs, same-count substitution,
  nonwinning additions, ABA, interrupted writes, bounded overlays and
  recovery. Measure real primary/index storage at 1k/10k/100k/1M with
  multiple scopes. Require constant descriptor reads for a fresh scope
  (no full scan on the query path), bounded point work, and zero stale
  admissions, independently of timing.

## What is actually implemented

`MdbxKnowledgeUnitStore` owns the mutation; search adapters do not patch
a root after commit. This restricted profile borrows the
[coordinator](2026-10-24-mdbx-publication-coordinator-protocol.md) rule
that state and frontier share the owning transaction. It does **not** make
the separate Raw, manifest, projection and catalog writers atomic by
calling a second coordinator. The source opener delegates to the existing
authoritative article hydrator, including its resource frontier, manifest,
projection, binding, catalog and CAS checks. No change to strict search.

| Mutation path | Coverage and failure behavior |
| --- | --- |
| New upsert, single/guarded/batched create, mutable revision, deactivate, erase | Same writer updates canonical leaves and event log. Exact replay does not issue a replacement write. Used IDs cannot be recycled. Scope migration is not an edit. |
| Covered update in another scope | Retain the requested scope stamp; the edited scope remains unavailable until independently caught up. |
| Import including partial publication; projection or manifest change; artifact rebinding | Treat the first nonparticipating commit as a global gap. A later cooperating write cannot heal it. Tests exercise real import, fault after Raw, removal and replacement and binding writes. |
| Competing store, raw writer, sync, supersession outside the store, migration | No eligibility through these paths. A catalog change outside the owner blocks reads. Independent rebuild under a new incarnation required. |
| Restore of an entire environment or replay of an old approved pair | Requires a trusted host high-water mark/restore barrier outside this database. Never claim rollback protection from the restored database itself. |

The supported discovery population is active M0 Chunks only, not rows of a
particular lexical or vector scorer, ConversationEpisode, RuntimeEpisode or
mixed-source publications. Its Original projection is deterministic from
the canonical unit. Stored projection/manifest coverage is **not** inferred
from it. A future index must derive its own witness from its own persisted
rows. The host must use the exclusive owner model, not inject foreign writes
into the same managed transaction. A raw writer capable of forging proof
rows and the fence is outside this integrity boundary.

### Work and identity

* Each scope has two independently constructed 16-level radix trees over
  64-bit IDs, addressed by leading nibbles. Domain separation includes
  incarnation, scope and location. A 512-byte node contains 16 SHA-256
  children; an absent subtree has a reserved empty value. The leaf binds
  serialized primary bytes including revision-bound source, and Original
  bytes and version. The secondary scope index is **not** a census oracle.
* In the single experimental KV table `AMPW0001` is the singleton fence
  (incarnation plus catalog modification ID, or only incarnation while
  unavailable). Other keys have family + big-endian incarnation + scope
  digest, then: nothing for C/I descriptors; level + group for c/i nodes;
  unit ID for B/D base and delta rows; scope-local sequence for J events.
  Unknown primary metadata or ambiguous decimal IDs stop bootstrap.
* At most 64 admitted scopes, 2M covered entries in total at bootstrap
  (checked during primary census and again for the producer), 64 KiB per
  payload and 6M physical primary records. After activation each scope
  has its own 2M limit. Full bootstrap is a maintenance operation:
  one primary walk, independent producer, one committed B-row walk and two
  independent reductions. The initial implementation sorted both vectors
  of (ID, digest) and held both at once. The new one groups canonical
  decimal IDs by width (at most 20 runs per scope), emits 16 levels in
  place, then releases those runs before reading the other origin. That
  origin needs just one run per scope. **O(N)** CPU for ordering and
  reduction at fixed ID width, **O(N)** digest scratch for one origin
  plus vector spare capacity. Node writes are streamed; the census is
  neither constant-memory nor online. Staging caps key/value bytes at 512 KiB and
  4096 records per write transaction. Input callbacks run outside writers.
  The high-water reservation disables the old fast path before staging;
  an incomplete attempt consumes its incarnation. Retain old namespaces;
  no deletion, migration or reuse in this profile.
* Member changes append old hash, new hash, post-root and actual payload
  or tombstone. Replay in batches of at most 128 checks the old effective
  row, the stored replacement and every intermediate root. Tombstones
  suppress B, not just missing D. Compaction folds up to 128 events at
  once under MDBX MVCC. Unfolded events are limited to 4096 per scope;
  exceeding that disables coverage rather than concealing a missing update.
  A valid primary row larger than the optional 64 KiB limit, or an
  insertion beyond the covered scope capacity, also invalidates the
  global proof in the same commit instead of blocking the primary batch.
  Storage errors and broken invariants still abort. A cooperating writer
  cannot repair the invalidation by publishing an unrelated change.
  A partial replay cannot certify current absence or a complete ranking.
* `current` is one read guard, environment stat and three bounded KV
  lookups. A selected member also verifies the index path, overlay/base
  and exact primary bytes. A stamp is **operation-local**, not a
  portable credential. Two independent databases with the same scope,
  counters and root formerly accepted each other's stamp. A retained,
  immutable prefix object now binds the identity of this opening (not
  merely the prefix text); it holds neither the database nor a reader.
  Obtain a new stamp on reopen. A foreign stamp or a different requested
  scope must reach neither a membership probe nor the exact opener's
  grant callback, even on the same connection. This
  detects accidental crossing, not intentional forgery by the host;
  the external restore barrier is still mandatory.
  Separate `open_original` takes an operation-stable host grant for
  (scope, ID, revision) before discovery and after
  authoritative hydration; it re-pins the scope at T1 even if the winning
  unit did not change. Only the matching raw_chunks_original v1 recipe
  and prefix are accepted (64 KiB returned range, 64 MiB verified CAS
  maximum; independently lowerable). This one-source primitive is not a
  guarantee against revocation after the last check or a grant to expose
  scores. The host owns the trusted CAS root. No early candidate K.
* Membership is deliberately **not** single-source eligibility. After
  a Raw import, attach a real second unit as `derived_from` to an
  otherwise unchanged primary. The previous grant still opened the
  bytes after independent rebuild. Keep both active records in the
  audited population; refuse that grant before hydration and before
  scoring in the joined consumer. Only a verified member with one
  OriginalText source and no parent is supported. A derived extraction
  also fails; a matching content hash does not convey these facts.
  The store's M0 decoder separately enforces a revision-bound source,
  recipe 2 and a valid content digest.
  However, a correctly rehashed envelope with **generation zero** can
  still round-trip. The [root reader](../../src/agent_memory/infrastructure/mdbx/MdbxResourceFrontierSnapshot.cpp)
  treats that generation as unassigned. The old single-source eligibility
  check admitted the row for scoring. Restore such a row without a parent,
  repeat the two-member census, and require it to count but fail eligibility
  and exact opening before hydration. This does not change primary decoding.

### Substrate gate and reproduction

Not buildable with the current default dependency **when enabled**.
The ordinary build does not use this code. The upstream owner has now
published both requested inspection fields as [mdbx-containers #350](https://github.com/LimiNode/mdbx-containers/pull/350).
For this qualification only, take the following public commits and run
`git merge-tree --write-tree` on them in a disposable upstream checkout:

- [#348](https://github.com/LimiNode/mdbx-containers/pull/348)
  `0ce676430043b8a41845fb2ea2495a1463faf8d8`;
- #350 `a54bce1a290b4afd0866781665a5b440f19c8893` (parent #339);
- expected tree `cd364c7fccda3141be321d75757bc4ed76df672b`.
  Export it with `git archive` to a fresh source directory. Compile all
  consumers together (two inspection result layouts changed). #348 alone
  lacks the field. No consumer-side source patch is needed. This is a
  local integration tree, **not** an accepted pin or release authority.

Read catalog evidence only in the pinned reader or in a fresh writer
**before** mutation, including before allocating an ID. Reuse that
predecessor for an entire owning batch. Later events can observe the
fence written in the same transaction. Abort rolls back both rows and
proof. A missing predecessor or a gap never certifies coverage.
The initial controls used #348 plus a one-field test override. Both
that build and the exact two-PR tree passed the four focused tests.
These are different experiment identities. Require independent upstream
admission and repeat on the resulting pin before promotion.

Why not simply compare transaction numbers? With normal BIGFOOT builds
the observed read/write/read IDs were 14/15/16 **across one commit**.
Comparing snapshots to the writer ID, or assuming a gap of one from a
previous writer, rejected healthy updates. Relinking without BIGFOOT
removed that symptom but is not a consumer solution. This experiment
uses the actual catalog modification ID. Unknown, unsupported and zero
evidence must not certify current. Qualify this behavior for each
dependency/provider before promotion.

Configure C++17 with `AGENT_MEMORY_ENABLE_MDBX`,
`AGENT_MEMORY_BUILD_TESTS`, `AGENT_MEMORY_BUILD_RESEARCH_TESTS` and
`AGENT_MEMORY_EXPERIMENTAL_MDBX_POPULATION` set to ON. Set
`AGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR` to the exported tree.
Use the normal SYSTEM provider. Build the three test targets matching
`agent_memory_mdbx_(population|knowledge_unit_store|resource_frontier_snapshot)_test`;
Run CTest matching
`^agent_memory_mdbx_(population_(test|source|pressure|reopen)|knowledge_unit_store_test|resource_frontier_snapshot_test|provider_backup_test)$`
(also build `agent_memory_mdbx_provider_backup_test`).
The unsplit standalone test on `e24f52bb` timed out at 420.45 s and
then passed at 419.92 s without any change on the shared HDD. Separate
the independent core, journal pressure and source fixtures for CTest;
serialize these and reopen with the same resource lock, 420 s per test.
No arguments and both scale modes still run all three fixtures.
The reopen test uses separate processes for all four interruption cases;
it is not a power-loss simulation. Run the population executable with
`--scale` for CSV. Use a fresh writable temporary location with room
for several GiB. Two scopes (80/20), 257 alternating fresh readers with
a deterministic point proof, then 64 revision edits and 64 single-event
catch-ups followed by one compaction. Timings are microseconds and file
sizes are extents, not a byte charge for the selected rows.

### Combined negative control

The standalone backpressure test creates 4,096 real rows, catches up in
32 batches, frees one event, fills that slot and overflows the log across
two scopes. Verify both primary inserts survive, no reads can resume
through catch-up, and rebuild under a new incarnation. Then inject an
oversized primary **between** valid rows. Before correction this rejected
the whole canonical batch with `unsupported discovery input`. Require
the complete batch to persist, both scopes to become unavailable, and
an independent census after deleting the unsupported record. The empty
and full populations both require exactly three probes and 234 bytes;
the one-byte and one-probe short budgets must fail.

### Directory coexistence

With the private directory of [#844](https://github.com/LimiNode/agent-memory-cpp/pull/844)
at `7b1310e6967f9c3b4b8d5f576108392acb6c2b30` also present, enable
`AGENT_MEMORY_EXPERIMENTAL_MDBX_DIRECTORY` as well. The same population
test compiles `independent_publication` (look for
`AGENT_MEMORY_TEST_COMPACT_DIRECTORY=1` on its compile line). It runs
without the other local integration branches. Use the same #348+#350
tree throughout. No new dependency on the directory in a standalone build.

In one environment the initial population audit crosses the directory
writer fence. A direct replacement then refuses. Revalidate the directory,
replace a code and require an older reader to see only the old pair.
A new reader can authenticate the new code but must reject the old
population witness and any stale member token. A fresh audit with a
different incarnation restores the population **only**, not proof of
the semantic relationship to a particular code. Both the intervening
publication and the subsequent audit have a cost. This
conservative refusal is an availability limitation, not an atomic joint
publisher or a scalable Product activation.

An additional control keeps the code bytes, root and generation fixed.
After recovery, run only directory revalidation on a second thread.
The old pinned reader must retain both approvals. A new one must see
the replacement selector and refuse population coverage. A subsequent
primary write to an unrelated, untracked scope must neither heal the gap
nor permit catch-up. Only a new independent census restores coverage.
This is a test of the two existing fences; no joint writer is authorized.

At #843 `f7c5037a` plus #844 `af5d5d03` (joint tree `2a1a49da`),
enable both experiments. The population CTest passed on MinGW and
MSVC. Each also passed the five rollback sites and two member failures,
and rejected the premature commit. To isolate the regression, run just
`independent_publication` in the joint fixture. It passed on both
compilers with both the 319- and zero-token private builds described
in #772. In a disposable MinGW zero-token copy remove only
`|| (writer != prior && predecessor != prior)` from `changed` and
link that object ahead of the unmodified archive. The previous
**isolated case** still passed; the new one exited 1 with
`revalidation gap was silently bridged`. No claim that the entire
previous suite would accept that mutation.

### Opt-in packed discovery and exact opening across both components

The separate [consumer](../../tools/compact-cascade-qualification/covered_rows.cpp)
tests an **explicit host pairing** of two approved snapshots. It does
not infer a relationship from matching counts, transaction IDs or a
shared database. First import the three real #827 E5 documents (DE
ordinals 54/137/138) through Raw Markdown and retain their complete
primary identities in physical order. The pinned input contains their
texts, FP32 vectors, THQ codes and models. Check the TQ1+PQ8 residual
stream against the digest of the same three rows of the million-row
materialization. This is an offline provenance assumption, not proof
that the host ran a particular encoder.

Publish 128-byte rows (32-byte full envelope binding + 96 common bytes)
and 64-byte residuals. Directory certification here deliberately checks
only against the producer's manifest. During **population** bootstrap,
read both layers from that published seal, compare the ordinal, primary
binding and both code rows against the independent frozen input, and
feed only the joined envelopes to the physical census comparison.
This costs a full maintenance pass. Retain the successful seal and
scope stamp as one operation-local host decision. No restart trust,
shared commit, mutable pairing or new stable schema is implied.

With the join omitted, a physically valid duplicate replaced the last
row, yet the submitted list passed (exit 1: `accepted: wrong primary`).
With it enabled both GNU and MSVC Release rejected that duplicate, an
omission, a stale revision and the wrong residual. Only admitted slots
are read and scored in one guard; scores match a direct packed replay.
The chosen source is then independently opened through CAS and T1. A
denied leader yields the next allowed document, never that leader.
Editing a nonwinner blocks discovery both before and after coverage
catch-up. Rebootstrapping the old codes also fails. This is direct
scoring on three rows, **not** release of a selective-verification
profile, proof of ANN completeness or end-to-end million-row search.

Historical replay only (at #843 `49d62147`; for current HEAD see
[library-linked replay](#library-linked-replay-current-instructions)).
Build the joint library as above; use #827 at `e715b727` only for
its independent encoder translation unit. INPUT is `model-and-rows.bin`
from its `check-product-packed-artifacts.py`, SHA-256
`6fcd0d2f4a0922ba4ffef817f69b3924471d4bb23246b18413935aca73790cdf`.
Use a fresh direct workspace path without symlinks or reparse points
for the trusted CAS. Example (substitute directory names):

```text
g++ -std=c++17 -O3 -DNDEBUG -DNOMINMAX -DAGENT_MEMORY_HAS_MDBX=1 -DAGENT_MEMORY_ENABLE_JSON=0 -DAGENT_MEMORY_ENABLE_ZSTD=0 -IJOINT/src -IPACKED/src -IUPSTREAM/include -IPREFIX/include tools/compact-cascade-qualification/covered_rows.cpp PACKED/src/agent_memory/index/PackedTq1Pq8ScorerInternal.cpp JOINT_ARCHIVE PREFIX/lib/libmdbx.a -lntdll -o covered.exe
covered.exe INPUT FRESH_DIRECTORY
```

Use a **fresh** CMake build directory and the actual archive from its
population test link command for `JOINT_ARCHIVE`. Check with
`ninja -C BUILD -t commands agent_memory_mdbx_population_test`.
MinGW produced `BUILD/lib/libagent_memory.a` in the first build and
`BUILD/libagent_memory.a` with the later provider configuration.
Do not substitute a similarly named file
from an older build tree. During local integration an older static archive
in the build root plus new private stamp headers produced an invalid
binary (access violation). Rebuilding against the CMake-selected library
passed. The private headers are not cross-version ABI.

MSVC: use the same defines, `/std:c++17 /EHsc /O2 /MD /Zc:__cplusplus`,
the CMake-selected `agent_memory.lib`, matching `mdbx.lib`, `ntdll.lib`, `user32.lib`,
`advapi32.lib` and `shell32.lib`. Run each compiler in a different directory.
No other preflight library is linked.

The local joint source tree for #843 `49d62147` plus #844 `7b1310e6`
was `781981eda9cb985db9d9490404aa89bb8643d68b`. Six focused tests
passed on each of MinGW 15.2 and MSVC 19.44 Release, including both
process-reopen suites. Both standalone consumers passed on this tree.
This is not approval of either upstream dependency.

### Provider refresh

At main `fc77aa51` use the SYSTEM provider built from its exact
libmdbx `a032e40c` (0.14.4), with the same #348 + #350 containers
tree above. Merge `e24f52bb` and #844 `2fc879d3` locally:
tree `7b87c1fd3bcbee0c98d74403ab0acc4ee4fd5192`. Build both
experiments in the same archive with fresh CMake caches. The four
population/store tests above, two directory tests and the added
`agent_memory_mdbx_provider_backup_test` passed on each compiler.
Initial simultaneous runs on the shared HDD timed out on the population
test at 420 s on both toolchains. Running just that test sequentially,
with the same binaries and timeout, took 378.23 s on MinGW and 411.64 s
on MSVC. Other six tests passed on the first attempt for each compiler.
Do not infer latency on an idle disk. Both re-linked three-source
consumers passed against these exact archives, including denial of
the leader, rejected old and incomplete codes, and T1. The provider
upgrade **does not** promote the two containers branches.

### 2026-12-16: current source and joined readers

Compose #843 `4961d8362cac6f30ce28560b6c1dbc15db48b976` with
#844 `17ccbacb07317d1a45a481a2ccd67a42c6d41d96`, tree
`96b72f7b9ab46c6d4a65b1ed11b21e6a3cbe3c53`. Use the same
#348 + #350 upstream tree and SYSTEM 0.14.4 above. Start fresh Ninja
Release builds and enable both private options. Add
`agent_memory_mdbx_compact_directory_test` and
`agent_memory_mdbx_compact_directory_reopen` to the seven focused
tests. Check `AGENT_MEMORY_TEST_COMPACT_DIRECTORY=1` on the population
test compile line. Run one toolchain at a time; the scale run shared
the HDD. All 159 installed headers matched each other **and** the
source bytes, with no Internal headers. DBI validator and self-test
passed for each branch and for the combined manifest.

| C++17 Release | CTest | Core s | Pressure s | Source s | Process reopen s | Directory / reopen s | #827 join |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| MSVC 19.44 | 9/9 | 73.47 | 361.94 | 10.75 | 21.40 | 242.34 / 110.72 | PASS |
| MinGW 15.2 | 9/9 | 66.48 | 379.99 | 13.35 | 15.13 | 258.57 / 103.65 | PASS |

Includes backup provider, knowledge-unit store and resource frontier.
The #827 join above was compiled separately from the tests and linked
to those same archives. The MinGW command with pedantic warnings also
reported upstream `__int128` and unused variable diagnostics. The
process timings here precede the additional rollback test below.

### 2026-12-16: recovery is not a trusted restore

Run `agent_memory_mdbx_population_reopen` and
`agent_memory_mdbx_provider_backup_test` in the standalone build
described above (SYSTEM 0.14.4). Both passed on both compilers:
MinGW 44.32 / 5.76 s, MSVC 50.59 / 6.68 s. In addition to the four
interruption phases the first test uses the real managed `backup_to`
in normal and compact modes. Back up at incarnation 1, sequence 0,
then append, catch up and reopen the source at sequence 1 with two
members. Both copies contain only the original member.

The host knows about the restore and **requires incarnation 2**.
Refuse its reads and catch-up before the new audit. Trying to reissue
incarnation 1 must not reach the row producer. After a successful
rebuild with 2, check both membership and absence, reject the old
incarnation and recheck in another process. This does not discover
a rollback from database contents or reconstruct the missing append.

Two single-edit controls were compiled from the MinGW implementation
on standard input and linked before the unmodified static archive with
the same test object. Run the unmodified `backup` and `read` phases,
then the modified `restore` against each private copy. Changing
`incarnation > integer(*old, 0)` to `>=` reached the producer even
though publication later failed. Removing `integer(state, 0) == incarnation`
from `pin` admitted an invalid operation: retained prior roots must
not be accepted under the new fence. Both controls failed the test
(exit 1) on both copy types. No changes to the store or provider.

### 2026-12-16: owner regression and grant boundaries

SYSTEM 0.14.4, same experimental containers tree. Build the standalone
population variant. Run these CTest names with prefix
`agent_memory_mdbx_` and suffix `_test`, one at a time:

```text
resource_manifest_storage
resource_importer
knowledge_unit_store
knowledge_unit_typed_store
article_to_citation_vertical
raw_markdown_product_ingestion
projection_store
conversation_episode_memory
derived_publication_store
derived_publication_admission
resource_frontier_fencing
resource_frontier_snapshot
projection_aware_lexical_retriever
snapshot_revision_bound_retriever
artifact_catalog
artifact_catalog_process
verified_artifact_hydration
authoritative_article_hydration
shared_unit_projections_conformance
unit_projections_coownership
```

On `7bec5569` while a scale writer shared the HDD, MinGW passed
18/20 (495.88 s), MSVC 19/20 (539.82 s). Importer timed out at
120.15 s on both; the MinGW derived publication store returned 124
(17.87 s; internal writer wait). Retrying the latter alone passed
(14.22 s). Importer timed out again under load. Between scale runs
the same importer binaries passed unchanged (MinGW 5.09 s, MSVC
5.12 s). No timeout or durability setting changed. This does not
isolate the cause or establish a latency target.

After the generation-zero admission fix `7b43c206`, rebuild and repeat
between scale runs. MinGW **20/20** (32.59 s), MSVC **20/20** (31.13 s).
Importer 5.43/5.38 s, derived publication store 0.94/0.94 s. These
are regression checks, not grants to score episodes or mixed sources.
Also repeat the nine-test combined qualification with #844 `1256e384`,
tree `08313f1a492406f22d347a28d5eed5e867a8d6fe`: **9/9** per
compiler (61.31/61.26 s), both packed consumers passed.

### 2026-12-16: optional hybrid discovery with selective opening

Use #843 `b046c4e1` and #844 `1256e384` (tree
`39d00e0c8fca88ac5c2640fa97b42e15f916b396`). Add
[#772](https://github.com/LimiNode/agent-memory-cpp/pull/772)
`d27a4b13707bfea4c8ac03e8c28e57cdd0282ece`; expected joint tree
`8445f5593d894ed57edcf530b0055d36b5edc413`. In the joint build
above also build and run `agent_memory_bounded_discovery_test`.
Compile the [historical consumer](https://github.com/LimiNode/agent-memory-cpp/blob/b046c4e1ed422a03a2329b206aa22f52257c7fab/tools/compact-cascade-qualification/covered_rows.cpp)
against that archive, adding `-DAGENT_MEMORY_TEST_BOUNDED_DISCOVERY=1`
(MSVC: `/DAGENT_MEMORY_TEST_BOUNDED_DISCOVERY=1`). Use fresh work
directories. Both C++17 Release compilers passed the discovery test
and printed **both** success lines. The consumer without this define
also passed against the preceding two-component libraries.

This separate FP32 control uses the three **same** E5 document rows
and a self query (first body and first stored vector). It is not a
model replay or a comparison of PQ and FP32 ranking. Check all owners
in one read transaction under the approved scope. Retain the full
independent FP32 manifest even when a denied vector is withheld. Execute
BM25 and Cosine with equal-weight RRF60 via the private library.
K=1 must still leave all three discovery IDs (six scored rows), or
two (four rows) when denying the leader. The first is a self match;
the third wins Cosine after denial. Only an admitted ID can be
opened. Compare the returned bytes with the original input.

Charge one logical CAS opening and the selected excerpt **before**
calling the opener. Without denial the two rank lists and fused IDs
consume 120 bytes, plus 123 source bytes. Zero opens or 242 bytes
must refuse before the first exact grant callback, without partial
charge. One open and 243 bytes pass. Revoke at the second callback
and require refusal. Change an unselected member and catch up;
the old approval must still fail. The caller budgets logical outputs
and open attempts, not the physical IO of the hydrator, which has
separate verified/range limits. This does not change strict CAS-before-K,
qualify a joint writer, or establish millisecond performance at scale.

### Library-linked replay (current instructions)

The standalone encoder commands above describe **historical cuts**.
After the CMake output directory changed, manually linking a stale
archive from the build root again produced `incomplete hybrid window`
on both compilers. Discard those hand-linked runs. At `559b4d55` the
corrected manual runs on tree `54e5df25` passed using the actual
`lib/` link inputs. The updated consumer links the build target,
not an inferred archive path. No code from a Product preflight
checkout or an alternative encoder goes into the executable.

Compose in this order on the same base with ordinary local merges:

| Add | Expected tree |
| --- | --- |
| #843 `88a27e14` and #844 `9d9f7639` | `4b1ccbc323e671ee4266d454466f6b80eb5d8038` |
| [#819](https://github.com/LimiNode/agent-memory-cpp/pull/819) `e7ef8d1b` | `4e07e2f5903797bdada90d851010d15360a213ae` |
| Optional #772 `20e9c576` | `7246963daf014a88551062cc83e40b41b046d665` |

Use the same SYSTEM 0.14.4 provider, #348 + #350, both experimental
switches and research tests. The external-data consumer is excluded
from the default build. INPUT is the pinned 409,952-byte file above.
SIDE is the [independently materialized stream](https://github.com/LimiNode/agent-memory-cpp/blob/9d9f7639aefe9e389dfaa470db1d4fec5253bfd5/guides/experiments/2026-12-15-managed-compact-directory.md#independent-replay-and-inputs)
`side64.bin` (64,000,000 bytes). Check the full digest separately.
The consumer checks the extent and **only the three rows it reads**:
zero-based 54,137,138; SHA-256 of their concatenation
`43879ba21cbcdda6e82a0eadf876c45ac6854ff656602c430d351e3edc324adf`.
Use the output location from CMake and a fresh direct workspace.

```text
cmake --build BUILD --target agent_memory_covered_rows_replay
BUILD/bin/agent_memory_covered_rows_replay INPUT SIDE FRESH_DIRECTORY
```

The score check does not use a second kernel call as its only
oracle. Reconstruct the three vectors with
[#829's matrix inverse](https://github.com/LimiNode/agent-memory-cpp/blob/661ff3c7f8ea5a4ec4120fbc2cfcaf998537f30f/tools/agent-memory-bench/r4_screen_verify_codecs.py):
unpack the 2-bit THQ values in little-endian order, look up their
centroids, add the inverse of `sign * 0.7978846` times the FP32
scale, then add all eight PQ subvectors. Each computed norm rounds
to exactly its stored FP32 norm. Divide by the stored norm, then dot
with the first document normalized in binary64. Expected scores:
`0.9926758328240051, 0.6870403388584156, 0.7345325519465886`,
absolute tolerance 1e-12. First document wins, third wins after
denying the first. Also compare stored and direct results exactly.

Add 0.0001 to every returned score in a disposable #819 copy. The
previous MinGW consumer passed both checks with that mutation. The
new consumer rejects it on both compilers before creating the database.
Likewise, substitute INPUT for SIDE or SIDE for INPUT. These four
bad invocations create no directory. The opt-in hybrid additionally
uses the installing index generation in the E5 binding. Neither
fixture establishes source permission or million-row search quality
for arbitrary compact data.

MinGW and MSVC Release, separately: on `4e07e2f5` the packed CTest
(1/1) and covered rows passed. On `7246963d` packed and discovery
CTest (2/2) passed, as did covered rows and the bounded hybrid checks.
The source is common to both builds. No all-components merge intended.

### 2026-12-16: partial compaction under replay lag

One guarded ID receives a visible revision and then two metadata writes.
Replay one entry, request a fold of three: only one may retire, the next
fold is empty, and a fresh reader must still refuse coverage. Catch up
both same-revision changes, fold just the older one, and require the
latest payload. The sequence and root stay fixed but the generation
changes, so the prior approval is stale. Delete the ID, catch up and
fold the two remaining events separately. Neither may resurrect it.

In a local MinGW build, return zero from `compact` whenever the canonical
sequence exceeds the replayed one. The prior core suite passed this
incorrect stall; the new test rejects it at the first fold. Unmodified
implementation: core CTest passed on MinGW and MSVC (SYSTEM 0.14.4).
This test-only follow-up is separate from the scale measurement cuts.

### 2026-12-16: build dependency control

On the same provider and containers tree, combine #843 `33dbe701`,
#844 `9d9f7639`, #819 `e7ef8d1b` and #772 `f6f31a34` in that order:
tree `58d5425f8309e58ed6447abeecdb428eebeff085`. MinGW and MSVC
each passed the two packed/discovery CTests and the two positive
checks of the external replay (packed and hybrid). Rejecting a wrong
fixture and a wrong side extent did not create an output directory.
159 installed headers, no internal headers, DBI validator and self-test
passed.

One incremental MSVC build is **excluded**. The CMake target linked
the current library but Ninja did not rebuild the consumer after
`BoundedDiscoveryInternal.hpp` changed. Its object predated that header,
`ninja -t deps` showed zero dependencies and the hybrid check failed.
The CMake detection of the localized `/showIncludes` prefix was garbled.
Use a fresh build directory. Here MSVC 19.44 had only the Russian
language pack. Set code page 65001 and VSLANG 1049 for configure and
build in the same shell. Check that the generated prefix matches the
compiler and that the header is in the recorded dependencies of **both**
translation units. The new MSVC replay object recorded 67 dependencies,
MinGW 597. Counts are machine-specific; no project flag was changed.
Link the target, not a path inferred from a prior CMake configuration.

### 2026-12-16: unseen primary edits and rollback before commit

The core test changes the observation time of another active primary
through a separate table handle. Its ID, unit revision, scope and count
are unchanged. Even the unmodified selected member must refuse. A
subsequent covered write in beta cannot repair this gap. A rebuild
with the old payload fails and consumes its incarnation. Rebuild with
the actual payload under a new incarnation, then check both members.
In a disposable copy replace `current` inside `member` with the same
descriptor comparison but check only fence length and incarnation,
not the last catalog modification. The former MinGW core suite passed,
the new suite rejects this mutation. Unmodified core: 1/1 per compiler.

With tests, research tests and the population experiment on, explicitly
build `agent_memory_population_rollback` (excluded from all). The
[test generator](../../tools/compact-cascade-qualification/make_population_rollback.py)
requires a unique match for each site in the actual implementation.
Only the resulting build-directory test object defines the fault switch;
the ordinary static library has no such symbol (nm and dumpbin). Run
that executable twice, first without arguments and then with
`--premature`. Do not use any existing database.

| Exception inside the second operation of a pair | Proof / primary / content / kind rows before |
| --- | ---: |
| Canonical root written in the owning create batch | 3 / 0 / 0 / 0 |
| Replay overlay written and read back | 21 / 7 / 2 / 2 |
| Replay radix path and intermediate root checked | 21 / 7 / 2 / 2 |
| Fold overlay removed after base replacement | 39 / 7 / 2 / 2 |
| Fold journal entry removed | 39 / 7 / 2 / 2 |

Require the exact injected exception, then compare **all keys and
values** in all four tables via fresh readers. Retry each phase; check
ID allocation, replay lag, fold generation, two payloads, and that no
pending event remains. The second invocation commits prematurely at
the second site before raising that same exception: require exit 1
with `storage changed`, not just any failure. MinGW and MSVC Release,
SYSTEM 0.14.4: each 5/5 plus retries, each premature commit detected.
These are exception and transaction rollback tests, not power loss.
The separate child termination and restored-backup controls still apply.

### 2026-12-16: two-scope scale receipt protocol

Separate **durable WRITEMAP** lab mode. With the population option
alone, run `agent_memory_mdbx_population_test --scale-writemap` and
save the process's stdout as a new ASCII file. Check exit status
separately. Do not mix with the ordinary `--scale` mode. Build
artifacts and temporary database storage: a shared Windows HDD.
Both builds use MinGW 15.2 Release, Ninja, tests and research tests
on, JSON, Zstd and examples off, and the same #348 + #350 containers.
Use SYSTEM libmdbx 0.14.2 at `e00c692040051f9388c1bc197d41159cf9e1b157`
and 0.14.4 at `4961d8362cac6f30ce28560b6c1dbc15db48b976`. Executable
SHA-256, respectively:

```text
770f69844ad0336483702960340d8bbd681eed0e59821e87eb583005567f8ed0
03f9ecb35ca8ef18bb46dade4b236543371430244a349cd16b24d15ee47f6f6d
```

The [scale function](../../tests/infrastructure/mdbx/mdbx_population_test.cpp)
is identical; the library and preparatory tests are not. Only the
later cut has opening identity and rejects dependent single-source
opens. The first three sizes of the earlier run were visible before
writing this [independent checker](../../tools/compact-cascade-qualification/verify_population_scale.py).
The predicted counts below were fixed from geometry before the
million-row results. Only the separate receipts report measured runs.

```text
python -B tools/compact-cascade-qualification/verify_population_scale.py --self-test OUTPUT
```

Expect `2N + 3` primary records (unit, used-ID marker, three metadata
rows). Every full 16-ID group contains both scopes. For each of the
16 levels count occupied groups through N-1 for alpha and N for beta;
double for independent origins. Simulate packing the varying decimal
ID and two text fields, then the node rows and four descriptors.
Reserve and activate are not staged batches. Expected at 1M:
2,000,003 physical primary records, 266,722 nodes, 1,086 batches,
largest 524,256 key/value bytes. Require 3 probes / 234 bytes for
all 257 descriptor checks per size. The executable verifies this on
every read; stdout shows the last observed counters. The checker
cannot prove execution, durability or authenticity from text alone.

Create includes opening and primary insertion. Audit includes the
physical census, producer, staged readback, both reductions and
publication. Scope includes opening a fresh read transaction; member
rechecks that stamp and verifies the path and primary on that guard.
Write is the owning mutation, delta its separate catch-up; compaction
is required but not timed. No discarded warmups, no cache control.
Use sorted observation at zero-based index `floor((samples-1)*p/100)`,
not nearest-rank p99. One run per cut, with different contention;
do not infer a provider speedup or a service-level guarantee.

### Bootstrap ordering control (2026-12-16)

Target linear CPU work to order the two inputs, without changing primary
keys, database bytes or trust boundaries. Decimal IDs are canonical and
bytewise sorted within one length. Index rows have a fixed-width big-endian
suffix within each scope. Require strict numeric order in both reductions;
never accept a duplicate or assume that producer order proves index order.
Compare the complete node sets with point publication and replay, including
noncontiguous IDs spanning the sign bit, a deletion and reopen. Keep both
independently computed roots. This is not a claim about disk time or the
complexity of insertion into the provider's B-tree.

The original order was canonical, index, descriptors per scope. Reducing
the primary runs first stages all canonical nodes, then each scope's
index and descriptors. Do not mix the builds. The checker simulates
both orders independently; their **reported** batch count and largest
batch must coincide at these four fixture sizes. Individual transaction
boundaries need not coincide.

At `4f11550e`, core, journal pressure, source, process reopen, backup,
knowledge-unit store and resource frontier all passed in standalone
0.14.4 Release builds (7/7 each; MinGW 577.51 s, MSVC 532.09 s).
This includes sparse unsigned primary IDs through the sign boundary,
erase and reopen. All five fault/retry cases per compiler matched their
preimages; a premature commit failed with `storage changed` on both.

Separate CPU-only differential, not a database timing. Use the actual
SHA-256 implementation, the sorting reduction at `f39ee2ae` and the
run reduction at `4f11550e`. Substitute an in-memory recording sink
for the stage. Use family `c`, base 40 ASCII `A` bytes and leaf
`SHA256(decimal(id))`. For i = 1..n take nonzero unsigned 64-bit
IDs `seed + i * step` modulo 2^64. Compare every emitted key and
payload **in order**, node count, root count and digest for each of:
decimal key order partitioned by digit count and a single numeric run.

* (step, seed) = (1, 0), n in 0, 1, 9, 10, 11, 15, 16, 17, 99, 100,
  101, 255, 256, 257, 999, 1000, 10000, 100000, 1000000, 2000000.
* n = 16384, step = S = 0x9e3779b97f4a7c15, seed = 0.
  n = 4096, step = 1, seeds 2^63-2048 and 2^64-4097.
* For seeds 1..64 set n = 31 × seed, step = S + 2 × seed.

87/87 cases per compiler, 1,264,060 reference nodes per compiler
checked against **both** orders. Rejected 18 followed by 7 or 18,
both within and across runs (4/4 each). For 2M consecutive IDs:
133,347 nodes, root
`4c1c827d4996c320584ffa0982bb8486149d0966272e2130fbbf830b2653a6b7`.
The 2M case is synthetic, not a measured 2M MDBX bootstrap.

### Reject a misdirected stamp before work

On the same opened database, request beta using an approval for alpha.
Before the fix the exact opener reached the host callback. With only
that guard fixed, the direct membership API still spent descriptor
probes for a different opening or scope. The source test failed in
turn with `wrong scope reached policy or discovery` and `misdirected
stamp charged a read`. Require zero callback invocations and zero
probes for these refusals, then reuse the same guard and budget for
an authorized positive check. No bypass of current-root comparison for
the matching pair. This guard does not validate freshness of matching
stamps without reading the descriptors.

### One pinned window, bounded membership work

Before changing the point walk, use the same read guard to verify all
256 ascending IDs in a new alpha-only population. Keep the point
lookup as the reference. Each positive base member needs an overlay
miss, the base and the primary, plus 16 node probes and 3 descriptor
probes. Expect 5,632 probes for the loop. A shared walk must cost
**804**: three descriptor probes, 3 per ID, and 17 + 2 + 14 distinct
radix nodes for IDs 1..256. Require exact payloads, authenticated
absence and agreement after tombstones, edits, catch-up and folding.
Check insufficient budgets, invalid or repeated IDs, stale stamps
and snapshot isolation. No partial result. Reject an incorrect leaf
even beside an already checked sibling. No state survives the call.
Do not charge a cache hit as a mapped read, or infer storage latency
from the probe count. No change to grants, coverage or namespace.

Distinguish a covered owner from an audited scope. Create, edit and
erase an active beta unit through that owner after an alpha-only
bootstrap. Alpha's original approval must still verify the edited
alpha unit and an empty slot for the beta ID in each new snapshot.
Beta must lack evidence even when its count returns to zero: neither
reading nor advancing it can manufacture a descriptor.

The scale runs include the core checks before their CSV header. Keep
window diagnostics on stderr: stdout in core mode must contain only
`population proofs: PASS`, and the scale checker must reject a preamble.

### Pinned membership window results (2026-12-16)

The point loop failed the window bound with `repeated path reads`.
The shared walk checks the stamp and descriptors once, decodes a
payload once, and retains only one path for this call: at most 16
groups of 512 child bytes, plus IDs and string overhead. A hit must
still authenticate the incoming digest against that particular slot.
Each positive slot still requires a byte-for-byte primary match.
There is no cross-query cache. Only ascending, nonzero, distinct IDs
are accepted. The cap bounds membership work, not the population or
the caller's total query budget.

| 256 consecutive base members | KV probes | Logical key/value bytes |
| --- | ---: | ---: |
| 256 independent `member` calls | 5,632 | 2,559,244 |
| one `members` call | 804 | 216,168 |

These are synthetic payloads, not the imported document lengths below.
The counters exclude the separate environment inspection at each
`current`, decoding, grant evaluation, physical IO and CAS. They do
not predict the saving for sparse IDs. 803 probes or one byte short
refused the batch. Invalid windows and a mismatched scope spent zero
probes. Reading just the first two IDs again cost 25 probes, not a
reuse of the preceding call. Base, replacement, tombstone, compaction,
pinned-old versus fresh and sparse reopened point comparisons passed.

On both MinGW and MSVC, the standalone Release runs passed 7/7
(core, pressure, source, reopen, backup, primary store, frontier;
184.49 and 219.94 s respectively). The five rollback checks and the
premature-commit negative control still distinguished a changed store.
Two additional test-only injections on the **second** member, next to a
verified sibling, gave `member proof mismatch` and `source changed`
respectively. Clean retries passed. Extended core reruns on both
compilers also confirmed the untracked beta case: alpha remained
readable after all three changes, while beta could neither read nor
advance. Adding the first diagnostic to stdout broke the exact-output
control; moving it to stderr restored the single expected core line.
No scale receipt includes the window diagnostics.

### Wider joined control

Exercise the same single-source experiment at the 256-row internal
window ceiling, past the 128-physical-record census of the strict
Product reference. No changes to that limit, no activation. Take the
first 256 distinct ascending #827 full ordinals in its pinned payload
whose nonempty verbatim UTF-8 documents fit **one** 1,024-byte Raw
Chunk. The historical union of 18,362 ordinals is itself query-derived;
this is not a holdout. Within it, use no score, new query or grant to
choose the prefix. Require matching external IDs, full primary bytes,
the imported resource, revision, full range and body digest even for
nonwinners, exact independently quantized THQ96
and inverse-decoded final64 scores for all 256, not just the first K.
Run the same first-document query and deny the winner. Compare every
admitted score and the ordered winner; reopen its exact bytes. Require
both root and directory checks before letting either arm rank. Omit a
nonwinner, exchange two physical slots, change one revision, alter a
final code, exhaust the exact budget, revoke a grant and change an
unselected primary. Distinguish the zero-open refusal, a one-byte
shortfall, successful exact budget and revocation explicitly. Require
refusal at the applicable boundary, on
both compilers. Keep the three-row input as a separate regression.
This tests integration, not general search quality, throughput or
authority to return scores.

Use the [preparer](../../tools/compact-cascade-qualification/prepare_covered_window.py)
with Python 3.11, NumPy 2.4.6 and SciPy 1.17.1. ARTIFACTS is the
parent of the legacy and legacy-tmp directories. SIDE is the entire
64,000,000-byte stream from the library-linked replay above. VERIFIER
is the directory containing the pinned #829 inverse at `661ff3c7`.
Use an absent output file and an absent workspace for each run.

```text
python -B tools/compact-cascade-qualification/prepare_covered_window.py ARTIFACTS SIDE VERIFIER WINDOW
cmake --build BUILD --target agent_memory_covered_rows_replay
BUILD/bin/agent_memory_covered_rows_replay WINDOW FRESH_DIRECTORY
```

Same bytes at BLAS thread limits 1 and 4: 938,740 bytes, SHA-256
`599eab2b45b748979d3ba2cb6ab0e515e0678f3e944024280c27a07e410f5ab6`.
The 256 bodies span 23..1,023 bytes, 101,108 bytes total, at zero-based
ordinals 54 through 14,341 (not contiguous). No fixture text is shipped.
The C++ consumer checks the size and hash before touching the database.
Passing either input with the other invocation shape failed with
`wrong fixture` before directory creation on both toolchains.

First run: #843 `4f11550e`, #844 `9d9f7639`, #819 `e7ef8d1b` and
#772 `cbfd3e1b` in order, tree `aa804d64487f1d7de6ae16465868ffeff3b7d3c3`,
**plus** the updated consumer (SHA-256
`d090bb426004f6f81218035c3a8529d6db46aa8dcd06ced97f771fb5618a48c7`).
Same SYSTEM 0.14.4 setup as the three-row run. Release executable
SHA-256: MinGW `df016b145155d17a01370c8f118fe74f12b5c206b2344d7ae6c5642dc4eb54ac`,
MSVC `0cd9ce48198ba19aeddaaa623b771c89d6c4d5965452ed32592e8289a9c33fd4`.
Both passed the following controls; winners are document ordinals, not
primary IDs. The two profiles need not agree.

| Rows / primary records | Deny 54 | Packed | Dense / positive lexical | Hybrid RRF60 | Ranking / source bytes |
| ---: | :---: | ---: | ---: | ---: | ---: |
| 3 / 9 | no | 54 | 3 / 3 | 54 | 120 / 123 |
| 3 / 9 | yes | 138 | 2 / 2 | 137 | 80 / 690 |
| 256 / 515 | no | 54 | 256 / 243 | 54 | 10,032 / 123 |
| 256 / 515 | yes | 8,006 | 255 / 242 | 8,006 | 9,992 / 132 |

All packed scores agreed with the independent inverse to 1e-12.
On the FP32 control compare every admitted cosine to a binary64 dot
and norm (absolute error below 1e-5), positive lexical support and
BM25 to a separate TF/DF calculation using the same tokenizer (error
below 1e-5 times max(1, reference)), then the entire rational RRF60
order. No assumption of identical dense and lexical support. For the
wide window the exact output allowance was 10,155 bytes. At 10,154,
or zero permitted opens, no grant callback ran at the opening stage;
under revocation the second grant check failed. The CAS lookup is
for one winner, not a byte charge for the population audit, index,
scratch or intermediate storage. After the unrelated primary edit
even a matching winner cannot rescue the obsolete approval.

### Joined window differential (2026-12-16)

Repeat the two invocations with the frozen inputs above on SYSTEM
0.14.4. Local compositions in the order #843, #844, #819, #772:

* Point: `2c75920a`, `9d9f7639`, `e7ef8d1b`, `196d152a`,
  tree `a4b406bf4b71fb4f73b561b34231454db320be8b`.
* Window: replace just the first cut with `f5ca2fb7`,
  tree `a5ede269e06128733f5205b3f8247ce58c8a1d7c`.
* Window after #831: `d0de67a7`, `af5d5d03`, `8e5fe6e4`, `b7e2b3dd`,
  tree `adcc5f32ba3be24965d41ca360e3cddc630c1902`.

| Consumer | MinGW Release SHA-256 | MSVC Release SHA-256 |
| --- | --- | --- |
| Point | `ea19ff2734c459050105f13686fd6a4d484735792aa7e87895dbdadbcedb60da` | `963948201bae8ed6b9c85b8b0b2881ff5e5372b83259a6c6d698c5acd8884a56` |
| Window | `fd9c68e15c15b2081b92163c5d7b25798d2b9fd8c21a7ea4500bbc60a109490a` | `7953563c993ba764de445168789738cc5c0169348800add56fb575897cf5a5db` |
| Window after #831 | `15772247fd1d0c630d1b4db5ce9cda17fcd5fb40939594549938ae341fe363af` | `c017dc181b02c380ce3e0996f5590295249e4ce63e08c13bf68f7d6b4766f541` |

All six executables reproduced the four rows above, including the
different fallback winners in the small case. Both swapped invocation
shapes failed before workspace creation. The window builds require
exactly 28 and 804 membership probes for the three- and 256-document
hybrid checks respectively, even when 54 is denied. These checks cover
all manifest members. Packed scoring still uses the allowed subset.
They do not make directory maintenance and canonical mutation a single
writer. No permanent cache or CAS access for every verified member.

Each cut passed the eight focused discovery / scorer tests and five
population, opener, directory and child-reopen checks on both compilers.
For the last cut, 159 installed headers matched the ordinary post-#831
control byte-for-byte, with no private headers. DBI manifest, its
negative controls and the extension budget passed. Production inventory
unchanged (322 native tokens); strict release still refuses.

On that cut MinGW also passed 7/7 owner and allocation controls. With
MSVC, 5/6 passed in the first group. The durable correction allocation
test timed out twice at 120 s on the shared HDD. A direct run exited 0
(59 allocation and six rollback cases); running just that CTest again
passed in 106.01 s with no timeout or binary change. The seventh control
is separate: #831's standalone ownership target on SYSTEM MSVC does not
inherit the C++17 overload flag. Adding only [#846](https://github.com/LimiNode/agent-memory-cpp/pull/846)
at `4ed52d8c` (tree `9cad1b089be69075eea66ff6c3fce1a22822660b`)
gave 1/1 on MSVC. No pin change. These are selected tests, not the
full suite or a latency qualification.

### Two-scope results, SYSTEM 0.14.2

[Full receipt](scoped-population-0.14.2.receipt.csv), LF SHA-256
`d188c1fadc7d1f483faf92bf457d449d85f586e063f33341a8d4927478d3767f`.
Exit 0. Checker and 66 rejection controls passed. Scope and member are
in µs; write and catch-up in ms. Each triple is p50/p95/p99.

| N | Create s | Audit s | File MiB before / after | Scope | Member | Write | Catch-up |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1000 | 16.9948 | 10.6751 | 16 / 16 | 41.4/284.7/6215.9 | 274.3/6312.1/12080.6 | 927.274/2736.18/2859.5 | 896.844/2728.95/2993.72 |
| 10000 | 112.229 | 19.1797 | 16 / 32 | 34.3/49.9/69.9 | 242.4/322.1/409.9 | 542.21/747.73/888.744 | 564.648/721.155/772.223 |
| 100000 | 832.823 | 149.366 | 80 / 192 | 19.4/40.8/48.6 | 146/253.1/276 | 8.4232/108.726/284.069 | 8.564/74.043/120.134 |
| 1000000 | 19020.7 | 737.808 | 784 / 1808 | 16.1/28.2/31.5 | 128.6/176.5/187.2 | 5.7627/34.8944/44.0263 | 5.059/53.3966/62.1922 |

All 1,028 fresh descriptor checks used **3 probes, 234 bytes**.
At 1M the physical counts, staged batches and largest batch matched the
predictions. The file grew by 1,024 MiB (2.31× final vs primary), not
a measure of live page utilization. 64 edits per size advanced alpha
to 64 and left beta at zero after compaction. Read cost here is the
descriptor plus a separate positive membership check, **not** ranking,
grant resolution or CAS. High write tails at small N are retained.
This executable predates the opening-identity and single-source
admission corrections.

### Two-scope results, SYSTEM 0.14.4 before the order change

[Full receipt](scoped-population-0.14.4.receipt.csv), LF SHA-256
`90dd963f3b64266ba8d0d2dc61ffab7e303ab6cdf4d19c7bedf217c4367e5662`.
Same columns, units and selection of observations as above. The
captured stdout ends in `population proofs: PASS`, after all four
sizes. The original process handle was no longer available for an
independent exit-code check. Both the raw capture and its LF copy
passed the checker and 66 rejection controls. Treat this as a
completed measurement, not an exit-verified release gate.

| N | Create s | Audit s | File MiB before / after | Scope | Member | Write | Catch-up |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1000 | 0.747666 | 0.794456 | 16 / 16 | 15.8/28.7/42 | 118.9/160.6/183.8 | 4.0413/6.5829/14.1407 | 3.2155/4.1673/10.3575 |
| 10000 | 10.7658 | 6.90819 | 16 / 32 | 15.1/29.4/41 | 113.1/185.3/264.8 | 4.2558/5.7145/21.4061 | 3.7411/4.9447/12.4991 |
| 100000 | 485.491 | 72.1458 | 80 / 192 | 16.4/29.9/32.8 | 122.9/167.2/180.9 | 4.9589/14.0599/23.7063 | 4.0863/28.5409/38.9261 |
| 1000000 | 17477.2 | 749.039 | 784 / 1808 | 17.8/40.1/51.3 | 139.7/269.8/303 | 5.9206/31.5041/41.2656 | 6.1159/40.1569/57.8814 |

This is `4961d836`, **not** the linear ordering implementation. All
four counts, batch ceilings, file sizes and descriptor charges agree
with the 0.14.2 run. The same 1,028 descriptor checks and 256 paired
mutations do not establish equal clock costs across providers.

### Two-scope results, SYSTEM 0.14.4 with linear bootstrap ordering

[Full receipt](scoped-population-0.14.4-linear.receipt.csv), LF SHA-256
`bdbbab437049c2760e3f5d753fb3dc18f286c8c39f948d6b9479d15b42e6cc21`.
Same protocol and flags at `4f11550e5893a6eb8640d8e1166bc8d14f7feb89`,
after linear ordering and stamp checks, **before** the pinned batch API.
Executable SHA-256
`022c16ebd474c1a25e0253c218e236bb17072b407c9df9df9c5496681a1e95ae`.
Exit 0. The independent checker and 66 negative controls passed on
the capture and its LF copy. Triples: p50/p95/p99, scope and member
in µs, write and catch-up in ms.

| N | Create s | Audit s | File MiB before / after | Scope | Member | Write | Catch-up |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1000 | 0.696033 | 0.634056 | 16 / 16 | 16.3/28/30.2 | 124/148.7/166 | 3.9648/6.3882/16.3757 | 3.1598/3.9573/4.2081 |
| 10000 | 11.8778 | 7.05667 | 16 / 32 | 17.7/32.2/47 | 130.5/248.5/264 | 4.5284/5.9355/12.1428 | 3.9972/4.668/6.287 |
| 100000 | 545.799 | 104.505 | 80 / 192 | 17.9/37.4/47.4 | 134.9/256.3/288 | 4.9575/22.3409/37.784 | 4.1984/47.4891/370.085 |
| 1000000 | 17654.1 | 1254.85 | 784 / 1808 | 18.7/38.9/48.7 | 145.6/214.2/274.1 | 6.9784/33.7434/46.1906 | 10.3839/39.4099/49.7869 |

All four sizes matched the earlier counts, descriptor charges, batch
ceilings and file sizes. At 1M the two scopes required a full audit
of 2,000,003 physical primary rows; 266,722 proof nodes, 1,086 staged
batches, at most 524,256 bytes each. A fresh scope check still used
three probes / 234 bytes. This is not a constant-cost search, proof
of a complete Product publication or permission to skip CAS.

No measured end-to-end speedup: audit wall time at 1M was 1,254.85 s
vs 749.039 s above. Keep the 100k catch-up p99 of 370.085 ms as well.
Different competing builds and database writers shared the HDD. The
linear claim applies only to the ordering algorithm, not storage I/O
or the time to stage, certify and activate.
