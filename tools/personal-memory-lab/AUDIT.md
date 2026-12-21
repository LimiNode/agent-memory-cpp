# Personal memory: inventory before implementation

Research only, base `1682c0be6d183244401bb4eb4c32e19796cb8b0d`. “Gap” means
no end-to-end guarantee in this tree, **not** a request for a new DTO.

| Need | Implemented surface (relative to src/agent_memory) | Contract, plan or gap |
|---|---|---|
| Speaker, observer and model role | `domain/Conversation.hpp`: ActorRef, EntryRef, event revision, speaker/observer and LLM role, quote/forward links | The model role is not the author. A quote link is neither endorsement nor identity proof. Link accounts only with scoped, retractable host evidence; keep unresolved mentions separate. |
| Source and time | Conversation source and observation times, versioned content and state | Described event time, effective interval, as-of knowledge and observation differ. TemporalComponent / bi-temporal semantics in [knowledge units](../../guides/knowledge-units-roadmap.md) and [runtime](../../guides/agent-runtime-integration-roadmap.md) are not a current-employment resolver. |
| Subjects and origin | `domain/KnowledgeUnit.hpp` kinds, summary, provenance and single derived_from; conversation author is available independently | PerspectiveComponent's optional represented subject cannot encode arbitrary role tuples. EpistemicStatusComponent and confidence in the runtime plan do not certify truth. Need repeated role bindings, attribution chain, polarity and modality on an optional projection. |
| Proof and change | `storage/IDerivedPublicationStore.hpp` ordered, revision-bound inputs in one scope or direct evidence; [B2/B3](../../guides/current-derived-read-revalidation.md) | StoredMatch is not Current. Distinct complete supports are alternatives, not an AND of all known sources. There is no built-in rule solver or unrestricted cross-scope commit. |
| Episode | `infrastructure/mdbx/MdbxConversationEpisodeMemory.hpp` experimental publication from one conversation; MdbxRuntimeEpisodeMemory is not a relationship database | Reuse episodes for exact anchors; task/event/fact projections for state changes. Compose across conversations only after validating every input. An open task does not license a reminder. |
| Access | `storage/ConversationStore.hpp` access scope and policy binding; caller enforces authority | [AccessPolicy and RetrievalAccessContext](../../guides/policies-roadmap.md) are plans. [FilterFrontier](../../guides/retrieval-execution-roadmap.md) names an execution boundary, not a C++ DTO. No common production cross-chat grant. |
| Search | `retrieval/IRetrievalEngine.hpp` request, AND metadata filters, replaceable components of HybridRetrievalEngine | Metadata predicates alone are not authorization. The name does not promise dense fusion, ANN isolation, group policy or a profile index. Reuse this seam; compare additional algorithms in the lab only. |
| Grounding | [Context materialization](../../guides/context-building.md) and [linked derived knowledge](../../guides/linked-derived-knowledge.md) | Search traces, semantic links, snippets selected before truncation and actual provider input differ. No general claim verifier or action ledger follows from a context trace. |

## Reference boundaries

- [MEMORIA](https://github.com/Devilumen/local-ai-assistant-case-study/blob/20af75cf40011482a761510349e6a9a05077e74a/docs/memoria.md):
  useful group/private split and open stories. Its small reported 7/10, 0/24
  and 0/21 are not reproduced here. Separate access expansion from ranking.
- [ACTA](https://github.com/Devilumen/devcore-acta/tree/47530e21893ef5a7153977e5bb499acba9be4de8/examples/memory_receipts):
  compare action order, successful result, visible evidence and speaker.
  Scripted models and text expectations are controls, not evidence that free
  responses are entailed.
- [AG Memory V8](https://github.com/MaxSquizie/AG_Memory/blob/443460b9da3f7a48b535c7fcddc21596deaf4453/docs/AG_Memory_Architecture_V8.md):
  preserve unbound mentions, nesting and inference licenses. Its retraction
  code illustrates alternative evidence sets, not proof of the whole V8 plan.
  Use one bounded join, not a grammar, CSP, mandatory ontology or graph engine.
- Local precedents: `research/adaptive-evidence-bridges` (`4121cd5c`) bounded
  multi-root opening, `research/adaptive-evidence-retrieval` (`aa15519b`)
  and [derived evaluation](../../guides/experiments/2026-10-29-derived-representation-evaluation.md).
  Opening evidence is not proving a claim. Compare with a flat route on the
  same material and verify downstream answers.

The host (ADELIA) supplies authenticated identities, audience, use/purpose,
consent, revocations and clocks; it owns extraction models, initiative,
provider serialization, output decisions and any retry. Agent Memory owns
versioned evidence, compatible search, hydration and read statuses. Optional
views must remain discardable; neither a person-specific database nor
changing the global Search contract is assumed.
