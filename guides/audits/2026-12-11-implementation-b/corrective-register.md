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
- **INDEPENDENTLY_VERIFIED** — a separate pass confirmed the stated
  property and fixture on the named source cut; not a release decision.
- **INTEGRATED** — the corrective change is in `main` and its stated checks
  passed. This does not imply release eligibility.
- **DEFERRED_WITH_REASON** — the finding is outside the selected profile or
  is intentionally a separate experiment, with the reason recorded here.
- **NOT_APPLICABLE_TO_PROFILE** — the audited condition is excluded by an
  explicit, enforced profile boundary.

## P1 findings

| Finding | Current disposition | Evidence / next gate |
| --- | --- | --- |
| CODE-101 — Raw Catalog prefix enumeration | **FIX_IMPLEMENTED** | [#776](https://github.com/LimiNode/agent-memory-cpp/pull/776) `686822d4` replaces the range bound without changing key bytes; checks 254/255/256-byte IDs, opaque adjacent revisions, ambiguity, malformed exact-prefix rows and reopen. Pinned MinGW Release Catalog/Raw Markdown CTest suite passed 4/4; the independent probe also passed. |
| CODE-103 — physical key geometry after intent | **FIX_IMPLEMENTED** | #776 tests the exact native limit, limit + 1 and the 144-byte composite key, including unchanged catalog/CAS, reopen and success on a supported geometry. Impossible legacy intent is diagnosed and retained. No repair is performed. |
| CODE-104 — competing Catalog reservation | **FIX_IMPLEMENTED; acceptance open** | #765 (`bd24cfb6`) is characterization, not another finding. #776 `686822d4` adds a separate-process writer witness: the baseline fails because `BeforeIntent` does not hold a native writer, while the corrected tree passes reserved/published/recovery stages for both proposal orders with exact inventory and no competing CAS body. Hosted exact-head checks and Recovery Holds compatibility remain open. |
| CODE-202 — R1/R2 logical accounting | **OPEN for R2; R1 extraction tested** | [#777](https://github.com/LimiNode/agent-memory-cpp/pull/777) `e03b8e5a` adds shared accounting and the independent 310/311/318/319 control. R1 CTest 1/1; the isolated arithmetic-only trial passed 2/2 on fresh disposable R1/R2 fixtures and audited R2 failed at 311. The published PR does not change R2. Ask the owner whether to adopt fresh-only `AMDR0002` with unchanged refusal of `AMDR0001`; persisted retained-charge verification in recovery is open. |
| CODE-301 — retired lexical term | **FIX_IMPLEMENTED** | #735 (`b54c1eb0`) contains the targeted retired-token fix and remains Draft, behind `main`. Search owns exact integration-tree review and the retired-term/corrupt-statistics controls. |

## P2/P3 findings with actionable status

| Finding | Current disposition | Evidence / next gate |
| --- | --- | --- |
| CODE-001 — stack reconciliation | **OPEN** | R2, D1 and cohabitation candidates still have different dependency cuts. Qualify scoped prospective trees against current `main`; do not promote results from the historical adapter package to the current stack. |
| CODE-002 — Current research oracle | **DEFERRED_WITH_REASON** | #716 must compare the same historical frontier and discriminate the exact refusal. Keep this in the Current research line. |
| CODE-003 — installed Zstd package closure | **FIX_IMPLEMENTED** | [#778](https://github.com/LimiNode/agent-memory-cpp/pull/778) `99d4d245` resolves `zstd::libzstd_static`; the [Ubuntu installed and relocated consumer](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48908859128/job/150418733728) passed on hosted checkout `5f73bbf2a0ab684becd6cabbfd454cff2483efe3` with pinned Zstd. This is profile-specific evidence, not an all-platform package guarantee or approval of the combined PR. |
| CODE-004 — dead private helpers | **FIX_IMPLEMENTED** | [#782](https://github.com/LimiNode/agent-memory-cpp/pull/782) `b29b3301` removes only the unused `same_logical_state` and `append_u32` file-local helpers and separates the diagnosed TL1 statements without changing grammar. Canonical content, flat storage and typed locator tests passed 3/3 in MinGW Release. |
| CODE-005 — repeated AMXR serialization in AMCE preflight | **OPEN / bounded follow-up** | Audit's link probe counted two temporary AMXR encodings per nested reference. Reuse an exact-size seam only if it preserves validation, refusal mapping, byte-identical AMCE/AMXR and goldens; no broad serialization rewrite. |
| CODE-006 — repeated lexical postings work | **DEFERRED_WITH_REASON / owned by search line** | Track and qualify in the lexical writer, not in the AMCE/AMXR cleanup. |
| CODE-102 — duplicate Raw CAS verification | **OPEN** | Audit counts two digest passes for full-body catalog reads. #770 adds exact-size verification using #745's existing read core. Coordinate reuse rather than a parallel CAS patch: load metadata once, check budgets, verify expected size and digest through one open, and move the owning result. Include valid empty blobs and both directions of catalog/file size mismatch; the legacy range read alone does not establish exact full size. |
| CODE-105 — identity retirement reserve | **INDEPENDENTLY_VERIFIED on the audit fixture** | [#774](https://github.com/LimiNode/agent-memory-cpp/pull/774) `3b5c5224` removes the namespace-wide reserve without changing staged matching or atomic retirement. The matched allocation control below confirms removal of namespace-size staging for a document without matching block rows. Not integrated. |
| CODE-106 — catalog fault test can skip injection | **FIX_IMPLEMENTED; acceptance open** | #778 `99d4d245` requires the dedicated exception and exact stage in the seven-stage loop. MinGW test passed and the disabled-hook control failed as intended on the unchanged Catalog core. Still need pre-replay inventory on the corrected Catalog composition. Do not equate exception, process exit, native commit refusal and device failure. |
| CODE-201 — R1 concurrency evidence | **FIX_IMPLEMENTED** | #778 `99d4d245` adds a pending-writer witness, a watchdog and pre/post frontier checks. The production lock path is unchanged. Local MinGW Release passed five runs; the deferred-launch control failed as expected. |
| CODE-203 — D1 reconciliation budget | **FIX_IMPLEMENTED for receipt item admission** | [#779](https://github.com/LimiNode/agent-memory-cpp/pull/779) `1d669d02` preflights original receipt items. Default budget 64 admits 64; 65 is refused without mutating the journal unless explicitly configured. GNU Release CTest 1/1 with R2 `79e80fa2` and ADELIA `30a27a22`; old adapter fails the new control. Byte/work and aggregate guarantees, and current #747/#764 composition, are open. |
| CODE-204 — Current repeated work | **DEFERRED_WITH_REASON** | Conversation Current remains a separate HOLD with unchanged serving gates. Do not restart the broad Current matrix without a concrete consumer and measured bottleneck. |
| CODE-205 — R2 verification-only scans | **FIX_IMPLEMENTED** | [#780](https://github.com/LimiNode/agent-memory-cpp/pull/780) `240dc200` keeps payload views transaction-local and copies only accepted results. GNU Release MDBX CTest 2/2; large allocation requests fell from 536 KiB to 0 for the fixture's head/receipt paths. No speed or RSS claim; retest after R2 and recovery restack. |
| CODE-302/303/304/305/306/307 — search/numerical research | **DEFERRED_WITH_REASON / owned by search line** | Existing researcher PRs #767–#773 own these experiments. Do not duplicate implementation in Runtime/Core corrective branches. Integrate only through their exact contracts and independent qualification. |

## Independent CODE-105 allocation control

CODE-105 allocation control: reused Audit B's unchanged `identity_reserve.cpp`
from `ab55a79d`. Windows GNU 15.2, C++17, Release, pinned MDBX dependencies
below. Both executables used the same fixture object, native archive and
supporting archive (the involved support sources and baseline mapping are
unchanged in #780 `240dc200`); the fixed executable linked the #774 mapping
object before that archive. The largest intercepted `operator new` request
at 64 / 1,024 / 8,192 documents was 4,096 / 65,536 / 524,288 bytes on the
baseline and 24 / 24 / 24 bytes after the fix. Each case retired one document
with zero matching blocks; this measures the largest individual request,
not elapsed time, total committed memory or peak RSS.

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

At #778 `f13535c9`, the [MSVC Release MDBX job](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48905974182/job/150408958841)
checked out merge `24271ca3d17abb9e66810381ea647cd64bd60073`. The changed R1
and Catalog tests passed; the only failure (123/124) was
`agent_memory_mdbx_resource_importer_test`: `diagnostic compare timer did not
record a comparison`. This is an assertion failure, not the historical #691
process crash. Do not count it as #691 reproduction or resolution; #691
remains `ROOT_CAUSE_UNKNOWN`. [#781](https://github.com/LimiNode/agent-memory-cpp/pull/781)
`6527f91f` separately checks the actual ownership-check count instead of
requiring a strictly positive elapsed value; the pinned MinGW MDBX Release
importer CTest passed 1/1.

## Dependency cuts and profile gates

The following ancestry and prospective trees were checked against
`f2045ba62a22bf5edb85a2e023d72f954190eae1` without checking out or merging the
branches. A clean `git merge-tree --write-tree` is a composition check, not a
build or acceptance receipt.

| Candidate | Verified dependency cut | Prospective tree with audited main |
| --- | --- | --- |
| #747 `6bba3808` | Integrated R1 already available in main; CODE-202 corrective not installed into R2 | `c4e68b6af0570000b6db52b6cd2e512602676adf` |
| #766 `7b7b8322` | Shares older R2 `fa4e41b5` with #747; preserve the native refusal control by scoped transfer | `1d124e489c16912d47e1812a16f946cd229d220d` |
| #762 `be38713b` → #780 `240dc200` | Both contain #747 `6bba3808`; #780 is a separate read-path change | `a63d70bbeb2484d19e71f64b84003552b5c8fcf5` for #762; `4f922a24208808f60ca89d0c5a79986680eab7a9` for #780 |
| #750 `eaee4870` → #779 `1d669d02` | Historical D1 fixture; port the three-file corrective delta, not the old R2 implementation | Conflict in root and test CMake files and the DBI manifest |
| #764 `df1f1e84` | Contains #750, but uses earlier Verified Recovery `29b83713` and earlier R2 `fa4e41b5` | `5aa63d82b8e3f2af6a95d493b4eb6289c29b67f4` |
| #758 `8efd1d28` → #760 `fbb783d2` | #760 contains #758, not current #747 or the Catalog corrective; the old MSVC timeout is not a proven production deadlock | `d9997c09f467b7603f192168e60306a3af7aa490` for #758; `e40a0aa2c015b014b7b6fb6c4e6a4c4e9f927850` for #760 |
| #761 `37e74a84` | Exact-source storage; no searchable publication or current-eligibility claim | `9ec5661e4c1939855dd205a56dc74dd78e5d15ce` |

The audited main pins `libmdbx` `fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`,
`mdbx-containers` `b28ce3a969ccde427e699cbb3ece74d35acc08c5` and Zstd
`f8745da6ff1ad1e7bab384bd1f9d742439278e99`. The ADELIA seam commit
`cce89143365adfeb375403c441394b9ff03afc70` was verified in the local ADELIA
repository (tree `b91fc250a40a510c63c1a2d9b9149b0b0885aedb`), but GitHub did
not resolve that SHA. The hosted workflows at #764 do not invoke the
standalone optional session fixture. Its historical local result does not
qualify a fresh cross-project checkout.

| Profile or guarantee | Disposition | Remaining gate |
| --- | --- | --- |
| Integrated Conversation API, R1, Binary CAS | **INTEGRATED** | Preserve scoped fixes and existing profiles. No automatic release decision. |
| General Raw Catalog writer/recovery | **FIX_IMPLEMENTED; not accepted** | Complete interprocess and legacy-state controls on the final #776 tree, plus independent review. |
| Bounded experimental R2 | **HOLD** | Decide the persisted charge profile, apply the shared accounting to R2, carry #766 and conformance controls onto current main, and qualify the resulting exact tree. |
| Verified Recovery / D1 / ADELIA session | **HOLD** | Retained-charge verification, byte/work reconciliation bounds and a reproducible ADELIA seam. The host must fence one logical writer across recovery and session execution; a recovery cut is not a lease. |
| Recovery Holds / cohabitation | **HOLD** | Corrected Catalog + reconciled R2 + real shared-context rerun; explicit release of individual holds and report-only GC. |
| Persisted exact-source episodes | **TESTED in candidate scope** | No substitution of current source for historical identity; qualify durable source resolution and derived publication independently. |
| Searchable derived memory / compact search | **Not established by these changes** | Coordinate exact-source resolution and shared snapshot/metadata contracts with the search line. Require KnowledgeUnit and SearchProjection publication, retrieval with exact references, and a distinct stale/current control. |
| Zstd-enabled installed package | **TESTED on #778 `99d4d245`, Ubuntu** | Review exported dependencies and qualify any additional platform a release advertises. |

## Required corrective order

1. CODE-101/103/104 Catalog corrective implementation and independent
   reproducer rerun.
2. CODE-202 shared logical accounting and persisted-profile decision.
3. CODE-106/201 discriminating test controls.
4. CODE-003 installed Zstd package closure if that profile is in release
   scope; otherwise record the explicit exclusion.
5. Requalify #747, #758/#760, #762 and #764 on the resulting exact tree.
6. Prepare #735 for owner disposition after the exact integration-tree checks
   and scoped review; do not reimplement its search fix in this repository line.

No finding in this register authorizes migration, default activation, device
durability claims or release. A green check proves only the property exercised
by that check on its exact source tree.
