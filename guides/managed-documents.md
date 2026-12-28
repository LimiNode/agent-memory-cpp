# Editing a decision and a checklist

This C++17 example is a **host profile**, not a new document store,
ontology, Markdown standard or automatic decision policy. It uses
[canonical blocks](canonical-content-storage-roadmap.md) and the
[named facade](managed-memory-facade.md) against the same MDBX file.
A partial view is not a replacement document: write only the fields
addressed by the edit. Choose separate blocks for facts whose evidence,
revision or use can change independently.

## Contract of the example

- The host authenticates the role, selects a trusted, disposable database
  and serializes initialization. Command-line roles simulate dispatch,
  not authentication. A reader sees the whole shared document, including
  history; the editor changes fields and list structure; only the reviewer
  can attest a condition. Other callers cannot read or write. Do not mix
  private data or outside writers into this shared example.
- The small import adapter accepts a UTF-8 outline with one or more
  `# id: text` roots, `## id: text` sections and `- id: text` leaves
  under the most recent heading. It skips blank lines, accepts LF or
  CRLF, and treats inline text literally. IDs are explicit, not offsets,
  numbering or generated from text. The importer validates the entire
  input before creating a document. Unsupported lines, missing fields,
  duplicate or reserved IDs and oversized input are errors.
- The host expects a decision `adr` and two lists `backlog` and `done`.
  Date, condition, rationale, alternative, consequences, status, reason
  and successor are independent fields. Additional fields are preserved.
  Changing the condition and giving a reason can be a single atomic edit.
  The successor is an external label, not evidence that a successor exists.
  The host can organize other profiles without a core enum change.
- A reviewer checks the **condition only**. A protected block points
  to the precise document and condition revision checked. A date change
  does not alter this check. A condition change, even A to B to A, makes
  it historical. The preserved mark is not approval of the entire ADR
  or a verified outcome. A fresh check replaces the current mark without
  erasing the former document revision.
- Each write names an expected document revision. The editor uses fresh
  scoped aliases for field edits; the second alias stays pinned. Explicit
  canonical operations add tasks to the backlog, insert and delete leaves and move whole
  task subtrees without using list positions as identities. Deletion is
  not forgetting. Deleted IDs cannot be recycled. The profile admits
  at most 32 KiB of input, 64 blocks (one reserved for the check),
  48 lowercase ASCII letters, digits or hyphens per ID and 512 bytes
  per text field. The store is bounded by the example writer contract,
  not by navigation alone: selecting the document also reads its body.
- A view chooses a document revision once. The structured card, list,
  literal text search, Markdown and escaped HTML use that revision.
  Insufficient subtree budgets refuse the view, never a partial success.
  Markdown is display only: not round-trippable or safe to feed to an
  arbitrary HTML interpreter. These views do not select prompts, change
  facts or activate Product Search.

## Reproduce

With MDBX and tests enabled build `agent_memory_managed_documents` and run
`ctest -R agent_memory_managed_documents_test --output-on-failure`.
For a separately installed SDK and providers, configure
`packaging/consumers/mdbx-installed`, build
`agent_memory_documents_installed_consumer` and pass the binary to
`python3 tests/infrastructure/mdbx/check_managed_documents.py`.
The test is also an executable import fixture and command transcript.
Use UTF-8 arguments on POSIX. On Windows the client converts the wide
command line to UTF-8, including edit and search text and file names;
direct MinGW builds need `-municode` at link time.
It opens a new process for each step. Independent stores would require
an additional store identity for exchanging references.
