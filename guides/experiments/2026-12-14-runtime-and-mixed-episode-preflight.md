# RuntimeEpisode and mixed-source preflight

Status: experimental Draft on integrated R2 and ConversationEpisode. The
actual main at `3a24d614` has the previously qualified tree `b661fd0e`.
The corrective cut `4547f91b` and its merge with this main (`f8087291`)
have the same tree `3a5a7bde`. Promotion and release still require review.
No new physical storage profile, table, KnowledgeUnitKind, automatic journal
indexing, or source-of-truth replacement. The typed facade is opt-in.

The approach follows [Linked Derived Knowledge](../linked-derived-knowledge.md):
the versioned derivation record owns ordered immediate lineage. Search and
semantic navigation merely locate candidates; they cannot assert evidence or
grant access. Use an existing Summary knowledge unit plus a distinct recipe
and Summary projection for the first RuntimeEpisode. Only reconsider the
unit kind if that scoped fixture proves a semantic distinction unmet.

## First runtime slice

1. A trusted host explicitly selects exact records from one committed batch
   of an opt-in R2 journal, in original batch order. The first recipe assembles
   the complete payload of each selected record, separated by a newline.
   It accepts only the experimental `runtime.episode-text` payload profile
   revision 1: nonempty printable ASCII, at most 1024 bytes in the aggregate
   Summary. It does not interpret opaque application checkpoints or select
   records automatically. No runtime callbacks, LLM or external effects.
2. Resolve a qualified historical anchor at the authorized logical store and
   incarnation. Verify the original receipt, including all expected-head
   guards (even empty guard-only streams) and ordered members. Resolve selected
   exact records and verify qualified digest, predecessor and original batch
   position/count. Do not rank, sort, or collapse the original order in the
   receipt. Reuse the reference witness semantics; keep native readers out of
   the recipe. A missing required input is unavailable evidence, never
   current substitution, verified absence of the episode or a partial result.
3. Use the existing typed KnowledgeUnit store, Summary SearchProjection and
   derived v3 body/manifest/marker in one destination write transaction.
   History and destination are not a distributed transaction. A stable
   recipe key binds scope, recipe, complete logical store identity, original
   batch/ordinal and ordered selected refs. Content or witness changes at
   that identity conflict. A separate content/manifest digest authenticates
   consistency of the saved Summary and its exact bindings, not the issuer.
   The Conversation recipe and existing stored bytes stay unchanged.
4. Take a bounded caller-supplied candidate window; verify destination at
   one read-only snapshot and close it before source callbacks. Charge one
   operation allowance (including repeated lookups) with checked source and
   destination debits. Reader/runtime reports that are unavailable or exceed
   their allowance cannot authorize a hit. Return no provisional result if
   any required candidate fails verification. Keep denied, stale and ordinary
   absence distinct internally without revealing unauthorized evidence.

`IDurableRecordStore` enforces physical work limits per call but does not
report a work debit in exact-read results. Therefore a first consumer cannot
reset the full allowance on each call or infer physical work from the size of
an owning record. Reserve bounded per-call allowances out of the operation
budget, including frontier and receipt reads; do not refund unverifiable work
or retry with a larger cap. Usage-reporting contracts can be evaluated later
if conservative reservations prove too restrictive.

Use the existing v3 binding envelope, typed owners and established pre-copy
read checks. Do not wire #808 or ADELIA as a dependency for this experiment.
Scope and source identity are not ACL or ownership credentials. Historical
validation uses exact original evidence; eligibility is a separate host- and
recipe-specific decision. A later unrelated or same-stream append does not
invalidate a history-only episode. If a distinct recipe asserts a live head,
verify only the declared dependencies and require a complete Current proof
under its trusted host boundary. No workflow restart, execution/retry right,
or authoritative reconstruction follows from a verified episode.

The first experimental fixture uses durable R2 reopen, then existing
bounded lookup over a persisted summary. Check exact replay, input order and
membership (including a guard-only operand), conflict, missing exact evidence,
access denial, exact-fit/minus-one across reads and no partial hits, and
history-only eligibility after a later append. Compare warm/reopened outcomes;
do not infer corpus-wide retrieval or production Current Serving.

The host provides a scope plus the exact authorized store and incarnation
and a nonempty policy binding. This is a trusted host boundary, not a way
to authorize a store or an individual record from untrusted input. The first
profile requires permission to inspect the whole original receipt (including
guard-only heads); a policy allowing only a subset cannot use this profile.
No automatic inference of authority from namespace, payload or digest.

The recipe ID is `runtime-episode.selected-text.v1`. In its v3 manifest the
first input binds scope (length-framed), full canonical AMXR of the store
(length-framed; at most 3072 bytes here), 16 incarnation bytes, batch ID
(length-framed) and publication ordinal. Its witness SHA-256 covers the
original ordered guards (stream, next sequence, optional profile-qualified
digest) and ordered batch refs. Each subsequent binding is a selected
stream/position under that same anchor; its witness SHA-256 covers batch
index/count, qualified content digest and optional qualified predecessor.
Counts, lengths, revisions and sequence/ordinal values use big-endian
64-bit fields. The typed unit content key is the shortened SHA-256 of that
recipe and its ordered bindings **without** witness digests or body. The
projection and manifest frontier preserve the full SHA-256 with both.
Neither hash proves authenticity, authority or causal completeness.

