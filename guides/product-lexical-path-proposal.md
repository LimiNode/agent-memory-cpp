# Product Lexical Path proposal

Status: **Bounded implementation contract / product qualification pending**. Audited baseline:
`main@aea7d89f657c04b7b6388353530d9418a6a6ad81` (2026-11-23).
Specification follow-up (2026-11-30): synchronized with
`main@ee086a359dd0c1ed97b73843c2b5fa21e385e618`; the relevant lexical,
snapshot-admission and Markdown hydration source files are unchanged between
these baselines. This is not a new product qualification or owner approval.
Research work order (2026-12-06): synchronized with
`main@459244a44775453c73842c03fbe57db192a02b84`. The updated
`mdbx-containers` pin is covered by the separate
[downstream qualification](experiments/2026-11-27-mdbx-335-336-downstream-qualification.md);
neither that receipt nor this synchronization validates a query-frontier witness.
This promotes the local next-slice plan into tracked review material. It adds
no production API, test-double authority, persisted fields or defaults.
Implementation decision (2026-12-11): the first opt-in profile may be
implemented under the M/A/F restrictions below. This specification does not
qualify, activate or release a product route.

Goal: one opt-in persistent BM25 route with canonical eligibility, final top-K
and explicitly verified source materialization. The current candidate source
is implemented; the target composition is not. This is a bounded step towards
[Search integration Phase 1](search-integration.md#phase-1-closure-gates), not
a new milestone or a release gate waiver.

## Owners and current integration gaps

Normative owners remain [retrieval execution](retrieval-execution-roadmap.md)
(eligibility, budgets, deduplication and completeness),
[AccessPolicy](policies-roadmap.md#12-accesspolicy-and-retrieval-enforcement-planned)
(host-issued authority), [persistent lexical foundation](persistent-lexical-index-foundation.md)
(index identity/publication), [KB-0 admission](kb0-revision-bound-retrieval.md)
(existing result axes), [backend integration](storage-backend-integration-roadmap.md#63-same-context-consistent-read-snapshot)
(transaction ownership) and [Raw Markdown ingestion](raw-markdown-product-ingestion.md)
(bounded source hydration). This proposal requests composition seams, not new
identity, metadata, ACL, provenance or transaction subsystems.

| Reuse decision | Existing surface and observed limitation | Proposed action after approval |
| --- | --- | --- |
| REUSE | [`MdbxPersistentLexicalCandidateAdapter`](../src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.cpp) BM25/window, numeric controls and legacy TF behavior | Keep scorer, typed identities and deterministic ordering; do not use `generate()`'s pre-admission final-limit cap |
| EXTEND | [`MdbxPersistentLexicalIndex::read_snapshot()`](../src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.cpp) opens its own transaction, reconstructs flat state and returns an opaque pin | Add a narrow optional-MDBX read under the operation-owned transaction; reuse decoder, not a cast of `read_transaction_owner` |
| EXTEND | Adapter `generate_impl()` obtains a local snapshot; the response retains only frontier values, not its pin | Score the supplied coherent lexical view without silently opening another snapshot; apply approved eligibility before candidate creation |
| REUSE / EXTEND | [`MdbxSnapshotRevisionBoundRetriever`](../src/agent_memory/infrastructure/mdbx/MdbxSnapshotRevisionBoundRetriever.cpp) privately has `admit_in_transaction()`; public `admit_candidate()` opens a fresh transaction each time | Reuse admission checks in a batch under the query transaction, retaining full persistent observations |
| REUSE | [`MdbxKnowledgeUnitStore`](../src/agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.hpp), [`MdbxProjectionStore`](../src/agent_memory/infrastructure/mdbx/MdbxProjectionStore.hpp), [`MdbxResourceManifestStorage`](../src/agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.hpp) already expose typed transaction reads | Join these reads, not independent `find()` calls; verify context/namespace provenance |
| EXTEND | [`MdbxKb0RetrievalFacade`](../src/agent_memory/infrastructure/mdbx/MdbxKb0RetrievalFacade.cpp) uses the legacy rebuilt producer and snapshot final admission | Prefer minimal opt-in composition here; no parallel facade or replacement engine |
| EXTEND | [`make_revision_bound_retrieval_trace()`](../src/agent_memory/retrieval/RevisionBoundRetrievalTrace.cpp) copies every response identity, including stale observations | Authorize/redact before ordinary trace construction; existing diagnostic observations are not policy-safe product hits |
| REUSE / EXTEND | [`MdbxAuthoritativeArticleHydrator`](../src/agent_memory/infrastructure/mdbx/MdbxAuthoritativeArticleHydration.cpp) already proves exact Markdown bytes, but uses its own initial/final metadata snapshots | Reuse typed artifact join, catalog and byte verification; reconcile its frontier with the query, not merely append `hydrate()` |
| NEW, pending | No approved revision-qualified metadata mapping or implemented application access context in this route | Request owner-approved evidence only; no speculative authority implementation |

`admit_persistent_lexical_candidates()` calls the generic
`RevisionBoundLexicalRetriever` and separately rereads projections. It checks
resource generation and full projection version, but does not share the lexical
transaction. The snapshot retriever's public candidate seam accepts only the
reduced unit/revision/kind/score identity: simply substituting it would lose
those additional persistent-observation checks.

## Target flow and result boundary

```text
Query + approved immutable host policy context + total work budget
  -> validate supported predicates; pin one agreed query read frontier
  -> establish strict scope/access/metadata eligibility at that frontier
  -> persistent BM25: eligible candidates, explicitly authorized statistics population
  -> retain a bounded ranked window, not final K
  -> canonical unit/projection/manifest + full persistent-observation checks
  -> exact source opening + access/revision/provenance revalidation
  -> verified bytes; canonical-ID deduplication; deterministic final K
  -> redacted trace + honest completeness/materialization
```

This is a semantic flow, not new classes. The execution owner requires the
strict frontier **before candidate/hit creation**. Physical posting visits may
precede per-row eligibility checks inside the trusted backend, but cannot expose
an unauthorized candidate envelope or apply a small unrestricted top-N and call
post-filtering equivalent. Metadata pushdown may use a conservative superset
only under the existing exact-validation and conservative-completeness rules.

Final K follows every mandatory admission check and canonical-ID deduplication.
Rejecting the best-scored unit must leave the next eligible unit selectable.
If source bytes are required, hydration failure cannot consume a returned-hit
slot as if it were a hydrated success. A bounded refill policy is needed when
the available window is insufficient; no continuation mechanism is approved here.

The three existing axes remain separate: `Current` is neither authorized nor
`Hydrated`; `SummaryOnly` is a declared intermediate/diagnostic outcome, not a
source-backed product hit. Legacy `Complete` means the bounded operation ran;
it is not a certificate of exhaustive admitted top-K. Do not reinterpret legacy
enums or counters (`admitted_count` counts freshness). The product entry point
needs an approved mapping to the existing query/route completion vocabulary;
if the current DTO cannot express a safe outcome, that is a blocker, not a
reason to return a successful empty response. The bounded reference uses its
own small route response below, without extending the existing core enums.

Eligibility changes candidate membership, not the BM25 population. Scope-local
active-snapshot N/DF/length may be used only when the host explicitly allows
that entire population for ranking this query. This is separate from permission
to return a given item's identity, provenance or bytes. If the required
isolation disallows influence from materialization-denied records, use a scope
whose full population is permitted under that policy, or refuse the profile.
Do not silently recalculate per-principal statistics. Omitting raw scores
does not establish rank, timing or completion-category noninterference.

## Canonical-owner decisions

The 2026-12-06 research restrictions and A01–A18 / E1–E6 evidence boundary
remain in force. The 2026-12-11 implementation decision selects the following
narrow profile in the existing owning specifications. This is not a claim that
the prerequisites are implemented, tested or ready for activation.

| Decision / specification owner | Proposed bounded choice | Remaining approval / evidence source |
| --- | --- | --- |
| [M — metadata authority](knowledge-base-roadmap.md#714-product-lexical-metadata-authority-proposal-m) | No additional predicates. Nonempty filters return `UnsupportedQuery` before candidate work. | Filtered profiles and per-key bindings remain OPEN. |
| [A — application access](policies-roadmap.md#121-product-lexical-access-decision-proposal-a) | Explicit Trusted Local Host: bounded grant valid through T1; separate permissions for ranking population, candidate eligibility and disclosure. | Host binding and output shape must be demonstrated by the implementation. Dynamic policy has no fallback and remains OPEN. |
| [F — query frontier](storage-backend-integration-roadmap.md#631-product-lexical-query-frontier-proposal-f) | One coherent T0 capture; bounded CAS verification outside a transaction; T1 before release. Native MDBX read ID is a conservative reference within one retained environment. | Bounded authoritative census, coverage and exact source evidence must be verified independently of equal IDs. Scoped witness remains OPEN. |

The product implementation must still demonstrate bounded membership work,
whole-universe publication coverage, an actual host binding and safe output.
The strict publication audit remains an independent reference, not the default
serving validation algorithm. Missing evidence is a refusal, not successful
empty. No formal GitHub `APPROVED`, activation or Phase 1 closure is inferred.

## Minimal proposed API delta, not approved signatures

| Boundary | Smallest request and invariant |
| --- | --- |
| Optional MDBX lexical reader | Read the existing payload with a supplied operation-owned read transaction; validate connection provenance and descriptor, and reuse the existing decoder |
| Candidate adapter | Consume that lexical view plus approved eligibility evidence; preserve complete persistent resource/projection observations, work counts and truncation |
| Existing snapshot admission | Batch under the same transaction with full `ProjectionVersionRef`, resource generation and canonical checks; not repeated `admit_candidate()` calls |
| Existing facade | Explicit opt-in composition with approved M/A/F and bounded runtime context; keep existing entry points/TF/defaults and dependency-free core unchanged |
| Existing Markdown hydrator | Reuse metadata-validation/byte-verification logic under F's proposed capture/verify/revalidate rule after approval; never manufacture `Hydrated` by changing an enum |

No signature is frozen by this table. Prefer internal/optional MDBX overloads;
do not introduce generic `ITransaction`, a public executor framework or another
coordinator.

The operation owns the transaction on its creating thread and holds context,
stores, tokenizer and borrowed evidence alive until reads finish. Readers,
cursors, views and the opaque pin cannot escape or cross threads. Returned
values/bytes must own their storage. An attached connection is host-owned:
no shutdown during in-flight work and no inferred liveness from `shared_ptr`.

Use the execution owner's runtime cancellation/deadline contract, not mutable
fields in the value query. Bound reconstruction (payload/active-state limits),
posting visits, candidate/authority reads, source opens, decoded/verified bytes,
refill rounds and total time/work together. Repeated terms consume actual work.
Budget/cancellation must release the transaction and return the approved explicit
non-complete outcome. No unbounded external call while holding an MDBX snapshot.

### Bounded BM25 reference implementation

`MdbxKb0RetrievalFacade::retrieve_product_bm25` is a separate, explicit opt-in
entry point. It neither changes the legacy trace/retrieval routes nor creates
an authority provider. The host provides already opened canonical, lexical and
source handles, which the reader checks against the facade's exact environment
and namespace. Opening or recovering stores belongs to the host before the
operation; this query takes only read transactions and cannot create DBIs.
A trusted local host supplies the exact scope/descriptor, namespace, subject,
audience, approved query and limit, and grants through T1.
The host must authenticate the subject and keep those grants immutable for the
operation. The local monotonic deadline bounds their lifetime; it cannot turn a
copied revocable decision into an immutable approval. Only exact authorized
unit/projection/source/range bindings enter the candidate accumulator. The
host must separately accept whole-environment influence on timing and coarse
outcomes for the actual audience. Without that approval the route refuses before
T0. In particular, rows from other scopes consume primary census budget, and
an unrelated commit can invalidate the T1 witness. Opting in is not permission
to deliver any additional identity or bytes. The route is not for a hostile
observer or a host that cannot approve this exposure.

The reference admits only Original with StandardTokenizer and the existing
`original@1`, `standard-v1`, `lowercase-v1` lexical identity. It refuses filters,
embedding queries and a zero requested result count. The caller must publish
the selected persistent lexical index separately; Raw Markdown ingestion does
not activate or populate this derived route. T0 independently censuses the
primary Chunk envelopes and confirms current Original body and manifest
evidence for every Active row.
Unproved Active rows, tokenless inputs and missing or mismatched lexical
publication refuse the operation. Non-active rows do not rank; their primary
storage still consumes census budget. Strict B1 decodes the flat value once,
matches the complete normalized publication, and builds only requested
postings. Strict B0 remains an independent control, not a preliminary replay.

The ceiling is 128 primary rows, 256 KiB primary payload, 4 KiB query and 32
terms, 256 KiB flat payload, 8,192 expected token occurrences and up to 8,192
constructed and visited postings each. Point projection, unit and manifest
reads have fixed 64 KiB limits and manifest checks are capped at 32 records per
read. In addition, a single 256 KiB metadata allowance covers the primary
census, Original projection and manifest reads, repeated point reads during
admission, and the typed join and artifact catalog. Each serialized lookup
key and accepted value is charged before decoding; repeating a read charges
it again. The census takes the lesser of the remaining aggregate allowance
and its own cap. The flat lexical payload keeps its separate allowance.
T1 needs only a same-environment native snapshot identity check, no extra
metadata decode. At most 16 candidates are admitted; at most 16 CAS attempts and 8 MiB
of whole-object verification can produce at most 256 KiB of owned bytes.
Lowered budgets never permit fallback or partial success. These are bounds
on the stated work, not a heap or latency SLA.

After T0, CAS verification retains the whole ranked window privately. T1
requires the same MDBX environment and unchanged native revision before the
operation releases final top-K. The product response carries only unit IDs and
verified bytes; scores, provenance details, counters and raw diagnostics are
not emitted. Typed query, authority, budget, publication/frontier and source
refusals all carry an empty hit list; an independently covered genuine miss
may return empty `Complete`. Hosts requiring revocation or side-channel
isolation must not use this profile.

The [public C++17 consumer](../packaging/consumers/common/mdbx_kb0_product_bm25_consumer.cpp)
imports a real fixture, closes its writer, reopens the store, and exercises the
same route from normal and relocated package prefixes. Its `--measure` mode
times only full facade calls (authority checks, primary census, publication
matching, scoring, admission, CAS and T1); import, reopen, validation of the
returned hit and CSV formatting are outside the timed interval. After the
initial correctness call and four warmups, it emits 50 raw samples for one
fixed Chunk, one fixed query and `K=1`.

On the initial Draft head `6c591fa4`, before requiring host-opened handles,
two Windows x64 GNU 15.2 Release repetitions on that fixture yielded
nearest-rank p50/p95 of 2.55/44.67 ms with a compiler running and 4.05/316.02 ms
without one visible at start. The unstable upper tail is observational only:
these are repeated samples, not independent workload coverage or a
performance comparison. The raw local CSV files are
`full-facade-concurrent-smoke.csv` (SHA-256 `21d86d7607e1415548db78d2879d46e9c3b07f00d794f62cddb1f847d83b74f3`)
and `full-facade-no-compiler-visible.csv` (SHA-256 `fa3eb96642621e375849ed6e3be6c38ba775e59801bb9d5873c9d78c4f80d364`).

The host-opened corrective ran the same 50-sample smoke at 2.57/3.85 ms p50/p95
(`full-facade-host-opened-smoke.csv`, SHA-256
`a50ce50b5f3be00bf8964a48c6a56ae98250d84941462eb2936a28b41de2d0c4`).
Setup of the now host-opened handles was outside that interval. None of the
runs establishes a matched full-route B0/B1 result or a stable tail. The
corrective regression instead proves the read completes under another native
writer and that an unrelated scope's extra row can exhaust an exact census
budget only when the host elected this environment-sensitive profile.
Runtime cancellation, high-load qualification, and dynamic host policy remain open.

## Explicit Product Exact Dot parity slice

`MdbxKb0RetrievalFacade::retrieve_product_exact_dot` is a separate opt-in
route over the same read-only Raw Markdown publication and source gate. It
accepts one finite FP32 vector, without text, metadata predicates or fallback.
It does not normalize the input, perform cosine or L2 scoring, invoke an
embedder, or change the legacy and Product BM25 defaults.

The trusted host opens the exact generation store and common canonical/source
handles before retrieval. The immutable request grant binds the namespace,
named index, selected generation ID, full space descriptor (including
model, recipe and dimensions), exact FP32 query bytes, requested K and
the authorized unit/projection/source-range targets. It separately accepts
the ranking population and whole-environment influence. The host, not the
facade, attests embedding provenance and keeps the decision valid through
release. A grant for one generation is refused while another is selected,
even if both are compatible. This is not a permanent revocation if the
approved immutable generation is reselected before T0.

Both product routes use the actual primary census and active Original/manifest
checks in the same T0. For Exact Dot, the durable generation must prove complete
equality to that independent current population, including full projection
versions and source revision bindings. A selected generation can pass its own
completion validation and still be refused because it omits a current Chunk.
Only authorized targets are scored; zero and negative scores still count.
Dot uses the durable scorer's double accumulation and numeric unit-ID tie
break. The entire bounded window is admitted before typed source preparation,
whole-object CAS verification outside T0, and a final environment/transaction
identity and grant expiration check in T1. K is applied only then. Neither
scores nor generation identifiers are returned. Failure of any admitted
source suppresses even an already verified higher-ranked result.

The shared primary, canonical metadata, source and CAS limits remain literal.
Exact Dot additionally caps generation value payloads at 1 MiB, variable
binding inputs at 256 KiB and scored coordinates at 32,768. The common query
budget applies to FP32 bytes; the lexical payload and postings fields are not
used. The candidate cap bounds the authorized dot window, not the independent
canonical population. The installed header exposes no generation-read seam,
and the route requires no new DBI or format migration. These are bounded
reference semantics, not large-corpus, dynamic-revocation or Hybrid evidence.

## Explicit Product Hybrid reference

`MdbxKb0RetrievalFacade::retrieve_product_hybrid` is a distinct opt-in
bounded composition of the two Product routes above. It requires text and
one compatible finite FP32 dot vector; the combined input must fit the
common query byte budget. Neither standalone route implicitly dispatches
here. No metadata predicates, second read snapshot, fallback, production
default, or new persistent format are involved.

The host must approve fusion explicitly using `ReciprocalRank60` and supply
both operation-bound approvals. Text is bound by the lexical grant, the
exact bytes and generation by the semantic grant. Their subject, audience,
namespace, requested final K, and complete typed allowlist must agree;
allowlist order does not matter. The earlier expiry applies. Individual
grants for different audiences or even for the same unit with a different
range/version are not combinable.

Both index windows must be complete against the **same independently checked
current population in T0**. Authorization restricts both arms before rank.
RRF adds `1 / (60 + rank)` per arm using one-based ranks, with zero
contribution from a completed arm that did not rank that unit. Dot ranks
every eligible unit, including negative scores; BM25 may have a genuine
miss. The union uses the checked numeric unit identity and exact
cross-multiplication of the rank fractions, with smaller unit ID breaking
ties. Completeness, not successful prefix ranking, is required from both
arms. A budget exit or publication gap in either arm suppresses the entire
response.

The whole operation shares the candidate limit and a single canonical/source
metadata allowance, including the BM25 repeat admission reads. Lexical
payload/postings and Exact generation/binding/coordinate limits hold
independently. The union is prepared and verified once through the common
CAS gate, then released only after the common T1 check and final K. No
scores, arm ranks, or generation IDs are disclosed. This validates a
bounded reference behavior, not relevance gains or scaling under load.

## Fail-closed acceptance matrix

`E1`–`E6` below are **existing component checks**, not new product-path proofs.
**SPEC** means a required future executable scenario, not a passing test.
The first PR adds scenarios only; unsupported authorities may later use explicit
test doubles to exercise composition, never a production policy or a duplicate
reference engine. Existing component coverage does not close a SPEC gate.

| Case | Fixture / intentional counterexample | Required observation | Existing evidence / product gap |
| --- | --- | --- | --- |
| A01 BM25 | Fixed token stream, repeated terms, unequal lengths, equal scores; filtered membership | Frozen numeric goldens within `1e-6`; exact-index parity within `1e-5`; stable canonical-ID order; eligibility does not change the explicitly authorized ranking population | E1 unfiltered subset; full/filtered product replay SPEC |
| A02 Empty/no-match | Empty text, zero limit, tokenless text; absent term in a valid query | Preserve declared unsupported/zero-limit semantics; genuine no-match is distinct from failed admission | E1/E2 have different entry-point edge semantics; unified product mapping SPEC |
| A03 Freshness | Replace/supersede projection or advance unit revision after generation | No stale text/bytes; full projection version, not just unit revision, checked at F | E1/E3; common generation/admission frontier SPEC |
| A04 Delete | Canonical unit erased/tombstoned while lexical row remains | No current product hit, no resurrection after reopen | E1/E2; product/reopen SPEC |
| A05 Source revision | Same URI with different resource generation/digest; stale artifact join | Reject substitution; no newer or similar source bytes | E1/E4/E5; shared query F SPEC |
| A06 Manifest/scope | Missing/inactive manifest or canonical scope differs from query | No admitted product hit; failure not silently relabelled a no-match | E1/E2/E3; policy-safe product outcome SPEC |
| A07 Metadata AND | Two predicates; one wrong or missing, then both matching | Only all exact conjuncts pass; missing supported key never ignored | Current route unsupported; authority-qualified positive/negative SPEC (M) |
| A08 Metadata evidence | Matching copied/stale metadata; unsupported predicate; unreadable authority; operational field changes without unit-revision increment | No allow from copied/stale evidence; explicit unsupported/failure instead of absent-field non-match or successful empty | E1/E2 unsupported subset; M/F integration SPEC |
| A09 Denied leader | Highest BM25 scorer denied, next scorer allowed, K=1 | Leader never becomes visible candidate/hit; next eligible verified unit wins without early-K loss | SPEC (A/F); E1's stale/scope rejection is not ACL proof |
| A10 Missing/error policy | Missing/stale allow, callback failure, authority budget exhausted | Fail closed, explicit non-success/incompleteness, never infer allow from scope | SPEC (A) |
| A11 Policy change | Local grant validity cannot be established through T1; or dynamic grant/revocation evidence changes between T0 and T1 | Refuse the local request without valid evidence. For the future dynamic profile, discard the whole pending result/bytes/trace; no mixed-policy pruning or hidden retry | SPEC (A/F); dynamic extension remains open |
| A12 Truncation | Cap candidates, postings or terms so better eligible matches may be omitted | No exhaustive `Complete`/`Exact`; mapped failure retained through admission | E1 candidate/posting subset; final product mapping SPEC |
| A13 Dedup/refill | Duplicate canonical ID or conflicting revision; leader rejected; insufficient window | One logical hit after checks; conflict rejected; bounded refill or explicit incomplete result | E1 duplicate rejection/window subset; product dedup/refill SPEC |
| A14 Mixed publication | Publish replacement or add an unselected higher scorer between T0 and T1; ABA change; interrupt membership publication | Whole-query witness detects change even if selected hits match; reject mixed/incomplete evidence; no "snapshot-consistent" claim from admission alone | E3 final-admission race only; E4 hydration race only; whole-query SPEC |
| A15 Hydration | Current preview; missing/corrupt CAS, wrong quote/range/UTF-8 or verification cap | `SummaryOnly` never promoted; only authorized exact verified bytes count as hydrated hits | E4/E5/E6 bounded Markdown; authorized query-frontier integration SPEC |
| A16 Ordinary trace | Denied/stale protected leader; sentinel ID/path/text in backend error; varying raw scores/counters; absent ranking-population grant; disclosure absent, granted, then revoked | Refuse an unapproved ranking population; no protected identities/content/diagnostics in ordinary channels; default omission, not zero masking; only expressly permitted fields disclosed under agreed A/F evidence | SPEC (A/F); existing DTO/trace is not omission/redaction proof |
| A17 Work/lifetime | Exhaust each budget, cancel mid-read/refill, attempt foreign-context evidence | No hidden scan/refill or leaked pin; explicit outcome and no completeness upgrade | E1/E2 budget subset; cancellation/provenance/product envelope SPEC |
| A18 Reopen | Update/delete then close all handles; reopen same process, then distinct writer/reader processes | IDs/scores/order and eligibility/source bindings preserved; fail-closed faults still rejected | E1/E6 same-process subsets; full product fresh-process SPEC |

### Existing executable checks and their limits

CTest names below are registered in [`tests/CMakeLists.txt`](../tests/CMakeLists.txt).
Source inspection at the audited baseline establishes their assertions; the
accepted [integration report](https://github.com/LimiNode/agent-memory-cpp/pull/687#issuecomment-7084894114)
and its final-main checks are historical component evidence, not a new product
qualification run or a source rebind to this documentation commit.

| Key | CTest name / fixture | Evidence boundary |
| --- | --- | --- |
| E1 | `agent_memory_mdbx_persistent_lexical_candidate_adapter_test` ([source](../tests/infrastructure/mdbx/mdbx_persistent_lexical_candidate_adapter_test.cpp)) | Actual persisted BM25; independent score literals; canonical admission uses test-double stores; same-process lexical reopen |
| E2 | `agent_memory_revision_bound_retrieval_test` ([source](../tests/retrieval/revision_bound_retrieval_test.cpp)) | Generic admission/status/budget/unsupported checks, not MDBX snapshot or authorization |
| E3 | `agent_memory_mdbx_snapshot_revision_bound_retriever_test` ([source](../tests/infrastructure/mdbx/mdbx_snapshot_revision_bound_retriever_test.cpp)) | Real MDBX final admission/facade trace races; legacy rebuilt ranking, no persistent-generation frontier |
| E4 | `agent_memory_mdbx_authoritative_article_hydration_test` ([source](../tests/infrastructure/mdbx/mdbx_authoritative_article_hydration_test.cpp)) | Typed join, CAS/quote/span verification and final metadata races, not application access admission |
| E5 | `agent_memory_mdbx_verified_artifact_hydration_test` ([source](../tests/infrastructure/mdbx/mdbx_verified_artifact_hydration_test.cpp)) | Artifact digest/range/missing/recovery, not query membership |
| E6 | `agent_memory_mdbx_raw_markdown_product_ingestion_test` ([source](../tests/infrastructure/mdbx/mdbx_raw_markdown_product_ingestion_test.cpp)) | Existing import/rebuilt-candidate/byte-hydration composition and same-process reopen, not persistent BM25 or ACL |

The separate `agent_memory_flat_markdown_consumer` driver already exercises
fresh processes for a canonical/rebuilt-lexical path; it is not A18 evidence for
the proposed persistent BM25 route. E1's next-current-hit selection is a local
test loop, not a product final-K/refill implementation. Neither is promoted by
this proposal.

After normal MDBX-enabled test configuration from [Build and test](build-and-test.md),
build E1–E6 targets and run the focused set (PowerShell or POSIX shell):

```text
ctest --test-dir <new-task-build> -C Release --output-on-failure -R "^agent_memory_(revision_bound_retrieval|mdbx_(persistent_lexical_candidate_adapter|snapshot_revision_bound_retriever|authoritative_article_hydration|verified_artifact_hydration|raw_markdown_product_ingestion))_test$"
```

Do not execute SPEC rows through a fake engine and label them product evidence.
After owner approval, bind each to the real opt-in composition and use a small
independently enumerated eligible-set/numeric oracle plus negative mutations.

## Next slices and separate flat-reconstruction proposal

1. Review this documentation and its owning specifications independently
   before integration. Keep historical experiment sources and receipts separate.
2. Implement the transaction-aware read seams, then the minimal opt-in
   composition and applicable A01–A18 checks. Preserve legacy defaults and
   installed C++17 compatibility. Do not change Conversation Core authority.
3. Qualify the whole query, not just scoring: GNU/MSVC, Linux MDBX, applicable
   MDBX ON/OFF and installed consumers, update/delete, same/fresh-process reopen,
   publication races, correctness/completeness and source hydration. New latency,
   allocation/memory and source-open measurements must bind source/binary/input
   identities; synthetic fixtures do not establish representative quality.

Separate performance proposal: first check selective traversal of the existing
`flat-v2` payload without new persisted bytes or a duplicate decoder. The value
contains dictionary and unit inputs, not independent token posting rows; a DBI
cursor/range API alone cannot make it posting-selective. Retain full reconstruction
as the baseline; assess selective decoding versus generation-qualified reuse
only with exact pin/invalidation/lifetime semantics and whole-call costs. If no
bounded layout-preserving option is viable, report that result before proposing
a physical-layout/migration review. No WAND/BMW, BM25F or new algorithm here.

Completion is reported separately: component subset **implemented/integrated**;
target product path **not implemented/integrated/correctness-qualified**;
representative quality/performance **not qualified**; bounded M/A/F **specified**;
release eligibility **not established**. Historical importer incident
[#691](https://github.com/LimiNode/agent-memory-cpp/issues/691) stays open with
unknown root cause; no speculative importer fix or untargeted retest batch.
