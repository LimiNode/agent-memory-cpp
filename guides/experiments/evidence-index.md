# Evidence index: what can be reused?

This is a route into the records, not another benchmark report. Start with
the **question**, follow any correction, then check the exact inputs and
limits before comparing numbers. The [coverage audit](../retrieval-roadmap-coverage.md)
remains the implementation authority. No row below authorizes production use.

- **Search** owns the [routing ledger](r4-routing-evidence-ledger.md),
  [serving profiles](2026-10-02-serving-mode-bakeoff.md) and
  [codec evaluation](codec-evaluation-report.md). The
  [compatibility audit](pre-release-ann-r4-compatibility-audit.md) and
  [research timeline](research-timeline.md) explain older decisions.
- **Storage** owns [Current](2026-11-24-conversation-durable-current-plan.md),
  [MDBX persistence](2026-10-04-mdbx-finalist-storage-bakeoff.md) and
  [recovery evidence](2026-10-13-historical-research-preservation.md).
  The [preservation manifest](2026-10-13-historical-research-preservation-manifest.json)
  records references even when the corresponding artifacts are unavailable.

The [experiment guide](README.md) is bound to an older snapshot by the
[PCA12 preservation check](../../tools/validate-pca12-residual-preservation.py).
Its September protocol is not a statement of today's active work.
When a result changes a decision, update this index and the owning note
in the same review. Record the inputs, runner and evidence revisions
separately when they differ. Link both ends of a correction and state
what remains open. Keep raw archives and private inputs out of the index.

## Decisions and corrections

The three status columns are independent. **Raw** describes access to
the underlying inputs and measurements, not merely a readable summary
(`available`, `partial`, `unavailable`). **Check** describes the work
actually done: `preserved` (record only), `recovered-frozen` (checked
retained material), `replayed` (executed a named stage on fixed inputs),
or `fully-reproduced` (rebuilt and ran the entire stated experiment).
**Use** is `research`, `candidate`, `qualified` for an explicitly reviewed
scope, or `superseded`. Neither replay nor merge implies qualification.
Draft means the cited snapshot was under review, not a moving status feed.

