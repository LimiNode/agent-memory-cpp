# Durable Record recovery evidence contract

Status: **contract proposal; no public API or persisted format change**.
The current `IDurableRecordStore` can read an exact record, a receipt or a
bounded range, but it cannot enumerate the complete logical population of a
store. Therefore `capture_frontier()` and metadata counts alone cannot be
reported as complete recovery evidence. This document is the acceptance
boundary for a future bounded recovery slice; it is not an implementation
claim.

## Required evidence

A recovery audit is scoped to one exact `RecordStoreIdentity` and persisted
incarnation. Its population is sovereign: it derives the inventory from that
logical journal, then checks the inventory against the owner's stream policy.
It returns an owning report
bound to a verified historical frontier:

- exact store identity and incarnation;
- recovery frontier and whether it is current or historical;
- ordered stream inventory, with no unexpected streams (guard-only streams
  need not contain records);
- ordered commit receipt traversal;
- every receipt's original expected heads, including guard-only streams;
- every receipt member, original index/count, predecessor and payload digest;
- verified record and batch counts derived from traversal, not copied from the
  metadata state row;
- bounded work and continuation position when the audit is incomplete.

The report must distinguish `Complete`, `Incomplete`, `BudgetExhausted`,
`Corrupt`, `Unavailable`, `ForeignStore`, `IncompatibleProfile` and
`InvalidFrontier`. `Complete` is permitted only after the selected population
and all receipt/member/guard links have been checked at one consistent cut.
No semantic decoding of opaque payloads is required.

## Boundary and concurrency

The first profile may use a full bounded audit in one read snapshot of one
logical journal. A concurrent writer may proceed if the report remains bound
to that consistent cut. A report assembled from independently changing cuts
is `Incomplete` or `Unavailable`, not `Complete`. Reopening a runtime for
execution additionally requires an exclusive logical writer or an atomic
revalidation/fence before later publication; a consistent read alone is not
such a fence. The first implementation may have no continuation and return
`BudgetExhausted` without a complete report. A later continuation must be
owning, bound to store identity, incarnation and frontier, and must not be a
serialized native MDBX cursor. It carries no authority to append or execute
effects.

Recovery must reject or report:

- missing member or receipt;
- orphan record or orphan receipt;
- duplicate or non-monotonic publication ordinal;
- unexpected stream or scope;
- missing historical guard evidence;
- inconsistent state counts;
- unknown digest/profile framing;
- replacement store or foreign frontier;
- exhausted work or output budgets.

Lost acknowledgement is reconciled from the retained original proposal and
the exact receipt/member bytes. A batch identifier alone is not evidence that
the same proposal committed. Recovery does not append, retry, execute tools,
or admit external effects.

## Minimal implementation gate

Before exposing this as a backend-neutral operation, implement the same
bounded audit against R1 and R2 (or a narrow adapter-specific fixture) and
compare reports for identical admitted histories. The fixture must include
one guard-only stream, interleaved members, correction/reopen where supported,
missing member, orphan row/receipt, wrong incarnation and a writer race. It
must report the exact refusal class and continuation boundary. Until such a
fixture exists, R3/B can only claim point-read and receipt reconciliation,
not full ADELIA session recovery.

## Executable negative control

`agent_memory_mdbx_durable_record_recovery_fixture` checks the same two known
proposals on R1 and R2, including original guard operands and member order,
payload bytes, predecessor, a historical anchor, refusal for a different
incarnation, and a work-ceiling refusal. R2 repeats the checks after reopening.
Both stores then admit one extra stream and commit not present in the caller's
proposal list. All listed proposals still reconcile. The unrelated commit is
verifiable if its ID is already known, but cannot be discovered by a verifier
that only has the list. This is a discriminating control demonstrating the gap,
not an implementation of full recovery. Missing/orphan physical-row injection,
whole-journal traversal and concurrent writer acceptance are **NOT RUN** here.

The [scale fixture](experiments/2026-12-11-r2-retained-history-scale.md) is
separate: it characterizes admission and read work.
