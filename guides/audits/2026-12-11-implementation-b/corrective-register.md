# Independent Audit B — corrective register

Status: **review register, current as of 2026-12-15**. The source audit is
the immutable evidence at `ab55a79d39c3c92d1b4709c93db06b50cd25d553`,
against main `f2045ba62a22bf5edb85a2e023d72f954190eae1` (tree
`4ac50afa5fc95b525e5849ad21b1d7a713bc5f63`). This file does not alter the
original audit and does not close a finding merely because a PR exists.
The original promotion base was `5febb349b4c412f9331796794e2090c7ce89ce89`
(tree `932933368a41f58d9a7abd33d2c7dd1c7c15d27b`); the older receipts below
remain tied to the audit base and original candidate trees.

## 2026-12-15 — Actual integrations and corrective queue

This section supersedes earlier queue labels; the dated receipts below
remain historical evidence on their own cuts. No release activation.

| Scope | Exact cut and evidence | Disposition |
| --- | --- | --- |
| #799 R2; CODE-202/205 | HEAD `7b6521c4`, merge `e184b736bd86d9edfbfb006a7686995e8350bfee`, tree `211d92fb6b5d89a63b2b26efe996ee9a8603cef9`. CI 49358944715, Packaging 49358944618 attempt 3 (8/8); post-main 49526397459 and 49526397374 passed | **INTEGRATED**, opt-in, no migration |
| #785 ConversationEpisode | HEAD `291da0bf`, merge `3a24d614cf53eeaacb8bce79210e02bdc2cbf91c`, tree `b661fd0e1e7ac1f35bea61bcc579284b8c40c17b`. CI 49526512508 (32 successful), Packaging 49526512676 (8/8), checkout `7b36e59a`; actual parents are #799 merge and refreshed HEAD | **INTEGRATED**; mandatory-row refusal is tracked in #832 |
| #779 D1; CODE-203 | `01d705e9` / tree `a9b700a5` on actual #799. CI 49526520767 and Packaging 49526520433 passed. Exact joint session with the published private seam: relocated Windows 2/2 and Linux WSL 2/2 | Draft. Private hosted D1 **NOT RUN**; no public access to private sources |
| #755 → #770 → #784; CODE-102 | Search-owner coordination requested on the post-#785 base. Packaging 49359468956 attempt 3 passed 8/8 for #784 `11860e6a` only | Drafts; preserve both internal reader exclusions and qualify the updated composition. #798 evidence only |
| #828 → #834 | #828 `dae8a06f` requires #770, scoped #758/#760 and R2, not #784. #834 `027dae9f`: 24/40 table cohabitation, exact retained revisions and cold recovery; focused Windows MinGW/MSVC and Linux WSL 2/2 each | Drafts. Do not merge the preflight or #800 wholesale; no GC |
| #831 substrate | `8de3c9e2` on actual #785. Inventory of production sites exactly matches main. Ratchet/ownership checks passed, unsupported sync ON rejected at configure and compilation | Draft. **Release blocked** by 322 native references across 8 files. Upstream candidates do not change the pin |
| #832 RuntimeEpisode | `0b434484` on actual #785. Missing typed primary or exact projection was skipped as stale; now unavailable. Five precommit exits/throws, lost ack and replay. MinGW 10/10, MSVC 6/6, relocated 4/4, six Conversation table hashes and nine v1/v2/v3 hashes unchanged | Corrective Draft, not production mixed admission or workflow authority |

CODE-001 remains open across the unintegrated cuts. #691 remains **OPEN /
ROOT_CAUSE_UNKNOWN**; a green rerun does not supply a native dump or stack.
Only the two authorized integrations above were performed in this window.

## Historical 2026-12-14 integration and ownership checkpoint

Actual `main`: `174c321f64baeaa157579db54a9a8bf2bf2cb144` after #801,
tree `55bd6e13205eb176f01af2ee94307209eeb0df96`, parents `5f868beb` and
`55b3a890`. Exact #801 PR CI 49328583638 and Packaging 49328583637
passed (Packaging attempt 2, retry of the unstarted macOS job only).
Post-main CI 49358766704 and Packaging 49358766904 passed. #735 post-main
Packaging passed; the missing Framed Zstd macOS run in 49317960288 was
cancelled without acquiring an ARM runner again. That is not a failing test.

| Cut | Local / published exact tree | Hosted status at checkpoint | Integrated / release disposition |
| --- | --- | --- | --- |
| #799 R2; CODE-202 and CODE-205 | `7b6521c4d7f51cdcd43d2fbbcc266220c7541386` / `211d92fb6b5d89a63b2b26efe996ee9a8603cef9`; MinGW 3/3, AMDR0001↔0002 refusals unchanged, relocated 1/1 | CI 49358944715 checkout `fbda2cf7` matches exact tree and parents, PASS. Packaging 49358944618: missing macOS runner, attempt 2 pending | Draft, experimental opt-in; **not integrated or release eligible** |
| #785 ConversationEpisode | `105ed995` published; qualified prospective `b661fd0e` with R2, MinGW 8/8 and relocated 4/4 | Old HEAD CI/Packaging pass is not the final rerun. Renew checked composition after actual R2 | Draft, **not integrated or release eligible** |
| #779 D1; CODE-203 | `52da814c`/`d764664f` and ADELIA seam `9ae1fbd0`: exact published local WSL and MinGW GCC 15.2, physically relocated consumers 2/2 each; separate prospective Windows joint session 2/2 | Regular #779 CI/Packaging passed at `52da814c`. Private jobs did not start because of billing: **hosted D1 NOT RUN** | Restack after #799; do not make ADELIA access part of public CI. **Not integrated or release eligible** |
| #755 → #770 → #784; CODE-102 | Search owner agreed pins/order, not merge. #784 `11860e6a` / `fcacd25f`, same qualified MinGW 7/7 and relocated 2/2 | #755 Packaging succeeded after a capacity retry. #770 all checks passed after missing macOS retry. #784 two missing macOS jobs retried, pending | All Draft, **not integrated or release eligible**. #798 evidence-only |
| #828 Recovery Holds | `dae8a06fe3a96e665fac36c5d74ba7383fc80141` / `3851e122b609869766e9b8112ef91ce8503b821e`, MinGW 9/9. Negative baseline `1d730e51` admitted false size into Active/Finalized | CI 49359457406 and Packaging 49359457597 passed on the explicit nonmerge preflight base | Narrow Draft; needs #770, R2 and narrow Holds foundations, **not #784**. #800 evidence-only; no destructive GC |
| #831 substrate and logical ownership | `5adfa48b`; scanned 127 immutable cuts, supported sync OFF 4/4; no MDBX 1/1; unsupported sync ON configuration and compile fail closed. Logical ownership 1/1 each on MSVC Release/Debug after isolating `NOMINMAX` to the fixture | Initial hosted MSVC compile failure diagnosed; new runs on `5adfa48b` pending | Draft. No default, profile or dependency pin change. Before release, zero direct production MDBX debt |
| #832 RuntimeEpisode | `c9be21bb` / `6900087c` on R2 + #785 preflight `313def03`. Atomic Summary + projection + v3, MinGW 9/9, MSVC 5/5, relocated C++17 4/4, old/new identical Conversation physical row hashes. Verified no new native sites against the preflight tree | CI 49387579755 and Packaging 49387579719 on the preflight base, not product qualification | Draft. The real mixed-source fixture does not establish a general production mixed resolver; await actual #799/#785 for promotion |
| Upstream MDBX primitives | #338 `25bbe442`, #339 `868e3cf6`, #340 `6f0bdc1e` and separate sync corrective #341 `deccafb4` | #338 standard jobs passed; #339/#340 checks advisory on their stacked base. #341 exact local C++11/17 and pinned 0.14 controls passed, hosted pending | All Draft, no pin movement. #339 inspects catalog without comparator identity claim; #340 charges stored keys; #341 fences KeyValueTable capture preparation failures without changing sync wire |

