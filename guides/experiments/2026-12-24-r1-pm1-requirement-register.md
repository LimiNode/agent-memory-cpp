# R1/PM1 handoff: evidence updates, 2026-12-24

The [192-row register in #889](https://github.com/LimiNode/agent-memory-cpp/blob/ea104e0ed6a9301bd2cec7b53d86b9a7f957509f/guides/audits/r1-coverage/requirements.tsv)
owns dispositions. This note cross-references its IDs and records follow-up
evidence; it is **not** a second acceptance ledger. See its
[integration map](https://github.com/LimiNode/agent-memory-cpp/blob/ea104e0ed6a9301bd2cec7b53d86b9a7f957509f/guides/audits/r1-coverage/README.md)
for base and dependency edges. A local combined tree or a Draft is not main.

| ID | Evidence and correction | Limit |
|---|---|---|
| P01–03 | [#870 replay](2026-12-24-pm1-current-qualification.md): 23 focused and 138 total CTests, not 161 distinct tests. No 65-message publication cliff in the exercised cases. | The pinned implementation still folds cold input. At 4,096 entries a 2,048-visit allowance refuses. See the [lifecycle matrix](2026-12-24-current-serving-matrix.md) for #894, the early **global** control `b0ab502b` and the distinct F + points tree `fc3a5278`. Work depends on selected chains. |
| P04 | #887 `2bc4e5d4`: flat, lazy, cached and materialized selections from existing authorized units. | Preserve flat fallback; no second personal database, automatic summarizer or mandatory cache. |
| P05, R20–21 | #876 `bc971b2b` binds roles and exact targets; #891 `ad55986c` distinguishes a question, association, fiction, counterfactual and model-dependent interpretation. | Attribution is not assent. These are supplied structures, not language understanding. |
| P06 | [#877 open_stories](https://github.com/LimiNode/agent-memory-cpp/blob/98a8a6f471b85db3f468ba0b3942ade7deebd8de/tests/storage/revision_store_test.cpp) tests intent and commitment on one source, a possible continuation, completion of one story while another stays open, and withdrawal of confirmation via ordinary R1 queries. | Corrects “not checked” at `81f45a6d`. Scenario coverage is not an independently annotated natural-language corpus. No scheduling or behavioral policy. |
| P07, Q12 | #878 `a1a1a51d` rechecks declared planner inputs through delivery; #890 `98db6700` also checks them **before** provider callbacks on #883, including rejected requests. #897 `8782495f` exercises a cross-chat cue and a distinct authorized fallback. | The host must identify every material planner input. Identity and metadata do not authorize a read. |
| P08 | #871 operation receipts and #878 context selection are separate. #895 `3c7185d2` on #887 preserves selected byte/citation ranges and original ordinals. #896 `6c84406a` tests versioned, host-supplied assessments. | A formatted slice does not prove delivery to an external model or semantic support. A current citation is not attestation. |
| Q09–14 | #892 `c01a5b2a` adds optional token phrase filtering on #888 before ranking and paging. [External references](2026-12-24-r1-pm1-literature-review.ru.md) explain the policy boundary. | No global morphology, trigram, alias or score threshold decision. |

The combined **local** tree `407640f8fda4614f7b73be228995b705ff41dfc6`
including #890–892 passed 147/147 Release tests. The standalone #870 run
and the combined run have different registrations. The later tree
`7488f2f6e00417cdb6fd174a60298b30a077509d` with the corrected #895 and
#896 passed 147/147 Release tests, the relocated C++17 delivery example
(12 processes, 196 checks), and the [PM1 consumer replay](2026-12-24-pm1-current-qualification.md).
Adding the #897 test and guide produced `6d22640d6c7366df098ac50584a1eb5ebdfed14a`:
2/2 focused and 70/70 minimal without optional backends. These are not hosted CI
for all constituent PRs. Keep #699, long-lived context cost, physical
layout and continuous-writer publication separate from PM1 correctness.
Production Current, Product Search, migration and release remain HOLD.
