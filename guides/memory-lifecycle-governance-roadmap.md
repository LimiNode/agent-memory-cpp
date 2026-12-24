# memory-lifecycle-governance-roadmap.md

Roadmap extension for memory lifecycle governance in `agent-memory-cpp`.
This document turns recent project-expansion proposals into scoped, reviewable
contracts for the core library.

Primary references:

- `Memory for Autonomous LLM Agents: Mechanisms, Evaluation, and Emerging Frontiers`
  (arXiv:2603.07670, https://arxiv.org/html/2603.07670v1) -
  write/manage/read lifecycle framing and evaluation beyond static retrieval.
- Graphiti / Zep documentation
  (https://help.getzep.com/graphiti/getting-started/overview and
  https://help.getzep.com/graphiti/working-with-data/searching) -
  bi-temporal graph pattern, provenance-aware incremental updates and
  hybrid search.
- getzep/graphiti repository (https://github.com/getzep/graphiti) and Zep
  engineering notes:
  https://blog.getzep.com/scaling-agent-memory-zep-30x/ and
  https://blog.getzep.com/graphiti-hits-20k-stars-mcp-server-1-0/ -
  episodes as source evidence, deterministic-first entity deduplication,
  search-backend separation, MCP/query-safety lessons and the OSS-vs-managed
  infrastructure boundary.
- Mem0 public repository and benchmark notes (https://github.com/mem0ai/mem0)
  - entity linking, multi-signal retrieval, temporal retrieval and
  memory-specific benchmark axes.
- Letta / MemGPT (https://github.com/letta-ai/letta) - context virtualization
  as an application/runtime pattern, not a core storage dependency.

The normative contracts in this document are self-contained. Local review
attachments are intentionally not cited: they are not portable project
evidence and cannot be resolved by another checkout or CI.

## R1

**Normative slice for the first product release, not a shipping claim.**
[Milestones](milestones.md#first-product-release-revisable-knowledge-r1) take
precedence over the M2+/proposal labels below. The
[foundations audit](audits/2026-11-23-memory-foundations-corrective-audit.md)
rules out equating transaction time with validity or treating perspective as
authorization. No parallel identity service, ontology or model is required.

| Need | At 1682c0be | Required delta / component | Acceptance case |
|---|---|---|---|
| Identity, aliases and transfers | AMXR, EntryRef, ActorRef, scoped unit ID | Tagged targets through persistence, reversible equality, non-equivalence of succession | 03, 05, 07 |
| Attribution | Conversation revisions correct imports | Source, sender, signer, controller, speaker, quoted author and subject are separate roles; scoped defaults and exceptions | 01–06 |
| Knowledge and relations | Envelope has Fact; checked MDBX creation is Chunk v2 | Accept/reject proposals, dispute exclusive claims, retain coauthors and n-ary event roles | 04, 06–10 |
| Provenance | Publication integrity, not current support | Exact revisions, alternatives of conjunctions, rule/context versions and bounded indirect explanations | 05, 09–11 |
| Time | Event and import times | Separate valid time, as-known cut, observation and decision time | 01, 02, 08 |
| Revision | Expected state on representation correction | Atomic semantic decision, idempotency, short retention and erasure | 09, 12–14 |
| Personal memory | PM1 fixtures and runtime evidence, no automatic authority | Reuse authorized prior events for open tasks, changed facts and perspectives | 06, 08, 16 |
| Access | Host authorizes a scope, not individual proof paths | Current rights at selection and delivery, even on old cuts | 13–16 |
| Derived knowledge | B2/B3 fenced direct publication | Transitive invalidation, reverse lookup, negative answers, strict re-publication and rebuild | 09–11, 14–16 |

Implementation order: scoped IDs and causal decisions, conditional commits,
durable profile, then serving, invalidation and external qualification. R1 is
opt-in; old data has **no R1 history**. Never reinterpret Chunk v2, AMXR v1,
the conversation codec, immutable records or B2/B3 manifests as revision
rows. Create a fresh explicit profile only; missing or incompatible profiles
are not current state. Migration and activation require a separate decision.

**Commands.** Repair a bad import under the source's expected revision.
A publisher edit is a new source revision; older citations do not float.
A correction about the same period is a new decision, not a rewritten quote.
A change in the world bounds periods; represent an exception as a narrower
explicit period. A removed proposal is not a withdrawn acceptance. A revoked
specific acceptance does not fall back to an account default. Losing support
means unknown, not false. Only overlapping exclusive roles in the same context
dispute each other. Identity is a supported equivalence path, not a permission,
and removing it asserts no inequality. Record sender, observer, addressee,
agreement, awareness and authorization independently.

**Time.** Use signed application ticks (UTC Unix microseconds for this
profile), never zero as a sentinel. Half-open [start,end), point events,
open and unknown bounds are distinct. Coarse dates use an explicit coverage
interval and precision; uncertain bounds cannot establish applicability.
A scope-local ordered commit cut, not client time or message arrival, orders
decisions. An old answer always uses current rights as well as the old
disclosure boundary. An unavailable cut is never silently replaced.

**Publication.** An accepted statement can have alternative complete proofs;
within one proof all inputs are required. A displayed derivation uses the
exact proof it cites. A new surviving alternative can support a statement,
not its cached answer or text citing lost evidence. Negative answers require
a completeness fence. Include the rule and any material context in the inputs.
No circular proof, silent stale worker publication or cross-subject permission
transfer. Use an explicit public withdrawal when the reason is confidential.
Direct queries, reversed lookup, ranking, paging, cached results and context
delivery must agree with the authorized full scan.

**Retention.** Full by default for authoritative decisions where permitted;
explicit shorter retention for rebuildable outputs. Journal retains transition
metadata, not old content. Revision-only retains current correctness inputs
and the revision, not old payloads, descriptions, digests or deltas. Raising
retention cannot restore discarded history. Erasure is distinct from losing
relevance, archiving, withdrawing, blocking use and losing access. It covers
all dependent representations under this profile's control, not a separately
authorized source, exported copy, retained backup or physical media. Restored
copies must reconcile outside revocations before use.

**Application boundary.** PM1 / R0–R5 inform the tests, not release thresholds.
ADELIA selects authorized conversations, supplies policy and valid-time inputs,
proposes interpretations and decides whether to accept them. Agent Memory
stores observations, scopes, proof and revisions and serves admissible
results, including still-open tasks. A signed-in account alone proves neither
who spoke nor who may read prior sessions. The application owns external
revocations, CAS reachability outside this store, host caches and backups.
A model output is at most a proposal.

### R1 acceptance ledger

These IDs are stable review targets, not claims that a configuration passed.
Check the designated outcomes independently of the full-scan oracle, then
with rebuilt views and an actual durable reopen. Verify the decision, cause,
exact revisions and negative disclosure boundary, not just hit counts.

| ID | Distinguishing outcome |
|---|---|
| 01 | Same edition: A signed it; old author A, revised B. Explain the loss for A. |
| 02 | Five-to-ten inclusive; records 46 and 47 differ. Late change, gap and exception. |
| 03 | Account and record key collision in both insertion orders; only the intended message moves. |
| 04 | Rejecting a suggestion does not withdraw an acceptance; withdrawing a specific decision does not restore a default. |
| 05 | Empty, joined, split, empty; explain intermediate changes both ways and test a surviving alternate path. |
| 06 | Direct speech, quotation, subject and observer coexist without granting access. |
| 07 | Organisations, same event, rename, successor and identity are distinct. |
| 08 | Real move vs corrected prior belief; unknown time, epoch, event time and decision time. |
| 09 | Incorrect negation corrected without rewriting the source or retaining the old summary in search. |
| 10 | Single, conjunctive, independent, opposing and circular support; no stale affirmative context in a dispute. |
| 11 | Change only the rule or material context; no obsolete worker or policy publication. |
| 12 | Full vs transition-only vs revision-only history; trimming and subsequent expansion. |
| 13 | Warming, block, erasure, sharing, quarantine, external responsibilities and re-import. |
| 14 | Conditional contention, immediate retry, interruptions, stale work and changed page permissions. |
| 15 | Invalidate an empty result and a negative summary after new membership. |
| 16 | No hidden matches, grounds or previews before ranking or at delivery, including old cuts. |

### R1 API and admission

The installed [C++17 example](../packaging/consumers/common/revision_consumer.cpp)
uses only public headers, a shared storage context and the application policy.
The same [RevisionStore](../src/agent_memory/storage/RevisionStore.hpp)
can run in memory without MDBX. The [types](../src/agent_memory/domain/RevisableKnowledge.hpp)
describe roles, not separate databases.

- Choose a unique `Space{instance, scope}` for a writable profile. Preserve
  the origin, parent, actual allocation domain and key variant in AMXR.
  Neither external numeric keys of different signedness, nor "123" and 123,
  nor an account and a message with the same spelling are interchangeable.
  Role, property, context and exact typed subject select a decision. A
  conversation entry, external record or unit names a specific source
  revision. Only lookup of an existing source lineage omits that revision.
- Read `next()` for an unallocated ID (not a reservation). Supply the exact
  expected `Version`, an opaque non-zero retry number, a principal, decision
  time and non-zero reason code. Only a trusted writer may do this. One
  successful `apply` advances the space's cut exactly once. Contention may
  require rereading the head and resubmitting. An immediate identical retry
  of the last operation is `Duplicate`; older predecessors are conflicts,
  not a persistent unbounded deduplication log. No-op edits, refusals and
  exhausted counters do not publish partial rows. Numeric operation IDs are
  scoped to a record and predecessor, not content digests. A different
  payload, decision principal, date, reason, requested storage policy or
  publication policy cannot confirm a write under a reused token. After
  erasure only the deletion token, predecessor and action can be compared:
  no second copy of the deleted decision metadata is kept for retries.
- `Create` accepts a decision or records an observation, named piece of
  evidence, rule or context. `Propose` creates a claim with no effect until
  an explicit `Accept`. `Dismiss` only cancels a proposal. `Withdraw` removes
  support; `Refute` is a distinct negative decision. Supply the unchanged
  proposition and period with explicit negative grounds. A new positive
  decision requires `Correct`, not automatic reuse of those grounds.
  `CorrectImport` fixes a representation and retains its artifact binding;
  `EditSource` advances its source revision and, if present, must provide
  a new artifact. `Correct` replaces an interpretation on its own selector.
  `ChangePeriod` changes only the validity of an **accepted** claim; it
  never reverses a refutation or withdrawal. For an actual move, end the prior
  period and record the next one; group the two decisions when a gap must
  not be visible. A statement about what was said is not a diagnosis.
- Store coauthors as multiple `Many` assertions, and participants as separate
  roles over a shared event. Use `Exclusive` to resolve competing values;
  equivalence is a currently supported path of `Same` decisions in the same
  context. `Same` is symmetric: a query at either end returns the original
  oriented decision and its exact grounds. If an applicable, authorized
  refutation contradicts any positive path inside a component, do not
  expand through the disputed component. Direct attributions still stand.
  Withdrawal alone does not contradict a surviving independent path.
  If several shortest paths exist, walk breadth-first from the requested
  party, visiting each node's eligible incident links in ascending local
  record ID order. Report the chosen links from the direct author back to
  the requested party. The index, scan, context and explanation must agree
  on this evidence, not just on message membership.
  `Successor`, similar names, receipt, agreement and authority do
  not create equivalence. Account defaults are explicit decisions, never
  inferred from an account ID. An observation needs an event time to use one.
  Specific applicable decisions override a default even after withdrawal.
  A dismissed suggestion cannot suppress it.
- `Read.valid_at` is world time. For a role of a dated act, evaluate both
  specific decisions and the account default at that act. `Read.known_at`
  is a committed cut; omit it for the present. Use `resolve` to arbitrate a
  selector and `get` to look up one record. A disputed exclusive value
  has no affirmative `get` payload and cannot support an ordinary hit or
  context. The authorized alternatives remain inspectable via `resolve`.
  `history` is a record's retained transitions. `explain` compares a party's association in both directions,
  including an intermediate join and split even if both endpoints are empty.
  Give it a visit budget. Truncated history, lack of authority and an
  exhausted budget are not evidence that a fact is false.

### R1 atomic edit groups

`plan_group` reads one predecessor and the first free ID, not a reservation.
`create(i)` names the zero-based i-th new record. Its predicted revision one
can be a proof term in another edit. Supply new records in allocation order.
The group has a nonzero operation, a predecessor and 1–64 ordinary edits;
each ID appears once. Expected revisions refer to the predecessor. Check
support, selectors, coverage and cycles against the combined result. A no-op,
unsupported overlapping cleanup, stale proof, duplicate ID or conflict
publishes nothing. A successful group publishes one cut and an ordered
vector of versions. Existing single-edit retry semantics are unchanged.

An exact retry, even after other commits and reopen, returns Duplicate
with the **original** cut and versions. Identity is scoped to the space and
predecessor; reusing the token there with a different ordered request is
a conflict. Retain one operation number and canonical request digest per
successful group, not text or a second history. These writer receipts are
not D1 append receipts, access grants, citations or evidence that a result
is still usable. Reconciliation never accepts the abandoned space.

### R1 vocabulary and addressable knowledge

Anything represented in memory can itself be the subject of other knowledge.
Use a typed source reference for an observation, an Entity with an external
key for a concept, event or process, and a Version for a specific local
statement, rule, relationship, context or other R1 record. A Version is not
an actor. Include each exact R1 subject and object in **every** alternative
proof. A correction does not silently rebind a statement about the old version.
An observation can serve as support, counterevidence, context and object of
study without re-import. Kind controls processing (e.g. observation lineage,
unique rule/context selectors, admission and projection refresh), not a
taxonomy of human memory. A leaf need not be Kind::Evidence to be a premise.

Use the optional `KnowledgeTerms` interner for application vocabulary:

```cpp
using namespace agent_memory::revision;
KnowledgeTerms terms;
auto axis = terms.axis("memory:form", "Form of memory");
auto future = terms.category("memory:prospective", "Future");
auto label = terms.classify(source, {axis, future}, {{source}}, "local");
auto query = terms.classes(source, axis);
auto predicate = terms.predicate("app:quoting", "Quotation, not agreement");
auto mention = terms.relate(speaker, predicate, quoted, {{quoted}}, "local");
```

Here source and quoted are exact Versions and speaker is an ActorRef.
Submit the resulting ordinary claims through apply or apply_group. Allow
multiple memberships per axis. Correct a category under the same selector;
an axis change requires a new claim and withdrawal, optionally in one group.
Technical tags on host Metadata carry no decision, proof or access right.
The installed revision consumer demonstrates a group with a new source,
authorship and classification. The reported_statements test represents a
conditional negative quote, participant roles and an unresolved mention
without inferring agreement or a world fact. Model n-ary relationships
using one event and predicates for each participant. A domain predicate
does not implement Same or another built-in relation.

The host owns stable names and definitions. Export manifest() alongside
the data. Before interpreting imported terms, concatenate trusted local
and incoming descriptors and construct a fresh KnowledgeTerms: conflicting
kinds or definitions fail the entire construction. Use a new name (e.g.
`app:quoting/v2`) for changed semantics. An unregistered name round-trips
as data. Without a trusted manifest the library cannot verify the meaning
of a reused name. IDs are local to the live dictionary, not serialized or
compared between processes. Persist portable names in ordinary property
and text fields. Do not overload the mutable search token dictionary:
frequencies, clears and token ID reuse do not define semantic identity.
No new DBI or code change is needed for additional terms.

### R1 derivation and delivery

Every proof is a conjunction of exact local versions. A claim supports up to
64 alternative proofs of up to 64 distinct input records each. Each proof
must justify the **entire** claim; it is not permission to embed private
evidence in a public value. For source-targeted claims and projections every
proof must include the exact corresponding observation. Put evidence-specific
prose, a citation card, summary, transformed vector or a classification output
in a projection with **one** concrete input set. Bind material context and
rule versions as well as input bytes. A view with alternatives exposes only
one authorized surviving proof. It must not be used as a claim that every
other proof remains available. A withdrawn or changed premise invalidates
the dependent path transitively; an exact version does not float to its
successor. Reference cycles are rejected. At admission the logical dependency
graph, including inactive alternatives, may contain at most 128 records
on any path starting at the proposed record. Count both that record and
the terminal premise. A longer path is invalid, not a successful write
that immediately requires recomputation.

Arbitration can require checking another decision's own proof without
adding it to the original proof path. Independent proofs each have their
own 128-record limit; nested evaluation shares a cycle guard and a limit
of 256 simultaneously active records. That is a stack limit, not a
bound on the number of records visited. If evaluation reaches an unhandled
branch beyond this limit, abort the read with `Exhausted` and no payload,
continuation or partial explanation. Do not treat a rival that could not
be evaluated as refuted or absent. A later alternative is not attempted
after exhaustion.

For an authorized historical read, a **missing retained body** is not
evidence against a claim. This also applies to an indirect premise or to
a competing decision whose loss could silently turn a dispute into an
affirmative answer. Return `HistoryUnavailable` without a partial answer,
page, context or diff when the distinction matters. In a conjunction,
another definitively ineligible term already rules out that path. An
independently complete alternative may still justify the claim. Denied
or permanently erased premises must not produce a history-gap signal.
This is a historical completeness check, not an instruction to serve
an earlier body on a current read.

When the old role decision itself is retained, a missing premise on
another party's unrelated act or on a different role is not a gap in
this lookup. Check all competing decisions on a possible observation,
including account defaults, exceptions and authorized aliases. If the
role decision itself is gone, its old object cannot be inferred from
the current one. The scan must observe the same distinction without
relying on a reverse index.

The host names complete populations via opaque `topic` metadata and uses
`coverage(topic)` on negative or aggregate outputs. Membership and semantic
dependency changes fence existing aggregates in the same commit, including
the first invalid cut for retained history. A later return to an identical
population does not undo that invalidation. Incomplete topic assignment,
omitted inputs, audience-specific negatives published as universal results
and external edits that were never submitted are not detectable. This is
not an omniscient extractor. Do not copy external source bytes behind a
reference without a corresponding observation and a revocation path.

`Publish` requires the observed policy number and exact inputs. `advance_policy`
changes that number by compare-and-advance; it withdraws admission for the
earlier projection policy even on old cuts, not the underlying truth. Use
`pending()` from a trusted host to discover outstanding recomputation IDs;
it is not a user-facing list or a work lease. Old workers must still use
the expected record version, inputs and policy. Nothing runs in background.

For `Read`, pass a nonempty audience, a host authorization generation and a
pure, non-reentrant callback. Current and retained-version grants are both
required. Reset the generation on any authorization change. An empty label
denotes **separate authority to disclose journal metadata** after dropping
the earlier contents. Do not grant it by default. Numeric cuts, raw writer
results, policy, work and cleanup counts are trusted maintenance metadata,
not values to forward to arbitrary readers.

`search` admits accessible records **before** temporary lexical statistics,
exact cosine retrieval or RRF (offset 60). Use a complete embedding recipe
including dimensionality and any attributed inputs. Only reuse a plain-text
embedding if its entire input is unchanged. Role lookup returns observations
and their authorized path. Read::max_visits is a shared per-call computational
allowance across admission, proof paths, joins and nested historical views; it
is not a latency SLA. max_candidates remains a separate admitted-candidate
limit. Both kinds of exhaustion return no partial page or continuation.
full_scan omits reverse postings as a correctness control. The
current postings are rebuildable. Historical roles build request-local
postings, not a fully versioned persistent index. This is the exact R1
profile; it does not activate the general Product Search route, ANN, provider
inference or the conversation Current lane.

A cursor and a `Prepared` page are local to the same open attachment, cut,
audience, authorization generation, time and semantic query. They retain
host inputs, never hydrated answer bodies. `deliver` recomputes admission
and checks the ordered versions. Use `context` at handoff for a byte-limited
result with citations. Restart on `Stale`; never continue on a different
generation silently. Any raw strings, embeddings, citations or exported
pages already delivered are now the host's responsibility.

### R1 storage and forgetting

| Request | What remains, and what can be recovered |
|---|---|
| `Full` | All retained values and authorized grounds. The default for observations and authoritative knowledge, unless the application needs a shorter policy. |
| `Journal` | Current value plus authorized transition version, cut, time, action and reason code; no old values or proof bodies. |
| `RevisionOnly` | Current value, revision and current correctness metadata, with no transition list. Default for reproducible projections. |
| `SetRetention` | Trim existing history immediately, including dependent historical bodies. A missing input may leave a content-free `Pending` slot until a fresh decision. Increasing depth starts at what remains. |
| `Demote` / `Archive` | Lower ranking tier / no ordinary search or context. Direct authorized lookup remains possible. |
| `Block` | Bar use now, including through old versions and dependent paths. `Reinstate` removes the restriction, never simultaneously accepts a withdrawn claim. |
| `Erase` | Remove the managed body, all its earlier versions, dependent representations and postings. Keep only a non-reusable ID and the metadata needed to enforce the prohibition. There is no undo. |
| `PruneProof` (output only) | A claim survives cleanup on an independent proof. Advance its version at the cleanup cut and drop the removed paths. This is a system transition, not a new assertion by the previous author or a disclosure of the cleanup request. |

For `PruneProof`, the exact registration point is `since`. There is no
decision principal, wall-clock timestamp or user reason: the actor is
empty, `recorded_at` is absent and reason zero is reserved. The same
rule applies to the restricted journal. User edits require a principal,
an explicit tick (including zero) and a nonzero reason. Existing action
tags retain their encoding. The appended output tag has no decision audit
body; journal time and reason slots are reserved zeroes for this tag only.
Older draft readers refuse this unknown action; do not infer missing
metadata or migrate a previous research profile.

Treat selectors, scope names, topic labels, rule identifiers, access labels
and reason codes as opaque non-content metadata. Do not put forgotten prose
in these fields. A selector ban prevents fresh intake including acceptance of
an earlier suggestion. An independently admitted record is not a new import.
Erasing a suggestion alone is not a decision ban. The host must not generate
a different identity to work around an existing prohibition. `preserve_source`
on an observation requires Full and bars erasure. Reject conflicting policies
before import. Do not change bytes under an immutable artifact ID.

The cleanup receipt counts removed dependent heads and surviving profile
references to shared artifacts (including retained versions), not unique
files. The index indicator means the affected disposable postings were
updated consistently. Dropping old bodies is not an instruction to destroy
an independent source containing the same fact. Treat `external_pending` as
a reminder to reconcile other handles, caches, exports, CAS retention,
snapshots, backups and media with their owners. No physical media erasure
or cleanup of data already copied by callers is asserted. An old open handle
checks the committed header and refreshes before its next operation; discard
idle attachments when releasing their process-local copies is required.

**Durable attachment.** Reserve a dedicated prefix. The default
`OpenMode::OpenOrCreate` creates only when absent, otherwise it validates the
existing profile. `OpenExisting` refuses absence. `CreateNew` refuses any
existing table. No mode populates an existing empty DBI, changes the ordering,
or retries a failed open as creation. `RecoveryMode::Normal` does not release
quarantine. `Restored` requires `OpenExisting`, never implicit creation.

On the pinned provider `b28ce3a9`, table construction owns its transaction.
Serialize R1 attachment locally, and exclude other processes and unrelated
DDL during initialization. A failure between DBI creation and header commit
leaves an incomplete table: refuse it; the host must resolve it explicitly.
With typed transactional setup, inspect and create with the initial header in
one writer. A subsequent read-only strict open binds the committed table.
An attached connection must support the wrapper's built-in key binding.
The dedicated `<prefix>_revision_r1` integer-key table uses key zero for the
`AMRK0002H` header and one `AMRK0001R` row per local ID. Group receipts
(`AMRK0002G`) descend from UINT64_MAX in commit order in the same DBI.
Check the count, predecessor order and allocation bounds on reload. Old
`AMRK0001H` profiles retain the one-ID-per-cut invariant and single edits;
they refuse groups and exact R1 targets without automatic conversion.
In the experimental AMRK0002 profile, appended target tag 6 holds local
ID and revision, with the space inherited from the header. Old tags are
unchanged. Earlier draft readers cannot read the new tag. Rebuild static
consumers and update exhaustive visitors of Target. Each value is limited
to 64 MiB **including history**. Unsigned fixed-width fields are big-endian
inside the values; lengths use four bytes, ticks use 64-bit two's complement,
vectors use IEEE binary32, and external keys retain their AMXR encoding.
The physical DBI and value codec are not a portable backup protocol. Unknown
tags and incompatible formats are refused. No migration of old rows is
implied. Format or storage failures are exceptions, not empty results.

Header and changed rows commit together after checking the predecessor in
one write transaction. Reads use a committed header; opening or observing a
different cut loads and validates the retained profile and rebuilds indexes.
Full history increases row rewrite cost. This reference path trades startup,
space and multi-handle refresh for simple atomicity. It is not a large-store
latency qualification.

**Explicit revision symbols (experimental AMRK0004, not an upgrade).**
The compact profile is only for a small, shared, non-sensitive vocabulary
whose names have a stable public meaning. Leave OpenOptions::symbols empty
for AMRK0001/2. Opt in at creation. Use the same ordered manifest on
reopen. An attachment missing a published definition, or presenting a
different name, namespace, definition version or definition at any
published position, refuses the profile. Never retry by creating a table.
The trusted host distributes descriptors with a backup or export and
retains them through restore. There is no ambient registry.

```cpp
using namespace agent_memory::revision;
auto names = std::make_shared<const RevisionSymbols>(
    std::vector<SymbolDescriptor>{
        {SymbolKind::AccessLabel, "team", 1, "Project members"},
        {SymbolKind::Context, "team", 1, "Project work"}
    });
auto records = MdbxRevisionStore::open(context, space, "work",
    {OpenMode::OpenOrCreate, RecoveryMode::Normal, names});
Content body;
body.access = "team";   // normal API, not an authorization decision
auto label = names->resolve<SymbolKind::AccessLabel>("team").value();
body.access = names->describe(label).name; // an already-resolved handle
```

- A handle belongs to one immutable manifest, not to an arbitrary store.
  Share it with readers; do not retain references past the manifest's
  lifetime. Explicit UI aliases resolve to canonical names. They cannot
  change bytes, semantic identity or permissions. A presentation rename
  affects no rows. A new meaning requires a new qualified name and version.
  Archived names stay reserved, even when no record uses them. Retire
  them in the host UI; do not physically remove or reuse their numbers.
  Erasing a record removes the managed content per R1, **not** shared
  vocabulary. Private, mutable or individually forgettable labels belong
  outside the vocabulary. The host must also clear its derived caches,
  aliases and exports. An older copy needs the usual restore quarantine,
  a fresh instance, and re-resolution from descriptors.
- One immutable ordered manifest (1..65536 entries) may be extended at
  the tail. The next accepted transaction writing a slot registers the
  entire pending suffix, not one row per occurrence. Races serialize
  through the existing predecessor comparison. A conflicting extension
  cannot change an assigned meaning. A failed operation publishes neither
  descriptors nor slots. Repeated compatible opens and duplicate edits
  publish nothing. Concurrent readers have immutable snapshots; no global
  interner or lock is introduced.
- Header AMRK0004H adds a four-byte count after receipt_count. The
  existing integer DBI stores blocks of up to 128 AMRK0004D descriptors
  at 2^63 + one-based block index. Only the last partial block may be
  extended after checking its exact prefix. Normal IDs stay below 2^63 and
  receipts descend without overlap. Row string lengths use the formerly
  impossible high bit to distinguish four-byte typed references from
  literal lengths. A wrong kind, zero, unpublished or foreign reference
  fails validation. R1 operation witnesses stay portable and literal.
  As with other slots, structural validation does not detect arbitrary
  coordinated replacement of one valid reference by another.
- Coverage headers, source prose, locators, actor names and ordinary text
  remain literal. Only declared canonical access labels, contexts, topics,
  recipes and encoded KnowledgeTerms axes, categories and predicates in
  the corresponding fields are eligible. An embedding **space** has no
  independent Content field: its name can be resolved in the same schema,
  never substituted for an embedding recipe. The adapter expands names on
  read before the domain engine sees them. No claim of faster scoring,
  smaller in-memory rows or automatic interning. Import into another
  profile by compatible meanings and portable rows, never raw ordinals;
  `names->with_imported(foreign)` preserves the local order, admits new
  descriptors and refuses conflicting definitions before combining them.
  This transfers a schema, not records, grants, templates or UI aliases.
- The lexical dictionary's document frequencies and clear semantics and
  the document/block-only #658 mapping cannot represent these names.
  KnowledgeTerms still owns the original classification grammar. Its
  ephemeral IDs are not persisted. The manifest uses its term validation,
  not a second ontology, and ordinary MDBX Containers transactions.

**Explicit restore only.** A host that restores a copy must attach it
with `{OpenMode::OpenExisting, RecoveryMode::Restored}` before making it available. This commits a quarantine
which survives reopening. Obtain a complete list of revoked IDs for that
snapshot from outside its rollback boundary. Use `reconcile` with that
snapshot's space, the list (possibly empty) and a unique fresh instance
name. Keep the scope. Cleanup and the branch change commit together;
relative references now resolve in the new instance. Discard old handles,
cursors, pending work and old-instance versions. Reopen using the new name.
An unknown revoked ID or a non-erasable source cannot silently release
quarantine. Stay offline if mapping or external revocations are uncertain.
The host owns instance uniqueness, former-to-new reference mapping and
checks on future imports. Ordinary opening cannot detect an undeclared,
internally consistent rollback. No global freshness service is required.

### Personal memory: reuse and limits

The [PM1 protocol at 296e4d8a](https://github.com/LimiNode/agent-memory-cpp/blob/296e4d8ad27fe6f0fe845dfe808bab0d2bb73bc6/tools/personal-memory-lab/PROTOCOL.md)
uses R0–R5 as **study arms**. They are not roadmap levels; its R1 is not
the release identifier in this guide. Keep the
[measured limits](https://github.com/LimiNode/agent-memory-cpp/blob/296e4d8ad27fe6f0fe845dfe808bab0d2bb73bc6/guides/experiments/2026-12-21-personal-memory.md):
the evaluator's labels are not runtime evidence. A successful lookup does
not prove that evidence entered a prompt, was believed, or authorized action.

| Arm | R1 library surface | Application responsibility |
|---|---|---|
| R0 raw | Exact typed observations | Select allowed conversations |
| R1 raw + metadata | Independent speaker/author/observer decisions | Verify asserted roles and issue grants |
| R2 generic projections | Materialized text, exact supports | Supply extraction and recomputation |
| R3 subject/author | Role-specific reverse lookup | Choose identity and context rules |
| R4 thematic + temporal | Select by domain time and knowledge cut, include evidence | Choose topics, coverage and presentation |
| R5 follow-up | Another bounded authorized query | Decide whether to ask, charge budget and validate the answer |

In `between_conversations`, an accepted open review is still recalled after
a proposed cancellation. A verified completion makes the old card stale.
Revoking the earlier conversation suppresses that card (including on the
old cut) without deleting the independent new message. Keep the two
participants as typed roles on one event. An alias does not identify their
permissions. The ADELIA-side same-speaker correction guard (#365,
`1442ba89`) still applies in its own domain. This is a synthetic C++ control,
not a new ADELIA integration or a repeat of the PM1 answer experiment.

## 1. Boundary

`agent-memory-cpp` is the embedded memory/retrieval core. It owns durable
memory records, evidence, provenance, lifecycle state, mutation policies,
retrieval plans and evaluation traces.

Sibling agent/runtime projects own:

- user mental models and theory-of-mind hypotheses;
- online consultation flows and post-session coaching logic;
- event-driven workflow orchestration;
- prompt/reasoning/process reward models;
- UI, ASR/TTS, browser automation and agent loops.

The core may store evidence that those layers use. It should not directly
declare hidden mental states as facts unless an application-specific adapter
persists them as ordinary, provenance-backed knowledge units.

The separation between memory evolution, agent behavior evolution and model
adaptation is owned by the [runtime integration boundary](agent-runtime-integration-roadmap.md#memory-behavior-and-model-adaptation-boundaries).
This document owns memory admission and lifecycle semantics; those semantics do
not grant behavior activation, training eligibility or action authority.

`external/mdbx-containers` should stay domain-neutral. It may provide typed
tables, range indexes, reverse indexes, relation indexes, multi-table atomic
writes and large-value/blob helpers. It should not know about
`KnowledgeUnitKind`, `MemoryRelationKind`, user models or agent policies.

## 2. Write / Manage / Read Policy SPI

The existing `WritePolicy` remains the low-level mechanical gate for flush,
importance, dedupe, supersede and merge thresholds. M2+ should add a higher
level policy SPI around the autonomous memory lifecycle:

```cpp
class IMemoryWritePolicy;
class IMemoryManagementPolicy;
class IMemoryReadPolicy;

struct MemoryWriteDecision {
    bool store_raw = false;
    bool create_atomic_units = false;
    bool schedule_consolidation = false;
    double importance = 0.0;
    std::optional<double> confidence;
    RetentionClass retention;
};

enum class MemoryManagementAction : uint8_t {
    Keep,
    Supersede,
    Merge,
    Deprecate,
    Erase,
    Revalidate,
    RequestEvidence
};

struct MemoryReadPlan {
    std::vector<RetrieverSpec> retrievers;
    bool use_graph_expansion = false;
    bool require_temporal_reasoning = false;
    bool require_causal_evidence = false;
    std::size_t candidate_limit = 100;
    std::size_t final_limit = 20;
    std::size_t token_budget = 3000;
    Duration latency_budget;
};
```

Policy decisions must be traceable. A write or management action should record
the policy id/version, evidence refs, confidence and resulting primary/index
deltas. This keeps autonomous consolidation auditable without hard-coding one
agent behavior into the storage layer.

## 3. AM-13: Bi-Temporal Knowledge

Beyond [R1](#r1), AM-13 remains an M2+ candidate, not a full temporal query
subsystem. Before its implementation or persistent-format freeze, complete the
[Temporal Semantics Audit](audits/2026-11-23-memory-foundations-corrective-audit.md#2-temporal-semantics-audit):
reconcile legacy zero-sentinel and optional-bound sketches, interval/uncertainty
semantics and distinct time owners. Reuse the existing T0 frontier/visibility
rules; do not add universal timestamps or change Conversation codec bytes.

Current `TemporalComponent` is a single-axis validity component. M2+ should add
an explicit bi-temporal component for workloads that must distinguish source
validity time from the time when the agent recorded or invalidated the claim.

```cpp
struct BiTemporalComponent {
    std::optional<std::int64_t> valid_from_ms;
    std::optional<std::int64_t> valid_until_ms;
    std::int64_t recorded_at_ms = 0;
    std::optional<std::int64_t> invalidated_at_ms;
    std::optional<RuntimeSequence> recorded_sequence;
    std::optional<RuntimeSequence> invalidated_sequence;
};

enum class TemporalQueryKind : std::uint8_t {
    ActiveAt,
    KnownAt,
    ActiveAtKnownAt,
    InvalidatedAfter,
    KnownAtSequence,
};

struct TemporalQuery {
    TemporalQueryKind kind = TemporalQueryKind::ActiveAt;
    std::optional<std::int64_t> valid_time_ms;
    std::optional<std::int64_t> recorded_cutoff_ms;
    std::optional<std::int64_t> invalidated_after_ms;
    std::optional<RuntimeSequence> sequence_cutoff;
};
```

Required query forms:

- `active_at(valid_time_ms)`: facts valid at a source-world time.
- `known_at(recorded_cutoff_ms)`: facts the agent had recorded by a time.
- `active_at(valid_time_ms, recorded_cutoff_ms)`: what the agent would have
  believed at a past point, excluding later corrections.
- `invalidated_after(recorded_time_ms)`: audit and contradiction review.
- `known_at_sequence(sequence)`: what a runtime component could have known when
  an external event sequence was processed.

Here recorded-time "known" or "believed" means the declared historical record
view, not proof of observer endorsement, authorization, successful retrieval or
actual decision use. Those distinctions belong to the perspective/awareness
audit and must not be inferred from temporal eligibility alone.

`recorded_sequence` and `invalidated_sequence` are optional producer-origin
runtime log positions. `RuntimeSequence` is specified in
[`agent-runtime-integration-roadmap.md`](agent-runtime-integration-roadmap.md).
Sequence values are numerically ordered only inside one runtime/replica origin.
They are useful for agent runtimes that have a durable event log and need
deterministic replay or "what did component X know at decision Y?" audits.
For imported or reconciled occurrences, `KnownAtSequence` uses append-only
`KnowledgeVisibilityReceipt` records for the querying origin; a producer's
sequence never implies visibility at another replica. One receipt exists for
each `(GlobalKnowledgeUnitId, RuntimeOriginKey)` first-visible fact; a
conflicting sequence or evidence is preserved as an import conflict for
reconciliation, not accepted as a second visibility time.

For ordinary context construction, the same origin-scoped replay frontier also
excludes a unit when an invalidation, reconciliation, or superseding transition
was visible at or before the requested sequence. A transition after the cutoff
does not rewrite the historical answer. Audit mode may return the historical
unit with the transition evidence; it must not present that historical result as
currently active knowledge.

`TemporalQuery` is the retrieval-plan representation of these forms. Validation
requires exactly the fields named by its tag: `ActiveAt` needs `valid_time_ms`,
`KnownAt` needs `recorded_cutoff_ms`, `ActiveAtKnownAt` needs both,
`InvalidatedAfter` needs `invalidated_after_ms`, and `KnownAtSequence` needs an
origin-qualified `sequence_cutoff`. `InvalidatedAfter(t)` selects records whose
recorded invalidation time is strictly greater than `t`; records without an
invalidation time are excluded. Candidate construction and final hydration
evaluate the same query frontier; trace records the normalized effective
frontier. The legacy single-axis `TemporalWindow` remains M1 compatibility input
and cannot claim bi-temporal replay semantics.

Storage implications:

- add scope-aware range indexes over `valid_from_ms`, `valid_until_ms`,
  `recorded_at_ms` and `invalidated_at_ms`;
- use the A1 `runtime_sequence_index` discriminator rows for both producer
  sequences and `KnowledgeVisibilityReceipt` lookups;
- keep temporal semantics in `agent-memory-cpp`;
- use generic MDBX range-index primitives rather than a Graphiti-specific
  graph schema.

### Relative expressions and interpretation (M2+)

Relative temporal expressions are source evidence, not automatically absolute
timestamps. A structured interpretation of “last week” retains the original
expression and exact source anchor, with optional reference date, timezone,
calendar/week convention, quoted-context anchor and interpretation recipe.
Without adequate anchors it remains unresolved; an import or recording time
must not silently supply the speaker's reference date, nor may a missing
timezone silently become UTC. Multiple plausible intervals and uncertainty
stay explicit. Resolving an expression creates a
versioned interpretation, not a rewrite of the original or of a historical
schema. This is a future AM-13/structured-profile fixture, not an implemented
date resolver or new Conversation field.

### Physical Query Profiles And Benchmarks (M2+)

Temporal optimisation keeps valid time and recorded/observed time as separate
access paths. The acceptance matrix covers `active_at`, interval overlap,
latest valid value, subject/predicate history, `known_at`, and recorded-time
cutoffs; one range index must not silently answer the other axis.

Time-partitioned immutable segments, conservative min/max time synopses,
start-time plus end-time indexes, delta-of-delta timestamp columns, and RLE or
dictionary coding for repeated source/session/speaker values are M2+ physical
experiments. They may skip only segments whose immutable bounds prove no match.
Every profile is measured against the range-index baseline for candidate count,
segment reads, decoded bytes, p50/p95/p99, update/compaction cost, and
time-travel correctness.

### AM-13.1: Temporal Navigation And Historical Read Semantics (T0, M2+)

AM-13 defines which temporal query a caller means. T0 defines how a caller
navigates that query without turning the core into a calendar or a second query
API. It is a conceptual retrieval contract and evaluation lane; exact public
method names and physical indexes remain implementation work.

The navigation basis must keep these axes distinct:

~~~text
valid time          = source/world interval during which a claim is valid
event time          = point or interval at which a discrete occurrence happened
recorded time       = when the selected origin recorded the occurrence/claim
KnownAt(cutoff)     = existing AM-13 recorded-time view at a recorded cutoff
origin visibility   = what a querying origin can establish from its
                      KnowledgeVisibilityReceipt / origin sequence
~~~

Event time is not automatically valid time: an event may be a point while a
claim about its consequences remains valid over an interval, and some claims
have no single event point. Conversely, a source-world validity interval does
not prove that an observation was recorded or visible at every point in that
interval. Query tags must state which basis they use rather than silently
mapping one field to another.

`KnownAt(recorded_cutoff_ms)` keeps the existing AM-13 meaning: it selects the
record-time view defined by `BiTemporalComponent.recorded_at_ms` and the
declared read/frontier rules. It is not, by itself, a promise that an arbitrary
replica or observer had seen the record by that wall-clock time.
Origin-qualified knowledge uses the existing `KnownAtSequence` semantics and
an origin-qualified `KnowledgeVisibilityReceipt`; a producer's
`recorded_sequence` does not imply visibility at another origin. If the
required receipt or an explicit mapping is unavailable, origin-qualified
visibility is unavailable/unknown rather than inferred from `recorded_at_ms`.

For example:

~~~text
10:00  origin A records an occurrence
10:30  origin B receives/imports it and obtains a visibility receipt
10:15  a query asks what origin B could know
~~~

An `ActiveAt` or `KnownAt(recorded_cutoff_ms)` query uses its existing
source-world or record-time semantics and must not be labelled as B's observed
knowledge. A `KnownAtSequence(B, sequence_before_receipt)` query excludes the
import; a sequence after the receipt may include it. This distinction remains
true even when the imported record's original `recorded_at_ms` is 10:00.


Historical stability is a separate property from the meaning of a temporal
predicate. `KnownAtSequence(origin, sequence)` is stable only relative to
the append-only visibility receipts and a pinned read frontier for that
origin. `KnownAt(recorded_cutoff_ms)` is a recorded-time predicate; it does
not, by itself, guarantee that repeated materialization stays unchanged as the
store evolves. A later import can become visible to a recorded-time query if
the selected policy permits a late insertion carrying an earlier recorded
timestamp. Stable historical materialization therefore requires a pinned
`ReadFrontier`, or an explicit registration-time invariant that rejects late
insertion with an earlier recorded time. Without one of those conditions, the
query must not be advertised as replay-stable.

For example, origin A may record an occurrence at 10:00, while origin B
receives it at 10:30 and obtains its own visibility receipt. A
`KnownAt(recorded_cutoff_ms=10:15)` query follows the existing record-time
policy; it must not be described as what B observed. A
`KnownAtSequence(B, sequence_before_receipt)` query excludes the import, and
a sequence after the receipt may include it. If an implementation preserves
A's 10:00 timestamp in B's record, it must use B's receipt/frontier for
origin-qualified knowledge rather than silently treating A's timestamp as B's
knowledge time.

The T0 acceptance suite must include a repeated-query fixture with a fixed
cutoff before and after a late import. It must show that a pinned-frontier or
receipt-scoped view remains stable, while an unpinned recorded-time view may
change unless the declared registration policy forbids late old-time inserts.

The first navigation intents are:

| Intent | Required binding |
|---|---|
| Timeline range | time basis (`valid`, `event`, `recorded`, or receipt-qualified visibility), scope/stream or subject, direction, limit and read frontier |
| Episode read | episode/source identity, selected revision and detail level |
| Neighbour read | same stream/episode or an explicit relation channel, direction and edge budget |
| Event query | typed predicates, temporal query tag, access frontier and deterministic order |

An implementation may expose operations with names such as `scan_timeline`,
`read_episode`, `read_neighbors` or `query_events`, but those names do not
create a new public API until their owner and ABI are approved. Every operation
has a bounded budget and returns completion/unknown information when the
frontier, time range or adjacency work was not fully inspected.

Navigation order is deterministic within the declared stream and origin. A
cursor binds at least the normalized temporal query and time basis,
scope/origin, read frontier, lifecycle/projection generations, ordering rule
and cursor schema. The cursor is rejected when any binding is stale or
unavailable; it must not silently continue on a newer frontier. Unknown event
or valid time is explicit and is not sorted into a claimed chronological
position. `read_neighbors` returns typed relation/episode context and must
not treat mere adjacency as support, causality or independent evidence.

The historical-read contract is:

~~~text
active_at(valid_time)
  -> source/world validity semantics; event point and valid interval stay distinct

known_at(recorded_cutoff_ms)
  -> existing AM-13 record-time semantics, not arbitrary-observer visibility

known_at_sequence(origin, sequence)
  -> only knowledge with an origin-qualified KnowledgeVisibilityReceipt by that sequence

late evidence received now about an old event/valid interval
  -> present query may include it
  -> a pinned-frontier or receipt-scoped earlier query remains unchanged
  -> an unpinned recorded-time query is stable only under its declared
     no-late-old-time registration policy
~~~

An audit route may show a historical unit together with a later invalidation,
reconciliation or resolution receipt, but it must label the result as
historical. It must not present a record that was unknown at the requested
origin-qualified cutoff as if it had been known then. Temporal navigation also
preserves the existing lifecycle and access gates: a neighbour traversal cannot
revive an erased, inaccessible or stale unit.

T0 acceptance fixtures should cover:

- a discrete event point and a claim valid over an interval, proving that event
  time and valid time are not conflated;
- equal event times with deterministic origin/sequence tie handling;
- the late-import example above, with different `KnownAt(recorded_cutoff_ms)`
  and `KnownAtSequence` outcomes;
- `ActiveAt`, `KnownAt`, `ActiveAtKnownAt` and
  `KnownAtSequence` returning their distinct, expected frontiers;
- unknown time remaining explicit rather than being assigned a false order;
- cursor rejection after frontier or projection-generation change;
- previous/next episode navigation scoped to one origin or stream;
- neighbour expansion that is bounded and distinguishes no-neighbours from
  policy or budget suppression;
- redacted or inaccessible neighbours not leaking through navigation traces.

T0 extends the existing AM-13 `TemporalQuery`, `FilterFrontier`,
`ReadFrontier`, `KnowledgeVisibilityReceipt` and
`RetrievalTrace` contracts. It does not add a global event log, a scheduler, a graph database
or a durable cursor table.

## 4. AM-14: Abstraction And Derivation Graph

Raw documents, chunks, facts, episodes, summaries and higher-level models are
different abstraction levels. The core needs explicit derivation metadata so
retrieval can move from compact summaries back to evidence without conflating
observation and inference.

```cpp
enum class AbstractionLevel : uint8_t {
    Raw,
    Atomic,
    Episodic,
    Aggregated,
    Model
};

struct AbstractionComponent {
    AbstractionLevel level;
    std::vector<KnowledgeUnitRef> derived_from;
    std::vector<KnowledgeUnitRef> supports;
    std::vector<KnowledgeUnitRef> contradicts;
};

struct DerivationComponent {
    std::vector<KnowledgeUnitRef> source_episodes;
    std::vector<RuntimeObjectRef> runtime_sources;
    std::string producer_id;
    std::string producer_version;
    std::optional<double> confidence;
};
```

Rules:

- `Raw` and `Episodic` units preserve source evidence.
- `Atomic` units extract individual facts, preferences, claims or decisions.
- `Aggregated` units summarize many units and must retain `derived_from`.
- `Model` units are application-defined derived records; they are not hidden
  truth unless backed by evidence and a policy.
- derived `Atomic`, `Aggregated` and `Model` units must retain a path back to
  raw episodes or external runtime sources through `DerivationComponent`.

The relation storage should be generic: relation indexes over ids and relation
kinds, not a domain-specific graph database inside `mdbx-containers`.

Graphiti's useful split is:

```text
Episode
  -> Entity / Fact / Relation / Decision / Preference
  -> Scenario / Profile / Skill / Model
```

For `agent-memory-cpp`, episodes are canonical evidence records of observations
or reports, not privileged world truth; facts and relations are derived
interpretations. Sensitive or psychological model records
must not exist without evidence and producer metadata.

## 5. AM-15: Causal Memory Relations

Some retrieval tasks require "why" and "what changed" reasoning, not just
similarity. M2+ should introduce an explicit relation vocabulary for causal and
consistency links:

```cpp
enum class RelationClass : uint8_t {
    Semantic,
    TechnicalLineage,
    Evidence,
    Supersession
};

enum class MemoryRelationKind : uint8_t {
    CausedBy,
    EnabledBy,
    PreventedBy,
    Predicted,
    Contradicts,
    Resolves,
    Supersedes
};
```

These are application-level relation semantics stored on top of generic
relation indexes. Every relation record carries one `RelationClass`; physical
`graph_edges_by_src` / `graph_edges_by_dst` storage may be shared, but a normal
semantic graph expansion includes only `Semantic` relations. Technical lineage,
evidence and supersession traversal require an explicit retrieval-plan channel
and separate fan-out budget. `ArtifactCatalog::artifact_relations` remains
technical lineage outside the semantic graph unless an application records an
explicit cross-reference. Retrieval may use bounded semantic expansion when
`MemoryReadPlan::require_causal_evidence` or a similar query intent is set.

A source's claimed cause is not verified causality, and an action's intended
purpose is not its achieved outcome. Retain the exact assertion, observer,
evidence and validation status independently; relation labels or temporal
ordering alone do not establish either causal proof or success. Domain schemas
may express these distinctions without adopting a mandatory event ontology.

## 6. AM-16: Progressive Retrieval

Progressive retrieval should move across abstraction levels under explicit
depth, token and latency budgets:

```text
high-level model / summary
  -> episode or aggregate evidence
  -> atomic facts / decisions / preferences
  -> raw message, document chunk or tool output
```

Expected contract:

- the first stage retrieves compact candidate units;
- expansion fetches supporting or contradicting units only when needed;
- raw bodies are loaded lazily from `ResourceBodyStore`;
- every expansion step is recorded in `IRetrievalTrace`;
- context assembly may stop at any level when the token or latency budget is
  exhausted.

This complements, but does not replace, lexical/dense/hybrid retrieval. The
retriever selection belongs to `MemoryReadPlan`.

## 7. AM-17: Evaluation Harness Expansion

Retrieval metrics alone are insufficient for agent memory. M1 keeps the
existing golden retrieval gate; M2+ should add memory-specific datasets and
metrics:

```cpp
struct MemoryEvaluationResult {
    double retrieval_recall = 0.0;
    double context_relevance = 0.0;
    double answer_groundedness = 0.0;
    double answer_relevance = 0.0;
    double temporal_accuracy = 0.0;
    double provenance_accuracy = 0.0;
    double latency_ms = 0.0;
    std::size_t context_tokens = 0;
};
```

Dataset axes:

- document RAG over raw `.md`, `.txt` and extracted PDF text;
- long-term conversational memory;
- temporal memory and supersedence;
- entity memory and relationship memory;
- causal recall;
- contradiction handling;
- forgetting, deletion and privacy-correctness.

Metrics:

- `Recall@K`, `NDCG@K`, `MRR`;
- context relevance and answer groundedness;
- temporal accuracy and stale-fact rate;
- contradiction rate and contradiction-resolution accuracy;
- task success for agentic workloads;
- citation/provenance accuracy;
- latency, token cost, write amplification and memory growth;
- deletion/privacy correctness.

Benchmark comparisons should include exact vector, binary candidate filter,
BM25/BM25F, hybrid fusion, graph expansion, hierarchical/progressive retrieval
and temporal reranking.

## 8. AM-18: Policy-Selectable Mutation Model

Append-only memory is useful for audit logs and raw episodes, but it should not
be universal. Facts, preferences, summaries and application model records need
policy-selected mutation behavior:

```cpp
enum class MemoryMutationPolicy : uint8_t {
    AppendOnly,
    Supersede,
    Merge,
    Mutable,
    Immutable,
    OperatorConfirmed
};
```

Guidance:

- raw episodes and source documents default to `AppendOnly`;
- factual claims default to `Supersede`;
- duplicate or near-duplicate derived notes may use `Merge`;
- curated cards may use `OperatorConfirmed`;
- legal/audit records may use `Immutable`;
- mutable in-place updates must still increment `KnowledgeUnitEnvelope::revision`
  when retrieval-visible content changes.

## 9. Application Edit Intents

Agent/runtime layers may propose edits, but the core should validate revision,
evidence and policy before applying them:

```cpp
using MemoryRecordRef = KnowledgeUnitRef;
using StateRevision = std::uint64_t;

enum class MemoryEditOperation : uint8_t {
    Supersede,
    Merge,
    PatchMutableFields,
    Deprecate,
    Erase
};

struct TypedPayload {
    KnowledgeUnitKind kind;
    std::vector<std::uint8_t> encoded_value;
    std::uint32_t schema_version = 1;
};

struct EvidenceRef {
    KnowledgeUnitRef unit;
    std::optional<EvidenceAnchorId> anchor_id;
};

struct MemoryEditIntent {
    MemoryRecordRef target;
    StateRevision expected_revision;
    MemoryEditOperation operation;
    TypedPayload proposed_value;
    std::vector<EvidenceRef> evidence;
    std::optional<double> confidence;
};
```

`MemoryRecordRef` and durable evidence always use `KnowledgeUnitRef`, never a
bare local `KnowledgeUnitId`. Applying an intent is a compare-and-swap: in one
write transaction the store resolves `target`, checks that its current envelope
revision exactly equals `expected_revision`, validates all evidence bindings,
then applies the policy-allowed operation and increments the retrieval-visible
revision. A missing target, stale expected revision, mismatched local/global
binding, invalid payload kind, or forbidden operation returns a non-applied
conflict result; it must not silently merge or overwrite durable memory.

## 10. AM-19: Deterministic-First Entity Resolution

Entity resolution must not default to "ask the LLM for every new name." The
Graphiti/Zep lesson is to use cheap deterministic gates first, then let an LLM
produce an auditable proposal only for ambiguous cases.

Suggested pipeline:

```text
canonical normalization
  -> exact id/name/alias lookup
  -> scope/type compatibility check
  -> lexical candidates
  -> MinHash/LSH or binary signature candidates
  -> dense candidates
  -> deterministic score fusion
  -> ambiguous result
  -> optional LLM resolution proposal
```

```cpp
enum class EntityResolutionStatus : uint8_t {
    ExactMatch,
    HeuristicMatch,
    ProbableMatch,
    Ambiguous,
    NewEntity,
    Rejected
};

struct EntityResolutionResult {
    EntityResolutionStatus status;
    std::optional<KnowledgeUnitRef> resolved_entity;
    double confidence = 0.0;
    std::vector<KnowledgeUnitRef> candidates;
    std::vector<ScoreContribution> scores;
    bool requires_llm = false;
};
```

Rules:

- LLM output may propose a merge, alias or new entity; it must not silently
  mutate durable identity.
- Merge decisions require evidence and a policy id/version.
- Low-entropy or short names should be marked ambiguous earlier because fuzzy
  similarity is unstable there.
- Deterministic thresholds are project-owned constants and must carry
  provenance in docs/tests when copied from an external reference.

The ambiguous path has a durable proposal boundary, rather than a special
Graphiti-only write path:

```cpp
enum class EntityResolutionRecommendation : uint8_t {
    CreateNew,
    LinkAlias,
    MergeIntoExisting,
    KeepDistinct,
    FlagContradiction,
    Reject,
};

struct EntityResolutionProposal {
    EntityResolutionRecommendation recommendation;
    KnowledgeUnitRef subject_entity;
    std::optional<KnowledgeUnitRef> proposed_target;
    std::vector<KnowledgeUnitRef> considered_candidates;
    std::optional<KnowledgeUnitRef> source_mention;
    std::vector<KnowledgeUnitRef> evidence;
    std::string resolver_policy_id;
    std::uint32_t resolver_policy_version = 0;
    std::string resolver_fingerprint;
    double confidence = 0.0;
};
```

The proposal is immutable evidence. Applying it creates a regular
`MemoryEditIntent` or a new Relation/Fact lineage with an expected revision;
it never rewrites an existing entity, fact or graph edge in place. Policy may
auto-apply only deterministic exact matches that meet its explicit threshold
and whose `KnowledgeUnitRef` bindings have passed the same local-to-global
validation as a proposal.
Every heuristic or LLM-assisted recommendation is auditable and may be
accepted, rejected, or superseded without destroying the original episode.
Application validates every local-to-global `KnowledgeUnitRef` binding for the
deterministic result's resolved entity/candidates and for a proposal's subject,
target, candidates, mention and evidence before applying an intent; an
unresolved or mismatched binding fails closed.

Required M2+ fixtures cover exact alias resolution, same-name distinct
entities, ambiguous candidates, an evidence-free rejection, a stale
compare-and-swap application, and a later contradiction that keeps both claims
retrieval-visible in audit mode.

## 11. AM-20: Typed Query And MCP Safety

LLM-facing tools must never turn model output into storage syntax.

Rules:

- free strings never become table names, graph labels, DBI names, Cypher labels
  or index identifiers;
- external filters are parsed into internal ids through a registry allowlist;
- backend-specific query text is built only after typed validation;
- all values are passed as parameters when the backend supports parameters;
- permissions distinguish read, episode write, fact proposal, fact
  confirmation, invalidation and deletion.

```cpp
struct EntityTypeFilter {
    std::vector<EntityTypeId> allowed_types;
};

enum class MemoryPermission : uint32_t {
    ReadMemory,
    WriteEpisode,
    ProposeFact,
    ConfirmFact,
    InvalidateFact,
    DeleteEvidence
};
```

For backends where labels or index names cannot be parameterized, adapters must
use static registry mapping:

```cpp
const DatabaseLabel& resolve_label(EntityTypeId id);
```

The LLM never supplies `DatabaseLabel` text.

## 12. AM-21: Logical Index Separation And LLM-Free Read Path

Zep's managed service separated graph operations from vector and BM25 search
when production load made one backend do too much. `agent-memory-cpp` should
borrow the contract boundary, not the immediate microservice architecture.

Logical interfaces remain separate even if the M1/M2 implementation stores them
inside one MDBX environment:

```cpp
class IEntityStore;
class IRelationStore;
class ITemporalIndex;
class IGraphTraversalIndex;
class ILexicalIndex;
class IVectorIndex;
```

The default read path should be deterministic and replayable:

```text
query
  -> lexical / vector / entity candidates
  -> temporal filtering
  -> bounded graph expansion
  -> fusion
  -> deterministic reranking
  -> result
```

LLMs may be optional adapters for query transformation, rare ambiguous entity
resolution, offline extraction, or final answer generation. Baseline retrieval
must remain usable without an LLM call and must record all expansion/filtering
steps in `IRetrievalTrace`.

## 13. AM-22: Temporal Context Graph Profile And Graphiti Evaluation

`TemporalContextGraphMemory` is an M2+ profile assembled from existing
canonical concepts, not a second graph database or a parallel source of truth:

```text
raw Episode / ConversationEpisode / Note
  -> Entity, Fact and Relation units
  -> BiTemporalComponent + DerivationComponent + ordinary lifecycle lineage
  -> graph_edges_by_src / graph_edges_by_dst and temporal candidate indexes
  -> bounded hybrid RetrievalPlan route + canonical hydration
```

Episodes remain immutable source evidence. Facts and Relation units are derived
claims with validity, recorded/invalidated times, derivation evidence and
policy-controlled supersedence. The profile may use prescribed entity/relation
kinds or an approved learned ontology registry, but model-generated labels
must first resolve through that typed registry. They never become backend graph
labels or DBI names.

Retrieval uses the existing CandidateSet, `RetrievalAccessContext`, temporal
frontier and final hydration rules. It may combine lexical, dense, entity,
temporal and bounded graph-expansion routes, but must use one shared lifecycle
and authority check. A traversal cannot revive an inaccessible, invalidated or
stale unit merely because a neighbouring edge still exists for audit.

The profile creates no new upstream `mdbx-containers` abstraction. Its first
implementation uses the existing downstream Relation-owned two-orientation
edge recipe, scope-aware temporal indexes, transactions and bounded pages. Any
additional physical DBI delta, graph traversal cache or service split needs an
explicit profile manifest row, owner, benchmark and restore/rebuild contract.

Graphiti is an optional external baseline and adapter experiment, not a linked
runtime dependency. A fair comparison uses the same episode corpus, source
revision policy, identity/alias fixtures, query set, access filter, embedding
model and cold/warm procedure. Report entity-link precision/recall, fact and
temporal-answer accuracy, citation/provenance fidelity, contradiction handling,
update/delete latency, p50/p99 retrieval latency, ingest throughput, disk/RSS
and any LLM token/cost. Feature coverage and semantics must be published beside
performance numbers; no result may imply that the two systems share an
identical storage model.

Acceptance requires a revisioned fixture set with alias, same-name ambiguity,
fact invalidation, preference change, cross-episode integration, conflicting
perspectives, historical `KnownAt` query and evidence-anchor recovery. Native
and external-baseline runs use the same golden expected answers and retain a
`ComparisonParityManifest`.

`ComparisonParityManifest.workload_contract_digest` is versioned and binds the
alias/identity fixtures, resolver policy and thresholds, ontology registry,
source-revision policy, temporal and contradiction policy, traversal limits,
access policy, query/answer set and evaluation procedure. AM-22 acceptance
rejects a comparison whose digest differs, even when the corpus name matches.

Lifecycle timings follow [`evaluation-roadmap.md`](evaluation-roadmap.md):
acceptance, durable commit, derived-index readiness, and first search visibility
are distinct events. The minimum mixed-workload scenario runs searches
concurrently with insert/update/delete and rebuild, with operation mix and
thresholds locked before execution. It reports query/write p95/p99, visibility
lag, backlog, restart behavior, and stale-generation or deleted-record
resurrection. This is a planned M2 gate, not evidence that an external vector
store is selected.

## 14. AM-23: Fail-Closed Memory Admission And External Materialization

This capability has two independent gates. **Ingress preflight** decides
whether raw external content may be retained briefly and shown to a parser,
extractor, embedder, or external model. **Semantic admission** decides whether
the resulting candidate may become durable memory. `WritePolicy` remains a
third, lower-level mechanical policy for an already accepted unit.

```text
raw source
  -> BoundedIngressBuffer / InspectionLease
  -> limits -> secret scan -> sensitivity scan -> sanitization
  -> authorized SanitizedContentView
  -> parser / extractor / external model / embedder
  -> MemoryCandidate
  -> semantic admission receipt
  -> pending KnowledgeUnit + projection jobs
  -> retrieval-visible KnowledgeUnit
```

No adapter may bypass either gate. In particular, a model-produced candidate
does not prove that its model input passed preflight: the input must have been
an authorized sanitized view before the model was invoked.

```cpp
enum class MemoryAdmissionAction : std::uint8_t {
    Accept,
    Reject,
    Quarantine,
    RequestConfirmation
};

enum class ExternalMaterializationPolicy : std::uint8_t {
    ReferenceOnly,
    EphemeralSnapshot,
    DurableSnapshot
};

enum class ContentInspectionAction : std::uint8_t {
    Allow,
    Reject
};

class IContentIngressPolicy;
class IMemoryAdmissionPolicy;
class IMemoryAdmissionAuditSink;

struct ContentInspectionDecision {
    InspectionDecisionId id;
    WorkspaceId workspace_id;
    SecurityScopeId scope_id;
    PolicyFingerprint policy;
    ContentInspectionAction action = ContentInspectionAction::Reject;
    std::vector<IngressReasonCode> reasons;
    ContentDigest raw_input_digest;
    std::optional<ContentDigest> sanitized_view_digest;
    std::optional<SanitizerFingerprint> sanitizer;
    std::optional<ContentTransformationReport> transformation;
    std::vector<SensitivityLabel> effective_labels;
    std::vector<DownstreamDestination> allowed_destinations;
    std::uint64_t decided_at_ms = 0;
    std::optional<std::uint64_t> expires_at_ms;
};

struct SanitizedContentView {
    InspectionDecisionId inspection_id;
    ContentDigest digest;
    SanitizedPayload payload;
    std::vector<DownstreamDestination> allowed_destinations;
};

struct MemoryCandidate {
    CandidateId id;
    WorkspaceId workspace_id;
    SecurityScopeId scope_id;
    PrincipalId initiating_principal;
    AuthorityContextFingerprint authority_context;
    CandidatePayload payload;
    CandidateProvenance provenance;
    InspectionDecisionId ingress_inspection_id;
    ContentDigest raw_input_digest;
    ContentDigest sanitized_view_digest;
    SanitizerFingerprint sanitizer;
    ContentTransformationReport ingress_transformation;
    std::vector<DownstreamDestination> allowed_destinations;
    ContentDigest candidate_input_digest;
    std::vector<EvidenceRef> evidence;
    SourceTrustClass source_trust;
    std::vector<SensitivityLabel> input_labels;
    ExternalMaterializationPolicy requested_materialization =
        ExternalMaterializationPolicy::ReferenceOnly;
};

struct MemoryAdmissionDecisionReceipt {
    DecisionId id;
    WorkspaceId workspace_id;
    SecurityScopeId scope_id;
    AuthorityContextFingerprint authority_context;
    CandidateId candidate_id;
    ContentDigest candidate_input_digest;
    PolicyFingerprint policy;
    MemoryAdmissionAction action = MemoryAdmissionAction::Reject;
    std::vector<AdmissionReasonCode> reasons;
    std::vector<SensitivityLabel> effective_labels;
    ExternalMaterializationPolicy requested_materialization =
        ExternalMaterializationPolicy::ReferenceOnly;
    ExternalMaterializationPolicy authorized_materialization =
        ExternalMaterializationPolicy::ReferenceOnly;
    std::uint64_t decided_at_ms = 0;
    std::optional<std::uint64_t> expires_at_ms;
    PrincipalId decision_authority;
};

struct AdmissionConsumptionReceipt {
    AdmissionConsumptionReceiptId id;
    DecisionId decision_id;
    ContentDigest candidate_input_digest;
    std::vector<GlobalKnowledgeUnitId> unit_ids;
    std::vector<ContentDigest> canonical_unit_digests;
    std::uint64_t consumed_at_ms = 0;
};

struct AdmissionRevocationReceipt {
    AdmissionRevocationReceiptId id;
    DecisionId decision_id;
    AdmissionRevocationReason reason;
    PrincipalId authority;
    AuthorityContextFingerprint authority_context;
    std::uint64_t revoked_at_ms = 0;
};

struct ConfirmationRequestReceipt {
    ConfirmationRequestId id;
    WorkspaceId workspace_id;
    SecurityScopeId scope_id;
    ContentDigest candidate_input_digest;
    PolicyFingerprint policy;
    AuthorityContextFingerprint permitted_authority_context;
    MemoryAdmissionAction requested_action = MemoryAdmissionAction::Reject;
    ExternalMaterializationPolicy requested_materialization =
        ExternalMaterializationPolicy::ReferenceOnly;
    std::uint64_t created_at_ms = 0;
    std::uint64_t expires_at_ms = 0;
};

enum class ConfirmationResolution : std::uint8_t {
    Confirmed,
    Rejected,
    Expired,
    ExpiredByRestore
};

struct ConfirmationResolutionReceipt {
    ConfirmationResolutionReceiptId id;
    ConfirmationRequestId request_id;
    ConfirmationResolution resolution = ConfirmationResolution::Expired;
    PrincipalId authority;
    AuthorityContextFingerprint authority_context;
    std::uint64_t resolved_at_ms = 0;
};

struct QuarantineReleaseReceipt {
    QuarantineReleaseReceiptId id;
    QuarantineRecordId record_id;
    CandidateId released_candidate_id;
    PrincipalId authority;
    std::uint64_t released_at_ms = 0;
};

struct QuarantineDeletionReceipt {
    QuarantineDeletionReceiptId id;
    QuarantineRecordId record_id;
    QuarantineDeletionReason reason;
    PrincipalId authority;
    std::uint64_t deleted_at_ms = 0;
};

struct ProjectionVisibilityReceipt {
    ProjectionVisibilityReceiptId id;
    GlobalKnowledgeUnitId unit_id;
    DecisionId admission_decision_id;
    ContentDigest required_projection_profile_digest;
    ProjectionGenerationId generation_id;
    std::vector<ProjectionKind> committed_projection_kinds;
    std::uint64_t visible_at_ms = 0;
};
```

`ContentInspectionDecision` is fail-closed. `Reject` requires an absent
sanitized digest and an empty destination list. `Allow` requires a sanitized
digest and at least one explicit allowed destination. A rejected inspection
therefore has a complete, auditable representation even when size/type checks,
secret scanning, a required scanner failure, or safe sanitization prevented the
creation of any sanitized view. `SanitizedContentView` exists only for `Allow`
and must match the decision digest and destination allowlist.

All lifecycle records above are immutable and append-only. An equal retry is
idempotent; a different terminal resolution, revocation, consumption, or
quarantine transition for the same target is a conflict. `AccessDenied`,
`Corrupt`, and `BackendUnavailable` are operation outcomes and are never
receipt states. `AdmissionConsumptionReceipt` is the single-use binding between
an `Accept` decision and its exact canonical output units; the two vectors have
equal length and are ordered pairwise. A pending `Accept` decision can be
consumed once or revoked once, but not both; later changes to a published unit
use its lifecycle transition rather than retroactively changing admission.

These names define the intended M2 contract, not public M1 headers. The values
must have canonical serialization and equality before implementation. The
canonical `candidate_input_digest` covers the candidate payload, provenance,
ingress decision, evidence, source trust, input labels, requested
materialization, workspace/scope, initiating principal, and authority-context
fingerprint. This prevents a decision from being replayed for another payload,
tenant, permission set, or materialization request.

### Ingress Preflight

`BoundedIngressBuffer` / `InspectionLease` is neither a `SourceRevision` nor a
materialization policy. It exists solely to make inspection possible before
materialization is authorized. It is memory-only by default; an implementation
may use an explicitly enabled encrypted spill only within fixed byte and time
limits. It is inaccessible to retrieval, catalog, indexes, traces, and ordinary
consumers. Abort, expiry, and successful hand-off produce a cleanup receipt.

`IContentIngressPolicy` evaluates size/type limits, secret detection,
sensitivity classification, and sanitization in that order. It returns a
`ContentInspectionDecision` and, only for permitted destinations, a
`SanitizedContentView`. An `Allow` decision records raw and sanitized digests,
sanitizer/classifier identity and version through `SanitizerFingerprint`, a
transformation report, effective labels, and allowed downstream destinations.
A `Reject` records its explicit reason codes without inventing a sanitized
representation. A missing required scan, expired inspection, altered view, or
non-allowed destination fails closed. Raw content must therefore not be
embedded, sent to an external model, indexed, logged, copied into a trace, or
placed in an LLM-derived record before preflight succeeds.

`MemoryCandidate` retains the inspection id, raw and sanitized digests,
sanitizer/classifier identity, transformation report, and allowed destinations;
its payload is the post-preflight candidate input. Model output remains a
proposal: model identity and version belong in `CandidateProvenance` and do not
confer authority.

### Semantic Admission And Visibility

`IMemoryAdmissionPolicy` returns one immutable,
scope-bound `MemoryAdmissionDecisionReceipt`, rather than an unbound action
sketch. Only an unexpired `Accept` receipt whose candidate digest, workspace,
scope, authority context, policy fingerprint, and requested materialization
all match permits one consumption. `expires_at_ms` is the deadline for that
consumption and for publication of its required projections. The local
transaction atomically persists the `Accept` receipt, pending canonical units,
one `AdmissionConsumptionReceipt`, and projection outbox rows. The transactional
outbox is part of that same transaction; it is not an alternative to atomic
receipt-to-unit binding.

An accepted write is initially **pending and non-visible**. Projection workers
receive a receipt reference, validate the receipt and candidate binding before
every delivery, and are idempotent. They may create partial physical rows only
inside a `Staged` projection generation. A crash after dense projection but
before lexical projection can therefore leave staged dense data, but retrieval
must ignore it. After every kind required by the profile is committed, one
`ProjectionVisibilityReceipt` names that complete generation and makes it
eligible for ordinary retrieval. A revoked or expired receipt before
publication, a candidate digest mismatch, or a failed projection leaves the
unit non-visible; it never makes partial lexical postings, embeddings, binary
signatures, graph edges, summaries, or normal retrieval results visible.

`ProjectionVisibilityReceipt` is a technical completeness barrier. It is
distinct from `KnowledgeVisibilityReceipt`, which records the first-visible
sequence for one runtime origin under `SequenceReplay`. A profile that enables
both capabilities must pass both barriers: the completed projection generation
for ordinary retrieval and the origin-scoped replay receipt for historical
runtime visibility.

Expiry before consumption or `ProjectionVisibilityReceipt` prevents publication.
Expiry after a unit has been published does not hide it retroactively; later
removal or hiding needs a separate lifecycle transition.
Restore validates that the historical receipt was valid at consumption and
publication time, not that it remains unexpired at the current clock.

Admission does not alter lifecycle truth or access rights. A visible accepted
unit still passes normal authority, lifecycle, temporal, and hydration checks
on every read.

Semantic memory admission authorizes the specified use in memory. It does not
automatically provide training eligibility, permission for external transfer,
or action authority. Each subsequent transition must pass its applicable
ingress/egress and authority contract; the admission receipt is not a reusable
grant for a different destination or purpose.

### Rejection, Quarantine, And Confirmation

`Reject` destroys the transient payload after the required opaque audit event.
It creates no canonical memory or retrieval projection.

`Quarantine` is not a low-confidence retrieval tier. It may retain a candidate
payload only in a dedicated quarantine store with a separate security domain
and encryption key, mandatory TTL and bounded size, explicit
`review_quarantined_memory` permission, and an expiry/deletion receipt. The
store has no embeddings, lexical indexes, summaries, LLM enrichment, normal
workspace-backup membership, or retrieval visibility. Ordinary audit records
only an opaque `QuarantineRecordId`; the content is available only to the
authorized review path. `QuarantineReleaseReceipt` records an authorized release
and the resulting new candidate; `QuarantineDeletionReceipt` records expiry,
deletion, or other terminal removal. Release re-runs both applicable policy
gates and cannot make the quarantined payload retrieval-visible directly.

`RequestConfirmation` creates an immutable `ConfirmationRequestReceipt` with a
request id, workspace/scope, candidate digest, policy fingerprint, permitted
confirming authority, requested action/materialization, and creation/expiry
time. Its terminal status is not mutated in place: exactly one
`ConfirmationResolutionReceipt` records `Confirmed`, `Rejected`, `Expired`, or
`ExpiredByRestore`. It may retain only a minimal confirmable sanitized draft or
a safe external reference in a non-retrieval pending store. Confirmation is
single-use and fails on expiry, candidate/source-revision/label change, revoked
authority, or changed policy. It never changes the candidate directly to
`Accept`: it permits the host to submit the unchanged candidate to semantic
admission again under the current policy, which must issue a new receipt.

### External Source Materialization

The application declares a requested materialization policy per source
connector or candidate class; importers must not quietly retain a body merely
because it was available during inspection.

| Policy | Durable contract | Retrieval consequence |
|---|---|---|
| `ReferenceOnly` | After a complete verified byte observation, retain a validated locator, source identity/revision, permitted citation metadata, and an `ArtifactProvenance` binding marked `NeverRetained`; destroy transient source bytes. A locator-only source retains no artifact identity or byte-stable anchor. | A result may cite the observed source but cannot promise offline body hydration. |
| `EphemeralSnapshot` | Keep a bounded encrypted working copy only for the declared processing lifetime, with expiry/cleanup receipt. It is not a `ResourceBodyStore` revision. | It is unavailable after expiry and cannot be presented as durable evidence. |
| `DurableSnapshot` | Retain immutable revision-bound bytes in `ResourceBodyStore`, with digest, retention class and deletion policy. | Revision-bound citations and later evidence hydration are permitted subject to normal access checks. |

`ReferenceOnly` is the safe default. Preflight always happens under an
`InspectionLease`; `EphemeralSnapshot` and `DurableSnapshot` need a matching
post-preflight admission receipt. A later upgrade is a new policy-governed
write with fresh evidence/revision validation. It must not portray a
reference-only citation as though bytes had previously been retained.
`ArtifactProvenance` owns catalog, source-revision, blob-retention and anchor
semantics; admission creates neither a parallel catalog nor BlobStore.

### Audit, Import, Restore, And Migration

Admission audit is distinct from `IRetrievalTrace`. The default audit sink uses
an opaque candidate id or `workspace-keyed HMAC(candidate_input_digest)`, never
the raw SHA-256/content digest. The protected receipt may retain the canonical
digest for integrity validation. Raw candidate content, raw query text, secrets,
unredacted source bodies, and model chain-of-thought are excluded from audit.
Required audit delivery joins the receipt and accepted write through one atomic
local transaction and its durable transactional outbox; failure to record a
required event fails closed.

Every HMAC-backed audit envelope includes an `AuditPseudonymKeyId` alongside its
pseudonym. Key rotation may therefore issue a different pseudonym for the same
candidate without making historical audit records unverifiable or ambiguous
during export/import.

Three operations remain distinct:

- An **external content import** creates a new ingress lease, candidate, and
  admission decision.
- A **canonical workspace-backup restore** validates the historical admission
  receipt, consumption/revocation and projection-visibility receipts, identity
  scheme, reference closure, and scope compatibility before publishing. It
  validates receipt expiry at historical consumption/publication time and does
  not re-admit historical content under a newer policy. Pending confirmation
  payloads are excluded from normal backup closure; every unresolved request is
  restored only with an `ExpiredByRestore` resolution, never as active and
  actionable.
- A **legacy migration without a receipt** uses an explicitly named migration
  policy, records migration provenance, and never masquerades as a historical
  admission decision.

### Required Fixtures

M2 fixtures cover an accepted revision-bound candidate and its single
consumption; an untrusted or secret candidate rejected before embedding;
unauthorized model destination; ingress spill expiry/cleanup; each
materialization mode; a `NeverRetained` anchor after complete verified byte
observation; and a locator-only source rejected from artifact/anchor creation.
They also cover quarantine authorization, release and expiry/deletion;
confirmation replay, resolution, expiry, policy change and `ExpiredByRestore`;
decision/candidate/scope/authority mismatch; an audit record with no raw body or
query text plus its key id; and restore of a receipt that had expired only after
historical publication. Projection fixtures cover crash after decision/before
unit, after unit/before outbox, after dense/before lexical projection, duplicate
outbox delivery, receipt revocation while pending, and candidate-digest mismatch
during worker replay. They prove that staged partial projections never become
retrieval-visible and that every visible unit has the required
`ProjectionVisibilityReceipt`.

## 15. AM-24: Session Extraction And Derived Memory Projection

A session may produce derived memory projections after the canonical source has been committed. This is a bounded, replayable projection contract, not an implicit rewrite of the source or a training pipeline.

The source dialogue or event episode is committed first. An extraction receipt then binds the source/read frontier, selected revisions, extractor/model and configuration versions, policy version, output digest, and completion status. Summary projections and fact/procedure candidates are separate derived outputs; a summary does not silently become a fact, procedure, or independent evidence.

Extraction idempotency is keyed by the scope, source frontier, selected source revisions, extractor/model identity and version, configuration digest, and policy version. These values are either included directly in the idempotency key or canonically covered by the configuration identity; a digest that omits a relevant version is invalid. A retry with the same key may reuse the existing receipt or publish an equivalent projection, but must not duplicate provenance or advance lifecycle state merely because a model was called again. Changing any relevant source, extractor/model, configuration, or policy identity requires a new projection identity and cannot silently reuse an incompatible result. Unknown, partial, or failed extraction preserves the source and records the incomplete outcome. Model-produced importance, confidence, salience, or memory worthiness are advisory inputs to policy, not authority and not evidence status.

A projection may be refreshed when its source revision, extractor version, or policy changes. The old projection remains addressable until the applicable publication/lifecycle policy retires it. Corrections, conflicts, rare constraints, independent corroboration, audit records, and mandatory retention records are never discarded by a novelty or importance gate.

Session extraction does not automatically alter agent behaviour, procedure activation, model weights, training eligibility, external sharing permission, or action authority. Any such transition belongs to its existing owner and must carry its own policy receipt.

### AM-24 acceptance cases

- Commit a session, extract a summary and fact candidates, replay the same receipt, and verify one source lineage with no duplicate derived authority.
- Fail or interrupt extraction after the source commit; verify the source remains retrievable and the projection is marked incomplete/unknown.
- Correct a source fact after extraction; verify the correction creates the declared history and does not silently overwrite the prior projection.
- Attempt to use model importance to remove a protected correction, conflict, exception, or audit record; verify the policy rejects that removal.

AM-24 is a contract-only extension. It does not add a storage type or require an LLM dependency.

## 16. Deferred To ADELIA / Runtime

The following proposals are valuable, but they are not core
`agent-memory-cpp` roadmap items:

- `FocusView`, `ContextWorkspace`, `ContextPage` and
  `IContextMaterializer` as application context virtualization.
- `UserModelNode`, mental hypotheses, theory-of-mind sidecars and
  personalization models.
- MetaMind, Mind Modeling and predictive-coding reasoning loops.
- Event-driven workflow engines, Archon-style DAG policies and orchestration.
- Declarative `ScenarioPackage`s, `StageDecisionDraft`s, host-evaluated
  transition predicates, workflow blackboards, scenario renderers and trace
  viewers. A model may propose a stage decision, but the host validates schema,
  transition admissibility, completion, revision/CAS, budget and policy before
  one atomic workflow commit.
- UI/runtime integrations, ASR/TTS, browser automation, Candle/langchain-rust
  inference adapters and process reward models.

They can consume the memory core through regular read/write/policy interfaces.

## 17. Roadmap Placement

Suggested maturity placement:

- M1: keep current `TemporalComponent`, `WritePolicy`, retrieval metrics and
  raw resource support.
- M2: add bi-temporal component/indexes and the T0 historical-navigation
  contract, policy-selectable mutation model, fail-closed
  memory-admission/external-materialization policy, optional admission audit,
  and expanded evaluation metrics.
- M2+: add abstraction/derivation graph, causal relation vocabulary and
  progressive retrieval; add deterministic-first entity resolution, typed
  query/MCP safety, logical index separation, the W0 durable working-context
  adapter boundary and the optional `TemporalContextGraphMemory`
  profile/evaluation lane.
- M2+/research: screen bounded adaptive associative recall and event-centric
  grounding under the existing retrieval/evaluation contracts; neither lane
  is a production default or a new storage model.
- M3/research: application-level mind models and workflow orchestration in
  sibling projects, validated against the same memory trace/eval harness.