```text
#735 + #801 in main
  -> #799 -> #785 (authorized in order; must pass exact hosted checks)
       \-> #779 Draft + private ADELIA -> joint exact-head D1
#799 + #785 -> RuntimeEpisode Draft -> independent mixed-source admission
#755 -> #770 -> #784 Draft
           \-> #828 Draft (also needs R2 and #758 / #760; no #784 dependency)
mdbx-containers #338 -> #339 inspection, #340 bounded mapped reads -> downstream ports
mdbx-containers #341 -> KeyValueTable capture safety (independent of read primitives)
```

CODE-001 remains **OPEN** until actual compositions, not simulated merges,
have been checked. #691 remains **OPEN / ROOT_CAUSE_UNKNOWN**. The Linux
session control verified the original batch guards, wrong-session and
foreign-source refusal, restart before/after commit, lost acknowledgement,
no repeated completion, same-journal exclusion across session IDs, MDBX
independent-prefix progress and normal/exception/crash release. These are
fixture bounds, not a distributed lock, external exactly-once effect or
authority to activate a workflow.

All sections below retain their original evidence and checkpoint context.

## Disposition vocabulary

- **OPEN** — the audited violation or evidence gap remains on the stated
  profile.
- **FIX_IMPLEMENTED** — a corrective branch contains a candidate change;
  exact-tree regression and independent review are still required.