| Claim | Owner | Raw | Check | Use | Supersedes | Superseded by | Question, parameters and limit |
| --- | --- | --- | --- | --- | --- | --- | --- |
| ORACLE-INITIAL | Search | partial | preserved | superseded | - | ORACLE-CORRECTED | [September control](2026-09-12-semantic-k8-r4-spann-oracle.md): Euclidean training with raw dot probes; **not** cosine K-means. |
| ORACLE-CORRECTED | Search | partial | preserved | research | ORACLE-INITIAL | - | [Corrected oracle](2026-09-12-semantic-k8-r4-spann-oracle-corrected.md): DE-1M, 152 queries, K=512, fixed nprobe, seed 20260912. Matched Euclidean vs normalized control, not a K8 implementation or hard budget. |
| R4-DE | Search | partial | recovered-frozen | research | - | - | Draft #830: [historical orders](https://github.com/LimiNode/agent-memory-cpp/blob/667332b91af89377fc5f02bd50b3436eb472f07e/guides/experiments/r4-routing-evidence-ledger.md), 152 DE-1M queries. Teacher Top-10 survival 0.992763 / 0.997368 at A=8192 / 16384. Full live route not recovered. |
| R4-ARG | Search | partial | replayed | research | - | - | Draft #830: [fixed windows](https://github.com/LimiNode/agent-memory-cpp/blob/667332b91af89377fc5f02bd50b3436eb472f07e/guides/experiments/2026-12-15-r4-retention-drift.md), ArguAna, 1401 queries. Stage losses are not relevance loss; no retraining or independent holdout. |
| PACKED-305 | Search | partial | preserved | research | - | - | [Seven final scorers](2026-10-03-fresh-packed-quality-and-layouts.md), 305 DE-1M queries, 5000 IDs then THQ128. Here `modern_r4` is a surrogate. TQ1+PQ8 nDCG@10 0.656407, MRR over all 128 0.703905. |
| FINALIST-LAYOUT | Storage | partial | preserved | research | - | - | [Row vs segment](2026-10-04-mdbx-finalist-storage-bakeoff.md), four payloads, three processes, OS cache not flushed. 4096 **rows per segment**, not a database page size. |
| HISTORY-GAP | Search | unavailable | preserved | research | - | - | [September note](2026-09-06-flat-code-and-fp32-free-final-rerank.md): THQ full-scan v2 raw files marked `REFERENCED_NOT_AVAILABLE` in the manifest. Not a claim that no other copy exists. |
| STRICT-2048 | Storage | partial | preserved | research | - | - | [Strict fold](2026-12-01-current-optimization.receipt.json), formal-edit8, 2048 × 8, page 32, Windows, ten first pages, p95 206.4935 ms vs 100 ms. Historical provider, no cold OS-cache claim. |
| PROJECTION | Storage | partial | preserved | research | - | - | Draft #708: [checkpoint and materialization screen](https://github.com/LimiNode/agent-memory-cpp/blob/02d169a31a0bfdd86abfdefbd4615b37bb8465b4/guides/experiments/2026-11-24-conversation-durable-current-plan.md), same edit8 input. Strict reconstruction missed 100 ms. The faster materialized path checked fewer canonical rows and exceeded the write budget. |
| ROOT-LOCAL | Storage | partial | preserved | research | - | - | Draft #711: [root-local screen](https://github.com/LimiNode/agent-memory-cpp/blob/7b447a1436c7a3335a3c9f6f941c74b6d69d4bb4/guides/experiments/2026-11-24-conversation-durable-current-plan.md), 2048 × 8, synchronous write p95 failed. The receipt's page_size=32 is messages, not bytes. See ROOT-GUARD before reusing its checks. |
| ROOT-GUARD | Storage | partial | preserved | research | - | - | Draft #716: [generation check](https://github.com/LimiNode/agent-memory-cpp/blob/2a849c3b2f998af990caa789fad15e59b5382fba/guides/experiments/2026-12-06-root-local-corrective-guards.md) and one 32768-root latest scrub. Necessary order constraint, not proof of freshness or historical coverage. Does not replace #711 timings. |
| CURRENT-LAB | Storage | partial | preserved | research | - | - | Draft #847: [full-path harness](https://github.com/LimiNode/agent-memory-cpp/blob/f05683c8d5cff05113c3095839d1af6bff616752/tools/conversation-qualification/FULL_PATH.md), 2048 × 8 and 32768 roots. Trial hashes in the note; no raw runs here. HOLD, not a replacement for strict history. |
| ATTR-PILOT | Knowledge | partial | replayed | superseded | - | ATTR-FIX, ATTR-MODEL | [Original synthetic pilot](https://github.com/LimiNode/agent-memory-cpp/blob/d5bfc3a3f1df8441411d8dbb75fc2ba1b8b7dfa4/guides/experiments/2026-12-22-attribution.md#advisory-model-control), patch tree `0a8f8103`. Preserve the 96 answers; do not infer a letter or position effect from this confounded pair. |
| ATTR-FIX | Knowledge | partial | replayed | research | ATTR-PILOT | - | Draft #862: [lab corrections](https://github.com/LimiNode/agent-memory-cpp/blob/d5bfc3a3f1df8441411d8dbb75fc2ba1b8b7dfa4/guides/experiments/2026-12-22-attribution.md#correction-and-decision-2026-12-23), ambiguous legacy input refused in both orders, accepted default survives proposal withdrawal, both link changes recorded. C++ must accept *both* distinct typed addresses. |
| ATTR-MODEL | Knowledge | partial | replayed | research | ATTR-PILOT | - | [Local controls](https://github.com/LimiNode/agent-memory-cpp/blob/d5bfc3a3f1df8441411d8dbb75fc2ba1b8b7dfa4/guides/experiments/2026-12-23-decision-controls.md), 24 diagnostic + 24 new stories. Prompt change alone: 19/48 choices; schema alone: 0/48 in matched controls. Repetitions are not new stories. No automatic attribution. |
| REV-INITIAL | Knowledge | partial | replayed | superseded | - | REV-PROOF | [Initial native profile](https://github.com/LimiNode/agent-memory-cpp/blob/d5bfc3a3f1df8441411d8dbb75fc2ba1b8b7dfa4/guides/experiments/2026-12-23-revision-native.md#versions-and-controls), measured tree `34c63d05`. ID agreement did not establish proof equality. Do not transfer 8,192-message timings to the corrected implementation. |
| REV-PROOF | Knowledge | partial | replayed | superseded | REV-INITIAL | REV-HISTORY | [Installed C++17 profile](https://github.com/LimiNode/agent-memory-cpp/blob/d5bfc3a3f1df8441411d8dbb75fc2ba1b8b7dfa4/guides/experiments/2026-12-23-revision-native.md), Draft #861, tree `b989917f`. Check the complete authorized path, proof depth and system transitions. Warm reads are not open time; guest advice does not evict host caches. Not Conversation Current. |
| REV-HISTORY | Knowledge | partial | replayed | superseded | REV-PROOF | REV-SCOPE | Draft #864: [lost historical support](https://github.com/LimiNode/agent-memory-cpp/blob/4136ba7826ce37355d8099bc6e43efc1384954d2/guides/experiments/2026-12-23-revision-native.md#lost-historical-support), tree `46bda5c6`. A disputed answer must not become affirmative because one historical premise or a rival was trimmed. A sufficient independent proof remains usable. No 8,192-message timing on this tree. |
| REV-SCOPE | Knowledge | partial | replayed | candidate | REV-HISTORY | - | Draft #864: [role scope and paired lookup](https://github.com/LimiNode/agent-memory-cpp/blob/0a8c16ee004939cb4ec391af36d285f5903f19d5/guides/experiments/2026-12-23-revision-native.md#scope-of-a-missing-premise), tree `029973bc`. Missing proof for one role must not block unrelated answers. New 8,192-message series on this tree. Current postings won all 480 pairs; scans sometimes beat transient historical postings. No general routing threshold. |

## What the labels leave out

For **R4-DE**, the [#407 fine loop](https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/neuroute_r4_k1_coarse_refine.cpp)
(tree `43ae2c3b7092ffa8e51083894e2aba4a4df9a785`) evaluates up to **32**
representatives. The mean uses at most 16. The [#410 orders](2026-09-15-r4-k1-seed-pareto.receipt.json)
do not establish a K16 maximum or the older K8 lineage. The recovered
A=8192 file has 760,000 IDs (5000/query); whole last postings add 2082
occurrences, no extra teacher hits in this fixture. Representative lists
cannot reconstruct missing full memberships.

For **R4-ARG**, width 8, three seeds, 64 cells per seed, whole postings
to a target of 512 unique IDs yielded 739,707 IDs across queries.
[First loss](https://github.com/LimiNode/agent-memory-cpp/blob/667332b91af89377fc5f02bd50b3436eb472f07e/guides/experiments/2026-12-18-r4-selection.md)
out of 14,010 teacher slots: 292 coarse + 595 selection, 1 THQ128,
1312 reconstructed TQ1+PQ8 cosine, 11,810 retained. The linked fixed-window
note reports nDCG@10 0.390467 vs 0.389358 on the same shortlist. This
does not establish equivalence, per-query tails or results for other codecs.
The later hard cap of 512 is a different experiment. Corpus, topology and
budget differ from R4-DE; the effect of any one change is unidentified.

For **STRICT-2048** the receipt names the [measured source](https://github.com/LimiNode/agent-memory-cpp/blob/afdd08f35aedf2802d5315b6dff802e408bf13cf/src/agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.cpp)
(tree `fc9e376d1082efb9043f5d4b48b0b2f0345c68c3`).
For **PROJECTION** the [experimental code](https://github.com/LimiNode/agent-memory-cpp/blob/b19b80ec7cf60d9faf42d54cb9d104a38e3b6757/tools/conversation-qualification/current_projection_experiment.ipp)
(tree `9e2189567e1e53739d0b64bb7fccc5092cad992d`) differs from the runner commit.
For **ROOT-LOCAL** the [measured implementation](https://github.com/LimiNode/agent-memory-cpp/blob/632333676039af0f8a1e0a5139ebcf19ca5f6f52/src/agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.cpp)
(tree `5c4504e812e78cb6e5187decc7c1e31127fac755`) precedes ROOT-GUARD.
For **CURRENT-LAB** use the cited research tools and their
[separate base](https://github.com/LimiNode/agent-memory-cpp/blob/906923e8870083828b3739e4f6640633530f7d3e/src/agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.cpp)
(tree `78debe120717c6d8cbcd803847eb628dc9420b9a`).
Opening, the first page, warm reuse and strict historical verification
answer different questions. Do not compare latency without the read budget,
provider, cache conditions and integrity contract.

**Geometry matters.** FINALIST-LAYOUT reports `mdbx_page_size=256` in
all 40 rows. The [earlier model](2026-10-03-finalist-layout-model.result.json)
assumed 4096 bytes; it did not measure that database. STRICT-2048 (the six
`formal-edit8*` cases), PROJECTION and ROOT-LOCAL share a source fixture:
SHA-256 `c35223ea03040163f551497f8f570c4b8aac21e0018b737aa658dd08edc10807`.
The [page counter](https://github.com/LimiNode/agent-memory-cpp/blob/632333676039af0f8a1e0a5139ebcf19ca5f6f52/tools/conversation-qualification/canonical_fingerprint.cpp)
sums whole pages times `ms_psize`. The two Draft receipts give 34,686,720
canonical live bytes: divisible by 256 but not 512. Of the supported powers
of two (256 to 65536), only **256 bytes** fits. Do not infer this for
another database from the workload name, file length or result page size.

## Immutable records

Each link pins the **evidence** commit. The tree is the root tree of that
commit, not an inferred build ID. SHA-256 covers the linked Git blob bytes
before checkout conversion, not the underlying dataset. A reference records
a gap; do not invent a hash for a missing receipt. A note hash identifies
only the note. For historical rows without an independently identified build,
use the linked snapshot for inspection, not as proof of the executable.

- ORACLE-INITIAL: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/5b75209e65b71196bffbeee0fc1ca474fda344fb/guides/experiments/2026-09-12-semantic-k8-r4-spann-oracle-result.json)
  tree `fc4bf1c5cb52d64411849bd558ed1146e6f79d08`; SHA-256 `aaa5c4e73a72e84541cf9ceabf6b019e0567efc5ec5a5a0eb07eb9579e275ee9`.
- ORACLE-CORRECTED: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/6cf680669a771f596db083afaede75b77da528a9/guides/experiments/2026-09-12-semantic-k8-r4-spann-oracle-corrected-result.json)
  tree `5bb6e78cf55ac78a3a42a2157540dc4b43d6d14b`; SHA-256 `562a6ca9404c563f3387bd6c631a35213aae5051927e4f29c1dfef2b59d3cf78`.
- PACKED-305: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/a49014f1a38c774940bd95f08c40074ee6ec026a/guides/experiments/2026-10-03-fresh-packed-quality.result.json)
  tree `f1e7d92f58078eac327b44e4aad478bdf748d7af`; SHA-256 `597e7b93a567608e13902e6d54e4cc0a92de8d769b2eb30b0ce19ffeb550ebdd`.
- FINALIST-LAYOUT: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/6b00ae611251631f371f0bfa81d2ac49934d1239/guides/experiments/2026-10-04-mdbx-finalist-storage-bakeoff.summary.json)
  tree `f340ef7d0a9d464a028bdbf7ee9c800d71c59437`; SHA-256 `9bce7146ebcb4211c5647d513ccd2503d806a30fe38cee24aeb196fb0568a350`.
- HISTORY-GAP: [reference](https://github.com/LimiNode/agent-memory-cpp/blob/60cbb17a44a6c4749abf425c35a25682857229a6/guides/experiments/2026-10-13-historical-research-preservation-manifest.json)
  tree `1315627d2b3f105c6906d9cbe825bffcc8665516`; no receipt.
- STRICT-2048: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/738f740f4769a85f734be4fcf04273b444fbc8bc/guides/experiments/2026-12-01-current-optimization.receipt.json)
  tree `f9d20bd254cd56e2149e5ebe0623b050badb4eea`; SHA-256 `a5dced43249cfbc8d86278dfe1e9eb9ce88b144d3d56ff9b13a4e21919593734`.
- R4-DE: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/667332b91af89377fc5f02bd50b3436eb472f07e/guides/experiments/r4-historical-recovery.receipt.json)
  tree `4b06a7f0c656917949cb5c9eca5d688722ecc8bd`; SHA-256 `096dc049839b3dbe5c0e61630915fadaeec0fb1b959a8d40270fb9af1a2666a3`.
- R4-ARG: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/667332b91af89377fc5f02bd50b3436eb472f07e/guides/experiments/r4-frozen-stage.receipt.json)
  tree `4b06a7f0c656917949cb5c9eca5d688722ecc8bd`; SHA-256 `9d442ee7666c3d48fd0a08b7b4f1a1345f86eac6de8a036f944455023037d7f8`.
- CURRENT-LAB: [note](https://github.com/LimiNode/agent-memory-cpp/blob/f05683c8d5cff05113c3095839d1af6bff616752/guides/experiments/2026-11-24-conversation-durable-current-plan.md)
  tree `80fb366dcb4b6f90a538875f3bce512de8fd43ac`; SHA-256 `74c2f5bf8f3de85a49c768355cc71aa117310d8ef36b60eac77c5fd6113f2651`.
- PROJECTION: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/02d169a31a0bfdd86abfdefbd4615b37bb8465b4/guides/experiments/2026-12-02-current-projection.receipt.json)
  tree `a327ba19e5f968baffc040f102a9da988a2226bb`; SHA-256 `251b57128eeab92b366ddd3780c8e82e7581e603b4f67ac1f154e33c20ae63e7`.
- ROOT-LOCAL: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/7b447a1436c7a3335a3c9f6f941c74b6d69d4bb4/guides/experiments/2026-12-06-current-root-local.receipt.json)
  tree `10a813aeccff30724f9756a247fc6bd0260e5eb0`; SHA-256 `d3326ce73e5f3b5c32544fe41a4a2de0e0ebe71bdaabac80ef4cb2432cd6b0f5`.
- ROOT-GUARD: [note](https://github.com/LimiNode/agent-memory-cpp/blob/2a849c3b2f998af990caa789fad15e59b5382fba/guides/experiments/2026-12-06-root-local-corrective-guards.md)
  tree `23bdcdedabd04d003652516f9b7986a3d15ee199`; SHA-256 `a58813399db98b2b7d691fb4b2a4ba6aa462ee590d6fd71dacc1f554833e1152`.
- ATTR-PILOT, ATTR-FIX, ATTR-MODEL: [control receipt](https://github.com/LimiNode/agent-memory-cpp/blob/d5bfc3a3f1df8441411d8dbb75fc2ba1b8b7dfa4/guides/experiments/2026-12-23-attribution-controls-v1.receipt.json)
  tree `79922ecf3b55b7782a83d59071bf62cccc3feca6`; SHA-256 `1019bc68926926fe367fa4440d00b138e2b9d4d4de3d4bb45c289129a5f2dfee`.
  The receipt binds the original patch, corrected runner and synthetic transcripts,
  not historical model weights or all of the earlier performance data.
- REV-INITIAL, REV-PROOF: [native receipt](https://github.com/LimiNode/agent-memory-cpp/blob/d5bfc3a3f1df8441411d8dbb75fc2ba1b8b7dfa4/guides/experiments/2026-12-23-revision-native-v1.receipt.json)
  tree `79922ecf3b55b7782a83d59071bf62cccc3feca6`; SHA-256 `a240ed2e80e6915f4eb2e62f2059b39248c57f9b42754ef65e3bd2f931dec156`.
  The measurement arms identify separate library trees. The first-write and
  shared-edge controls are on `eb468c0e`, not the later proof-boundary fix.
- REV-HISTORY: [history receipt](https://github.com/LimiNode/agent-memory-cpp/blob/4136ba7826ce37355d8099bc6e43efc1384954d2/guides/experiments/2026-12-23-revision-history-v1.receipt.json)
  tree `c91db14bfd895c3944e6b189a5abd18e9288a44d`; SHA-256 `5d290e1f9c1cc71bb54f040c6b692f0f6bea8880d1f049fd0255ffbdfe735fe2`.
  The external C++17 case failed before the change, then passed against both
  installed profiles. The separate graph oracle did not cover retention gaps.
- REV-SCOPE: [scope receipt](https://github.com/LimiNode/agent-memory-cpp/blob/0a8c16ee004939cb4ec391af36d285f5903f19d5/guides/experiments/2026-12-23-revision-scope-v1.receipt.json)
  tree `a512d427b758bc60d9a7407fcf0c586278f5bfc8`; SHA-256 `6211f81073e0fa282453e9d3122db8a022a7509892694e66271534af1f3bde5f`.
  The measured library and both current and old-cut controls use `029973bc`.
  The isolated B2a profile was checked for behavior, not timed in this series.