The fixed source reservations are 256 work visits and 2 MiB per anchor,
receipt, or record call. Output ceilings are respectively 8 B, 64 KiB, and
4 KiB; the receipt allows up to 128 guard and position items combined.
These are conservative use limits for this narrow recipe. An otherwise
valid long journal or large batch may refuse; this does not change R2 limits.

## Mixed-source path

No separate Conversation/Runtime/document manifest type. Each authorized
adapter provides a v3 input with its profile and exact bounded binding:

| Input owner | Required evidence before publication/retrieval |
| --- | --- |
| Conversation | Exact `EntryRef` and canonical AMCE digest at its occurrence; state evidence only when the recipe depends on live selected content. |
| Runtime | `QualifiedRecordRef`, original commit/guard/member evidence at an exact anchor, and qualified digest. |
| Resource | Exact revision, scope and artifact binding plus verified source bytes/excerpt under the existing resource-owner contract. |

Preserve ordered bindings and the recipe stamp in the same manifest. A
stored match proves neither source reopen nor authorized mixed-source access;
the host and typed adapters must validate every required input independently.
Do not treat a digest or a heterogeneous list as a global frontier.

The small `exact_source_publication_fixture` extension uses real in-memory
Conversation and R1 runtime sources, plus a fixture-owned pinned document
body (not a durable document reader). It writes a mixed v3 manifest via the
existing MDBX derived store, verifies exact replay/reopen, different input
order/content digest/recipe and same-ID conflicts. Authorization in this
fixture is a supplied observation; no cross-store Current/owner lease or
RuntimeEpisode retrieval is qualified. The production resolver is deferred.

Local preflight: MinGW 15.2 Release, strict C++17, pinned MDBX SYSTEM provider
packages and physically relocated Agent Memory package built from the
standalone Episode composition `44a0ac21`; 1/1 fixture passed. The library
archive SHA-256 is `2f456104a484f95b97ff98c8c1fe3961eb074fc634716e7caaa5b0b53102c6ca`.
The original in-memory runtime profile and the existing derived-store reopen
remain in use. No native R2 mixed admission or persisted document source is
proved by this run.

### Real document admission and C++17 composition

The additional mixed-source test retains a real document in ArtifactCatalog,
reopens its typed `ResourceRevisionRef` → `ResourceArtifactBinding` join
and verifies the exact CAS bytes under a bounded materializer. It rejects a
wrong revision, foreign scope and one-byte-short verification budget. The
existing synthetic document control remains distinct. Conversation proofs
come from the bounded exact history API and Runtime proofs from reopened
R2, including the original batch; there is no cross-source snapshot or generic
production mixed resolver.

At the host boundary a C++17 sketch can compose the existing provenance
building blocks without making a graph or a second publication manifest:

```cpp
using namespace agent_memory;
using namespace agent_memory::experimental;

// Host-supplied authorized access, pinned references and bounded adapters.
const auto c = history.read_exact(conversation_access, conversation_entry, conversation_limits);
const auto r = runtime_episodes.inspect(journal, runtime_access, episode_id, episode_limits);
const auto join = resource_bindings.find(document_revision);
if (c.status != ConversationReadStatus::Complete || c.records.size() != 1 ||
    c.records.front().envelope.metadata.ref != conversation_entry ||
    r.status != EpisodeReadStatus::Historical || !r.hit || !join)
    return; // Reject before publication.
// The host checks scope, exact document lineage and authorization first.
const auto d = materializer.materialize(checked_document_request(*join));
if (d.status != VerifiedArtifactMaterializationStatus::Materialized)
    return;

DerivedDirectEvidence inputs{"host.mixed-summary.v1", {}};
inputs.ordered_inputs.push_back(bind_conversation(conversation_entry, c.records.front()));
inputs.ordered_inputs.push_back(bind_runtime(*r.hit)); // Includes receipt and qualified RecordRefs.
inputs.ordered_inputs.push_back(bind_document(document_revision, *join, d));
// Host codec and eligibility policy own these binding functions; the v3
// store only checks persistence. Its marker is not a mixed-source ACL.
request.direct_evidence = std::move(inputs);
publications.publish(std::move(request));
```

On read, check all exact bindings again under effective policy before
emitting derived text. Ordinal/generation from one source is never treated
as a global frontier for the other two.

### Prospective R2 control

On the local combined Episode/R2 cut `bc481486` (tree `b661fd0e`), a
test-only follow-up replaces the mixed fixture's runtime source with
fresh AMDR0002. It retains caller order for two runtime records and a
third, guard-only stream. After a later append to the same workflow stream
and a close/reopen of the journal, the historical anchor reproduces both
original exact bindings. A zero-work frontier request refuses with no pin.
The existing v3 store then persists and reopens the four ordered bindings
(Conversation, two Runtime records, fixture-owned document).

