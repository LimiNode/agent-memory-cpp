# Requirements and integration register — 2026-12-24

Decision record, not a feature flag. This snapshot starts at
[main 1682c0be](https://github.com/LimiNode/agent-memory-cpp/tree/1682c0be6d183244401bb4eb4c32e19796cb8b0d).
It records the owner-approved **next product** requirements, including
revisable knowledge, separately from the already narrower Technical Preview,
the historical milestones and the current code. In particular **R1** can
mean three things: the revisable-knowledge release slice, the runtime
reference journal or the canonical federation read slice. No acceptance
transfers between them.

- [Requirements](requirements.tsv) is the single filterable register of
  original intent, target, disposition, closest implementation, distinguishing
  evidence, actual consumer boundary and missing proof.
- [Reviewed heads](heads.tsv) gives exact Git identities and declared review
  bases. A base name is not necessarily the first parent. For changes with
  more than one commit, use the graph below and an ancestry check, not just
  the final commit.
- [Lifecycle and ownership](boundaries.md) explains who must refuse what,
  what a receipt proves, and why rejection and cleanup are different.
- [Experiments and precedents](evidence.md) distinguishes fresh observations,
  recovered results and comparisons still missing. Corrections supersede
  claims only in their declared scope.

## Reading the register

A source such as `milestones.md:54` is relative to `guides/` **on that
baseline**, not the line number after this edit. `#n` means the project PR
(or issue #691). R1-01 through R1-16 refer to the acceptance ledger in
the [release proposal](https://github.com/LimiNode/agent-memory-cpp/blob/364abe54200f4a759549179e499e7a8e8f4029eb/guides/memory-lifecycle-governance-roadmap.md#r1).
Test names usually omit `agent_memory_` and `_test`; lowercase R1 case names
are in `tests/storage/revision_store_test.cpp` on the **combined** branches.
Experiment basenames refer to `guides/experiments/` on the cited tree.
A source commit without a path identifies a change or withdrawal, not the
latest text. S03 is an explicitly local research control, not a mainline ref.

**Status applies to the named slice**, not a whole library or a release.
`IMPLEMENTED` means code and a concrete control exist in main for the specified
boundary. `IMPLEMENTED_NOT_INTEGRATED` means a tested implementation outside
main. `PARTIAL` means at least one necessary part of the stated contract
remains open, even if a useful subset shipped. `DOCUMENTED_ONLY` means no
matching executable path was established; a neighbor or an enum does not
count. `RESEARCH_ONLY` covers isolated tools, experiments and laboratory
comparisons. `SUPERSEDED` links to a replacement. `REJECTED` needs an
explicit negative decision. `EXPLICITLY_DEFERRED` is a disposition, not a
claim that the idea is unnecessary. `UNKNOWN` means evidence is insufficient.
Reserve `REGRESSED` for a previously working scenario proved to fail on a
later tree. The 65-message failure and analyzer omissions have counterexamples
but no established earlier green boundary, so they are defects, not dated
regressions. Do not divide counts by rows to infer completion.

### Audit method and blind spots

- Cross-read architecture, the capability ladder, first-release profile,
  policy, lifecycle and retrieval roadmaps, all five baseline ADRs, experiment
  index, scoped acceptance receipts, public headers, implementation, tests,
  installed consumers, and the recorded integration and research handoffs.
  Inspect project-owned TODO/FIXME as prompts, not as executable requirements.
- Inventory GitHub through #888: 887 pull requests (643 merged, 74 closed
  without merge, 170 open including 169 drafts) and issue #691. These are
  **metadata counts**, not 887 rereviews. Follow the relevant histories,
  including split and closed candidates, and inspect owner or branch-specific
  evidence where it changes an outcome. No claim to recover unrecorded
  conversations, deleted remote refs, private SDK guarantees or every user's
  implicit goal.
- Follow-up through #897: added eight change snapshots (#890–897). The
  #893 row is the first handoff commit, not a moving branch reference.
  #889 is this register, not a product delta. No new inventory totals.
- Follow-up #898–901: preserve all 192 original IDs and requirement text.
  S02 is now PARTIAL (scoped tested candidate, not an activated service).
  R22 stays PARTIAL. The 45 implemented outside main are unchanged.
- Compare `git log --all --diff-filter=D --name-status -- guides docs` with
  the deleting commit and its parent. Examples X01–X05 include a withdrawn
  promotion, replaced receipts, and documentation removed while its executable
  control survived. `git blame` traces AR0 to 495c458b, MVA-0 to 5985d29c and
  Task Closure to 7e68f6fc. Later research includes #824; the earlier
  same-name plan alone is not the latest result.
- Keep owner requirements across branches. Update the row, the source
  contract and its evidence when the profile, default, merge, adverse result
  or qualification changes. Record the superseding tree and any acceptance
  gates carried forward. Use the existing experiment register for the
  experiment itself. Do not fork a separate PM or storage backlog.

## Integration map

These are **review lanes**, not orders to merge. GO means review or
qualification may proceed; each target still needs actual mergeability,
its required CI including packaging, independent review and approval on
the intended base. A successful CI gate with a cancelled package job is
not full qualification. Do not replace hosted macOS with another OS.

| Lane | Review dependency order | What must survive |
|---|---|---|
| Portability | #802 → #867; #866 independent | Declaration order, standard test declarations, checked JSON archive. Verify clean and cached configuration independently. |
| Functional episodes | #870 from main | Exact Current membership, requested order, no full output or historical substitute, unchanged caps. Re-open, concurrent mutation, stale evidence and cold exhaustion. |
| Runtime | #873 → #875 | Minimal usage delta, not the historical #779 stack; qualify D1 against old/current readers and the actual installed host. #868 is the prior baseline, not a second integration. |
| R1 base | #857 → #858 → #859 → #860 → #861 → #864 → #865 → unique #869 changes | Exact history gaps and rivals, release ledger, both storage profiles. #862 and #863 are evidence lanes. |
| R1 writing | #869 → #871 → #872 → #876 → #877 | One cut, journal compatibility, attach and recovery, addressable version and role semantics. |
| R1 reading | #869 → #874 → #878 → #882 → #883 → #884 → #886 → #888 | Shared visit ceiling; live access and planner provenance; exact baseline before optional activation or approximate routes. |
| Follow-up reading | #883 → #890; #888 → #892; #886 → #897 | Preflight before external planning, optional ordered tokens before top-K, explicit dependencies of recall hints. Keep #890 when combining with #884. |
| Follow-up knowledge | #877 → #891; #876 → #896; #887 → #895 | Combine the write and read fixtures without losing either set. #895 includes original ordinals for projected context; do not reuse its pre-view first commit alone. |
| Measurement and evidence | #870 → #894; #889 and #893 from main | A standalone selected-root driver, a single register and a cross-reference. Neither private C1+ nor the local combined tree is a production PR. |
| Other R1 consumers | #869 → #885; #878 → #887 | Keep policy preferences out of truth; retain current KU and flat controls. Reconcile includes and consumer tests with both lanes. |
| General search | #879, #880, #881 independently on main | Model identity, Unicode build/relocation, mandatory filters and pinned benchmark. Combine with the text API only after standalone gates. |
| Managed MDBX | accepted mdbx-containers #361 → refreshed #838 → #839 | Wait for the actual accepted commit. Preserve #845, libmdbx v0.14.4, old replay and a distinct current-main transition. Evaluate #840 and product consumers separately. |
| Labs | #843/#844, #847, #852/#855, #854, #856 | Do not merge a research branch as a production feature. Check selection, recall, progress, snapshots and physical cost independently. |
| Additional candidates | #844 → #898; #876 → #899; #886 → #900 | Scoped renewal, opt-in typed manifest, opt-in spacing respectively. No bulk promotion or mandatory per-row state. |

### Review inventory at the unchanged main boundary

This table partitions the 45 `IMPLEMENTED_NOT_INTEGRATED` rows by their
primary review lane, once each. Cross-lane prerequisites below still apply.
The accompanying candidate checks do **not** make a row integrated.

| Rows | Count | Review route / decision |
|---|---:|---|
| P02 | 1 | Independent #870; no #699 or Product Search dependency |
| X08 | 1 | #802, then #867; #866 independent. No second application in #869 |
| D06–D07 | 2 | #873 then #875; opt-in D1. No wholesale import of #779/#868 |
| R1-01–16, R17–21, R24–26 | 24 | R1 base and write/read lanes below; preserve #865 and only the three unique #869 deltas |
| P04–P07 | 4 | #876/#877, #878, #887, #891, #895, #897; require flat fallback and actual permissions |
| Q06–Q14 | 9 | #879–#884, #886, #888, #890, #892; #900 is an optional policy, not a prerequisite |
| L15, S04, S05 | 3 | #821, #848, #854: separate review of narrow Search controls, no serving approval |
| X06 | 1 | #849 and #863 continuity; evidence only |

Review #901 independently against main; carry the same scratch lifetime
into the callback implementation in #839, not the native call site.

The first proposed queue is **#870 → #802 → #866 → #867**. If one lane
stalls, another independent lane can advance with fresh base, tree, reviews,
hosted CI and installed tests. X08 represents one original requirement,
not a new requirement for every supporting PR. The historical #802 review
base is not an authoritative diff for its new two-parent head; compare
against actual main and inspect the merge base before integrating.

### Why #869 is not another base implementation

Its declared base is main, but #865 is a direct ancestor. The four commits
after #865 are `3c5749d4`, `8dcfd82c`, `addaeb6f`, `59f36a13`.
`git cherry 59f36a13 ef50af3d 1682c0be` marks `39261fe2` with a minus.
The two BinarySignature.cpp blobs are identical; `8dcfd82c` is the same
logical #802 change. Review the other three against the accepted chain,
not the entire apparent base diff. Do not cherry-pick both fixes.

The local rehearsal took #867 (therefore #802), merged #866 and #865, then
replayed the three unique commits. Tree
`adcad8c2e816afa5a4b7049518cc3e05e63ed010` differed from #869 **only**
in #866's three files and #867's two test files. The combined R1 composition
`964b2ba7f26a059ba6a6552db63cc38d57e9b4aa` includes the write and read
lanes, #879–#881, #885, #887 and #888. It required explicit resolution of
overlapping includes and both installed-consumer scenarios. Carrying its
delta relative to #869 onto the clean replay produced
`6d625b5c2e146cebfd21c2011171caa953f896bb`, identical to the composition
under `src/`. Adding #870 and #875 yielded
`b3699b08cc888098597b4986900084d8382b199b`, no gitlink change. These are
**local tree identities**, not new upstream commits or a new stack to merge.

The #890–892 additions give local tree
`407640f8fda4614f7b73be228995b705ff41dfc6`. The #895 and #896 deltas
give `7488f2f6e00417cdb6fd174a60298b30a077509d` (commit
`9383b94aef2bc5c0b153618948ac5008689e0c64`). This combines the initial
context patch, assessment fixture and the **required** view correction,
not the entire history of the #895 merge parent a second time. Local
`395c315b0b012687c93a14442992dca70a1590f9` adds #897 (test and guide
only, tree `6d22640d6c7366df098ac50584a1eb5ebdfed14a`).
These compositions preserve all production dependency pins.

## First product plan

1. **Foundation — review GO, acceptance conditional.** Preserve C++17,
   static core, working no-MDBX and no-model modes. Keep independent
   portability, analyzer, Unicode, receipt and bounded root fixes moving.
   On each new base recheck exact tree, hosted matrix and actual installed
   consumers. Do not waive failed or missing jobs, including issue #691.
2. **Required R1 slice — implementation review GO, product HOLD.** Review
   R1-01–16 plus R17–26, P04–08, Q06–14. An explicit control or a negative
   disposition is acceptable for alternative ranking policies, not for loss
   of provenance or access. Exercise standalone and combined installed
   consumers against memory, durable reopen, interruption, restore,
   revocation and cleanup. Production requires the accepted provider and
   atomic profile initialization. No silent conversion of old draft readers.
3. **Content and retrieval — HOLD.** Keep M0 and the separate Normalized-First
   N01–13 gates; a bounded Raw Markdown Technical Preview is not their waiver.
   Test the four source families, exact locator and digest, retention,
   stale-denial and backup recovery. Keep the exact admitted control through
   Prepared delivery and context. Pair operational and task-level cost with
   independently judged relevance, abstention and tail losses. No mandatory
   neural backend, graph service or second personal database.
4. **Activation gates — HOLD separately.** Production Current needs both the
   unchanged #699 disposition and a product matrix for a long-lived context.
   Product Search needs progress under concurrent publication, scoped
   completeness and independently reproducible end-to-end comparisons.
   Require zero direct production MDBX references, exact installed profiles,
   declared compatibility, restore and rollback rehearsal before any release
   or migration decision. No activation by a documentation change.

M1a, M1b, M1c, M2+, A0–A4, PM research and adaptive retrieval keep their
own owners and acceptance tests. Only the explicitly selected R1, content
and product gates are additional release obligations. The individual
priority of an experiment does not make every alternative mandatory.

### First product scope vs experiments

Use the row IDs below as filters over the one register, not as a second
set of statuses. Keep scope and implementation maturity independent.

- **Required**: R1-01–16 and R17–26, P02/P04–08, Q06–14; M00–07 and
  Normalized-First N01–13, with V01–07, H01, H05–06 and H10–12 gates for
  the surfaces that ship. Reuse an existing control where it meets the
  contract. Require supported behavior, not every possible representation,
  model or backend. In particular R22 does not prescribe universal interning.
- **Unresolved product gates**: V07 plus long-lived Current, S01–02 plus
  the full Search serving chain, H01–04 including #691, P08 application
  ownership, R22 per-field disposition, R23 authority boundaries and
  remaining M/N and retention/recovery obligations. Keep concrete blockers
  in each row; a working lower layer does not retire them.
- **Independent consumers**: D06–08 qualify D1; historical and external
  interoperability are not a general release or a host-default change.
- **Alternatives**: P03, V08, Q01–05, L01–13, S03 and S05–08 are not a
  mandate to deploy each route. In particular #900 and an extra candidate
  channel require independent opt-in, withdrawal and utility evidence.
- **Deferred or separate**: H02–03 are blocked on the accepted upstream
  (required before production, not waived); H14 is explicitly not a required
  first-release external witness. Keep later milestones and advanced
  research at their original owners unless separately promoted.
