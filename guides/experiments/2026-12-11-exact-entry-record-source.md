# Exact Entry and Record evidence in derived publications

Status: **reference fixtures and a proposed narrow source seam**, not a new
provenance format or authoritative Current reader. Bases: #715 internal
Conversation Core and #730 qualified R1 reference contract.

The [source and lineage owner](../linked-derived-knowledge.md) already requires
exact, ordered immediate inputs, recipe and bounded evidence. The installed
[`DerivedPublicationInput`](../../src/agent_memory/storage/IDerivedPublicationStore.hpp)
is a bounded KnowledgeUnit-specific slice. An EntryId cannot be put in
`KnowledgeUnitId`, and a RecordRef is not a Resource revision. The current
storage-only match is not proof of upstream state or host authorization.

Propose an **opt-in direct input evidence slot** in a separately reviewed
manifest profile. Its identity is an authority-qualified, typed exact
source binding and a captured evidence frontier, verified by the owning
adapter under trusted scope/access and bounded work. Keep concrete native
types at those adapters; do not replace all existing source APIs with a
universal variant or rename the existing KnowledgeUnit path. Preserve ordered
inputs, output revision, recipe, exact-source digest and the distinction
between missing, denied, unavailable and stale. Use the existing coarse
publication seam to store body/manifest/marker; an adapter still needs a
proved consistent read/commit boundary for authoritative Current. A host-
authorized recheck is separate from historical evidence and from persistence.

| Existing source | Exact evidence and currentness owner |
| --- | --- |
| Conversation | `EntryRef` and retained source artifact/revision; explicit Current state/content refs for the episode recipe. Correction preserves old bytes; a later Restore does not retroactively activate a publication tied to an older state transition. |
| Runtime | `QualifiedRecordRef` and original committed batch receipt/member order at a `RecordHistoricalFrontier`. An episode describing a workflow head goes stale if that head changes; unrelated streams are not inherently staleness. Commit visibility does not prove execution or causal order. |
| Resource / artifact | Existing exact resource revision, binding, decoded digest and owning verified read. File CAS retention and publication durability are separate. |
| KnowledgeUnit | Existing revision-qualified input and fenced publication path; no migration or implicit widening. |

The [reference fixture](../../tests/storage/exact_source_publication_fixture.cpp)
checks exact evidence, policy denial, missing and stale outcomes, no latest
substitution and the same-witness replay rule. A checks Correction,
Tombstone and Restore. B checks original receipt/membership and a qualified
historical anchor, then advances the workflow head. Its wrong-incarnation
control does not fall back by namespace/name. Both use a one-slot test receipt,
not new publication persistence. No derive/search engine, LLM or ANN is
invoked. Cross-process reopen/authoritative fencing and persisted manifest
publication are **NOT RUN**; qualify them only against the selected backend
and data authority, without inventing a filesystem/MDBX atomicity promise.

## Local verification — 2026-12-11

MinGW Release, MDBX and JSON disabled: the dedicated fixture CTest passes
both source scenarios in one executable. The tests exercise existing stores;
the proposed direct-input manifest profile is not implemented.
