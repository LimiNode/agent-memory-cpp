# Cross-store ownership and withdrawal contract

This is the acceptance contract for the reviewed composition, **not** a
claim that all rows already enforce it. Prefer one owner per invariant over
either one global transaction or a new stack per feature.

| Owner | Stable fact or boundary | Reuse by other paths | Does not establish |
|---|---|---|---|
| Conversation | Ordered events, exact entry versions, edits, tombstones, restore, branch and pinned historical frontier | Validate live roots in one read; cite exact retained versions separately | Replaying an old entry is not a Current answer |
| DurableRecordStore | Immutable bytes, guarded stream positions, publication ordinal, original receipt in a store incarnation | D1 reconciliation and historical RuntimeEpisodes | Current truth, successful external side effects or projection completeness |
| RevisionStore | Scoped object ID, exact versions, valid time, as-known cut, supported alternatives, blocks and decisions | Mutation groups, proofs, selection, context and explanation | Ownership of primary files, impersonation of actors or cross-store atomicity |
| KnowledgeUnitStore | Canonical unit identity, revision and admitted source binding | Project, index and cite; retain one source used in many roles | A raw Chunk is not a semantic segment or every use of a document |
| DerivedPublicationStore | Fenced publication against a declared exact resource frontier | Use B1 read, B2 fenced writer and B3 current read, not a stored-match shortcut | Textual entailment, authority or discovery of hidden undeclared inputs |
| Retrieval and context | Channel work, admitted candidate ordering and page selection | Share tokenizer, analyzer, embedding and exact indexes across profiles | Index evidence is neither canonical truth nor proof that a model used an answer |
| ArtifactCatalog + file CAS | Typed retained bytes, digest, reachability, reservation and independent file lifetime | Hydrate only on exact identity, scope, revision and locator | Permission from an existing file or automatic deletion of independent copies |
| MDBX / containers | One environment's snapshots, writer, conditional comparisons and transaction visibility | Reuse the same managed writer for changes to covered tables | Visibility across environments, complete secondary indexes, truth or external access |

The registration of DBI flags, comparators and binding lifetime belongs
below Agent Memory. Atomic group edits need one writer, not a second
transaction manager. The reviewed R1 format uses one integer-key DBI,
not the three record-journal DBIs. A repeated attachment must validate its
whole profile. On pinned `b28ce3a9` a separately committed empty DBI is
possible; it is incompatible, never evidence for auto-repair. Attachment
exclusion is a precondition on that path. The prospective transactional
setup is needed for DBI plus descriptor creation in one commit; it is not
a request to open new tables on every ordinary write. Table modification
IDs are local evidence, never a sync cursor, a logical revision or an
incarnation proof. No new upstream primitive was demonstrated necessary
beyond the already reviewed setup.

## Admission and removal are different operations

1. **Admit before use.** Bind instance, space, conversation/owner, source
   version, query analysis and policy. Default-deny the candidate, its
   selection path, every material planning input, and cited evidence until
   all mandatory checks pass. An identity path, participant match,
   descriptor, access label, metadata match or high score does not grant
   access. Check external inputs **before sending anything to a provider**;
   the library cannot undo a host disclosure. A provider returning a vector
   cannot assert access to its training or planning sources.
2. **Update one owner.** Compare expected revisions at the predecessor.
   Publish accepted changes and the receipt in that owner's commit. Treat
   changes to access, scope, valid time, alias, proof, rule, incarnation,
   negative population or selected view as potential invalidation. Do not
   silently substitute a new proof into an old Prepared response.
3. **Stop use now.** For a block, erase or stricter policy, revoke relevant
   live grants and prevent serving via old cuts, secondary hits, snippets,
   projections, queued work, embeddings, cached pages or delegated tools.
   Check again before returning IDs, context or bytes. Old successful
   retrieval is not a lasting entitlement. Host policy versions and
   external revocations must be truthful, stable for the operation and
   advanced on change. Serialize restore against attachments; where
   independent cuts cannot be reconciled, refuse or take the separately
   authorized flat route. Do not turn a refusal into a negative assertion.
4. **Clean by ownership.** Purge the affected managed history and
   representations, rebuild disposable rows and verify absence on reopen.
   Keep the minimum non-reusable identity/prohibition metadata and preserve
   independent alternative grounds. Retention may already have removed
   previous data; never invent it from a newer cut. Preserve a shared
   artifact until its own independent obligations and references allow
   collection. Reconcile outstanding caches, idle handles, CAS, hosts,
   exports and backup policies separately. Do not report complete erasure
   while those obligations are unresolved.
5. **Restore under restriction.** Require the existing profile, quarantine
   and reconcile external prohibitions before ordinary service. Successful
   structural verification alone does not establish recency. A trusted
   external freshness witness for an otherwise coherent rollback has not
   been made a mandatory first-release feature.

Current implementation limits matter: #887 persists selections as
ordinals, not bodies. It brackets checks across distinct stores, not a
common atomic cut. Superseded metadata is not physically reclaimed by this
reader. Disable materialization where even that metadata cannot be
retained. A reader pin can keep older bytes reachable until it ends.
R1 erasure alone is not a deletion protocol for an independent immutable
journal, an external embedding service or data already copied by a caller.
Resolve conflicting preserve-source and erase obligations **before** intake.

## What counts as evidence?

