# Independent Audit B — corrective register

Status: **review register, current as of 2026-12-12**. The source audit is
the immutable evidence at `ab55a79d39c3c92d1b4709c93db06b50cd25d553`,
against main `f2045ba62a22bf5edb85a2e023d72f954190eae1` (tree
`4ac50afa5fc95b525e5849ad21b1d7a713bc5f63`). This file does not alter the
original audit and does not close a finding merely because a PR exists.

## Disposition vocabulary

- **OPEN** — the audited violation or evidence gap remains on the stated
  profile.
- **FIX_IMPLEMENTED** — a corrective branch contains a candidate change;
  exact-tree regression and independent review are still required.
- **INTEGRATED** — the corrective change is in `main` and its stated checks
  passed. This does not imply release eligibility.
- **DEFERRED_WITH_REASON** — the finding is outside the selected profile or
  is intentionally a separate experiment, with the reason recorded here.
- **NOT_APPLICABLE_TO_PROFILE** — the audited condition is excluded by an
  explicit, enforced profile boundary.

## P1 findings

| Finding | Current disposition | Evidence / next gate |
| --- | --- | --- |
| CODE-101 — Raw Catalog prefix enumeration | **OPEN** | The audit reproducer finds a 255-byte binding by point read but not by revision enumeration. No corrective PR is integrated. Fix only compatible bytewise cursor bounds; test 254/255/256-byte IDs, adjacent revisions, reopen and ambiguity. |
| CODE-103 — physical key geometry after intent | **OPEN** | The audit reproducer leaves an intent that prevents reopen on a 102-byte native key limit. Preflight every eventual key before intent, preserve old rows, and add exact-limit/limit+1 controls. Existing damaged intents need a separate owner-controlled recovery procedure. |
| CODE-104 — competing Catalog reservation | **FIX_IMPLEMENTED (characterization only)** | #765 (`bd24cfb6`) reproduces the lost-intent ordering, but does not fix production code. Treat CODE-104 and #765 as one finding. Corrective implementation must compare the complete proposal inside the writer transaction and recheck finalization/recovery. |
| CODE-202 — R1/R2 logical accounting | **FIX_IMPLEMENTED, not integrated** | R2 corrective branches add frontier/sequence conformance and publication-ordinal charge; the audit additionally identifies missing ordinal charge during admission and persisted retained-counter compatibility. Require one checked charge mechanism, independent 310/311/318/319 boundary oracle, and a fresh-only or explicitly versioned policy for old experimental journals. |
| CODE-301 — retired lexical term | **FIX_IMPLEMENTED, not integrated** | #735 (`b54c1eb0`) contains the targeted retired-token fix and 38 successful/skipped hosted checks, but remains OPEN. Merge only after exact-head review; retain the mutant/retired-term controls. |

## P2/P3 findings with actionable status

| Finding | Current disposition | Evidence / next gate |
| --- | --- | --- |
| CODE-003 — installed Zstd package closure | **OPEN** | Audit reproducer shows a Zstd-enabled installed consumer cannot resolve `zstd::libzstd_static` without an ambient package. Add a self-contained Zstd-enabled installed/relocated consumer or explicitly remove that profile from the advertised package. |
| CODE-006 — AMCE/AMXR helper cleanup | **OPEN** | Local maintenance/REUSE finding; no corrective evidence recorded. Keep AMCE/AMXR wire and digest contracts unchanged. |
| CODE-101/103/104 tests | **OPEN** | Existing tests do not cover the valid boundary, physical preflight or competing writer order. Corrective tests must fail on the original audited behavior and pass on the fix. |
| CODE-102 — duplicate Raw CAS verification | **OPEN** | Audit counts two digest passes for full-body catalog reads. #745 supplies bounded binary primitives but does not by itself repair the catalog path. Preserve one complete verification and exact metadata semantics. |
| CODE-105 — identity retirement reserve | **OPEN** | Audit reproduces allocation proportional to the whole namespace for one-document retirement. Remove only the unjustified global reserve; preserve staged matching, bounds and atomic retirement. |
| CODE-106 — catalog fault test can skip injection | **OPEN** | The seven-stage test passes with the hook disabled. Require an observed fault point and a failing mutant; distinguish exception, process exit, native commit error and device failure. |
| CODE-201 — R1 concurrency evidence | **OPEN** | Audit's deferred/sequential mutant still passes. Add phase evidence proving overlap, winner/Conflict and old-pin/new-cut behavior; do not infer a production race solely from this test gap. |
| CODE-203 — D1 reconciliation budget | **OPEN / contract-dependent** | Per-operation limits are not an end-to-end reconciliation ceiling. Define aggregate work and evidence-unavailable behavior before claiming bounded recovery. |
| CODE-204 — Current repeated work | **DEFERRED_WITH_REASON** | Conversation Current remains a separate HOLD with unchanged serving gates. Do not restart the broad Current matrix without a concrete consumer and measured bottleneck. |
| CODE-205 — R2 verification-only scans | **FIX_IMPLEMENTED in #762, not integrated** | `VerifyOnly` exists in the recovery candidate. Reuse it for strict prefix/guard paths only after measuring rows, decoded bytes, hashes, allocations and unchanged integrity coverage. |
| CODE-302/303/304/305/306/307 — search/numerical research | **DEFERRED_WITH_REASON / owned by search line** | Existing researcher PRs #767–#773 own these experiments. Do not duplicate implementation in Runtime/Core corrective branches. Integrate only through their exact contracts and independent qualification. |

## Integration candidates and boundaries

- R2 #747 remains a Draft experimental backend. Its hosted checks may be
  successful, but CODE-202 and the fresh-only persisted-charge policy remain
  acceptance gates for the profile.
- Verified recovery #762 and ADELIA consumer #764 remain Draft. Their tests
  demonstrate bounded recovery and a real session path, not writer fencing,
  external-effect recovery, device durability or release readiness.
- Recovery Holds #758 and shared-context #760 remain Draft. Their geometry and
  cohabitation evidence does not repair Catalog CODE-101/103/104. The Holds
  overlay must be retested after Catalog correctness changes.
- Persisted exact-source #761 remains a storage-only candidate. It stores
  exact ordered bindings and replay evidence; it does not resolve source
  authority, establish Current, create a KnowledgeUnit or provide retrieval.

## Required corrective order

1. CODE-101/103/104 Catalog corrective implementation and independent
   reproducer rerun.
2. CODE-202 shared logical accounting and persisted-profile decision.
3. CODE-106/201 discriminating test controls.
4. CODE-003 installed Zstd package closure if that profile is in release
   scope; otherwise record the explicit exclusion.
5. Requalify #747, #758/#760, #762 and #764 on the resulting exact tree.
6. Merge #735 only after its exact-head checks and scoped review; do not
   reimplement its search fix in this repository line.

No finding in this register authorizes migration, default activation, device
durability claims or release. A green check proves only the property exercised
by that check on its exact source tree.
