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
| R4-DE | Search | partial | recovered-frozen | superseded | - | R4-LIVE | Draft #830: [historical orders](https://github.com/LimiNode/agent-memory-cpp/blob/667332b91af89377fc5f02bd50b3436eb472f07e/guides/experiments/r4-routing-evidence-ledger.md), 152 DE-1M queries. Teacher Top-10 survival 0.992763 / 0.997368 at A=8192 / 16384. Frozen-only limitation at that revision. |
| R4-LIVE | Search | available | replayed | research | R4-DE | - | Draft #818: [original heads, K8 lineage and K1/FF32 replay](https://github.com/LimiNode/agent-memory-cpp/blob/4810a84fd74bb343675a3bff6172a0a02cb47a68/guides/experiments/r4-routing-evidence-ledger.md). #203 refit, three seeds, full DE-1M postings, both #410 orders and 152 teacher pools checked. Not a blind transfer or product latency. |
| R4-PREFIX | Search | available | replayed | research | - | - | Draft #829: [posting controls](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/r4-routing-evidence-ledger.md). A8192 FF16/32: 1471/1439 hits at hard 528 vs 1484/1504 at 1024. Same coarse sets, promoted long lists, not qrels. |
| MATCHED-FINAL | Search | available | replayed | research | - | - | Draft #829: [14 finalists and Pareto slices](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/codec-evaluation-report.md#which-profiles-survive-different-constraints). Matched DE shortlists, tail losses, model and incremental bytes. Not the PACKED-305 route or a managed serving benchmark. |
| OUTPUT-WINDOW | Search | available | replayed | research | - | - | Draft #851: [N and K](https://github.com/LimiNode/agent-memory-cpp/blob/e2abe76bf6365efb76df8b282de7b699fa85afd8/guides/experiments/2026-11-19-production-reranker-admission.md#minimum-admission-profile-20-december). 22 reverse-order cases per Windows compiler. Preserve linear admission for bounded returns; no automatic switch. |
| ADC-BOUND | Search | available | replayed | candidate | - | - | Draft #795: [model-bound scan](https://github.com/LimiNode/agent-memory-cpp/blob/beddc1994bff7733ce09a63b3f247ddeca181d89/guides/experiments/2026-12-12-thq-model-bound-scan.md). Bind transform and thresholds. Reject impossible output counts **before** reserve or access, unlike the #771 base. Profile match is not row provenance. |
| ADC-BYTE | Search | available | replayed | candidate | - | - | Draft #817 on ADC-BOUND: [384-D byte LUT](https://github.com/LimiNode/agent-memory-cpp/blob/34d39cb21973181edaa747281d8c526144afc5c7/guides/experiments/2026-09-21-thq-fastscan-v3.md). 96-byte ordinal rows, 98,304-byte table. Historical four-accumulator FP32 parity, not scalar FP64 equivalence or activation. |
| SERVING-SCREEN | Search | available | replayed | research | - | - | Draft #852: [RAM and managed reads](https://github.com/LimiNode/agent-memory-cpp/blob/ab877bb2e048fd1957a7fb0fec13f99fe5a302b4/guides/experiments/2026-12-20-search-serving.md). 16 DE sizes through 1M, 323 judged NFCorpus queries, 709 new DE topics (teacher only). Eligible-range and first-access controls, not host-RAM exhaustion, production latency or automatic thresholds. |
| R4-ARG | Search | partial | replayed | research | - | - | Draft #830: [fixed windows](https://github.com/LimiNode/agent-memory-cpp/blob/667332b91af89377fc5f02bd50b3436eb472f07e/guides/experiments/2026-12-15-r4-retention-drift.md), ArguAna, 1401 queries. Stage losses are not relevance loss; no retraining or independent holdout. |
| PACKED-305 | Search | partial | preserved | research | - | - | [Seven final scorers](2026-10-03-fresh-packed-quality-and-layouts.md), 305 DE-1M queries, 5000 IDs then THQ128. Here `modern_r4` is a surrogate. TQ1+PQ8 nDCG@10 0.656407, MRR over all 128 0.703905. |
| FINALIST-LAYOUT | Storage | partial | preserved | research | - | - | [Row vs segment](2026-10-04-mdbx-finalist-storage-bakeoff.md), four payloads, three processes, OS cache not flushed. 4096 **rows per segment**, not a database page size. |
| HISTORY-GAP | Search | unavailable | preserved | research | - | - | [September note](2026-09-06-flat-code-and-fp32-free-final-rerank.md): THQ full-scan v2 raw files marked `REFERENCED_NOT_AVAILABLE` in the manifest. Not a claim that no other copy exists. |
| STRICT-2048 | Storage | partial | preserved | research | - | - | [Strict fold](2026-12-01-current-optimization.receipt.json), formal-edit8, 2048 × 8, page 32, Windows, ten first pages, p95 206.4935 ms vs 100 ms. Historical provider, no cold OS-cache claim. |
| PROJECTION | Storage | partial | preserved | research | - | - | Draft #708: [checkpoint and materialization screen](https://github.com/LimiNode/agent-memory-cpp/blob/02d169a31a0bfdd86abfdefbd4615b37bb8465b4/guides/experiments/2026-11-24-conversation-durable-current-plan.md), same edit8 input. Strict reconstruction missed 100 ms. The faster materialized path checked fewer canonical rows and exceeded the write budget. |
| ROOT-LOCAL | Storage | partial | preserved | research | - | - | Draft #711: [root-local screen](https://github.com/LimiNode/agent-memory-cpp/blob/7b447a1436c7a3335a3c9f6f941c74b6d69d4bb4/guides/experiments/2026-11-24-conversation-durable-current-plan.md), 2048 × 8, synchronous write p95 failed. The receipt's page_size=32 is messages, not bytes. See ROOT-GUARD before reusing its checks. |
| ROOT-GUARD | Storage | partial | preserved | research | - | - | Draft #716: [generation check](https://github.com/LimiNode/agent-memory-cpp/blob/2a849c3b2f998af990caa789fad15e59b5382fba/guides/experiments/2026-12-06-root-local-corrective-guards.md) and one 32768-root latest scrub. Necessary order constraint, not proof of freshness or historical coverage. Does not replace #711 timings. |
| CURRENT-LAB | Storage | partial | preserved | research | - | - | Draft #847: [full-path harness](https://github.com/LimiNode/agent-memory-cpp/blob/f05683c8d5cff05113c3095839d1af6bff616752/tools/conversation-qualification/FULL_PATH.md), 2048 × 8 and 32768 roots. Trial hashes in the note; no raw runs here. HOLD, not a replacement for strict history. |

