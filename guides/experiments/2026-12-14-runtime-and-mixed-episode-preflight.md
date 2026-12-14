# RuntimeEpisode and mixed-source preflight

Status: fixture and proposed first-consumer contract. Production RuntimeEpisode
publication and retrieval must wait for actual integration of #799 and #785.
No new persisted profile, table, KnowledgeUnitKind, public resolver, automatic
journal indexing, or source-of-truth replacement is proposed here.

The approach follows [Linked Derived Knowledge](../linked-derived-knowledge.md):
the versioned derivation record owns ordered immediate lineage. Search and
semantic navigation merely locate candidates; they cannot assert evidence or
grant access. Use an existing Summary knowledge unit plus a distinct recipe
and Summary projection for the first RuntimeEpisode. Only reconsider the
unit kind if that scoped fixture proves a semantic distinction unmet.

## First runtime slice

1. A trusted host explicitly selects one committed workflow transition from
   an opt-in R2 journal. The recipe is deterministic and bounded; it accepts
   only supported semantic record profiles and does not scan or index the
   authoritative journal. No runtime callbacks, LLM or external effects.
2. Resolve a qualified historical anchor at the authorized logical store and
   incarnation. Verify the original receipt, including all expected-head
   guards (even empty guard-only streams) and ordered members. Resolve selected
   exact records and verify qualified digest, predecessor and original batch
   position/count. Do not rank, sort, or collapse the original order in the
   receipt. Reuse the #761 reference witness; keep codecs and native readers
   out of the recipe. A missing required input is unavailable evidence, never
   current substitution, verified absence of the episode or a partial result.
3. Use the existing typed KnowledgeUnit store, Summary SearchProjection and
   derived v3 body/manifest/marker commit. Bind scope, recipe/version, exact
   inputs and body, deriving a stable publication identity. Exact replay is
   idempotent and changed evidence under an occupied identity refuses. Preparatory
   writes and the final marker are not an atomic transaction across stores.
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

The first production fixture should use durable R2 reopen, then existing
bounded lookup over a persisted summary. Check exact replay, input order and
membership (including a guard-only operand), conflict, missing exact evidence,
access denial, exact-fit/minus-one across reads and no partial hits, and
history-only eligibility after a later append. Compare warm/reopened outcomes;
do not infer corpus-wide retrieval or production Current Serving.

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
