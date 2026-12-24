# R1/PM1 requirement register

This register is the acceptance ledger for the 2026-12-24 handoff. A passing
test is evidence only for the row it exercises.

| Requirement | Evidence | Status | Next boundary |
|---|---|---|---|
| Planner sources are authorized before provider work | #890 `98db6700`, red/green fixtures, installed consumer | confirmed | Keep production Search HOLD until CI/review |
| Current can validate selected roots without a full output page | #870 `a61b0e06`; independent 23/23 replay in `2026-12-24-pm1-current-qualification.md` | confirmed for bounded selected roots | Measure #699 workload and long sessions |
| Current is constant-time for arbitrary cold history | C1+ lab still shows linear cold fold | disproved for tested implementation | Do not generalize C1+ to production |
| Corrections, tombstones, restore, ambiguity and reopen | #870 focused tests, including 64/65/341/342/512 fixtures | confirmed for tested contracts | Branching/continuous write campaign remains separate |
| Personal projections use common Knowledge Units/R1/DerivedPublicationStore | PM1 consumer and views cost matrix | confirmed as research path | No PersonalCardStore or default cache |
| Flat retrieval remains a valid fallback | PM1 consumer and projection cost matrix | confirmed | Keep flat as default |
| Kind/Target/Role represent nested attribution and modality | #891 `ad55986c`, 138/138 and queue 147/147 | confirmed for listed worlds | Add independent corpus with competing claims |
| Receipt facts are distinct from semantic support | PM1 lab receipts and literature review | confirmed as contract requirement | Implement/qualify trusted versioned attestation only if needed |
| Cross-dialog retrieval is permissioned | PM1 installed consumer: deny/mute/withdrawal/replacement arms | confirmed for tested fixture | Audit all planner-only dependencies and policy generations |
| Unfinished stories are representable and retrievable | No independent corpus yet | not checked | Add bounded fixture for intent/commitment/open continuation |
| Phrase constraint is optional and non-default | #892 `c01a5b2a`; strict positive/negative replay | confirmed | Owner review before any default change |
| Snowball/trigram/aliases generalize across languages | language experiment shows false matches | not established | Keep opt-in profiles and report transfer metrics |
| Long-lived `MdbxStorageContext` cost model | Existing #699 is historical; fresh matrix absent | not checked | Run startup/first/page/backward/switch/concurrency/repeat/RSS matrix |
| Split revision/generation physical layout | No new real-writer campaign | not checked | Measure multiple conversations and continuous writes |
| Production activation, migration and release | Explicit project policy | HOLD | Requires separate owner decision |

## Current acceptance rule

The bounded-root result is accepted as a compatibility-preserving research and
implementation delta. It must not be described as a general C1+ serving
solution, and it does not authorize a merge, activation, migration, or release.