MinGW 15.2 Release, physically relocated strict C++17 package: 1/1,
archive SHA-256 `d05b545c11ce258d20fef2382e58dea66269d26c596f6b44db7204d3f7e6bfd2`.
The original R1 control is retained. The R2 test requires an explicit 4096
byte MDBX page size; the low-level fixture supplies it through the pinned
provider. This test proves neither production RuntimeEpisode lookup nor
policy against a durable document source.

## 2026-12-15 — Mandatory rows and process interruption

Negative control on `c9be21bb`: deleting an exact Conversation projection
or a Runtime typed primary while preserving its committed marker returned
`Stale`. Search filtered the damaged candidate and could report a complete
window. Both strengthened tests failed before the shared correction.
A verified change of lifecycle/revision or of selected Conversation content
is still stale. Missing required rows, or contradictory contents at a fixed
version, now refuse inspection and the entire window without partial hits.
A completely absent publication is still a noncandidate; this test cannot
detect coherent deletion of *all* publication evidence.

The private destination probe exercises the real transaction after inserting
the typed unit and indexes, projection, body, manifest, and final marker.
At each point a thrown exception and a separate child calling `std::_Exit`
must preserve the six logical tables byte-for-byte, including the allocator
and an unrelated first publication. A lost acknowledgement after commit
must preserve both publications on replay. The child uses a test recipe
through the shared writer, not a workflow owner. Process exit is not device
or power-loss durability.

Reproduce with MDBX enabled and CTest `episode_|exact_source_publication_fixture`.
Windows Release: MinGW 15.2 SYSTEM 10/10 (also R2, typed units, projection,
derived publication), MSVC 19.44 BUNDLED 6/6. Physically relocated MinGW
C++17 consumers 4/4. The four-process Conversation control against the
previous `b661fd0e` tree preserved all six table fingerprints in both
directions. The independent pre-v3 executable and the corrected reader
preserved all nine body/manifest/marker hashes through old seed, v3 append,
old refusal and new reopen. No persisted migration or simultaneous mixed
writer claim.

## 2026-12-15 — Three extension probes on the corrected destination

Question: can an independent recipe, heterogeneous sources and a nested
relation reuse the same publisher without a new unit kind or store? On
`0b434484`, the test-only answer is yes for these bounded cases.

| Probe | Existing components exercised | Refusals / distinctions |
| --- | --- | --- |
| A: two UTF-8 notes | Two exact R2 historical batches, guard-only head, structural segment validation, Summary and v3 direct evidence | Cyrillic, CJK and emoji preserved; reject malformed UTF-8, reversed frontiers and exact byte limit minus one. Later appends do not change the pinned output. |
| B: mixed historical summary | Exact Conversation message, ResourceRevisionRef resolved through a reopened MDBX binding and verified CAS, and both real R2 notes; four ordered inputs in one manifest | Recompute all four inputs and body after reopen. Reject missing sender, wrong document binding or foreign R2 incarnation. |
| C: optional Approval(Transfer) | Same four sources, with role paths and occurrence id in recipe-local bindings; shared bounded binding reader and EpisodeDestination | Swapped actor/recipient preserve distinct IDs; reject duplicate targets, mixed occurrences, trailing binding bytes, wrong digest or derived text. |

No public interface or persisted format changed. Only the fixture adapters
produce these new recipe and binding identifiers. Existing units, indexes
and manifests need no rewrite. Producing a new recipe would require
republishing its own derived units from retained inputs; decoding arbitrary
roles without that recipe is not supported. The example is not an ontology,
a cross-environment atomic snapshot, a new authoritative workflow record or
a change to the printable-ASCII RuntimeEpisode profile.

Reproduce with CTest `exact_source_publication_fixture` (MDBX ON).
Release: Windows MinGW 15.2 SYSTEM 1/1; MSVC 19.44 BUNDLED fixture 1/1
against the unmodified #832 static library. Linux GCC BUNDLED 4/4 including
the unchanged Conversation, Runtime and destination process tests. MinGW
MDBX OFF 1/1 exercises the existing non-MDBX fallback only, **not** A–C.
The separate search representation probe is not part of this fixture.

### Search-owner boundary follow-up

Use the [agreed existing seam](https://github.com/LimiNode/agent-memory-cpp/pull/770)
rather than a second retrieval engine. The same episode search window
deduplicates input IDs, reopens the versioned manifest, projection and unit,
and checks the ordered role bindings against all four freshly resolved
sources. The caller supplies four independent grants; an actor role selects
a candidate and cannot grant disclosure. Truncation to one hit follows
admission of the entire bounded window. The first matching result must
not escape if CAS verification for the second candidate is one byte short.

The added assertions pass on MinGW GCC 15.2 Release, MDBX ON (1/1);
the OFF fallback still passes (1/1). This is a fixed fixture policy and
bounded candidate window, not a new general authorization layer, atomic
snapshot across stores, or approval of Compact Generation. The companion
[representation test](https://github.com/LimiNode/agent-memory-cpp/pull/836)
exercises the public query and index contract separately.
