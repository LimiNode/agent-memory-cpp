# Index Lifecycle Roadmap

> **Evidence baseline notice (2026-11-19).** The durable exact-generation
> profile and the OLD-to-NEW command below were qualified against a
> pre-numeric MDBX physical layout. They remain a lifecycle contract and
> historical replay, not proof that a numeric-key migration is compatible.
> Regenerate the upgrade fixture at the post-migration HEAD and record
> `migration`, `rebuild`, or `reject-old` before using it as release evidence.
> See [`mdbx-numeric-identity-evidence-register.md`](mdbx-numeric-identity-evidence-register.md).

Status: `Proposal`, owned by the storage/index boundary. Derived indexes are
rebuildable views; canonical resources, knowledge units, payloads, and source
provenance remain the source of truth.

## Required lifecycle states

```text
unpublished -> building -> published -> stale -> rebuilding -> retired
```

Each index generation records the corpus/profile generation, configuration
digest, builder version, and publication timestamp. Readers pin one generation
for a request and never mix postings or vectors from different generations.

## Mutation rules

- insert/update publishes new derived entries only after the canonical write is
  durable;
- update creates a new projection generation when identity or model inputs
  change;
- delete/tombstone filtering is applied at candidate materialization and during
  rebuild;
- targeted reindexing is preferred for one resource revision; full rebuild is
  an explicit maintenance operation;
- compaction and rebuild use bounded batches and resumable checkpoints, never
  one unbounded write transaction.

For compact storage, separate immutable block identity from generation
membership. The [directory experiment](experiments/compact-authenticated-pages.md)
tests phased certification and path copying. An approved selector must
cover the complete build and every committed delta; neither a count nor
the current database transaction ID authenticates a population. This is
a research choice, not a persisted format or a relaxation of the exact
generation, canonical or artifact contracts.

## Required checks before implementation

1. reopen after publish and after an interrupted build;
2. old generation remains readable until the new one is published;
3. stale postings cannot hydrate a deleted or superseded unit;
4. restart resumes or safely discards a checkpoint;
5. rebuild is deterministic from canonical storage and its manifest;
6. map growth, page limits, backpressure, and read-transaction lifetime are
   observable.

HNSW, compressed vectors, graph adjacency, lexical postings, and learned sparse
   views must each document their tombstone, update, serialization, and rebuild
   policy before entering a shipping milestone.

## Durable exact generation compatibility profile

The optional `MdbxExactIndexGenerationStore` owns derived lifecycle only. It
does not publish canonical units, resources, projections, CAS or access policy.
The existing `IVectorIndex` and its `ChunkId` contract remain unchanged.

One additional opt-in DBI, `<prefix>_exact_index_generations`, contains immutable
generation descriptors, numbered candidate rows, progress, completion manifests
and one active pointer per index name. Schema v1 supports bounded FP32 exact
reference vectors, dot product or negative squared L2, and no normalization.
The descriptor includes model/space and recipe identity, dimension, scalar bit
width, metric, codec, scope and Original projection family. It is stored once
per generation. Unsupported encodings fail closed; this is not an ANN backend.

A build declares its expected row count (1..1024), appends at most 32 rows per
transaction, and completes only after every row is present and validated.
Dimensions are bounded at 4096. Duplicate units are rejected. Completion binds
the descriptor and ordered row payloads with SHA-256 and records an independently
computed source frontier over immutable canonical/projection bindings. This
frontier identifies exactly the selected inputs, not a claim of corpus coverage.
An interrupted build remains unselectable; a new build uses a new generation ID.
Completed generations cannot be appended or overwritten. A repeated begin with
the identical descriptor/count is a no-op; conflicting reuse is rejected.