- **TESTED** — the named command or workflow passed on the stated source cut;
  this does not establish independent review, integration or release eligibility.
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
| CODE-101 — Raw Catalog prefix enumeration | **INTEGRATED** | [#776](https://github.com/LimiNode/agent-memory-cpp/pull/776) replaces the range bound without changing key bytes. The original Audit B probe loses the 255-byte row on the baseline and passes on the corrected candidate, including reopen and ambiguous binding refusal. |
| CODE-103 — physical key geometry after intent | **INTEGRATED** | #776 refuses before intent/CAS publication and reopens cleanly. The original probe hits `MDBX_BAD_VALSIZE` on ingest and reopen on the baseline (144-byte key, 102-byte native limit). The legacy impossible intent is diagnosed and retained; no repair is performed. |
| CODE-104 — competing Catalog reservation | **INTEGRATED** | #765 (`bd24cfb6`) is characterization. #776 documents non-reentry and the native writer held at `BeforeIntent`; the baseline fails the process witness, and the correction passes reserved/published/recovery stages in both orders. #800 covers cohabitation only in its selected 18/34 DBI profile. |
| CODE-202 — R1/R2 logical accounting | **R1 and R2 INTEGRATED** | [#777](https://github.com/LimiNode/agent-memory-cpp/pull/777) adds shared accounting. [#799](https://github.com/LimiNode/agent-memory-cpp/pull/799) applies it to fresh-only `AMDR0002` and uses verified borrowed payload length in recovery. R1/R2 passed 2/2 on MinGW and MSVC on `cc86d19a`, with the 310/311/318/319 and 950-byte controls. Historical `AMDR0001` remains intact. |
| CODE-301 — retired lexical term | **INTEGRATED** | [#735](https://github.com/LimiNode/agent-memory-cpp/pull/735) merged as `5f868beba8dcfcced86146e4b04d7dcfc42e71b0` from `bf29fb7b`, tree `ad85e5760da4ef47af8bfd0f65d1afec15285e58`. Its PR CI/Packaging 49255834577/49255834553 passed; the retired-term/corrupt-statistics regression also passed on the recomputed R2, Episode and Catalog compositions. |

## P2/P3 findings with actionable status

| Finding | Current disposition | Evidence / next gate |
| --- | --- | --- |
| CODE-001 — stack reconciliation | **OPEN; actual-main promotion staged** | #735 advanced the base. New R2/D1/Episode and Catalog compositions are known and locally qualified; exact hosted runs and the scoped Holds/dependency promotions remain separate. See the dependency graph below. |
| CODE-002 — Current research oracle | **DEFERRED_WITH_REASON** | #716 must compare the same historical frontier and discriminate the exact refusal. Keep this in the Current research line. |
| CODE-003 — installed Zstd package closure | **INTEGRATED; tested on Ubuntu** | [#778](https://github.com/LimiNode/agent-memory-cpp/pull/778) resolves pinned providers from installed prefixes. Historical `8b74e558` evidence: [MDBX ON](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48980397425/job/150651652182) 2/2 and [MDBX OFF](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48980397425/job/150651652219) 1/1 before and after moving the prefix. No all-platform package guarantee. |
| CODE-004 — dead private helpers | **INTEGRATED** | [#782](https://github.com/LimiNode/agent-memory-cpp/pull/782) removes two unused file-local helpers and separates the diagnosed TL1 statements without changing grammar. Canonical content, flat storage and typed locator tests passed 3/3 in MinGW Release. |
| CODE-005 — repeated AMXR serialization in AMCE preflight | **INTEGRATED** | [#783](https://github.com/LimiNode/agent-memory-cpp/pull/783) integrated the nonserializing preflight. Historical MinGW Release CTest 3/3 includes literal goldens and exact-fit/refusal; the private sizing header is excluded from installation. Audit probe: one reference 2→1 calls and 106→53 encoded bytes, two references 4→2 and 212→106. Frame sizes unchanged; no latency or RSS claim. |
| CODE-006 — repeated lexical postings work | **DEFERRED_WITH_REASON / owned by search line** | Track and qualify in the lexical writer, not in the AMCE/AMXR cleanup. |
| CODE-102 — duplicate Raw CAS verification | **TESTED; not integrated** | [#784](https://github.com/LimiNode/agent-memory-cpp/pull/784) retains one verified read and distinguishes path/status failure. Fresh actual-main composition `e10b01ef`/`fcacd25f` with #755 `c58369d7` and #770 `bced25d6`: MinGW Release 7/7 and relocated 2/2. Narrow dependency promotion still needs coordination; #798 is not an extra merge. Historical `47af93ee` 2→1 MiB and 2→1 opens were work counters, not a latency claim. |
| CODE-105 — identity retirement reserve | **INTEGRATED** | [#774](https://github.com/LimiNode/agent-memory-cpp/pull/774) merged at `a4b2bebf159907383f11d9908e9d9b6095753530`, tree `539d51692d9d3f87cf72d493be73644ea9bd075e`, after exact-tree checks and ordinary branch protection. The independent historical `3b5c5224` allocation control below remains tied to its original cut. |
| CODE-106 — catalog fault test can skip injection | **INTEGRATED** | #776 owns the stronger seven-stage interruption/reopen/replay control; #778 does not replace it. Disabled hooks are detected by the fixture; this is distinct from the separate-process runner and device failure. |
| CODE-201 — R1 concurrency evidence | **INTEGRATED** | #778 retains the pending-writer witness, watchdog and pre/post frontier checks of `99d4d245`. The production lock path is unchanged. Historical MinGW Release passed five runs; the deferred-launch negative control failed as expected. |
| CODE-203 — D1 reconciliation budget | **TESTED in #779; not integrated** | `49de0b26` and independent rejecting controls remain historical evidence. `52da814c` removed private checkout/token from public CI without adapter changes; its ordinary hosted CI/Packaging 49255263326/49255263283 passed. Recomputed local candidate `c8d806fd`/`a9b700a5`: R1/R2 2/2, relocated C++17 consumer 1/1 at the existing ADELIA base and separately 1/1 with the published private seam candidate. Hosted D1 **NOT RUN**; facade restart is not real session ownership. |
| CODE-204 — Current repeated work | **DEFERRED_WITH_REASON** | Conversation Current remains a separate HOLD with unchanged serving gates. Do not restart the broad Current matrix without a concrete consumer and measured bottleneck. |
| CODE-205 — R2 verification-only scans | **INTEGRATED in #799** | Historical [#780](https://github.com/LimiNode/agent-memory-cpp/pull/780) `240dc200` keeps payload views transaction-local and copies only accepted results; its GNU 2/2 and 536 KiB to 0 individual-allocation control remain tied to that cut, not speed/RSS. The new standalone R2 tree `211d92fb` preserves this code and passes the refreshed local controls. Do not separately merge #780. |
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

## Historical candidate boundaries (original audit checkpoint)

This section preserves the audit-time candidate boundaries. It is not a second
set of current dispositions: the tables and subsequent #799/#779/#785 sections
record the corrected candidates. In particular, historical #747/#762/#780 are
superseded for standalone R2 promotion by #799; they are not extra merges or
unresolved prerequisites to reimplement.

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
- [#785](https://github.com/LimiNode/agent-memory-cpp/pull/785) `a7e63707`
  is a scoped candidate on audited main that adds a searchable Conversation
  episode using the typed KnowledgeUnit store, Summary SearchProjection and
  existing derived-publication marker. MinGW Release MDBX CTest 4/4 includes
  exact-reference retrieval after reopen, deterministic replay, a missing
  projection, unrelated change, Correction, Tombstone and Restore. Historical
  inspection resolves the marker's exact evidence; it does not replay a
  historical Current fold. The host owns source/destination serialization;
  bounded token search over supplied candidates is not corpus-wide retrieval.
  Follow-up `8adca623` rejects the whole query with no hits if a required
  candidate cannot be verified; stale, absent and denied candidates are still
  excluded without disclosure. Tests distinguish a complete empty result and
  refusal at the 64/65-message boundary with either candidate order. MinGW
  Release CTest passed 4/4; the same scenario passed from a relocated C++17
  install. Aggregate work accounting and host fencing remain open.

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

## Corrective promotion rehearsal (not a merge)

The ordered local composition starts at `f2045ba62a22bf5edb85a2e023d72f954190eae1`.
Each prospective merge is conflict-free; `git diff --check` passes against
that base. No synthetic commit was pushed or merged into `main`.

| Step | Exact PR head prefix | Cumulative tree |
| --- | --- | --- |
| #781 importer timing assertion | `6527f91f` | `3dc0c4904e4e5ead1e3669eaad478816f001ddac` |
| #774 identity retirement reserve | `3b5c5224` | `bf7896ada5413fd8a7e766e3d29a07b1204deebc` |
| #782 dead code / TL1 | `b29b3301` | `b55d5a1df4ea9d465dd1f3089309c2c1b7717282` |
| #777 R1 logical accounting | `e03b8e5a` | `d7a0bbd879d4a15278847d9a5385c5338539df0e` |
| #776 Catalog correctness + CODE-106 | `ef2341ee` | `35658ff675102d35e1c76e063f2f29cf269dd94b` |
| #778 R1 scheduling control + package closure | `8b74e558` | `dd0ebf0d91628a3443ddccc821d4bbe0cf1cfeb4` |

The Catalog source and stronger recovery test remain byte-identical to #776
in the last tree (`d645049eb3612e7cd33bca9ce66d3805a04e50a6`). MinGW 15.2 and
MSVC 19.44 x64 Release each passed 11/11 focused tests with the pinned MDBX
dependencies, MDBX ON and JSON/Zstd OFF. The set covers R1, importer, identity
mapping, canonical content and flat storage, typed locators, Catalog and its
separate-process control, Raw Markdown, and both hydration consumers. The
initial local MSVC run replaced the default C++ flags with `/Zc:__cplusplus`
alone and passed 5/11. Restoring `/DWIN32 /D_WINDOWS /EHsc` with that flag
passed 11/11 on the same sources; the first result is not a qualified
comparison or a reproduction of historical #691. The same six previously
failing test names also passed on `f2045ba6` with the corrected build flags.

On the cumulative tree, MinGW Release also passed standalone C++17 consumers
with pinned Zstd ON: MDBX OFF 1/1 and MDBX ON 2/2 (system provider packages),
both before and after a real move of the installed agent-memory prefix.
The generated CMake exports contained no tested source/build paths. This
complements the hosted Ubuntu checks on #778; it is not release qualification.

The [#776 exact-head receipt](https://github.com/LimiNode/agent-memory-cpp/pull/776#issuecomment-7652887772)
records pinned MinGW Release 5/5, CODE-101/103 original recipes, rejection of
the old reservation and disabled hooks. The same Audit B fixture objects were
linked against the cumulative archive: CODE-101 passes and the baseline Catalog
object substituted into that archive loses the 255-byte row; CODE-103 rejects
the 144-byte key up front and reopens, while the baseline throws
`MDBX_BAD_VALSIZE` on both steps (the diagnostic executable itself exits zero).
The original CODE-104 single-process probe reproduces substitution only with
the old Catalog object; it deliberately reenters from `BeforeIntent` and is
not valid under the corrected callback contract. The separate-process control
passes unchanged and rejects the substituted old object because its callback
does not hold the native writer. For CODE-106, both a disabled `BeforeIntent`
hook and an isolated runner bypassing all seven hooks fail with the expected
missing-interruption diagnostic. These are matched regression controls, not
an independent external sign-off or restored legacy user data.
Hosted CI and Packaging are checked per PR head, not attributed to the
synthetic cumulative commit. The applicable checks completed successfully on
the heads in the table (including #776 `ef2341ee` and #778 `8b74e558`). Require
owner disposition and applicable checks against the real merge base at each
step. #775 can be reviewed as a docs-only
register; #783 and #784 are separate candidates, not part of this tree.

### Rehearsal against `5febb349`

Recomputed the same six merges against that rehearsal base, rather than
relabeling the earlier cumulative tree. None conflicts. The difference from
`dd0ebf0d` is seven guide files from #692 and #721; project sources, tests,
workflow files and dependency pins are unchanged. `git diff --check` passes
against that rehearsal base.

| Step | Exact PR head prefix | Cumulative tree on rehearsal base |
| --- | --- | --- |
| #781 | `6527f91f` | `8851529b4cedf9b806a8f4973828a02ba26a29af` |
| #774 | `3b5c5224` | `539d51692d9d3f87cf72d493be73644ea9bd075e` |
| #782 | `b29b3301` | `757f53da0c9234e058a3b93a404d0d3a86e3ee29` |
| #777 | `e03b8e5a` | `9f8722fe3b3868b1d160af5c809576f36289834a` |
| #776 | `ef2341ee` | `b4b1a195ee30c93e7aedd0a19daea679fec9348c` |
| #778 | `8b74e558` | `5b74db4d40470fd000e49bd4ca1d8f5b7bfeea05` |

The final local checkout is `54db1e516796ae90a74ded79d5cebc0ee5f7b320`.
MinGW 15.2 and MSVC 19.44 x64 Release each passed 125/125 in the configured
CTest suite with pinned MDBX enabled and JSON/Zstd disabled. A separate
MinGW Release installed C++17 package with Zstd ON and MDBX ON passed both
round-trip consumers (2/2) before and after the install prefix was moved.
Generated CMake exports held none of the checked source/build paths. These
are new local receipts for `5b74db4d`, not hosted runs or the earlier
`dd0ebf0d` receipts.
#783 can be reviewed and promoted independently: published head `602aade2`
has tested tree `1f2309eda4571dd29dfc81cb7de72021cf05fb85` on `5febb349`, and tree
`eed0ba5ed8db1d6d7890b657e17394b2998f503a` if composed after the six slices.
The latter keeps both private-header install exclusions. This dry-run is not
a hosted acceptance result or permission to merge.

The follow-up recheck found the same main and all six HEADs, with successful
CI/Packaging on each individual head. Every prospective cumulative tree above
was reproduced byte-for-byte; the 125/125 receipts therefore remain attached
to the same tree and have not been relabeled. Adding #801 `3a3e0203` after
#783 gives prospective tree `89358b2e9c5a916d803aafd2f407fab2e7b23915`.
At that rehearsal checkpoint no owner-authorized remote merge had been
performed. Actual integration is recorded below. #783 and #801 also had
successful hosted checks on their exact listed heads.

A separate local #784 + #776 composition (`d393effb9760934d944f1ea2fe1dc1c35128665f`)
resolves the pre-existing Catalog overlap with #770, retaining the shared
bounded metadata reads and the reservation/recovery fencing. MinGW 15.2
Release with pinned MDBX passed 6/6: Raw CAS, Catalog, interprocess Catalog,
Raw Markdown and both hydration tests. A direct full-body check read bytes
`00 80 ff` at the exact three-byte cap and refused four bytes without output.
That local tree is not the published #784 head or an integrated search path.

[Draft #798](https://github.com/LimiNode/agent-memory-cpp/pull/798) publishes
the reconciled Catalog/CAS composition. The original published tree
`549a65f4914abcd150716eaddedb060fe8e03b34` passed 6/6 in MinGW Release.
The updated tree `b079dee706552b70d9ad2f989a62082fc5625ec0` (head
`204abed28050d5f4bef4990d7105a5d63e76c9fa`) contains #770's reconciled
`6d4faf43` and main `5febb349`. It differs from that published tree only
in documentation and also passed the same 6/6. #784 `b95f32f3` (tree
`5ae264979b382ca26dda8e1f81eb0f59a3a09690`) passed 5/5 after synchronizing
the same #770 base. The original instrumentation and metadata-inspection
fault probe remain scoped to their stated revisions. #798 is an evidence
branch with both Catalog writer/recovery and bounded CAS reader checks;
do not merge it as another independent fix.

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
| #750 `eaee4870` → historical #779 `1d669d02` | Original standalone D1 fixture; preserved as source evidence | Superseded for promotion by #779 `49de0b26`, based on current #799 rather than the old R2 stack |
| #764 `df1f1e84` | Contains #750, but uses earlier Verified Recovery `29b83713` and earlier R2 `fa4e41b5` | `5aa63d82b8e3f2af6a95d493b4eb6289c29b67f4` |
| #758 `8efd1d28` → #760 `fbb783d2` | #760 contains #758, not current #747 or the Catalog corrective; the old MSVC timeout is not a proven production deadlock | `d9997c09f467b7603f192168e60306a3af7aa490` for #758; `e40a0aa2c015b014b7b6fb6c4e6a4c4e9f927850` for #760 |
| #761 `37e74a84` | Exact-source storage; no searchable publication or current-eligibility claim | `9ec5661e4c1939855dd205a56dc74dd78e5d15ce` |

An additional local merge-tree rehearsal, main → #780 → #777 → #766,
produced tree `092674d860903dabcbadd71a1b477d789f194893`. This only verifies
that the historical deltas compose without text conflicts; R2 in that tree
still writes `AMDR0001` with the old arithmetic. It is not a corrected R2
candidate and was not promoted or used to qualify `AMDR0002`.

[#799](https://github.com/LimiNode/agent-memory-cpp/pull/799) is the distinct
fresh-only implementation candidate, currently `aac19863ed44daf49e0c69d90331183abf4c407f`
(tree `dfd4eb141290d4b9d19e80af7b698c9beb5a75b8`). It includes #780,
#777 and the scoped native-commit control from #766. The original implementation
cut `cc86d19a` passed the two-binary `AMDR0001`/`AMDR0002` rejection checks:
snapshots of the three DBIs were unchanged and each correct backend reopened
its nonempty journal. Using the full verified history, recovery rejects sealed
counters 311, 318 and 320 at the known 319-byte charge despite successful
profile/frontier/receipt checks; 319 yields recovery evidence. Current head
differs only in the seven guide files from the documentation-only main update.

Hosted CI/Packaging on #799 `aac19863` have now passed, including MSVC
Release 125/125. A clean prospective integration of that head after the six
Audit B slices, #783 and #801 has tree
`689daa8122fec533596afd4285e59925054f95ad`. Relative to the six-slice tree,
the R2 delta is 21 files: the backend, Verified Recovery, scoped native failure
controls, profile documentation, tests, and package wiring. It does not
replace integrated R1 or Binary CAS wholesale. This tree composition is
verified, not yet a new executed integration receipt or a remote merge.
Use #799 as the consolidated promotion candidate after Audit B; retarget to
main and check the exact merge tree at that point. #747, #762 and #780 are
historical dependency cuts superseded for promotion by this candidate, not
additional AMDR0001 integration steps. Keep their source refs and fixtures
for reproduction; do not delete stacked branches or close dependent work
before it is retargeted. #766 contributes only its scoped native control.

On that exact head, the two focused durable-record CTests passed under
Linux x86-64 (WSL) ASan/UBSan in 8.74 s, with `ENABLE_ASAN=ON` and
`ENABLE_UBSAN=ON` in the bundled libmdbx CMake configuration. An earlier
attempt using only global sanitizer flags reported a misaligned 64-bit store
in libmdbx (`mdbx.c:694`). That attempt lacked the native `ENABLE_UBSAN`
setting, which selects the alignment-safe path. The pass is limited to the
correctly configured focused tests; it is not a full sanitizer matrix.

The installed, relocated MinGW package from `cc86d19a` (archive SHA-256
`cbe82047a2c5ee95cff0faa14b50874bbadd6142a804e609c845494b0b0f6173`) passed
the unchanged #779 `1d669d02` standalone adapter fixture with ADELIA
`30a27a22` (1/1) and the separate #764 `df1f1e84` adapter and session fixtures
with local-only ADELIA `cce89143` (2/2). The latter exercised a real
`BoundedWorkflowSession` restart but is not a reproducible hosted build or an
end-to-end writer-fence test. The first fixture checks the 64/65 item guard;
neither fixture qualifies aggregate D1 bytes or physical work.

A synthetic control on the same installed package confirmed the D1 byte
admission gap: with one guard and one member and an 8-byte output cap, #779
commits the batch, then reports reconciliation evidence unavailable. The
original receipt needs 184 output bytes; ordinary limits resolve the same
proposal at ordinal 1 without appending again. Use this control to qualify a
future supported receipt-cost preflight, independently of aggregate work.

The same one-member fixture shows a separate aggregate gap. The minimum
output-byte/work-item/work-byte allowances, measured through the public API,
are `8/2/253` for frontier capture, `194/6/720` for the pinned qualified
member read, and `184/7/846` for the pinned receipt lookup. The existing
adapter returns `OriginalCommitted` with simultaneous caps `194/7/846`,
even though the totals are `386/15/1819`. These are logical API accounting
thresholds, not process memory or storage I/O. A D1 fix needs supported
preflight and a common reconciliation allowance; neither follows from the
retained-byte recount, and copying native charge constants into D1 would
not account for history-dependent work.

These are historical controls on #779 `1d669d02`, not a statement that every
later #779 head still has these defects. The current bounded D1 corrective
is described in the follow-up receipt below.

#### Bounded D1 corrective

Updated the existing [#779](https://github.com/LimiNode/agent-memory-cpp/pull/779),
without a new Draft or rewriting its old history. Head
`49de0b26c9d2381b15ae4d7b5537f6b6e641bbdf`, tree
`832cb2ab46c55e8933bd70a8c8bf3013ed3268c3`, targets #799. It contains an
explicit merge retaining the old `1d669d02` consumer and corrected AMDR0002,
then implementation `b9c4cc5ebd02a181c3515a1af22be386155e941a`; the final
follow-ups change qualification documentation and CI private-access handling,
not the tested native implementation.

Core now provides checked usage subtraction and necessary complete-evidence
preflight using the private shared logical accounting. The D1 operation
passes only the remainder to capture, exact/qualified reads and receipt lookup.
It refuses unmetered or excessive reports and unavailable evidence, never
authenticating a partial result. The public/private header boundary and
AMDR0002 bytes are unchanged. Before append, 8, 184 and 385 output bytes
refuse without publishing; 386 admits the one-member fixture. Its combined
386/15/1819 allowance passes, and minus one in each dimension refuses before
and after reopen. Output items are aggregate too: the default 64 now covers
capture, original guards/references and member output, not merely the receipt.

MinGW Release R1/R2 passed 2/2 in 2.67 s; MSVC 19.44 Release passed 2/2 in
2.05 s. A physically relocated installed strict C++17 consumer passed 1/1 in
1.27 s with clean published private ADELIA `30a27a22`, including before/after-commit
process restart. Separate matched controls compile the unchanged `1d669d02`
adapter logic against the same package and fail on admission and aggregate
reset respectively. The [bounded receipt](../../experiments/2026-12-14-d1-aggregate-reconciliation.md)
records package SHA, flags, controls and excluded invalid MSVC configurations.
The first hosted attempt on `62bf6e1a` failed on ADELIA checkout, before D1
compilation. Repository visibility is PRIVATE; the earlier description of
this pin as public was incorrect. The ordinary repository token cannot read
the second private repository. The historical workflow offered a token-based
opt-in, but no access was provisioned. The current #779 workflow removes
the public checkout and token path. Hosted cross-repository D1 is **NOT RUN**
until a trusted private ADELIA-owned lane executes it.
Core CI and Packaging have now passed on `49de0b26`: runs `49165828401` and
`49165828424`, with exact-head MSVC Release 125/125 in 406.68 s of CTest.
The installed MDBX job log explicitly records D1 cross-repository **NOT RUN**.
These generic green checks do not replace the missing hosted D1 lane.
This is not the unpublished session
seam, external effects or host writer fencing; future verification work is
not reserved by admission preflight.

[Draft #800](https://github.com/LimiNode/agent-memory-cpp/pull/800) publishes
the exact opt-in cohabitation evidence tree: head `44baf2b0`, tree
`0dfef9ee2f0b0811846f62a095d5ddfd13235295`, with #799, Catalog #776 and scoped
#758/#760 changes. Six focused tests passed on MinGW Release, MSVC Debug and
Release, and Linux x86-64 GCC Release (WSL). The fixture adds whole-journal
recovery before and after reopen in the actual shared environment, including
the empty guard-only head. It observed 18/34 named DBIs, 16 free, and a 2022-byte
native key limit on 4 KiB pages. This is not qualification of the expanded
cohabitation profile, writer fencing or any destructive GC path.

Hosted CI/Packaging on #800 `44baf2b0` have now passed, including MSVC
Release 129/129. The selected profile is sufficient for the present reference
consumer; a theoretical expansion of the DBI matrix is not a remaining gate.
#800 and #798 are evidence compositions, not additional independent fixes to
merge. Promote scoped Holds changes #758/#760 after the corrected R2 and
Catalog; coordinate #755/#770 before advancing CAS #784.

### ConversationEpisode follow-up (independent of R2)

[#785](https://github.com/LimiNode/agent-memory-cpp/pull/785)
`2361111926f3773c6d5b0c2ca47cb0e9e803216d` (tree
`6d727927333a45a7919c02f595c51c4d7ff9a9cf`) adds one Conversation source
budget for the entire search. Two live candidates fit at the exact combined
allowance and refuse with no hits in both orders at minus one in each of
visits, decoded bytes or logical output bytes. Local MinGW Release passed
4/4 focused CTests; the relocated C++17 installed consumer passed. This
budget does not cover destination reads or the post-copy projection check.

For host qualification, bind the scope, source allocation namespace,
destination context/prefix and operation to one authoritative host admission
path. It must own the relevant write handles and hold protection from the
first source/destination read through the final marker commit or the owning
result. Rechecking `policy_binding` or holding a single MDBX transaction
does not span this operation. The acceptance control is a separate writer
attempt at both the source-fold/marker and destination-snapshot/unit-read
boundaries, plus wrong binding, unavailable protection and exceptional
release. Do not claim protection against writers that bypass that host.
Latest follow-up `10f28371f1d48170537f0308d85808807e8b1e4d` (tree
`b7ecfa8588df725987baf8daa6d4ca7c972b9ad8`) qualifies this cooperative
host-reference control and one shared source/destination allowance. All nine
destination row families are size-checked in mapped views before owning decode;
the exact old public baseline fails the self-controlled allocation regression.
MinGW Release, MSVC Release and Linux GCC Release (WSL) each pass 6/6 focused
tests; physically relocated strict C++17 consumers pass 3/3. The native
destination snapshot closes before source callbacks. The process fixture
covers wrong binding, busy admission, competing source/destination writers,
unrelated logical-owner progress in the same MDBX and exception/crash release.
It is not a library lease, a dynamic ACL engine, protection against bypass
writers or qualification of actual ADELIA ownership. A new counterexample on
the preceding `ace9d956` also showed a missing manifest-bound source input or
fresh Current could become successful absence/partial hits. The latest delta
refuses both with no hits, while historical inspection still works without
Current when exact inputs exist. All three local 6/6 and relocated 3/3 results
were rerun for this delta. The interface-level absence control is not a native
physical-row deletion test. Earlier ace9d956 Packaging passed on actual
checkout `0377af1d`, including relocated before-copy/host processes. Only its
unfinished superseded CI was cancelled after the new publication; historical
logs/artifacts remain. CI/Packaging on `10f28371` subsequently passed
(49179025066/49179025100).

Compatibility/snapshot delta `04f51c1f892a4a7545bd25cc47bbda9f570cefc7` (tree
`c3434b4b8106676d0cd6eb83e1288f57abed3adc`) makes the #761 direct-evidence
manifest v3 explicitly additive and opt-in. The same DBI retains older
v1/v2 publication bytes: four separate old/new/old/new processes validated
all nine row hashes; the pre-v3 reader still serves legacy publications,
refuses v3 as Unavailable and refuses a legacy rewrite at the occupied ID.
No general downgrade or concurrent mixed-version writer guarantee. Native
point readers now verify the active local read-only snapshot and share one
exact projection decode. A real foreign-environment matching row and a
local writable transaction are refused. Three platform lanes pass 6/6 and
relocated C++17 consumers 3/3 again; independent scoped review found no
blocker. New hosted gates are separate. Narrow shared reader coordination
is recorded on #808; do not make BM25 a wholesale dependency of #785.
The actual-main refresh `105ed995409ff806baede666a422cd03ef903b7c` (tree
`73442c569eb73f0564a594ec01556b764cc97584`) combines both private-header
exclusion lists from #783/R1 and #785 without a reader change. MinGW Release
8/8 (six Episode-related tests plus AMCE and R1), four-process v3 repeat and
3/3 relocated consumers passed again. CI/Packaging 49258382328/49258382290
passed on this head; these runs do not qualify the later actual-main composition.

The audited main pins `libmdbx` `fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`,
`mdbx-containers` `b28ce3a969ccde427e699cbb3ece74d35acc08c5` and Zstd
`f8745da6ff1ad1e7bab384bd1f9d742439278e99`. The ADELIA seam commit
`cce89143365adfeb375403c441394b9ff03afc70` was verified in the local ADELIA
repository (tree `b91fc250a40a510c63c1a2d9b9149b0b0885aedb`), but GitHub did
not resolve that SHA at the initial checkpoint. The private owner has since
published a Draft with the seam and the LocalFile guard-only negative control.
The hosted workflows at #764 do not invoke the
standalone optional session fixture. Its historical local result does not
qualify a fresh cross-project checkout.

| Profile or guarantee | Disposition | Remaining gate |
| --- | --- | --- |
| Integrated Conversation API, R1, Binary CAS | **INTEGRATED** | Preserve scoped fixes and existing profiles. No automatic release decision. |
| General Raw Catalog writer/recovery | **INTEGRATED for #776 scope** | Separate Recovery Holds cohabitation and the #784 CAS read correction are not included. |
| Bounded experimental R2 / Verified Recovery | **TESTED in #799; promotion staged** | Independent review and new local prospective qualification passed. After #801, retarget and await hosted checks on the actual main base. Owner approval is conditional on the checks and no new blocker; D1 is not a prerequisite. |
| D1 storage facade | **TESTED in #779; not integrated** | The `49de0b26` consumer and core CI/Packaging passed (MSVC 125/125). `52da814c` removes the public CI private-source route; hosted D1 remains NOT RUN until a trusted private consumer-owned run. This is not full session recovery. |
| ADELIA session | **HOLD for joint qualification** | The private owner has published the seam. LocalFile guard-only control and the relocated D1 facade are distinct evidence; actual session restart and logical ownership remain separate. A recovery cut is not a lease; no global MDBX transaction across LLM waits. |
| Recovery Holds / cohabitation | **LOCAL FIX TESTED; not integrated** | After R2 and Catalog/CAS, carry the narrow #800 changes plus the verified exact-length fix. The mismatch is reproduced on old #800 and the current scoped fix passes its refusal/reopen controls. No expanded profile or destructive GC. |
| Persisted exact-source episodes | **TESTED in candidate scope** | No substitution of current source for historical identity; qualify durable source resolution and derived publication independently. |
| Searchable derived memory / compact search | **TESTED in #785 Conversation slice** | `105ed995` hosted checks passed; the proposed current-main refresh and subsequent R2 composition retain compatibility, local before-copy controls and relocated checks. Exact hosted runs and the conditional experimental merge are still required. RuntimeEpisode, mixed-source production retrieval and candidate discovery remain open. |
| Zstd-enabled installed package | **TESTED with MDBX OFF and ON on #778 `8b74e558`, Ubuntu** | Review exported dependencies and qualify any additional platform a release advertises. |

## Historical corrective order (see current queue above)

1. Promote the narrow corrective slices in the rehearsed order after the
   owner reviews the exact tree and checks; keep CODE-106 in #776.
2. Review the fresh-only #799 candidate and the bounded #800 cohabitation
   evidence against their exact heads; do not promote the historical stack wholesale.
3. Restack #779 after standalone R2 promotion and rerun its installed
   consumer. Use the already-published private seam and qualify actual session recovery
   and writer fencing on exact pins; keep hosted D1 NOT RUN until a trusted
   private ADELIA-owned run. Do not fetch private ADELIA in public PR jobs.
4. Continue CODE-102 and searchable derived-memory qualification independently.
5. Preserve the integrated #735 regression when recomposing the later slices.

No finding in this register authorizes migration, default activation, device
durability claims or release. A green check proves only the property exercised
by that check on its exact source tree.

The unique cleanup journal and seven movement/prune logs are now also retained
under local `.artifacts/cleanup-2026-12-12/`. Each copy was checked against its
`.tmp` original by SHA-256. These records preserve the prior cleanup history;
this follow-up does not repeat the deletion or rewrite old experiment receipts.

The owner explicitly approved the eight ordered merges (the six Audit B slices,
#783 and #801) without an admin/branch-protection bypass. Ordinary branch
updates preserve the qualified trees, so existing local receipts are reused
while mandatory GitHub checks run on the refreshed HEAD. Merge Queue is not
configured (`mergeQueue(main) == null`); repository settings were not changed.

| Actual integrated step | Refreshed HEAD | Merge commit | Exact qualified tree |
| --- | --- | --- | --- |
| #781 importer control | `7e2864615764f7ed84269b47a6e74ab351cf3a52` | `8ec8cd47f8fc2061ff28b4cabbf38189d64b3822` | `8851529b4cedf9b806a8f4973828a02ba26a29af` |
| #774 identity reserve | `e645d5b09ce98b7ec57c84aeb1b57492558e2640` | `a4b2bebf159907383f11d9908e9d9b6095753530` | `539d51692d9d3f87cf72d493be73644ea9bd075e` |
| #782 private helpers | `a538f8a6526937f1912d26e82f14a2a54e33ea5d` | `1d222a6e8974498db25b583357c36502b81cd923` | `757f53da0c9234e058a3b93a404d0d3a86e3ee29` |
| #777 shared accounting | `2822294463bf36d6f35d6f798f2e8a6c15a2afe2` | `a0cd02380d30e7c661378b103c127d5f0ce0082f` | `9f8722fe3b3868b1d160af5c809576f36289834a` |
| #776 Catalog correctness | `a1a65025dacd3ae4122f3217036c43118ca602b2` | `c81aae076adc2edbc5433d65b42e1546c2d45785` | `b4b1a195ee30c93e7aedd0a19daea679fec9348c` |
| #778 R1 and Zstd | `6b574e37a9918d59955163eaa92579c46cd8c8b1` | `53301b1e78c4ebc04e2872b7afa42fb60be74456` | `5b74db4d40470fd000e49bd4ca1d8f5b7bfeea05` |
| #783 AMCE preflight | `2909db56378cd9cc91381ec6325ebfe592aac757` | `ef99257a5039c64a4c60b0b4123b9967b5d29514` | `eed0ba5ed8db1d6d7890b657e17394b2998f503a` |

Post-main CI/Packaging both passed at #774 (49169781852/49169781847), #782
(49187308422/49187308419), #777 (49198428472/49198428374), #776
(49199788903/49199789213) and #778 (49201374804/49201374871). The earlier
#781 post-main CI 49167985979 had a separate 120.66 s MSVC Debug importer
timeout (123/124), not a crash or a #691 reproduction; Packaging 49167985891
and later cumulative post-main lanes passed. Preserve that unsuccessful run.

At the previous checkpoint main was `ef99257a5039c64a4c60b0b4123b9967b5d29514`.
Its post-main CI/Packaging 49255032322/49255032452 later passed.
#801 prior refreshed HEAD `dffb69df0daaa9e273550eebb17963caa15e5986` matched
qualified tree `89358b2e9c5a916d803aafd2f407fab2e7b23915`. Its CI/Packaging
49255061596/49255061525 passed on the preceding main, not the current cut.
All earlier qualification receipts retain their original identities.
The prospective standalone R2 composition with the entire approved queue has
tree `689daa8122fec533596afd4285e59925054f95ad`, reproduced at local-only cut
`d1680c0d` (not pushed or integrated). MinGW Release R1/R2 focused tests pass
2/2 on that exact tree. After the actual queue completes, compare this tree
with the ordinary #799/main composition before retargeting the existing R2
Draft; do not merge #747/#762/#780 wholesale or make D1 an R2 prerequisite.
The user will coordinate the ADELIA owner; a checked local handoff archive
contains the minimal seam patch/bundle, current D1 reference and acceptance TZ.
Local archive `.artifacts/adelia-handoff-2026-12-14.zip` is 70,461 bytes,
SHA-256 `fd4d81b8412e3b02d917d93406dc292ef90d20fd5f345ff0c6fbb6c9dc40cb2d`.
The seam bundle and patch were verified against ADELIA `30a27a22` without
changing either ADELIA worktree; the archive contains no credentials or DBs.
The owner's addendum supersedes the earlier hosted-access section: no private
token or checkout in public CI. A distinguishing foreign guard-only stream
control must keep batch/record counts, owner heads and memberships unchanged;
those quantities alone do not prove the absence of an additional guard.
This is a static proof gap pending real LocalFile and D1 session tests.

The previous CAS research checkpoints were #755 `4976f42e` and #770
`f593b316` (already includes that #755). Existing #784 `b95f32f3` remains
on the historical `6d4faf43` dependency cut, not the current research heads.
That local-only composition with the then-anticipated #801 tree was
`75382c0c131841ef176f15cb7c69281fb51bb81b` (cut `7e10e22a`), differing
from the composition on `ef99257a` only by the #801 workspaces guide. MinGW
Release 6/6 covers Catalog, Catalog processes, CAS, Raw Markdown and both
hydration tests. Independent review confirmed one shared verified range
core and unchanged native reservation/recovery. Keep #798 as historical
evidence; publish a #784 refresh only after dependency coordination.

The local-only #779/R2 promotion preflight `46754e68`, tree
`9f0c09a2129417f49356002704c0b670f034f148`, passes MinGW R1/R2 2/2 and
relocated standalone D1 C++17 consumer 1/1 with private ADELIA `30a27a22`.
This historical preflight is not hosted D1 or a session seam qualification.

## Historical checkpoint after CODE-301

`main` advanced from the #783 merge to #735 `5f868beb` with only the retired
lexical adapter source/test delta. #783 post-main 49255032322/49255032452
passed. #735 post-main Packaging 49317960230 passed; CI 49317960288 was
still queued at this checkpoint. The corrected #801 head `55b3a8907ce0a1d90e943b6ba115a33cdad79666`
has tree `55bd6e13205eb176f01af2ee94307209eeb0df96`: the workspace guide is its
only diff against actual main. Wait for 49328583638/49328583637 and the actual
required gate without changing branch protection. GitHub's prospective merge
`8f5c325caa8decef4500e570a89aa7b0bf21b7a6` has the exact expected tree and
parents; this is not a completed merge or a successful hosted checkout.
The update carries the exact #735 source and regression blobs.

| Candidate | Exact scoped evidence and next gate |
| --- | --- |
| Standalone #799 | Local `328bafdbb829fea7bf1d3a8f2bb0aa4b4c5bf755` / tree `211d92fb6b5d89a63b2b26efe996ee9a8603cef9`. MinGW R1/R2 and #735 3/3, AMDR0001↔0002 refusal with unchanged logical rows in both directions, relocated C++17 1/1, independent review. After #801, retarget before pushing the exact actual-main composition; require CI/Packaging on the new PR HEAD and exact main base, then ordinary merge within the owner's conditional opt-in approval. |
| Standalone #785 | Published `105ed995` CI/Packaging 49258382328/49258382290 passed. Local `44a0ac21` / `a188b348` MinGW/MSVC/Linux 8/8 each, relocated 3/3, four-process v3 coexistence and unchanged row hashes. On the exact prospective R2 composition `bc481486` / `b661fd0e`, relocated consumers 4/4, focused MinGW 8/8 and old/new/old/new repeat PASS. R2 is inherited only via main, not a feature dependency or part of the diff. Require fresh hosted checks and ordinary merge within conditional opt-in approval. |
| #779 | Published `52da814c` normal CI/Packaging PASS; local `c8d806fd` / `a9b700a5` R1/R2 2/2 and relocated D1 facade 1/1 on both ADELIA pins. Restack only after actual #799, leave Draft. Hosted D1 NOT RUN. |
| #755 → #770 → #784 | `c58369d7` → `bced25d6` → existing `b95f32f3`; local MinGW 7/7 and relocated 2/2 on `fcacd25f`. Await dependency-owner disposition, exact main reproduction and separate promotion. #798 is evidence-only. |
| Recovery Holds | Old #800 baseline with the distinguishing fixture permits understated and zero-declared nonempty bodies and persists Finalized/Active. Local `870f9960` / `a952b518` uses the common bounded exact-length CAS verifier with no materialized bytes or second hashing pass. Holds/R1/R2/Catalog 9/9 including reopen, understated/overstated, empty/zero, exact/minus-one and missing/corrupt. Keep in Draft scope until R2 and Catalog/CAS are admitted; no expanded DBI or destructive GC. |

Dependency order:

```text
main with #735 + #801
  -> #799 R2 (fresh-only, opt-in)
       -> #779 D1 Draft + private ADELIA seam -> joint restart/ownership
  -> #785 ConversationEpisode (independent, experimental v3)
#799 + #785 -> RuntimeEpisode -> mixed-source retrieval
#755 -> #770 -> #784 -> scoped Holds (also needs #799)
```

The private ADELIA owner published the optional session seam and an
independently distinguishing LocalFile test for a foreign guard-only operand.
The corrected local D1 facade against that pin passes, but the same real
session restart/exclusive host claim on Agent Memory and trusted private
hosted cross-project checks are not established by that run. Preserve the
existing private handoff; do not fetch credentials or source in public CI.

Pre-integration `cfa82097` adds a fixture-only RuntimeEpisode recipe plan and
a mixed Conversation/R1/pinned-document v3 storage control, MinGW from a
relocated C++17 package 1/1. This is not a second production resolver,
durable mixed-source admission, or a claim that persisted input is
automatically authorized. #691 remains OPEN / ROOT_CAUSE_UNKNOWN.

The same Holds tree `a952b518` now also passes MSVC Release 4/4 (Holds,
exact length, cohabitation, restart) and the DBI-manifest self-test. The
Catalog/CAS dependency disposition still gates publication of the scoped
Holds candidate.

Local test-only follow-up `9f12f191` (tree `5e26b147`) extends the mixed
control to the prospective R2 composition. It preserves receipt order and
guard-only membership after a same-stream append and R2 reopen. A bounded
frontier refusal returns no pin; the shared v3 metadata reopens with all four
bindings. Strict relocated MinGW C++17: 1/1 against the combined package.
No new production API, schema, resolver, or cross-source access policy.

The local joint D1 fixture now passes 2/2 against the relocated
`c8d806fd`/`a9b700a5` package and the exact published private seam.
The unchanged #779 adapter is exercised through the real optional session
API. LocalFile/MDBX owner evidence matches after reopen, pre/post-commit
restart and lost acknowledgement do not duplicate completed work, and
the matched foreign guard-only control refuses with unchanged owner
counts, heads and memberships. The cooperative Windows ownership fixture
denies another writer on the same journal even with another requested
session ID; a distinct prefix in the same environment can progress.
Ownership releases after close, exception and process exit. This is local
MinGW Release evidence, not protection against bypass writers, and not a
run on the newly published Agent Memory restack. Private hosted D1 is
still **NOT RUN**; #779 and the ADELIA seam remain Draft.