| Observation | Evidence | Non-implication |
|---|---|---|
| A write happened | Original, matching owner receipt and proposal; compare actual durable rows | Not evidence of reading, using or agreeing |
| Input participated in planning | Declared planner input and version checked at selection/delivery | May never appear in the final list |
| Retrieved | Exact returned versions, selected alternatives and query cut | Not necessarily included in context |
| Included | Final selected positions and exact citation paths | Not evidence a person or model used it |
| Reference valid | Correct scope, authority, revision, effective time and opened source | Not proof of an arbitrary assertion about the source |
| Preferred | Explicit contextual policy, competence/lineage and reason | Not a new truth state or absence of rival grounds |
| Used or reinforced | Separate explicit host event for this audience and version | Not inferred from candidate count or passive recall |
| Semantic support | Admissible exact grounds plus an appropriate trusted interpretation | A seal, similarity, LLM answer or current URL alone cannot attest |

If attestation becomes necessary, represent a trusted party's statement
about a precise proposition version as another versioned decision. Bind
the evidence versions, scope, interpretation recipe, time and policy;
retain independent alternatives. Revoke on changed premises and do not
let the statement certify itself. This is a compatibility direction, not
an implemented verifier or requirement for an external service.

## Vocabulary and predicates

Everything represented in memory can be the subject of other knowledge.
Use a typed reference or an explicit identified observation, entity,
relation or proposition, not the incidental address of an in-process
object. A statement about a specific revision must name that revision,
not merely its mutable logical ID. Preserve distinguished roles (e.g.
Same and Author) and their dedicated reasoning. A new named predicate
does not acquire built-in identity or causal semantics by spelling.
Reify an event or relation once and bind each participant by role.
A quoted denial about someone else's intention is neither agreement
nor a completed action.

Keep processing Kind independent of evidence roles, taxonomy, epistemic
state, retention, priority and activation. One topic may have incompatible
opinions, several versions and multiple domain labels. Technical metadata
does not require a proof graph. A disputed semantic classification does.
External authority is required for the meaning of a vocabulary manifest:
identical portable names with incompatible definitions must not be joined
silently. A process-local numeric ID must never be treated as portable.

Do not reuse the lexical token dictionary as the domain vocabulary:
`ITokenDictionary` permits resetting IDs after clear, admits erasure, stores
document frequencies and does not promise concurrent registration. Those
are appropriate token-index properties, not stable meaning. Conversely,
persisting a vocabulary registry for every access/context/topic string
would couple publication, import, restore and garbage collection without a
demonstrated universal benefit. Prefer typed handles within one instance,
and explicit compatible meanings at its boundaries.

Example representation checks:

- A perception, a recollection of it and a skill learned from it are an
  observation and separately addressable claims, not three copies of the
  body. Episodic, procedural, semantic, associative and prospective are
  potentially overlapping categories.
- A hypothetical event, a conditional rule and a past decision about it
  have different applicability, grounds and authors. Express the assumption
  and fictional world in explicit context. Lack of a result is not negation.
- A mathematical object, a system description and a question about a
  previous claim can be reified and classified. Naming a category does
  not supply a theorem prover, reasoning policy or interpreter.
- Cooldown and recall operate on already admitted candidates. A boosted
  historical observation cannot overrule corrections, erase a rival,
  bypass a refusal or make a current profile adopt its former authority.

## Additional opt-in boundaries, 24 December

- Keep `body.access = "team"` and ordinary string literals. In #899 the
  program can resolve typed handles in one immutable snapshot; physical
  ordinals are local. Export kind, canonical name, semantic version and
  definition. An import can remap an ordinal, never reinterpret an old
  name. A display change or unambiguous alias does not change semantics
  or confer rights. Changing a definition needs a new qualified name and
  version. The host owns any earlier literal meanings and preserves the
  ordered manifest for backups.
- Publish the explicitly proposed suffix with the first successful row
  mutation in the same writer. Never recycle committed meanings, even
  when their last use disappears. Keep private or individually erasable
  strings out of that vocabulary. No schema migration was authorized.
  An embedding-space descriptor does not create a new Content field.
- Separate a stable knowledge identity, versioned support, independent
  importance and contextual activation. A host may choose no policy,
  recency, frequency, spacing or custom behavior per authorized use.
  Profile, collection, category or exact-version rules are alternatives;
  no hierarchy is required. A consulted classification is a planner
  input even if it is not shown. Never silently fall through when a
  required classification is unavailable.
- Bind any personal state to the exact version, instance and scope,
  consumer, role, audience, parameters and issuance. Allocate only on
  qualifying use. Keep the profile alive for the plan, recheck rights
  at delivery and retire issued copies when policy changes. Do not copy
  aggregates on correction, merge, split or audience change.
- An exact transfer needs sufficient statistics for the target. Otherwise
  require complete replay, explicitly declared approximation or reset.
  For an individual event, refuse selective revocation without adequate
  history or reset explicitly. Preserve a non-reused issuance after the
  last row is gone. A host demonstration of transactional revocation is
  not a deployed policy service. After restore quarantine prior state and
  revoke old grants before issuing new ones. A local generation cannot
  prove freshness of a self-consistent restored image.
- A per-call work ceiling is not CPU, latency or RSS. New pages, delivery
  and context are separate calls. A multi-stage host must reserve total
  work for fallback and retries, declare external planner inputs, enforce
  deadlines at boundaries and handle provider-specific cancellation.
  A boundary check cannot preempt arbitrary foreign code.
