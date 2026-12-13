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

No schema, default, training corpus, or production activation follows from this
register.
