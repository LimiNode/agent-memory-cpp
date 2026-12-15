# Persisted exact-source episode experiment

Status: **experimental storage-only candidate**. No Current fence,
KnowledgeUnit migration, retrieval publication, or release approval.

The existing MDBX derived publication transaction still commits body,
manifest and marker atomically. The opt-in v3 manifest keeps the ordinary
identity, revision, generation and frontier fields and replaces the unit list
with an ordered exact-evidence list. After the list count it encodes a
length-framed recipe ID; each input has a length-framed adapter profile and
exact binary binding plus 32 SHA-256 bytes. The cap is 256 inputs, 128 bytes
per recipe/profile label and 4096 bytes per binding. Both types of inputs
may not appear in the same manifest. Existing unit manifest and marker bytes,
fenced unit admission, and the DBI layout remain unchanged. An older reader
cannot claim a match for the new manifest. No new DBI or new projection kind.

Typed fixture adapters own the exact boundary. Conversation binds scope,
allocation namespace, Entry ID/revision, generation and SHA-256 of exact
canonical AMCE; Restore adds its distinct observed state as another input.
Runtime binds AMXR logical identity, incarnation, exact batch/ordinal, the
digest of ordered original guards and membership, exact scoped stream/sequence
and qualified payload digest. Its recipe describes a workflow head: advancing
the authority stream alone does not invalidate the episode. Neither adapter
substitutes a latest source revision for an unavailable exact one.

The admission observation and persistence are **not** one source transaction.
The fixture checks Current eligibility before submission; the stored result
is only `StoredMatch`, never authoritative Current or authorization. The
source may change between observation and publication. Reopening the derived
store tests durable historical replay; it does not demonstrate persistent
source reopen or cross-context atomicity. Retention and validated retrieval
over the published body require separate acceptance.

Targeted MinGW Release (MDBX ON, JSON OFF, pinned libmdbx and mdbx-containers):
the exact-source fixture plus the existing storage and fenced-admission
tests cover reopen, repeat/conflict, recipe/order, scope denial, and stale
recipe refusal. Source resolution, publication and retrieval are independent.
