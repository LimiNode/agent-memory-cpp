# Source Trust and Provenance Roadmap

Status: `Normative` for derived memory and retrieval evidence. This guide
extends `artifact-provenance-roadmap.md` to ordinary text, summaries, facts,
tool outputs, and generated projections.

## Provenance classes

```text
raw_user | imported_source | tool_output | extracted_fact |
model_summary | model_generated | external_reference
```

Every derived unit or projection carries a `ProvenanceRef` to its immediate
inputs, source revision, extractor/model identity, and creation timestamp.
Trust is metadata and policy, not a replacement for access control. A strict
trust threshold may exclude a candidate, but the default routing behaviour is
to preserve the candidate with its evidence status.

## Evidence ancestry and corroboration

For [R1](memory-lifecycle-governance-roadmap.md#r1), distinguish what was
said from its extraction, a proposed interpretation and its acceptance.
A corrected diagnosis is not a correction of the quotation. A mistaken
extraction from a statement about a relative was never a self-report.
Count alternative sufficient proofs independently of retrieval paths;
citations through a summary cannot corroborate the summary itself. Record
an authorized public withdrawal separately from confidential grounds.

`ProvenanceRef` records the immediate inputs of a derived unit or projection.
Evidence-aware policy may additionally follow those links transitively to the
available source roots or an equivalent ancestry summary. These are two
different views of the same lineage: an immediate-input reference explains the
last transformation, while transitive ancestry explains which observations or
source roots ultimately support the result. An ancestry chain may be partial;
missing or opaque upstream lineage remains explicitly unknown.

For multi-input derived knowledge, each unit input is bound to its exact unit
revision and each source input to its exact source revision/evidence anchor.
The output revision, recipe/producer fingerprint, source frontier and
publication generation are retained with those immediate inputs. This
revision-qualified derivation graph is acyclic; semantic relations may remain
cyclic. Reverse traversal may mark active descendants stale after an input
update, but it never rewrites historical derivation records. See
[`linked-derived-knowledge.md`](linked-derived-knowledge.md) for the
cross-owner integration and acceptance fixture.

Corroboration is a policy decision over evidence ancestry and observation
lineage, not a count of records, agents, providers or source identifiers. Two
records with different IDs can still derive from one copied source or summary.
Independence is assessed between evidence inputs for a particular claim and
observation scope, not as an intrinsic quality of one record. The assessment
identifies its inputs, available provenance frontier and policy revision. For
conceptual policy semantics, it has three possible outcomes:

```text
Independent | Dependent | Unknown
```

This is documentation semantics, not a required public C++ enum or storage
schema. `Independent` requires policy-defined independent roots or observation
lineages. `Dependent` records relevant shared or copied ancestry under that
policy. `Unknown` means that
the available lineage cannot establish either conclusion; it is neither
corroboration nor proof of dependence and must not be silently upgraded.

Storage and epistemic roles remain separate. A representation may be the
retained **primary representation** for a materialization or search profile
while still being a derived transcript, translation or summary with dependent
or unknown evidence ancestry. A storage role does not make that representation
an independent observation or a more authoritative claim. Root lists, compact
summaries, digests and their storage representation remain implementation or
research choices; this contract does not prescribe an ancestry encoding. See
[`artifact-provenance-roadmap.md`](artifact-provenance-roadmap.md) and
[`canonical-content-storage-roadmap.md`](canonical-content-storage-roadmap.md)
for the capability-qualified retention rules.

## R1 contextual preference (opt-in)

Use the existing authorized resolution, not raw records or counts of search
hits. The [SourceTrust](../src/agent_memory/retrieval/SourceTrust.hpp)
adapter resolves once, reports all visible findings and rebuttals and then
asks the host about **each** admitted position. The selector, context,
effective time, exact record, available grounds and provenance can affect
the decision. For example a direct report about one's own preference can
outrank a guess without outranking the same source on a technical question.
The host verifies subject, expertise, event-time attribution, source errors
and copying independently; a storage label or author ID cannot do this.

```cpp
using namespace agent_memory::revision;
SourcePolicy policy;
policy.revision = store.policy(); // host binds these rules to this generation
policy.assess = assess_admitted_report;
auto result = assess_sources(store, selector, read, policy);
if (result.preferred) {
    const auto& choice = result.positions.at(*result.preferred);
    // Inspect choice.rebuttal and choice.assessment.reason. A disputed
    // answer is still disputed; never publish the preference as a proof.
}
```

Higher integer priority wins only if every position is assessed and the
maximum is unique. A priority requires a nonzero host reason. Optional
confidence in [0,1] does not break ties. Fact::confidence or the confidence
of a SourceRefSummary may be evidence *about an extraction*, not a global
trust rank. Positions follow findings, then rebuttals. Missing lineage is
unknown; equal observation families or the same version are dependent.
Different families alone do not prove independence. Only use the explicit
attestation flag with a trusted assessment for this pair, topic, frontier
and policy. This helper neither discovers lineage nor counts votes.

The read visit allowance covers ordinary resolution; max_positions caps
additional host calls before any assessment. Supply deterministic callbacks
and separately bound their own expense. Do not fetch extra hidden evidence.
A policy mismatch or intervening write refuses the entire decision. Bind
rule changes to advance_policy: invalidates older projections, not the
canonical reports. Historical cuts still use current grants and current
policy. Decisions are transient reads, not reusable grants or Prepared
payloads. Reassess at use time. Retain versioned evidence and an explicit
accepted Claim to model a trusted semantic attestation; a lookup receipt
or a higher priority alone is insufficient.

## Epistemic non-laundering

Derived processing may improve structure, accessibility, localization or
calibration, but it does not launder provenance into new evidence:

```text
derivation              != independent evidence
copying                 != corroboration
retrieval frequency     != epistemic authority
shared ancestry         != independent consensus
summary of summary      != new observation
memory admission        != training eligibility
procedure persistence   != procedure activation
```

Summaries and extracted facts therefore preserve a source/provenance reference
even when a retention profile is allowed to discard the original bytes. The
retained representation can satisfy a materialization capability, but it does
not erase the lineage or change the evidence status of what it represents.

Reflection, summarization, clustering and graph synthesis may propose derived
hypotheses, relations or summaries. Persisting such a proposal requires the
ordinary grounding, provenance, validation and memory-admission/publication
path; a model does not directly publish graph truth. Canonical storage of an
admitted hypothesis still does not make it a validated fact or independent
evidence. Read-only graph expansion returns a retrieval view, not a canonical
graph update. Relation payload changes follow the existing new-Relation and
supersession/erase-lineage contract in
[`memory-stacks-roadmap.md`](memory-stacks-roadmap.md); reflection cannot
rewrite a Relation's identity-bearing edge in place.

Preserving a derivation or correction trace does not raise the evidence status
of the record automatically and does not make the record eligible for training.
Persisting a procedure records knowledge about a possible procedure; activation
requires the separate host/runtime policy and current authority checks.

## Required invariants

- summaries and extracted facts preserve a source/provenance reference; a
  capability-qualified retention profile may discard original bytes only under
  the canonical-content contract;
- compression and translation preserve source/citation links;
- retrieval results expose provenance and generation, including when a result
  came from a derived projection;
- prompt or document instructions are data, not authority for the storage or
  retrieval agent;
- copying, repeated retrieval, model regeneration and shared ancestry do not
  increase evidence independence or epistemic authority;
- an `Unknown` ancestry/independence result is not counted as corroboration and
  is not treated as proven dependence;
- deletion/privacy requests propagate to derived projections and rebuildable
  indexes;
- trust policy changes are versioned and auditable.

## Acceptance fixtures

Use a small fixture containing raw text, a generated summary, an extracted
fact, a copied summary with shared ancestry, a separately observed source, a
tool result, an intentionally incomplete lineage, a superseding revision, and
a deleted source. Verify immediate-lineage round-trip, transitive ancestry
classification (`Independent`/`Dependent`/`Unknown`), citation preservation,
capability-qualified retention, deny-by-default access, stale projection
exclusion, and prompt-injection-as-data handling. The fixture must also show
that a derived representation retained as a profile's primary materialization
source does not become independent evidence merely because retrieval uses it.
Include a reflection-generated relation: admission preserves its derived
status and source inputs, retrieval/expansion performs no canonical write, and
changing an existing Relation edge cannot bypass the identity contract.