Candidate identity is an explicit `KnowledgeUnitId` and unit revision, never a
vector position or `ChunkId`. During append, existing unit/projection/manifest
authorities are read in the same transaction. Each row captures the exact source
resource revision and digest and a fingerprint of provenance and Original
projection evidence. Completion and activation revalidate all bindings. Only
the active-pointer update is claimed atomic in MDBX; external artifacts are not
part of that transaction. Failed activation leaves the previous pointer intact.
Rollback explicitly selects a retained complete compatible generation, provided
its canonical inputs are still current.

Pinning validates completion and returns an immutable in-memory copy of that
generation with a weak lifetime-aware identity of its MDBX connection, table
prefix and logical index. Later activation cannot change it. An expired or
unrelated connection is rejected before reading candidates. Each query independently checks
current canonical admission in one MDBX snapshot, so a generation pin does not
freeze canonical truth. Stale revisions, erased units, inactive manifests and
changed provenance are excluded. Scope and a required host-owned authorization/
hard-filter predicate run before scoring and top-K. No stored field can grant
access. A missing predicate is rejected. This profile returns source-bound
candidate envelopes, not CAS hydration or a claim of verified full source bytes.

Rebuild paths remain distinct: topology rebuild consumes retained compatible
embeddings; lossless re-encoding consumes exact FP32; re-embedding consumes exact
retained text plus an immutable compatible model/recipe. This profile accepts
explicit exact FP32 inputs and persists them for reopen. It does not implement
an encoder or lossy decoding. A pinned snapshot's `retained_inputs()` copies
the exact persisted vectors with canonical IDs/revisions and retains the
original descriptor for compatible rebuild. The values are host-asserted
inputs: `model_id` and `recipe_id` are identity assertions, not cryptographic
model attestation. Callers must not mix spaces or relabel values as another
model's embeddings; the store can enforce dimensions and finite FP32 values,
but cannot identify an arbitrary external model mix-up. Missing exact vector
inputs produce typed `RebuildUnavailable`; a changed model is a different
descriptor/space, never a reinterpretation of old values. Identical rebuild
means a new immutable generation from the same inputs, not rewriting the old
generation.

The pre-release compatibility gate requires separate installed OLD and NEW
C++17 processes and canonical logical snapshot equality, not MDBX file-byte
equality. Missing upgrade proof is an open project-specific gate, not evidence
of a canonical schema incompatibility. Production R4 activation, performance,
compaction/resume and external model/codebook publication remain deferred.

### Consumer and conformance entry points

Include `<agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.hpp>`
with MDBX enabled. The focused `agent_memory_mdbx_exact_index_generation_test`
demonstrates begin/append/complete/activate/pin/query and typed negative results.
The `tests/installed-exact-generation` external C++17 consumer builds with
`find_package(agent_memory CONFIG REQUIRED)`; it does not add library sources.
The focused test removes its uniquely owned temporary MDBX/CAS directory after
success. Set `AGENT_MEMORY_KEEP_EXACT_GENERATION_TEST_DATA=1` only when retaining
that directory for a diagnostic run; failure paths retain it automatically.

`tools/run-exact-generation-upgrade.py` requires clean exact-revision OLD/NEW
checkouts, installed dependency packages and a fresh artifact destination. It
builds those packages itself, then runs OLD create, NEW upgrade, NEW interrupted
build, NEW reopen, NEW uncommitted-pointer crash, NEW reopen, OLD verify as
separate processes. The packaging workflow invokes it explicitly with
`--allow-pre-numeric-baseline`; that receipt is `HISTORICAL_ONLY` and carries
`post_migration_upgrade_proof=false`. It is retained for reproducibility, but
does not qualify a numeric MDBX layout.