## What the labels leave out

For **R4-DE**, the [#407 fine loop](https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/neuroute_r4_k1_coarse_refine.cpp)
(tree `43ae2c3b7092ffa8e51083894e2aba4a4df9a785`) evaluates up to **32**
representatives. The mean uses at most 16. The [#410 orders](2026-09-15-r4-k1-seed-pareto.receipt.json)
do not establish a K16 maximum or the older K8 lineage. The recovered
A=8192 file has 760,000 IDs (5000/query); whole last postings add 2082
occurrences, no extra teacher hits in this fixture. Representative lists
cannot reconstruct missing full memberships. **R4-LIVE** uses recovered
training data and full layouts instead. Its [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/4810a84fd74bb343675a3bff6172a0a02cb47a68/guides/experiments/r4-live-replay.receipt.json)
and [archive and ADC boundaries](https://github.com/LimiNode/agent-memory-cpp/blob/4810a84fd74bb343675a3bff6172a0a02cb47a68/guides/experiments/2026-12-18-search-continuity-audit.md)
identify the offline copies and frozen arithmetic heads. Submission for
review is not an approval. For **MATCHED-FINAL** see the [pool pins](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/r4-matched-pools.receipt.json);
the reranker record links both input digests and the measured runner revision.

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
- R4-LIVE: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/4810a84fd74bb343675a3bff6172a0a02cb47a68/guides/experiments/r4-live-replay.receipt.json)
  tree `3005c350a24a68431ef25c0c4de4555682d313d0`; SHA-256 `74552b77e7a29bd9ec60da1c41d7acfa7d191fe52363592f81e2123281b73d8b`.
- R4-PREFIX: [note](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/r4-routing-evidence-ledger.md)
  tree `59dbe2a65cea5f7b856034c13b2442306175a672`; SHA-256 `42dad94ea2ae75f90653af333da1dfef58c3d3779c1e9af298807beab6b9ce16`.
- MATCHED-FINAL: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/a45bb1188162a08e8cc2888652cef2eb403f6626/guides/experiments/r4-matched-pools.receipt.json)
  tree `59dbe2a65cea5f7b856034c13b2442306175a672`; SHA-256 `5501cb42603e5f6a7ed95da8823cd0d193f86f912a258024bdeb59f2ea5a37d0`.
- OUTPUT-WINDOW: [note](https://github.com/LimiNode/agent-memory-cpp/blob/e2abe76bf6365efb76df8b282de7b699fa85afd8/guides/experiments/2026-11-19-production-reranker-admission.md)
  tree `35fe1f3c28d3ac1c36671d9712a38f8e5723c9b5`; SHA-256 `88c0f35453f2c4b6d03de7d5b89890c3027ea2f19d094810e95ba5cb41d15bc0`.
- ADC-BOUND: [note](https://github.com/LimiNode/agent-memory-cpp/blob/beddc1994bff7733ce09a63b3f247ddeca181d89/guides/experiments/2026-12-12-thq-model-bound-scan.md)
  tree `f2ea6a1f1c413e9d529eae9963765b42b4d6bc72`; SHA-256 `70c7c1052a90e20be8bca621c70d3f1843019fa2703a70f96b32af21049ab0d2`.
- ADC-BYTE: [note](https://github.com/LimiNode/agent-memory-cpp/blob/34d39cb21973181edaa747281d8c526144afc5c7/guides/experiments/2026-09-21-thq-fastscan-v3.md)
  tree `74c8cd33633f332f39c9e975d84ae55c23d4b0fc`; SHA-256 `6bc01c174e0e189692923775a4b7d997311ac9cc69c69c72e47b131ce93c87c7`.
- SERVING-SCREEN: [receipt](https://github.com/LimiNode/agent-memory-cpp/blob/ab877bb2e048fd1957a7fb0fec13f99fe5a302b4/guides/experiments/2026-12-20-search-serving.manifest.json)
  tree `7e335ab497836ce93089df3feff25671def4abf3`; SHA-256 `a268f9ead1d1e0792fa37e1c46f7863681c5e4260d0c87aef6afc7d54d255e94`.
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
