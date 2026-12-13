# D1 complete-evidence admission and shared reconciliation allowance

Status: scoped corrective candidate over fresh-only AMDR0002 `aac19863`.
The standalone adapter is carried from #779 `1d669d02`; no ADELIA source is
changed. This does not activate a production profile or grant session ownership.

## Decision

Keep the existing pinned comparison protocol and add supported usage reporting
to capture, exact/qualified record reads and receipt lookup. One operation
receives one allowance; each subsequent call receives only its remainder.
Missing usage is unsupported evidence, not zero work. Checked subtraction
rejects an excessive report without partially changing the allowance. Refused
reads never authenticate a partial result. R1 reports inspected logical
charges; R2 reports its admitted key/value verification work, including missing
lookups. Neither is CPU time, RSS, elapsed time or physical device I/O.

This avoids a second comparison/reconciliation engine in core. It does retain
the existing repeated snapshot and prefix verification work. A same-cut batch
reader is a possible measured follow-up, not a prerequisite for correct bounds.

`preflight_record_reconciliation()` checks necessary output charges before
append, using the existing private accounting implementation. It includes one
frontier, the original receipt (including guards), and each original member
exactly once. Output items are `1 + guards + 2 * members`; bytes include the
pin, original receipt and complete owning member evidence. It does not expose
the private header or copy constants into ADELIA. A passing preflight does not
reserve verification work or promise a future read can complete: an evolving
history, operational failure or corruption can still yield `EvidenceUnavailable`.
There is no automatic append retry, even following verified absence.

## Controls

- The published one-guard/one-member counterexample keeps its independent
  expected totals: 386 output bytes, 15 work items and 1,819 work bytes.
  The old independently reset ceilings 194/7/846 now refuse reconciliation.
- Output ceilings 8, 184 and 385 refuse admission without a receipt, stream
  advance or frozen/uncertain state. A 386-byte ceiling admits exactly one
  batch, at ordinal 1. Exact-fit aggregate allowance succeeds; minus one in
  each of four dimensions refuses without confirmation, before and after reopen.
- The multi-member workflow proposal uses measured public read reports for
  combined limits, checking exact fit, all minus-one dimensions and changed
  canonical bytes. The 64/65 output-item test now counts the whole operation,
  not only the receipt: 61 guards + one member fit 64; 62 + one require 65.
- Existing absence, guard-only membership, foreign incarnation, corrupt-prefix,
  before/after-commit process termination and lost-acknowledgement controls remain.
- Shared R1/R2 conformance checks independently sum the public reports, then
  exercise the complete read sequence at exact fit and minus one. Missing and
  excessive reports cannot consume allowance; verified absence is not free.

## Qualification and boundaries

MinGW 15.2 Release, Windows x64, MDBX ON and JSON/Zstd OFF: the two focused
record-store CTests passed. The standalone adapter consumed a physically
relocated installed package and clean public ADELIA source
`30a27a22e4163e505ee7b6cae04667b7dd6d3186`. Its fixture passed including real
process termination/reopen. This is the D1 storage facade, not an actual
`BoundedWorkflowSession` restart or a session writer fence.

The packaging workflow now runs this same strict C++17 installed consumer
against that pinned public ADELIA checkout and a relocated Agent Memory prefix.
Hosted results must be tied to the published candidate HEAD; local results
are not hosted acceptance. Additional platform results and negative-control
outcomes are recorded with the candidate when completed.

AMDR0002 profile bytes, AMCE/AMXR, DBI count and defaults are unchanged.
No migration, destructive GC, effect recovery or new ADELIA session seam is
part of this change. ADELIA `cce89143` remains unpublished (API HTTP 422 when
checked); its publication and logical-session writer ownership are separate
integration requirements. ConversationEpisode destination budgets and host
serialization also remain open, independently of this D1 correction.
