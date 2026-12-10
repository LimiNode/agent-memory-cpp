# Conversation Core: proposed functional closure boundary

This is the historical 2026-12-06 proposal and evidence record. The
[2026-12-10 Phase 4 owner decision](../conversation-durable-store-phase4-plan.md#2026-12-10-acceptance-boundary)
now governs the separate functional, serving, API and deployment/release
acceptance paths; the evidence below does not accept a later tree.

Status: **HOLD for owner decision.** This qualification candidate starts at
#706 `adfab8e7f7d038c509e1fd5a41de40f160b95c49` and merges current main
`07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5` ordinarily. The merge
`8ad1b0d3e798a1cc1cfe3b230ed558b6b4b2b985` changes only README and Memorilla
documentation relative to #706; runtime, tests, package definitions and
dependency pins are unchanged. #708 and #711 are not ancestors and their
companion DBIs, publishers and serving mechanisms are not included.

## What this proposal does and does not change

Owners: [Phase 4 plan](../conversation-durable-store-phase4-plan.md#ordered-slices-and-concrete-acceptance-fixtures),
[physical contract](../conversation-durable-physical-contract.md),
[admission v2 decision](../conversation-durable-admission-v2-proposal.md).
The present ordered acceptance contract is unchanged. The owner is asked
to decide whether to accept two explicit boundaries before any integration:

| Boundary | Required evidence | Disposition |
| --- | --- | --- |
| A. Functional internal Canonical Durable Store | Exact canonical and source identities, correction/replay/conflict, atomicity, historical pins, scope and continuation, bounded resource refusal, crash/reopen, supported toolchains and packaging | Qualification candidate; no merge authority |
| B. Optimized Current Serving Profile | Same semantic oracle **and** approved integrity contract, unchanged fresh 100 ms p95, warm-page/pagination, write <=25% regression, memory/work/live/written space gates | HOLD; serving performance failed on frozen edit8 |
| Deployment and release | Device/filesystem/power-loss evidence, deliberate production profile/API, migration/retention and release authorization | Out of scope; process termination is not loss-of-power evidence |

Acceptance of A would permit **internal** use under the canonical
bounded contract, not claim 100 ms or pass B. It would not by itself
advance formal P4-5, publish the private backend or authorize migration,
schema activation or a release. This audit is additive and non-normative:
it deletes or weakens no requirement.

## Canonical scope and integrity

Exactly the existing three DBIs and the approved fresh witness2-only
candidate; the historical witness1 profile must refuse without mutation.
Canonical history, immutable source occurrences, exact historical targets,
Correction CAS, atomic source mapping/admission/allocator/generation,
replay/conflict ordering, numeric identities, AMCE/AMXR and persisted digest
bytes stay unchanged. Host grants and scopes are independent from tokens;
pins retain the original frontier and results are owning. A bounded read
can return a shorter *output* page but must withhold every message if its
required *input* fold is incomplete. No new public default or schema is
introduced in qualification.

Uncached Current rechecks the necessary canonical selected revisions and
their generation ledger plus exact retained Restore inputs in one snapshot.
It is not a sweep of every old revision or source/witness/metadata record.
The existing optional immutable fold cache stays off by default. A hit
revalidates instance/incarnation, conversation, scope, host-policy binding
and exact frontier under the current profile, then reuses owning state
from the previously completed fold; it does not reread those events and
cannot promise detection of later in-place damage at that frontier. Token
ownership, fail-closed input, and per-call work/live/output limits still
apply; actual visited/decode counts can be zero on a cache hit. Neither
mode authenticates a writer capable of recomputing unkeyed SHA-256 digests.
Fresh/cached verified projection, as explored in #711, are two other
contracts and neither is promoted here.

## Evidence to carry and evidence to repeat

- #706 historically passed 123/123 configured ASan/UBSan, CI 32 successful /
  2 skipped, and Packaging 6/6. These precede the candidate. Keep the 7.7%
  observed Debug SHA regression and sanitizer-native MDBX caveat.
- The candidate's test suite includes unchanged-oracle three fixed-seed
  randomized histories, retained pins and historical correction/reopen;
  deterministic branching/Tombstone/Restore; independently generated late
  composite tool result resolution and frozen replay; atomic fault/race and
  process-crash controls; scope/authority and cache budgets.
- The 65,537-admission boundary uses only a separate opt-in test host
  configuration, an authored expected stream beyond the in-memory fixture's
  quota, and fresh-process bounded reads/negative-quota/replay. It does not
  change public or library limits. This is a functional observation, not
  serving/deployment scale or formal P4-5 completion.
- Record native MSVC and GNU/MinGW, Linux MDBX, applicable MDBX/JSON ON/OFF,
  C/C++/linker plus native MDBX ASan/UBSan, installed/relocated C++17
  consumers and the private-header manifest. Installed examples exercise
  the public surfaces, not installation of the private durable backend.
  Separate exact binaries and logs from historical receipts.
- Same-key/different-witness conflict, original replay despite correction,
  old/current generation selection, exact targets and original source
  evidence must stay coupled. Witness2-only refusal evidence is not an
  in-place upgrade harness. Device faults, power loss, physical erasure,
  public activation and production recovery-policy qualification remain
  open and cannot be inferred from these tests.

The measured serving failure is preserved in the
[Current experiments](../experiments/2026-11-24-conversation-durable-current-plan.md).
Do not grant either acceptance, or substitute one for the other, from this
branch alone.
