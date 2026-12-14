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
relocated installed package and clean published ADELIA source
`30a27a22e4163e505ee7b6cae04667b7dd6d3186`. Its fixture passed including real
process termination/reopen. This is the D1 storage facade, not an actual
`BoundedWorkflowSession` restart or a session writer fence.

The standalone CMake consumer is reproducible with that pinned private ADELIA
checkout and a physically relocated installed Agent Memory prefix. Hosted
results must be tied to the actual published source pins; local results are
not hosted acceptance. Additional platform results and negative-control
outcomes are recorded with the candidate when completed.

The tested implementation is `b9c4cc5ebd02a181c3515a1af22be386155e941a`
(tree `3c14924205e39b6fffc476becb0907a5882e4c7d`). MinGW focused CTests:
2/2 in 2.67 s; MSVC 19.44 x64 Release: 2/2 in 2.05 s. The strict C++17
relocated standalone consumer passed 1/1 in 1.27 s, including the independent
aggregate-only control, exact/minus-one verified absence and process restart.
Its installed archive SHA-256 is
`1357ff6b9cdd2c81256f7f8b0e4b153a39e501b85d32c8f231b6906e7aa28325`.
Pins remain libmdbx `fc8b8e4`, mdbx-containers `b28ce3a` and the published
ADELIA commit above. The private logical-charge header is not installed;
the DBI manifest and packaging YAML checks pass.

Two matched negative controls compile the unchanged #779 `1d669d02` adapter
against the same new core/package and current fixture. The admission lane
fails specifically because the impossible byte allowance published a batch;
the separate aggregate lane fails because the independently reset 194/7/846
allowances authenticated the original. These are logic controls, not a claim
of binary ABI compatibility with an old installed package.

The first local MSVC configure omitted `/Zc:__cplusplus` and libmdbx rejected
compilation. A subsequent manual flag override omitted `/EHsc`; that invalid
qualification run failed both tests with unreleased-lock/transaction symptoms.
Both are excluded from PASS evidence. With the normal MSVC exception/RTTI
flags preserved and `/Zc:__cplusplus` added, the focused suite passes. Logs
are retained locally. This is not a reproduction or diagnosis of #691.

Hosted access finding: ADELIA is **private**, although its published pin can
be inspected with the local authenticated account. The first hosted packaging
attempt at `62bf6e1a` failed on checkout, before compiling D1:
[job 151242859038](https://github.com/LimiNode/agent-memory-cpp/actions/runs/49165158995/job/151242859038).
The default repository token cannot read a different private repository.
Earlier use of "public ADELIA" for this pin was incorrect; no publicly
reproducible or hosted D1 qualification is claimed.

Core CI and ordinary Packaging on `49de0b26` passed (runs
[49165828401](https://github.com/LimiNode/agent-memory-cpp/actions/runs/49165828401)
and [49165828424](https://github.com/LimiNode/agent-memory-cpp/actions/runs/49165828424));
the cross-repository lane was **NOT RUN**. The previous optional private
checkout is removed from public Packaging: leaving credentials unpersisted
does not isolate the private checkout from code executed by a public PR job.
Public Packaging reports **NOT RUN** without a private token, opt-in variable
or checkout. This does not change ordinary package checks, C++ sources, or
the standalone fixture. No repository settings or credentials were changed.

A future hosted cross-project result must come from trusted private
ADELIA-owned CI, building a reviewed exact published Agent Memory SHA and a
clean reviewed ADELIA pin against installed and relocated package paths.
Keep private sources, build artifacts and logs in the private boundary. The
workflow is not configured by this change, and no new hosted D1 acceptance
is claimed.

AMDR0002 profile bytes, AMCE/AMXR, DBI count and defaults are unchanged.
No migration, destructive GC, effect recovery or new ADELIA session seam is
part of this change. ADELIA `cce89143` remains unpublished (API HTTP 422 when
checked); its publication and logical-session writer ownership are separate
integration requirements. ConversationEpisode host serialization is a
separate fixture; it does not qualify ADELIA session ownership.