Dependency audit `mdbxc-db-load-private-template-2026-11-20` admits only the
external-tree transition
`b949d6822582edc1f445837442b91aabf5093ac6` ->
`b816ddeccafa0375c15b977e71d4a36f6728f59f`. The sole changed entry is
`mdbx-containers` from `4ab32b5eab3cdfce95d1a6c0f05f566019793ec4` to
`c2a2326273a3d85f29283e2cd34942c7b8d72cbd`: a private `db_load` template
deduction correction and its bulk-retrieval runtime test. Libmdbx remains
`fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`; every other external tree entry
must match byte-for-byte. Unknown, reversed or additional dependency changes
fail closed. Receipts record both external trees and `dependency_audit_id`,
remain `HISTORICAL_ONLY`, and carry `migration_proof=false` as well as
`post_migration_upgrade_proof=false`. This audit neither implements nor
qualifies a physical-layout migration and grants no production activation.

The later audit `mdbxc-335-336-merged-corrections-2026-11-27` admits only the
same historical OLD external tree ->
`f5679c6faf286af65e637301aed320c4e433f918`. Its sole changed entry is
`mdbx-containers` -> `b28ce3a969ccde427e699cbb3ece74d35acc08c5`, the merged
commit containing both #335 and #336. This preserves the loader deduction fix
above and adds a lazy successful-diagnostic overload plus stack ownership of
the manual transaction reservation before allocation. Both regression families
and sync ON/OFF diagnostics remain in the dependency. No storage grammar,
commit/durability policy or `libmdbx` pin changes. The guard still rejects any
other tree/pin/direction or additional external entry; this is a historical
consumer qualification exception, not a general dependency-update allowlist.
The original audit remains reproducible and all evidence-class restrictions
above apply unchanged. See the [downstream corrective qualification
receipt](experiments/2026-11-27-mdbx-335-336-downstream-qualification.md).

