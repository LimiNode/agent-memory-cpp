# Native PR-IVF generation reference

Date: 2026-12-11. Baseline: `aea038651054833d499c6dfe4208517ceb8cab1e`.
This is the bounded follow-up to the [promotion audit in #742](https://github.com/LimiNode/agent-memory-cpp/pull/742).
It asks whether a new query can use a frozen IVF model instead of replaying
the historical per-query candidate lists.

The [implementation](../../src/agent_memory/index/PrIvfReferenceInternal.cpp)
receives prebuilt centroids and memberships; it neither trains nor imports
FAISS. One framed byte sequence binds the generation, scope, model, recipe,
dimension, centroid coordinates, posting ordinals, original FP32 values and
the full Original projection version, resource generation and source SHA-256
for every row. Reopen checks a trusted expected digest and descriptor,
rejects malformed or incomplete sidecars, and verifies every revision binding
via a caller-supplied canonical observation. The binding is not model
attestation. The bytes are an internal fixture transport, not a released schema.

The query scores centroids using explicit FP32-input, binary64 cosine, unions
selected postings, checks the current bindings before scoring and reranks the
unique rows using their original FP32 coordinates. A zero query or document
has a positive zero score. Search orders computed scores descending, then
cell index or numeric canonical ID ascending. This is neither historical
FP32 normalization parity nor the existing durable raw-dot metric.

Limits apply before costly work: reopen accepts at most 3 MiB, 384 dimensions,
1024 rows, 256 centroids, and 8192 memberships; search independently limits
centroid scoring, raw membership traversal (including duplicates), and
distinct candidate scoring. This is not a process memory bound. Selected
stale bindings and exhausted budgets refuse without hits. All-cell probing
is exhaustive only over the checked generation, not over the current
canonical universe. A partial probe can return a useful approximate top-K or
an approximate empty; neither establishes publication coverage or authority.

## Executable evidence

The [control](../../tests/index/pr_ivf_reference_test.cpp) writes and reopens
an isolated frozen file, then discards its source bytes and searches the owning
generation. Its independent 2D reference computes exhaustive cosine from
normalized coordinates without consulting centroids or memberships. Six
queries at four K values must match it, including reversal, zeros, magnitude
invariance, ties and overlap. Additional controls require a known missed
leader and an empty cell to remain approximate; refuse insufficient bytes,
centroid, posting and candidate work; reject wrong descriptors, profile
versions, corrupt/truncated bytes, stale nonwinning rows, source-digest drift,
and malformed memberships/bindings. A refused replacement cannot displace
the retained generation; a valid replacement cannot change the prior pin.

On Windows x64, GNU 15.2.0 Release passed the focused CTest; MSVC
19.44.35228 passed the same control compiled with `/O2 /fp:strict`.
The fixture's canonical observation is in memory; neither run opened MDBX.

```powershell
cmake -S . -B C:/tmp/am-search-pr-ivf-replay -DAGENT_MEMORY_ENABLE_MDBX=OFF -DAGENT_MEMORY_ENABLE_JSON=OFF -DAGENT_MEMORY_BUILD_TESTS=ON -DAGENT_MEMORY_BUILD_RESEARCH_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build C:/tmp/am-search-pr-ivf-replay --config Release --target agent_memory_pr_ivf_reference_test
ctest --test-dir C:/tmp/am-search-pr-ivf-replay -C Release --output-on-failure -R '^agent_memory_pr_ivf_reference_test$'
```

Activation in this control is caller-owned selection of a fully validated
value, not a durable active-pointer transaction. A production candidate still
needs a real canonical corpus, owning operation snapshot, bounded
authorization and CAS verification, a reviewed persistence owner, and
interruption/reopen qualification. No production route, installed API,
historical artifact, quality claim or default changes here.

## 2026-12-12 corrective: shared cosine and binary boundary

The #768 candidate now reuses the scaled norm and compensated dot from
[#769](https://github.com/LimiNode/agent-memory-cpp/pull/769) for both centroid
selection and rerank. It keeps numeric IDs as tie breakers for computed
scores. The 3D cancellation control uses `FLT_MAX` and a signed unit residual:
the positive and negative scores must retain their signs and relative
accuracy, and the positive centroid must win the single-probe tie that an
uncompensated sum creates.

Freeze returns `ByteBuffer`; reopen consumes `ByteView` without owning input
bytes. A 778-byte independently encoded v1 fixture has SHA-256
`f64f69dc27e2f401da8118b67a6b4b7a294ef673535d583ec3eb786d9a19dfd5`
before and after the API change. Wire framing is unchanged; numeric scores
are intentionally corrected. Null nonempty input, over-budget input and
truncated declared arrays fail before their corresponding decode or
allocation.

The expanded-population control inserts a strictly smaller numeric ID tied
for first at the canonical layer, without replacing the generation. The
all-probe query still returns `ExhaustiveInGeneration` and misses that leader.
No generation-local check can promote this to current-universe completeness.

A separate offline fitted check freezes two normalized centroids built from
groups `[(1,0),(2,1)]` and `[(1,3),(0,1)]`: sum independently unit-normalized
rows per group, normalize the sum, round each coordinate to binary32. The
indexed row `(9,10)` and three queries are held out of the fit. Reopen the
binary generation and require all-probe rank/score agreement with the
independent exhaustive cosine oracle on every query. A single cell finds the
same leader on `(4,1)` and `(1,4)`, but deliberately misses the full-search
leader `(9,10)` on query `(10,9)`. The narrower request remains approximate.
This solves a small train/freeze/live-query conformance case; the historical
centroid bytes are not reproduced and corpus quality is unmeasured.
