# Versioned board: an application client, not a workflow engine

`examples/managed_memory_board.cpp` uses the public C++17 SDK. The small
[managed facade](managed-memory-facade.md) still has instance-local receipts.
This example adds a **host protocol** on top of the experimental
[record profile](durable-record-mdbx-profile.md) and
[verified recovery](durable-record-verified-recovery.md). It neither selects
a production format nor adds a task type, policy, worker or second text corpus
to Agent Memory. Only use fresh disposable files for the fixture.

## Authority and identity

One document has two stable task blocks. A publishes their canonical text.
Per-task source events name the exact document, block, document revision
and block revision. The application rebuilds aliases over those references;
the canonical store owns text, not ownership. The **only** assignment is
the first record in that task's owner stream. A committed batch publishes
it and the receipt evidence together. Never edit text to record a claim.

The host retains a nonzero, unique store incarnation, an authenticated actor,
a scope and the original command before dispatch. The demo supplies them as
arguments, not credentials. The logical store, mapping from tasks to blocks,
scope, publisher, workers B/D and reviewer C are fixed for this profile.
A real host must protect these inputs, authorize each disclosure including
historical results, exclude bypass writers, and fence replacement/rollback
of the environment. Paths and IDs do not authorize access. No compaction,
reassignment or ID recycling within an incarnation. Do not copy a request
to a new store with a substituted incarnation.

## Claim and lost response

A claim ID is unique across workers and tasks in this journal and scope.
The claim namespace is separate from editorial and review commands. Exact
input includes action, actor, task, source coordinate, request bytes and
the host's operation ID. The original source event determines the immutable
canonical target and source guard. Both owner and assignment-audit streams
must start empty. A retry never substitutes today's heads for those guards.
The host grants both workers access at setup. A may durably revoke either
worker for this incarnation (no regrant in this fixture). New claims and
progress compare that worker's original empty access head in the same CAS.
Every fresh process checks revocation on its recovered cut before disclosure.
A read already admitted on that cut is not recalled; cancellation of in-flight
deliveries beyond this boundary belongs to the host.

Check authority before looking up or returning a receipt. Resolve the
original batch ID, validate its ordered guards and members against the
proposal and read the exact store-qualified envelopes. Check the original
membership, position, predecessor, profile, digest and payload, not just
a matching ID. Another request under that ID conflicts. After raw CAS
conflict, inspect again: an identical concurrent delivery can already have
won. A proven lost race may publish a terminal rejection under the same ID
and observed guards, never an assignment. A subsequent rebase needs a new
ID. Only confirmed outcomes are final. Missing evidence, an exhausted
budget, wrong incarnation, denied access and an indeterminate write are not
interchangeable. A read-only status check cannot assign work.

## Exact review and the split-write boundary

A verified small-journal cut is a snapshot, not a lease. C reviews the
selected task/source and owner. Progress is itself a local journal event,
not an external effect. Its append compares the live heads for task,
owner, approval and previous progress together. A revocation changes the
decision head. A sibling change can advance the document without changing
the reviewed block. A same-text edit validates the live head through the
editor but publishes no source event or durable edit receipt. A correction
(even A → B → A) requires a fresh decision;
the existing assignee stays responsible for the revised task.

All application writers must publish a per-task **pending** source guard
before editing canonical text, and publish the exact replacement source
only after successful canonical CAS. An overlapping progress/claim/review
must commit before that guard or fail. This is not a transaction spanning
two stores. Out-of-protocol canonical changes are outside the writer
contract; a visible mismatch stops processing. After interruption, do not
infer execution or authorship from text equality or retry against a newer
revision. Inspect the old reference, pending intent, immutable revisions and
independent host evidence under writer exclusion. An authorized publisher
may explicitly adopt the inspected current revision as a **new** source
with a new ID. That restores service and requires fresh review; the old
unconfirmed operation stays `Unknown`.

## Reproduce

Configure with MDBX and tests enabled, then build
`agent_memory_managed_memory_board` (also available with examples enabled).
CTest runs `agent_memory_managed_memory_board_test`. For the installed SDK,
configure `packaging/consumers/mdbx-installed` with the Agent Memory,
mdbx-containers and libmdbx installation prefixes in `CMAKE_PREFIX_PATH`.
Build `agent_memory_board_installed_consumer` and pass its path instead:

```sh
python3 tests/infrastructure/mdbx/check_managed_memory_board.py /path/to/client --rounds 16
```

Each invocation is a new process. Windows uses a wide entry point and
converts arguments to UTF-8 before comparing command bytes or opening
the database (use `-municode` when linking directly with MinGW). On
other systems the host supplies UTF-8 arguments. The fixture uses disposable profiles,
fresh UUIDs, pipe barriers, timeouts and `AM_BOARD_TEST_CHECKPOINT` to
exercise interruptions and refusals. It does not simulate power failure.
Normal CLI usage (substitute a **new** 32-hex-digit incarnation at setup
and reuse it on subsequent calls):

```text
client FILE INCARNATION A init
client FILE INCARNATION B view 1
client FILE INCARNATION B claim op1 1 1 check
client FILE INCARNATION B resolve op1
client FILE INCARNATION C approve review1 1 1 0
client FILE INCARNATION B progress step1 1 1
```

Claim arguments after the ID are task, source event sequence and note;
review takes task, source sequence and prior decision sequence. Progress
names the task and reviewed decision sequence. The CLI reports domain
outcomes on stdout, including refusals; process success alone does not mean
authorization. Only claims implement durable redelivery and resolution by
ID. The host supplies unique action-specific IDs for other writes. The
fixture bounds complete recovery to 1,024 records and 1,024 batches and
uses the store's independent per-read limits; it has no archival policy,
large-journal latency claim or automatic takeover after a failed writer.

### Keeping a fresh board recoverable

The generic journal can accept more than that recovery budget. A board
must not silently publish an assignment that prevents the next process
from resolving even earlier receipts. For this two-task example we
partition the budget **before writing**, without a global writer lock:

- Per task, source, audit, rejected claims, reviews and progress each
  have 100 positions. Ownership and the two workers' access withdrawals
  are single-assignment. At most `2 * (5 * 100 + 1) + 2 = 1004`
  records, and no more batches than records, can be published.
- A record position comes from the same expected head checked by the
  journal at commit, not a racy check of a total read earlier. A pending
  edit also reserves space for its publication or explicit adoption.
  A full audit stream cannot consume the other task's assignment or
  the last withdrawal. A claim note is limited to 4 KiB.
- Exhausted admission returns `ResourceLimit` without appending a new
  receipt. It is not a recorded conflict. Reads and exact redelivery
  do not need a free slot. Separate recovery/read budget failures still
  refuse. These host quotas assume a fresh board and only compliant
  writers; they are not a migration or a general retention policy.
