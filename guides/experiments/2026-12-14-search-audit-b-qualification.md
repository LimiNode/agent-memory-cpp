# Search implementation audit: qualification register

This register records what was demonstrated for the search findings in
[Audit B at `ab55a79d`](https://github.com/LimiNode/agent-memory-cpp/blob/ab55a79d39c3c92d1b4709c93db06b50cd25d553/guides/audits/2026-12-11-implementation-b/search/search.md).
Component conformance is not evidence of full-route speed, retrieval quality,
or release eligibility.

| Finding | Tested component and discriminating control | Remaining work |
| --- | --- | --- |
| CODE-006 | [#788](https://github.com/LimiNode/agent-memory-cpp/pull/788) `c336cb42`: form the row segment in place or move its disposable owner. On the Windows GNU allocation probe, the copy took one allocation request for 122,880 bytes; the move took none. The six-test GNU MDBX suite on `8caffe3f` covered the segment codec, segmented readers/writers and composition with the other storage controls. | Independent promotion; no whole-writer speed claim. |
| CODE-301 | [#735](https://github.com/LimiNode/agent-memory-cpp/pull/735) `7e8c46a0`: the unchanged audit reproducer passed all six TF/BM25 cases after erase/reopen and failed four cases on the old adapter. The test rejected an unconditional skip that hides active postings with missing statistics. | Integration on the current base; [CI](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48995656824) and [Packaging](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48995656766) are evidence for the prior head. |
| CODE-302 | [#793](https://github.com/LimiNode/agent-memory-cpp/pull/793) `54b7653d` over [#769](https://github.com/LimiNode/agent-memory-cpp/pull/769): compensated binary64 dot retains 1 versus 0.5 in the audit cancellation case. The actually selected GNU Scalar/SSE2/AVX2 and MSVC Scalar/SSE2 legacy paths return 0 for the first score. GNU and MSVC 3/3 on the unchanged scorer/test blobs at `48a53225`. | Does not change the legacy policy or qualify a product generation. |
| CODE-303 | [#790](https://github.com/LimiNode/agent-memory-cpp/pull/790) `3b476f6d`: integer difference and binary64 `log1p` retain positive IDF at `N=df=8388608`. Old arithmetic fails the new control. GNU 3/3; an additional strict B0/B1 component test (1/1 on `8d1b63d3`) retained ranking, scores and bindings. | Not a new matched full-route benchmark. |
| CODE-304 | [#792](https://github.com/LimiNode/agent-memory-cpp/pull/792) `c43dea91`: validate dictionary order and use binary lookup. GNU 2/2; late-term comparisons dropped from 8,388,608 to 30,719 (45.479 to 7.979 ms median on the audit probe). Early-term comparisons rose from 2,048 to 32,767 (7.126 to 7.921 ms); C++ allocation count and publication sequence were unchanged. | Full write replay remains. |
| CODE-305 | [#787](https://github.com/LimiNode/agent-memory-cpp/pull/787) `42bb3e98`: reuse the canonical completion evidence in the same transaction, retain at most K owning hits after admission, and preserve v1 bytes. GNU MDBX 1/1, independent persisted checksum and reversed cutoff-tie controls. | Prior append scan remains. The paired smoke used 64 imported units at 384 dimensions, two batches of 32 and 16 samples per variant; completion medians 4.99/4.35 ms with an approximately 49 ms new outlier do not establish a speedup. |
| CODE-306 | [#771](https://github.com/LimiNode/agent-memory-cpp/pull/771) `5ab8c76b`: packed `e4 02` mixed-coordinate oracle gives 10, both fixed-coordinate/lookup mutants were rejected; a second heterogeneous case gives 37. [#795](https://github.com/LimiNode/agent-memory-cpp/pull/795) `ac222dae` binds thresholds and transform identity to the prepared query. | Repeat original rejecting mutants on the final composed tree; no trained-profile or throughput claim. |
| CODE-307 | [#786](https://github.com/LimiNode/agent-memory-cpp/pull/786) `f7888257`: identical rows rank differently for tile 1 versus the singleton tail at tile 16,384 under the historical BLAS policy. The explicit binary64 row-pairwise reduction gave IDs `[0,1]` and bits `[1031990564,1031990564]` at sizes 1, 8 and 16,384. | Diagnostic only; select and qualify the numerical policy on matched inputs before changing behavior. |

## Integration boundary

[#692](https://github.com/LimiNode/agent-memory-cpp/pull/692) and
[#721](https://github.com/LimiNode/agent-memory-cpp/pull/721) were merged normally
as `36775d55` and `5febb349`. Post-merge CI/Packaging passed for
[#692 CI](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48994759632),
[#692 Packaging](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48994759709),
[#721 CI](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48995527125) and
[#721 Packaging](https://github.com/LimiNode/agent-memory-cpp/actions/runs/48995527106).
They specify the product read and trusted-host authority contracts; they do not
enable Product BM25. The functional Product BM25 control
[#796](https://github.com/LimiNode/agent-memory-cpp/pull/796) `24411d84` is an
integration-only draft. A public installed and physically relocated C++17
consumer passed there; the measured query repetitions do not characterize
population scaling or compare full-route B0 and B1.

## Follow-up controls on 2026-12-14

- [#806](https://github.com/LimiNode/agent-memory-cpp/pull/806) `dd6870f4`
  replays the original CODE-306 Audit B mixed-coordinate case against
  #795 `ac222dae` with unchanged scorer source. GNU and MSVC focused
  direct-link controls accepted the regular scorer and rejected both
  fixed-coordinate and fixed-LUT mutants (wrong scores 22 and 5 versus
  expected 10). [Receipt](https://github.com/LimiNode/agent-memory-cpp/blob/68f4a4b9fb6f171dffa9c0ce0e12e124febff980/guides/audits/2026-12-11-implementation-b/search/adc_check.txt)
  SHA-256: `54dad38e5d2ebfd290c62085eac318a2efddb38d98b95acfa4264091616b9342`.
  The tightened wrappers were rerun on the same scorer/test blobs after
  restacking; they require both control executables to reject the mutant
  with exit 1, not merely a failed compile or crash. This is focused
  mutation evidence, not a full CTest or quality pass.
- [#786](https://github.com/LimiNode/agent-memory-cpp/pull/786) `d1adf91b`
  now exposes `binary64-row-pairwise-v1` as an explicit research document
  rerank policy. The 16,385-row counterexample returns candidate 16384 under
  the legacy policy and candidate 0 under the fixed policy. Three tile sizes
  return identical fixed-policy `[0, 1]` and FP32 score bits. The FAISS CLI
  smoke confirmed explicit legacy and default candidate files and manifests
  were byte-identical; the opt-in manifest names the selected policy. This
  does not qualify training, centroid scoring, posting assignment or quality.
- [#796](https://github.com/LimiNode/agent-memory-cpp/pull/796) `5fc99b0c`
  shares cumulative metadata bytes across admission, repeated manifest
  reads, canonical census and CAS source planning. Lexical work and CAS
  payload bytes have separately named ceilings. GNU and MSVC each passed
  seven focused tests, including exact allowance and one-byte refusal with
  no hits. The local matched B0/B1 full-facade probe reproduced IDs, scores,
  bindings and exact source bytes for five queries at each of 8 and 12 pinned
  documents. At 16 documents both arms refused the common query under the
  candidate ceiling, not the census or metadata ceiling. Repeats and phase
  probes are local characterization, not independent samples or quality and
  release qualification; the combined preflight remains non-mergeable by policy.
- [#808](https://github.com/LimiNode/agent-memory-cpp/pull/808) `66471e97`
  carries the scoped Product BM25 changes over only the named bounded read,
  admission and CAS dependencies. The composed GNU MDBX tests passed 6/6,
  and the C++17 installed consumer passed 1/1 after physical relocation.
  Those local runs used `2780d7ee`; the successor changes only Packaging
  exit-code checks to preserve the original failure diagnostic.
  The older combined reference stays open as evidence; the #808 base is
  not a branch to merge into main.
- [#805](https://github.com/LimiNode/agent-memory-cpp/pull/805) `a6357993`
  checks compact generation lifecycle (GNU/MSVC 1/1 each). It rejects
  stale activation, uncommitted reads and corrupt requested blocks, but
  does not implement typed source admission or persistent search.
- [#807](https://github.com/LimiNode/agent-memory-cpp/pull/807) `92b2f284`
  builds and queries a test-local non-learned K1/K16-max INT8 generation
  over 5,184 synthetic documents (GNU/MSVC 3/3 each). The soft target
  5,000 produces 5,022 unique rows after 10,206 membership visits; separate
  one-short caps refuse without results. This qualifies native route and
  budget controls, not historical learned R0 or quality.
- The [#794](https://github.com/LimiNode/agent-memory-cpp/pull/794) follow-up
  held historical supplied candidate IDs, row mapping and the final scalar
  INT8 scorer fixed. All four THQ shortlist sizes (64/128/256/512) retained
  80/80 direct INT8 leaders across eight previously exposed queries. Common
  final scores matched bitwise, keep-all matched the direct arm and eight
  corruption controls refused. GNU/MSVC each measured 144 local samples
  over the same 40,085 candidate occurrences. THQ adds 25% code payload
  relative to the 384-byte INT8 control (excluding keys, metadata and
  sidecars). These runs do not establish live-route or held-out qrels quality,
  production SIMD performance, resident memory or persisted layout cost.

## Retained raw evidence

The files below are relative to the primary checkout's
`.artifacts/evidence/2026-12-12-search-auditb/`. They were preserved on relocation
and are outside Git. Their historical receipt paths and timing inputs are not
rewritten.

| File | SHA-256 |
| --- | --- |
| `exact-completion-smoke.cpp` | `78c7e4bb38203b8d34daf9ebcd160f1a47fc7d1b9e2d9591388875b7d71ed947` |
| `exact-completion-smoke.csv` | `a33ba2c4a1d905e36009d28d345905e92de0b412fd7cd85568a99cfd47a3b708` |
| `product-package-evidence/full-facade-concurrent-smoke.csv` | `21d86d7607e1415548db78d2879d46e9c3b07f00d794f62cddb1f847d83b74f3` |
| `product-package-evidence/full-facade-no-compiler-visible.csv` | `fa3eb96642621e375849ed6e3be6c38ba775e59801bb9d5873c9d78c4f80d364` |
| `full-facade-host-opened-smoke.csv` | `a50ce50b5f3be00bf8964a48c6a56ae98250d84941462eb2936a28b41de2d0c4` |
| `flat-v2-results-v2/receipt.json` | `d7a82350cf2e0c6a7925a22cd5a2e760a5c480b9901e0e73cc9a565a86038c82` |
| `raw/code307-opt-in-replay.json` | `55718d20c14070545689617390130045ffb295010a87b999455991065b860686` |
| `raw/code307-cli-default.json`, `raw/code307-cli-explicit-legacy.json` | `a3c6969867906fc41c8687c567dfb117a15bd13e540045029991a6b3bb2e61a6` |
| `raw/code307-cli-fixed.json` | `9776eb9eda4fe8819e80f94e8441d344922c04ef6134299f490bb77615068b89` |

Matched product receipts live under `.artifacts/kb0-bm25-matched-5fc99b0c/`
with raw CSVs and runnable probe source:

| Receipt | SHA-256 |
| --- | --- |
| `scale-08/receipt.json` | `0c31e89d11804f4c4e5748551625e380c724d91c8aeeb0b1a7648809fb887c32` |
| `scale-12/receipt.json` | `b6b7fa1242c1a86695728d7183ac0c5194c411c30f314ea534c4f39f639227ce` |
| `scale-16/receipt.json` | `e0db93eef5786bda3cf12cc3dfc4fb6583459ed7c6ba7898d5921d13b9ccbdad` |
| `profile-08/receipt.json` | `5a20bded44e838b82f0694255dfa5ea60c10c4a3b2007ecf36c9947a2e08508b` |
| `profile-12/receipt.json` | `aa8a0bd3c5b563a900e0875d325309d93f7232761290aa40de2fba7d2b881c61` |

Supplied compact receipts under `.artifacts/2026-12-14-r4-supplied-compact/`:

| Receipt | SHA-256 |
| --- | --- |
| `gnu.receipt.json` | `4925d2853d6e6af1bbe24dc6c420e16a782822cc6cd4fd79c5564e39469656a8` |
| `msvc.receipt.json` | `becae3f8d2c108ef96848d161e0a85f538213c6d28fdf247845db6ad2e55e2d5` |
| `audit.json` | `9f74c0f5fd04b2b2ed475b8dc9e00d6d94d4602852109aa3085d35be5b064e96` |

No schema, default, training corpus, or production activation follows from this
register.

## Audited-base refresh and persistent retrieval follow-up

The newer development baseline `53301b1e` includes #776 Catalog correction,
#777 accounting and #778 Packaging. The [#755](https://github.com/LimiNode/agent-memory-cpp/pull/755)
`4976f42e` and [#770](https://github.com/LimiNode/agent-memory-cpp/pull/770)
`f593b316` readers reuse the Catalog decoder on that baseline. GNU targeted
CTest passed 2/2 and 6/6 respectively. #784 and #798 are not modified by the
Search stack. #735's previous successful evidence does not substitute for the
required check on the later `ef99257a` base (`bf29fb7b` is the new PR head).

- Scoped Product BM25 #808 `68ad7885` incorporates the audited Catalog and
  canonical readers. The unchanged product route passed 6/6 GNU tests on
  the identical composition tree `6b7b679f`; the older package evidence above
  remains bound to its old source. Promotion still requires dependency merges.
- #812 `3a181998` executes bounded Product Exact Dot via the same T0/CAS/T1
  boundary. Focused GNU/MSVC 8/8 each and installed/relocated controls passed.
- #816 `c6e63de5` composes BM25 and Dot with explicit approved RRF-60, exact
  rational comparison and numeric ties; both arms share population, budget,
  source verification and T1. GNU/MSVC 8/8 each; no fallback or release
  on an incomplete arm. The product reference stack remains Draft.
- #805 `57874103` verifies the compact seal once in a caller-owned snapshot;
  #810 `a2a603a8` rejects sealed semantic mutants. #813 `b6379f42` performs
  fresh native R4 INT8 queries in a separate process after build and activate.
  GNU/MSVC 3/3 each. None is approval of a public stored profile.
- #815 `3f482161` compares the same persistent R4 generation and final INT8
  scorer using a threshold/transform-bound THQ layer. GNU/MSVC 4/4 each.
  The frozen 256-document E5 input uses new non-learned RP-sign5 addresses,
  not the historical route. Two complement queries are characterization:
  shortlists 16/32/64 preserve 16/19/20 of 20 direct leaders. Compared with
  exhaustive INT8, the live direct route itself overlaps only 13/20 leaders.
  Every THQ arm reads 24,576 additional logical record bytes because the INT8
  block fetch set did not shrink. No relevant qrels were available for the
  bounded cohort; there is no semantic quality or latency verdict.
- #814 `63fe38d3` establishes DAAT arithmetic and cutoff parity on complete
  sorted numeric postings, without changing the #808 accumulator or its caps.

Native persistent comparison receipts in
`.artifacts/2026-12-14-persistent-r4-nested256/` retain both raw CSVs:

| File | SHA-256 |
| --- | --- |
| `gnu-verified/receipt.json` | `4316db92d905183f6032e9a9584fc6bc56100c457fa1cff7d9d8fb673272d3da` |
| `msvc-verified/receipt.json` | `844ac05f2b3de994292d8b7dce06a383c12af73a21fa51923d926d5713524c9e` |