Two **separate** audits cover the accepted [mdbx-containers #361](https://github.com/LimiNode/mdbx-containers/pull/361)
merge `c890f934634f60ff7f05d0638b773cffa091d36d` (not the PR head).
The destination external tree is `40eb87a6726a55af9c2b4d312c6e9704f575cce5`;
libmdbx is `a032e40c1c06eaf695a163cfc32d4a01ffb8b26c` (v0.14.4).

- `mdbxc-361-historical-2026-12-24` permits the pinned pre-numeric OLD
  external tree above to change exactly those two dependencies. Packaging
  continues to run `--allow-pre-numeric-baseline` as `HISTORICAL_ONLY`.
- `mdbxc-361-main-pin-2026-12-24` is a separate opt-in control. Run
  `--verify-main-pin --old-commit 1682c0be6d183244401bb4eb4c32e19796cb8b0d`
  with clean checkouts and fresh build and artifact paths. It requires the
  same `src` tree and only the containers gitlink to change from
  `b28ce3a969ccde427e699cbb3ece74d35acc08c5` in external tree
  `825d3249fd5574ffac5138ef2c5515ef76f098d0`. It runs the seven processes
  above with each side's own installed packages as `MAIN_PIN_ONLY`.

Neither control qualifies a managed adapter port, mixed-header ABI, Sync
or numeric migration. A changed origin, destination or dependency needs a
new audit. The main pin control does not broaden the historical CLI.

The [#368 merge](https://github.com/LimiNode/mdbx-containers/commit/579c4c763ef9734a6ed554e7b90ee3b7c9052ca3)
adds one destination, external tree `2f874c384bfce4923386af8dbb3bfa6625c531cb`,
with two independent audits. The mainline control above uses
`mdbxc-368-main-pin-2026-12-26`: only the containers gitlink changes,
and `src` must match. The historical control uses
`mdbxc-368-historical-2026-12-26`: only containers and libmdbx change.
Both require the full ordered gitlink list, including the flat v0.14.4
provider above, not the containers repository's nested provider. Check
the selected packages and installed headers on each side; the containers
CMake version alone cannot distinguish these commits. Rebuild consumers
against the matching SDK; cross the version boundary only on disk.
The #361 audits remain available, not as intermediate upgrade steps.

The migration-backed numeric OLD/NEW gate is **NOT_EXECUTED**. Selecting
`--post-numeric-upgrade` currently writes a `NOT_EXECUTED` receipt and exits with
code 3; it never runs the historical consumer as numeric proof. A CLI flag,
manifest text, or a supplied evidence file cannot establish execution.
Before numeric activation, implement a real fresh-process numeric OLD/NEW
consumer. Its post-numeric receipt must record logical
decoded-row equality (counts, revisions, scopes, digests, no-reuse and derived
index consistency), exact source/dependency/schema hashes, and the separate
reopen/crash process observations. A successful historical replay must never be
relabelled as this gate.

The separate `agent_memory_numeric_storage_conformance` CTest executes an
explicit **reject-old** policy and current numeric round trips. It uses real
typed KnowledgeUnit, identity, and canonical rows in separate processes, not
the historical exact-generation consumer. Run it in an MDBX-enabled test build:

```sh
ctest --test-dir <build> -R '^agent_memory_numeric_storage_conformance$' --output-on-failure
```

Each run retains a fresh receipt under
`<build>/tests/numeric-conformance-<config>/run-*/receipt.json`. The OLD input
is a physical-schema fixture pinned to the original flat-v1 definition, **not
an OLD library binary**. The NEW adapter must reject it and preserve its
decoded contents; a separate numeric v2 fixture must survive repeated reopen,
historical reads, index/no-reuse checks, interrupted publication and negative
corruption controls. The receipt is `POST_NUMERIC_REJECT_OLD`, with
`migration_executed=false` and `post_migration_upgrade_proof=false`, even when
all checks pass. This does not prove data migration, OLD-binary compatibility,
production activation, or recovery of an interrupted migration.

Synthetic SHA-derived reference vectors qualify lifecycle, not embedding
quality. The packaging workflow retains the selected receipt, log and
canonical snapshot as an artifact.

Authorization callbacks run inside the query's read transaction and must not
reenter this context or perform canonical writes. The store and test hook are
not concurrently mutable. Independent queries use their own thread-owned read
transactions. Generation snapshots own no live MDBX transaction.

## Opt-in Exact Semantic integration slice (2026-11-22)

This slice reuses `MdbxExactIndexGenerationStore` directly. It adds no vector
DBI, generation manager, router, canonical contract or automatic embedding
backend. `ExactVectorIndex`/`IVectorIndex` still use `ChunkId`; the durable API
uses explicit canonical `KnowledgeUnitId`. A vector position is not either ID,
and the integration performs no numeric conversion between them.

The host first publishes canonical units, Original projections and manifests
using the existing ingestion/storage APIs. It supplies FP32 values for a fixed
model/recipe descriptor, then uses the existing bounded lifecycle:

```cpp
store.begin(generation, descriptor, inputs.size());
store.append(generation, inputs); // At most 32 inputs in one batch.
store.complete(generation);
store.activate(generation, descriptor);
const auto pinned = store.pin(descriptor);
const auto hits = store.query(pinned, descriptor.scope_id, query_embedding, k,
    authorize); // A required application-owned predicate, before scoring/top-K.
```

For larger generations the caller divides inputs into bounded batches. The
source-bound installed consumer is the executable usage example; deterministic
FP32 fixture values exercise retrieval mechanics, not natural-language
embedding quality. Model/recipe labels are host assertions, not attestations
that an external model generated those values.

The numerical contract is FP32 inputs with scalar double accumulation. Dot
product and negative squared L2 are distinct descriptor metrics; neither is
silently treated as cosine similarity. Zero vectors are valid, non-finite
input coordinates are `InvalidInput`, and non-finite retained coordinates are
`Corrupt`. Missing retained rows after declared completion are also `Corrupt`.
Equal scores use ascending canonical unit ID. A zero limit still
validates policy, descriptor/scope and vector shape, but does not scan rows or
invoke authorization.

The existing row codec decodes canonical bindings up to 65536 bytes. Append
must reject a larger encoded binding before commit instead of persisting an
unreadable row. This derived-row limit includes source/projection provenance;
it does not impose a new URI or canonical-storage schema. Failure of a later
input in a batch must leave neither earlier rows nor progress published.
No persisted layout or migration is introduced by these checks.

Pinning freezes generation data, not canonical truth or external policy. Each
query reads current KU/projection/manifest evidence within its own MDBX
transaction; stale or erased evidence is excluded before top-K. A changed
host predicate applies to the next call. That callback does not make an
external policy store transactionally consistent with MDBX. Results are
admitted envelopes, not verified source-byte hydration.

Current-to-current reopen/interruption evidence is separate from the historical
OLD-to-NEW replay above. It cannot prove old-layout migration, model quality,
production R4 activation, a stable p99, or capacity. Metadata/access/shared
lexical-frontier interface requests remain with the canonical/domain owner;
this exact slice does not implement competing authorities or interrupt
Identity/AMXR work. Release/tag, migration, default activation and merge remain
outside this slice's authority.

### Executed slice evidence

Draft PR #687 uses `main@acd5ad5545386b3feeaa79f8a587855b60801b4d`.
The clean executed source is `392adb8c361302470188333896164a2c192bf74e`;
later documentation commits are not substituted for that execution. GNU 15.2
and MSVC 19.44 Release each passed eight focused CTests: exact generation,
exact vector index, vector contracts/similarity, canonical KU/manifest stores,
Raw Markdown ingestion and public-header self-sufficiency. Nineteen new typed
rejection controls cover non-finite inputs/retained values, missing rows and
oversized later-input rollback. Relinking the final GNU test with the unchanged
pre-fix generation implementation failed as expected: it accepted an oversized
binding. MDBX OFF GNU public-header CTest and the basic example also passed.

Both GNU and MSVC installed C++17 consumers linked only installed packages and
executed three separate processes, with exit codes `0 / 24 / 0` and all twelve
receipt gates passing. Their fixed three-row, two-coordinate fixtures have
independent analytic goldens: dot `{6,2,2}`, negative squared L2 `{-1,-5,-5}`.
The test-only MDBX provider resolves its native archive filename; MSVC uses
`mdbx.lib`, not a manually renamed GNU filename. Public API and DBI layout are
unchanged. The production implementation and consumer received separate
read-only source reviews with no blocking findings; those reviews are not
independent runtime replays.

Build `packaging/consumers/mdbx-installed` with `find_package` prefixes for the
installed library, `mdbx_containers` and MDBX. From a fresh output directory:

```text
agent_memory_exact_semantic_installed_consumer create current.mdbx cas create.json
agent_memory_exact_semantic_installed_consumer interrupt current.mdbx cas interrupt.json
agent_memory_exact_semantic_installed_consumer verify current.mdbx cas receipt.json
```

The middle command must exit **24**, not zero. Packaging runs this exact
sequence and retains `exact-semantic-installed-consumer`, including source,
compiler, dependencies and receipt/executable/installed-archive hashes.
Local raw receipts and metadata remain under
`.build/search-exact-semantic-installed-{gnu,msvc}/evidence-392adb8c/`.
The `verify.json` SHA-256 values are
`9dcade3743def5e4fa814fb40617de80651843039a905b417d8f51c14007ae48`
(GNU) and `e122b17eb4bb52bc7357085a66bf901185ca0b9b76e872b1c3ad9fc92db149e5`
(MSVC).

Each receipt includes seven repeated query-lifetime samples per metric,
including canonical admission and response destruction but excluding pinning
and embedding generation. They come from one query vector per metric in one
verification process after correctness calls, not seven independent queries.
The shared Windows/Xeon E5-2696 v3 host was uncontrolled; our builds stopped
before sequential consumer executions. These are diagnostic observations,
not comparative performance, semantic quality, p99, RSS or capacity evidence.
