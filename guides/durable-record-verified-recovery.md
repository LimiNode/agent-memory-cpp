# Bounded verified journal recovery

Status: **experimental R1/R2 candidate**. `recover_journal()` audits one
dedicated logical journal without selecting an ADELIA execution policy or
changing the journal. The corrected durable backend is the fresh-only
`AMDR0002` [profile](durable-record-mdbx-profile.md). `IDurableRecordStore` itself is unchanged;
the new operation is exposed by the concrete R1/R2 implementations. A
`Complete` report certifies coverage of this cut, not permission to append,
execute effects, or enable a production durability profile.

## Contract and handoff

The host supplies an exact `RecordStoreIdentity`: logical identity and its
persisted incarnation must both match. `allowed_streams` is an allowlist for
the entire journal, **not an input filter for the audit**. Unexpected written
or guard-only streams refuse. Supplied stream IDs are unique, in the store's
scope, and at most 1,024; the report includes them in request order, with an
empty head for an allowed stream that has never been written. The first
independent limits bound record count, batch count, inspected work items and
inspected bytes. The cap bounds charged backend work, not time or RSS.

On `Complete`, the result owns its heads, verified counts, instance-bound
pin, and (for nonempty history) durable historical anchor. On failure it
contains no evidence. First-profile audits have no continuation; callers that
run out of budget must not resume execution based on partial work. An empty
journal may be `Complete` with verified zero counts and no durable anchor.

`UnexpectedStream`, `BudgetExhausted`, `Corrupt`, `Unavailable`,
`UnsupportedDigest`, `ForeignStore`, `IncompatibleProfile` and `InvalidRequest`
are not substitute evidence. An unsupported or incomplete traversal must
not be accepted as `Complete`.

A read report is consistent even if a concurrent writer publishes after the
snapshot has been acquired; it does not reserve the live journal. For an
ADELIA session, the host must hold an exclusive logical writer lease or an
equivalent fence spanning recovery, semantic owner checks, and handoff to
later publication. A shared physical environment can contain unrelated
logical journals. The owner still verifies its native runtime and workflow
stream identities, exact batch structure, semantic checkpoints, and effect
admission; the library cannot replace those decisions with counts.

## Verification

R1 holds one store lock and traverses immutable, already admitted records. R2
uses one native read transaction for descriptor, state, receipts, records and
heads. No new DBI or row family is required for recovery. The backends
share the receipt reducer:

1. Enumerate all receipts and order them by exact publication ordinal. Require
   unique and gap-free ordinals beginning at one, independent of physical
   batch-key sort order.
2. Before each commit, check every original expected head against the replayed
   pre-commit head, even for guard-only streams. For each member, verify exact
   position, predecessor and original batch ID/order/count. The R2 reader
   checks sealed keys/values and hashes opaque payloads without allocating an
   owning copy of their bytes. Neither implementation interprets payloads.
3. Check every nonempty persisted head against the reconstructed heads.
   Compare the number of unique visited members with physical record
   cardinality. A state count is not considered independently sufficient:
   locating a unique row for every verified member and matching actual DBI
   counts rules out unmatched rows, while a missing member refuses even if a
   different row makes the count look right.
4. On R2, independently total the verified logical charge using the shared
   admission rules. A member contributes its verified borrowed wire payload
   length, even when no owning payload was materialized. Compare only after
   complete coverage with `State.retained_bytes`; a sealed but mismatched
   counter is `Corrupt`, not complete recovery evidence.

The receipt ordinal slots and decoded receipt values consume memory
proportional to a bounded part of the journal. This is intentionally a complete
small-journal audit, not a cheap replacement for point reads or a throughput
promise. A compromised process able to rewrite all rows coherently and
recompute every digest is outside the integrity contract. The audit does not
qualify device durability, physical page scrubbing, or backup integrity.

## Qualification

The focused fixtures use identical requests on R1 and R2, verify empty and
nonempty histories, out-of-order physical keys, original guard-only operands,
typed record/batch/work refusals, external incarnation checks, unexpected
streams, and old pin isolation after reopen. R2 native controls independently
exercise missing members and receipts, a valid sealed orphan row paired with
matching state counts, duplicate publication ordinals, a transplanted receipt
with the wrong historical guard, reader exhaustion, a concurrent writer, and
fresh-process audits after the existing interrupted-write controls. The
fixture shows a complete prior cut or a complete later cut, not writer fencing
or safety under a second session writer.

MinGW/GNU 15.2 Release, Windows x64, pinned libmdbx `fc8b8e4`,
`mdbx-containers` `b28ce3a`, MDBX ON and JSON OFF: targeted R1/R2 CTest.
The installed consumer audits and reads an independently reopened journal
using the returned owning pin. Full ADELIA session use, device durability,
Linux/MSVC/sanitizers on this exact recovery candidate and production serving
remain separate qualification steps.
