# Research results handoff — Search Serving, PM1 and historical recovery

Date: 2026-12-24. Research-only evidence; no production API, default or merge
decision is made here.

## Exact reviewed heads and individual PR state

| PR | HEAD | Role | Current CI / decision |
|---:|---|---|---|
| #854 | `315c39f2e13ac12f231b59f15d6688c305770c2f` | THQ4 internal kernel/test | CI gate failed because required macOS Framed Zstd was cancelled; Draft/HOLD |
| #855 | `5239e270a4a461b2a234b0c27ae59bdff64ae79d` | Search Serving research lab | CI gate failed for the same cancelled macOS job; Draft/HOLD |
| #856 | `2df57e843cc2c7b2775f8c83ec7389107cca0123` | PM1 evidence lab | CI gate green; Draft, no independent GitHub approval |

The three PRs have different acceptance criteria. The failed macOS jobs are not
treated as passes and no required check was bypassed.

## Search Serving replay preservation

The original archive is present and unchanged:

```text
D:/_repoz/agent-memory-cpp/search/serving-2026-12-20/
  Search-serving-review-20261220.zip
```

SHA-256: `939081580C88624E6E6FF50002C9980DCA4038695FED98A625D504DD43AD98AB`.
The clean replay root is
`D:/_repoz/agent-memory-cpp/recovery/search-serving-replay-20261224-clean`.
The official replay verified 986 members, 26 displayed tables/219 rows, 21
rejected mutations, 14,174 ordered GNU/MS lists, two isolated NFCorpus
rebuilds, 48 budget comparisons and the Windows controls. Receipt digest:
`2d66f94f52311f0fa6e74e2f9a121864990f513a7244ef10db113cc4ad85557c`.

The two continuity evidence packets are also authenticated:

* `Search-continuity-20261221-review.zip` —
  `CB8E96270CA9FE1F5DCA0781F380913CECD7145D14570C0C29DD934A11F40692`;
* `Search-continuity-20261221-full.zip` —
  `61975C5FC571C3D28E87D5A6712EEF56BF3CD1D1854520218B3417739591A9E4`.

The earlier “missing distribution root” report was a location/procedure issue,
not evidence deletion. The packets are evidence distributions, not complete
raw serving roots: vectors, model books, MDBX files and executables are
intentionally excluded and remain on D:. No replacement `SHA256SUMS` was
generated.

## Filtered ANN control

Script: `tools/search-serving-screen/filtered_ann_control.py` on lab HEAD
`3bda2e9bef0fd6171af31bf09e437976e4d3a40e` (PR #852 research branch).
Deterministic corpus: 100,000 records, `K=10`, seed `20261224`; authorization
fractions 100%, 50%, 10%, 1%; random and adversarial nearest-denied layouts.
Receipt:
`D:/_repoz/agent-memory-cpp/research/handoff-2026-12-24/filtered-ann.json`
(SHA-256 `8AE9BC256FEC37B51EE50051779ECC51FD2DA086295057A377F2DCEDDBE8D989`).

Observed results:

| Filter layout | Post-filter Recall@10 (100/50/10/1%) | Adaptive overfetch | Complete strategy |
|---|---|---|---|
| random | 1.0 / 0.6 / 0.1 / 0.0; incomplete below 100% | 1.0 / 1.0 / 1.0 / 0.4; 1% incomplete at budget 1280 | filter-aware partition or exact fallback: 1.0 at all fractions |
| nearest denied | 1.0 / 0.0 / 0.0 / 0.0; incomplete below 100% | 1.0 / 0.0 / 0.0 / 0.0; exhausted at budget 1280 | filter-aware partition or exact fallback: 1.0 at all fractions |

Architectural consequence: post-filtering a fixed top-K is not a complete
contract. Budget exhaustion must be distinguishable from a genuinely empty
result; access/revision checks precede payload delivery. Adaptive overfetch is
useful only with an explicit exhaustion outcome and does not solve adversarial
concentration by itself.

## Activation and candidate pool control

Script: `tools/search-serving-screen/activation_pool_control.py`, same lab
HEAD, deterministic corpus 10,000, `K=20`, seed `20261224`. Receipt:
`D:/_repoz/agent-memory-cpp/research/handoff-2026-12-24/activation-pool.json`
(SHA-256 `9A1CB11C72956990040B7BBFE3C295E06A10C4418A376D3094DF1AD1F0F895AE`).

Recall against the exact combined vector+activation oracle:

| Candidate width | ordinary shortlist then activation | expanded combined shortlist | separate activation channel |
|---:|---:|---:|---:|
| 20 | 0.00 | 1.00 | 0.50 |
| 40 | 0.00 | 1.00 | 0.75 |
| 80 | 0.05 | 1.00 | 1.00 |
| 160 | 0.05 | 1.00 | 1.00 |
| 320 | 0.20 | 1.00 | 1.00 |

Architectural consequence: activation applied only after an ordinary vector
top-K can permanently lose high-activation candidates. A separate activation
channel or an expanded shortlist is required when activation participates in
the final rank. ACL, temporal validity, tombstones and source revision remain
hard admission gates; activation is not authority.

## Native PM1 boundary qualification

Corrected PM1 HEAD: `2df57e843cc2c7b2775f8c83ec7389107cca0123`.
The Python suite ran **32/32**. The native executable was rebuilt from the
research checkout and the four PM1 tests passed:

* `pm1_storage` — ordinary baseline;
* `pm1_conversation_boundary` — uncached boundary sweep at 1, 16, 32, 63,
  64, 65, 128, 256, 320, 341, 342, 384 and 512 messages;
* `pm1_cached_boundary` — the same boundary sweep with cache enabled;
* `pm1_stored_supports` — retained-support/reopen control.

At 65 messages the current stock behavior is an incomplete 64-message page
with `denied_publish=2`, `current=0`, `unavailable=1`; this reproduces the
known boundary behavior and does **not** prove that a developer fix removed it.
At 341 and 342 the same diagnostic remains incomplete; 512 reaches the bounded
page budget. The optional bundled MDBX example tests were not built and are not
counted as PM1 evidence.

## Historical lexical / activation handoff

PRs #516 → #517 → #528 are merged and located at merge commits
`2e706949918c5024260bef8e037f33b9ca92a746`,
`f04abe01b141ac9f90414290705d02ee217ca4c4` and
`3be74a266a9902eece012f049692384e2191adf9`. They establish, respectively,
the independent lexical protocol, its smoke runner and C++ tokenizer-parity
gate. Later commits pin BM25 statistics scope, Classic-IDF crossover, shared
policies, Unicode lookup and configured query/fusion controls. They are
research and bounded/opt-in evidence, not a universal production ranking.

`b41f2707` is the canonical DecayPolicy formula; `f2878dea` records AR0 replay
semantics. ACT-R, MVA-0, Value of Read and Task Closure remain research
contracts without a comparative receipt qualifying a production default.

## Handoff requirements

The development agent should receive these concrete constraints now:

1. filtered retrieval must expose incomplete/exhausted separately from empty;
2. access, temporal validity, tombstone and source-revision checks precede
   payload/count/explanation disclosure;
3. activation cannot compensate for a candidate pool that excluded the item;
4. lexical query analysis must keep tokenizer, statistics scope, phrase and
   fusion policy explicit and versioned;
5. no result above changes Product Search, production defaults or release.

Search Serving timing/relevance campaign, PM2 counter-corpora and full
activation-policy comparisons remain CONTINUE. Product Search, production
defaults and release remain HOLD.
