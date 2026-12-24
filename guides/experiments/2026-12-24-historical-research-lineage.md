# Historical research lineage: lexical and activation

This inventory is deliberately evidence-first. It records what was actually
merged and what remains a research result; it does not promote any experiment
to a production default.

## Lexical recovery

| Stage | Commit / PR | Recovered artifact | Boundary |
|---|---|---|---|
| Protocol | PR #516, `2e706949918c5024260bef8e037f33b9ca92a746` | independent lexical/sparse protocol and fixture contract | protocol only |
| Runner | PR #517, `f04abe01b141ac9f90414290705d02ee217ca4c4` | Python smoke runner and fixture | smoke evidence, not serving |
| Parity | PR #528, `3be74a266a9902eece012f049692384e2191adf9` | C++ tokenizer parity exporter and golden fixture | tokenizer parity, not relevance |
| BM25 scope | `f28b81ce`, `8d132a5c`, `52b770c0` | Classic-IDF crossover, shared policies, private Product path | bounded/opt-in; no default change |
| Current query path | `22f10bac`, `830c6450`, `7f7af2e1`, `c01a5b2a` | token analysis, configured fusion, phrase and cosine floors | reviewed implementation surfaces, not universal ranking |

The first three PRs are merged on `main`; their scripts and fixtures remain
available under `tools/lexical-research`. Later BM25 work explicitly separates
statistics scope, admission, and final disclosure. A tokenizer or valid citation
does not establish semantic entailment.

## Activation and policy recovery

* `b41f2707` canonicalizes the DecayPolicy formula and removes duplicate
  definitions. It is a roadmap/policy contract, not a measured production
  policy.
* `f2878dea` aligns AR0 completion and replay semantics. AR0 remains a
  bounded, search-local research route; it is not cross-query proof or an
  autonomous action mechanism.
* `guides/knowledge-activation-roadmap.md` and
  `guides/policies-roadmap.md` retain the current definitions for activation,
  decay, MVA-0 and Value-of-Read candidates. The present repository contains
  no independent comparative receipts that qualify ACT-R, MVA-0 or Value of
  Read as a serving default.

## Consequence for the next campaign

The historical chain is now reproducibly located, but not mathematically
replayed end-to-end. A new campaign must bind each result to a manifest,
candidate pool, ACL/revision state and a separate relevance judgement. It must
report activation/candidate-pool effects independently from lexical score,
teacher retention and semantic relevance.
