# Search continuity audit (2026-12-18)

## Decision boundary

This note records the continuity work for the research Search agent after
audit18 and the architecture audit. It is not a Product Search design and it
does not authorize a production default, a storage-format change, or a public
release. Product Search and release remain **HOLD**.

Independent local fixes may proceed through their own reviewed pull requests.
Population Witness, Compact Storage, and the final Search API remain separate
architecture-audit inputs; they are not merged or treated as established
contracts by this note.

## Historical Modern R4 status

**Superseding result (2026-12-20):** the 18 December inventory was
incomplete. The three original #203 width-16 heads, per-scale thresholds
and address streams survived outside the initially indexed archive.
Retraining on the original German V3 split (153 train, 76 configuration,
76 internal) reproduced every learned tensor and every mining hash, not
the elapsed-time metadata. The complete historical query slice is the
last two groups in that order; it is **not** 152 new test queries.

The supervised encoder assigns documents. K8 (#228, later used in #267)
banks a normalized mean and up to seven greedy farthest exemplars.
#217/#221/#223 schedulers and #222's analysis are separate. The [original
scheduler replay](r4-routing-evidence-ledger.md#original-schedulers-separate-from-document-assignment)
verified all 48 checkpoints and reproduced 18,468 query rows with the
historical model selections, not #267's reconstructions. #407 instead starts with an actual
document closest to the centroid, selects up to 32 real representatives
and coarsely scores the unnormalized mean of the first **16**. It refines
against up to **32**, not 16. The repeated live computation from those
heads agrees with the three native order hashes and all 2,128 #410
subset/depth/query work and teacher-rank rows.

| Three seeds, soft target 5,000 | Occurrences | FP32 Top-10 hits | Full ID stream anchor |
| --- | ---: | ---: | --- |
| A8192 | 762,082 | 1,509 / 1,520 | All IDs and 96-byte canonical codes |
| A16384 | 762,100 | 1,516 / 1,520 | No second full-ID file; order hashes, work and teacher ranks only |

`live_historical_route_replayed=true` refers only to these orders and
whole-posting fusion. The earlier 760,000 prefix excludes 2,082 IDs.
Do not transfer this claim to the 305-query prototype or the ArguAna
739,707 / 1,401 ≈ 528 pool. Different inputs, address counts, splits,
budget and representations require matched controls.

## Frozen quality anchors

The following ArguAna values remain fixed anchors for the recovered R4 receipt:

| Variant | nDCG |
| --- | ---: |
| FP32 | 0.3904669381641854 |
| TQ1+PQ8 | 0.3893580247642129 |

The relative nDCG change is approximately **-0.28%**, with 1312 final teacher
losses. A changed FP32 Top-10 membership is not, by itself, a semantic-quality
regression. The acceptance report must show the per-query nDCG/MRR changes and
loss buckets before drawing that conclusion.

## Codec and scorer registry boundary

The [codec report](codec-evaluation-report.md#row-and-query-accounting-384-dimensions)
is the single accounting table for complete rows, incremental payloads,
models, LUTs and named scoring paths. LSQ32 requires 132 B, **not** 32 B:
the 36 B increment includes the norm and presumes exact reuse of a 96 B
ordinal base. TQ1+PQ8 requires 160 B (64 B incremental). The historical
thermometer stream used by the frozen prefix is not that 96 B base.
TQ2/TQ+ remain unmatched as native packed scorers; the TQ2 predecoded
control is a separate result. RQ, OPQ, generic PQ, RaBitQ, BBQ and QINCo2
controls do not stand in for the named composite scorers.

Learned ADC, score-weighted residuals, and joint residual variants remain
deferred or negative on the bounded shells. No codec is a product choice until
FP32 teacher recall, nDCG, MRR, tail degradation, and packed/native cost have
been measured on the same candidate population.

## Windows production-shaped reranker correction

The diagnostic `break_even does not match observed mean crossovers` was a
numerical-contract defect, not evidence that the benchmark should be rerun
until it passes. The C++ producer computes `mean_ms_by_variant` and uses those
binary `double` means for the crossover. The validator previously re-summed
JSON samples in Python; a boundary comparison (`<=`) could then disagree after
decimal conversion.

The minimal correction is now explicit:

- the receipt records `break_even.basis = "validated mean_ms_by_variant fields"`;
- the producer computes both `mean_ms_by_variant` and `timing.mean_ms` by
  summing the observed samples in the same order (percentiles still use a
  sorted copy);
- the validator requires exact equality between those two serialized copies,
  while retaining a separate tolerance-based check for the independently
  recomputed raw-sample summary; and
- the self-test rejects both a one-ULP crossover-changing mutation and a
  `1e-12` mutation that would have passed the former `math.isclose(rel_tol=1e-9)`
  check.

This does not change benchmark samples, production defaults, dispatch policy,
or the historical v1 receipt. It only makes producer and validator use the
same numerical contract. The benchmark remains `QUALIFICATION_ONLY` and no
production dispatch is activated.

## Required follow-up evidence

The research agent should continue with bounded, source-bound replays rather
than synthesize missing historical artifacts. The next accepted report must
include:

- a live/replayed status for every claimed historical route;
- corpus, topology, route, and candidate-pool manifests;
- stage-attributed candidate losses and per-query quality tails;
- the complete codec/native-scorer registry with matched-pool results;
- the negative control for the reranker crossover defect and the corrected
  validator receipt; and
- explicit `NOT_AVAILABLE` or `NOT_EXECUTED` markers where historical data
  cannot be recovered.

Identity of the live historical route is a narrower result than complete
search qualification. Product Search and release remain **HOLD**.

## Arithmetic integration receipt (2026-12-20)

#850, the validator-only correction, merged as `f577b784df`. The next six
changes merged in the order below. Each pair of run links is **CI / CMake
Packaging**, successful on the exact PR head before merge and on the actual
push to main after merge. Success does not imply that every job ran.

| PR | HEAD | Base | Prospective tree¹ | Merge | Reviewed ref² | Pre | Post |
| --- | --- | --- | --- | --- | --- | --- | --- |
| #790 | `dcbfd5cfc7` | `f577b784df` | `494053d9081d` | [`ab9dd52111`](https://github.com/LimiNode/agent-memory-cpp/commit/ab9dd52111f5e8f8dd8c815ae819de0c66418dc6) | `fea72432` | [50526244307](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50526244307) / [50526244244](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50526244244) | [50527879430](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50527879430) / [50527879369](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50527879369) |
| #769 | `a2e69e2dd6` | `ab9dd52111` | `d6bdba56829f` | [`85998e1ed2`](https://github.com/LimiNode/agent-memory-cpp/commit/85998e1ed2da9da539492b98a557e9e631b18c7d) | `82601095` | [50528456254](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50528456254) / [50528456255](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50528456255) | [50529659704](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50529659704) / [50529659666](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50529659666) |
| #789 | `1d36840395` | `85998e1ed2` | `518175394923` | [`cbf913dbd3`](https://github.com/LimiNode/agent-memory-cpp/commit/cbf913dbd311fb19fca9896ede6ee54fd72c63e8) | `eb708776` | [50529727747](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50529727747) / [50529727658](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50529727658) | [50531721988](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50531721988) / [50531721966](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50531721966) |
| #819 | `de01b94b40` | `cbf913dbd3` | `3b44077c5f0f` | [`cbc11c1598`](https://github.com/LimiNode/agent-memory-cpp/commit/cbc11c15981a923fa79a88f1c27c4aace2d94779) | `8e5fe6e4` | [50531815277](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50531815277) / [50531815227](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50531815227) | [50534066074](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50534066074) / [50534065988](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50534065988) |
| #823 | `33f94b4544` | `cbc11c1598` | `3282fc4c9db6` | [`6eeb90651e`](https://github.com/LimiNode/agent-memory-cpp/commit/6eeb90651e38aa3ef8c068a18f0d7403fbc49500) | `eb0a8b07` | [50534505626](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50534505626) / [50534505586](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50534505586) | [50536976390](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50536976390) / [50536977071](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50536977071) |
| #771 | `153b25edae` | `6eeb90651e` | `57dd124ef75d` | [`1682c0be6d`](https://github.com/LimiNode/agent-memory-cpp/commit/1682c0be6d183244401bb4eb4c32e19796cb8b0d) | `14980031` | [50543493733](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50543493733) / [50543493781](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50543493781) | [50544939990](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50544939990) / [50544939945](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50544939945) |

1. **Retrospective**, not a contemporaneous gate log. For each linked merge
   `M`, `git merge-tree --write-tree M^1 M^2` equals both `M^{tree}` and
   `M^2^{tree}`. Resolve the full base and head with
   `git show -s --format="%P" M`. No intervening first-parent change.
2. The independent audit's local `PR_VERDICTS.tsv` said
   **MERGE_WITH_CONDITIONS** on the older refs in this column. The six PRs
   have **no recorded GitHub approval**. No separate independent sign-off
   on the refreshed heads or complete pre-merge receipt was established.
   In particular #769 was to go back for a decision, and #823's earlier
   parity receipt was not a new approval. Treat those controls as missed.
   Comparing the files introduced or changed by each PR against its reviewed
   ref found **no change to numerical sources, test sources or fixtures**;
   differences were CMake integration and, for #823, a shared guide. This
   check and the SDK runs below do not retroactively grant approval.

Original MSVC x64 Release CTest logs (not proof of installed archive provenance):

| PR | Focused passing controls | What this does not prove |
| --- | --- | --- |
| #790 | Lexical value types, flat, contract and exact index (4): integer gap before binary64 log1p, float rounding, invalid options and overflow | Does not establish snapshot or Product ranking equivalence. |
| #769 | Vector contracts, similarity, exact index and explicit cosine oracle (4) | No route selection or new distributed-generation/CAS guarantee. |
| #789 | Shared INT8 (1): analytical directions, signed extremes, reversed-ID ties, bad last row | Symmetric codes only; positive scale cancels. Not the historical sidecar reduction. |
| #819 | TQ1+PQ8 (1): transform, packed decode, shape, norm and scale refusal, ownership | Caller must bind both buffers to the same admitted generation. |
| #823 | LSQ32 (1): asymmetric cosine, decoded oracle, invalid norms/model, budget and moves | [Original replay](2026-12-14-library-lsq32-port.receipt.json) predates the refreshed head; new replay below. |
| #771 | THQ4 (1): strict ordinal vs thermometer, clamped intervals, padding and order | Scalar oracle lacks provenance. Impossible result capacity was missed; #795 adds the failing control and guard. |

For every head above, the follow-up installed the Release build in a separate
prefix, configured `packaging/consumers/installed`, built and ran
`agent_memory_installed_consumer` (0.1.0), and inspected installed headers:
no `*Internal*` headers. The JSON-enabled #789 consumer required the matching
nlohmann_json package; configuration without that dependency failed as
expected. Other local installs used JSON off. All used MDBX off. These
are downstream smoke checks, not ABI or storage qualification.

### Clean-install cross-check (2026-12-20)

**Discard the earlier #769 install as head evidence.** Its archive
(`fa8afa698284…`) predated the lexical update in that checkout. Linked
against that archive, 1,758 of 3,084 IDFs differed from the high-precision
control; 438 rounded to zero. The entire result stream matched compiling
the pre-#790 `Lexical.cpp` blob `1529346f159a` under MSVC. At N=df=1,
for example, 0.28768211603164673 vs 0.28768208622932434. The refreshed
HEAD contains blob `ca5b6c82bd2d` like #790. An empty build directory
and fresh install fixed the result without a source change. This was
a local provenance failure, not evidence that the remote head regressed.

To avoid depending on timestamps, built the six merge heads and both
candidate heads **from empty directories**: MSVC 19.44 Release x64,
research tests on, JSON/MDBX off. Checked clean worktree, head and tree,
CMake home, CTest names, build vs installed library SHA-256, consumer's
resolved package directory, header manifest and smoke executable.
#769 reuses numerical primitives in ExactVectorIndex. The explicit-list
scorer is compiled with its research control, not a new installed API.
Shared INT8 and THQ4 are opt-in research components. TQ and LSQ internal
headers are not SDK surface.

| PR | Release controls | Installed library SHA-256 prefix | Installed consumer |
| --- | ---: | --- | --- |
| #790 | 4/4 | `bb9dc1a55ecc` | pass |
| #769 | 8/8 | `c38181c03929` | pass |
| #789 | 8/8 | `99e7c18a03ce` | pass |
| #819 | 9/9 | `8cf5e93d1899` | pass |
| #823 | 10/10 | `4450815f58fb` | pass |
| #771 | 11/11 | `6a7accfeabec` | pass |
| #795 | 11/11 | `a969ac64cea4` | pass |
| #817 | 11/11 | `30199066c3a8` | pass |

All 72 are **focused** CTest executions across revisions, not 72 distinct
tests or a full suite. Same 161 installed headers on all eight (sorted
manifest SHA-256 `4e46aa7327f274a14d226cf8e3364fcf674f7f906e0c8c01f502d540b509c930`).
Archive hashes identify these local builds, not a reproducible-build guarantee.

Numerical probes used seed 20261220, without dependence on those smoke
tests:

- 3,084 cases across powers of two through uint64 max, boundary and
  sampled DF; unit TF and length ratio. Require equality with
  `ln((2N+2)/(2df+1))` using 100-digit Decimal, rounded to binary32.
  All positive; minimum 2.71e-20.
- Cosine: 130 queries × 13 documents, dimensions 1–4,096, duplicates,
  reverse insertion, zero vectors, K=1/3/10/13. Compare with integer dots
  and Decimal norms; 754 returned items per path. Preserve the existing
  public string-ID ties vs explicit numeric-ID ties. Maximum absolute
  error 2.96e-8 (public) and 3.34e-16 (explicit). Identical public
  result streams before and after #769.
- 22,852 independently packed ADC rows, all combinations through seven
  dimensions plus samples through 4,096, heterogeneous thresholds, ties,
  and a one-byte-short budget at each of 14 dimensions. Scalar and bound
  paths matched literal per-coordinate interval clamps. Reconstructed
  all 14 profile digests separately from the domain tag, transform, LE
  dimension and threshold bits; changed transforms were refused after
  the creating model had gone out of scope.
- Repeated packed replays against **the final #819 and #823 heads**.
  Each matched all 19,456 historical scores with zero absolute error
  and all 152 ordered Top-10s. The #823 library and native-control
  binary64 streams both hash to `4bddcb98d2ee…`. For #819 also rebuilt
  the historical standalone kernel at `5891487ba276` with GNU C++17
  `-O3 -ffp-contract=off`: all 152 archived non-timing rows matched.
  Compare by ID on the original payload, not a freshly encoded residual.
- Shared INT8 scores matched the matched-pool run at all 19,456 positions
  on #789, #771, #795 and #817. The corresponding interval scores also
  matched at all positions on the three ADC heads. These are compatibility
  checks, not a comparison of their relative search quality.

The targeted probes and archived fixtures are local; no new install
artifact, model or private corpus is distributed by this note. These
checks do not supply the missing independent pre-merge decision.

## Prepared candidates (2026-12-20)

| PR | Parent → head | Prospective tree / GitHub test merge | CI / Packaging | Local MSVC Release |
| --- | --- | --- | --- | --- |
| [#795](https://github.com/LimiNode/agent-memory-cpp/pull/795) | `1682c0be6d` → `beddc1994b` | `f2ea6a1f1c413e9d529eae9963765b42b4d6bc72` / `5dac4e78bc` | [50547674579](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50547674579) / [50547674588](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50547674588) | 4/4 |
| [#817](https://github.com/LimiNode/agent-memory-cpp/pull/817) | `beddc1994b` → `34d39cb219` | `74c8cd33633f332f39c9e975d84ae55c23d4b0fc` / `6a010f5dd5` | [50548423344](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50548423344) / [50548423317](https://github.com/LimiNode/agent-memory-cpp/actions/runs/50548423317) | 6/6 |

Both downstream consumers passed; no internal header installed. #795
reproduced a `vector too long` exception with a size_t-max row count,
stride one and maximum budget on the previous implementation. It now
refuses impossible result storage before reserving it. Foreign equal-width
models (including a one-ULP last threshold or different transform), lifetime,
order, overflow, NaN and budget controls are separate from ADC parity.

#817 checks 24,576 table cells, byte order, model binding and a nontrivial
top-128. A separate GNU comparison against #438 at `04304e37` with
contraction and AVX2 disabled matched 80,000/80,000 scores bit for bit;
one scalar accumulator changed 62,669. Preserve reduction order. This is
a numerical check, not an end-to-end router or performance result.

Both remain **Draft** pending independent review; #817's parent is #795,
not main. Recheck the prospective tree, incoming main and the Storage
queue before each merge and wait for post-main checks between them.

## Remaining queue (2026-12-20)

| Work item | Status | Evidence / next boundary |
| --- | --- | --- |
| #795 → #817 | **REVIEW REQUIRED** | Bound coordinates and historical binary32 byte LUT are separate numerical policies. Keep each prospective tree, independent review and post-main check separate. |
| Historical K8 / Modern R4 algorithmic replay | **LIVE — bounded** | Three exact parameter replays, three native orders, 2,128 work/rank rows; external full-ID coverage limited to A8192. |
| Matched codec comparison | **MEASURED — review pending** | [#829](https://github.com/LimiNode/agent-memory-cpp/pull/829): 14 scorers, 19,456 fixed positions each, cross-compiler parity; no promotion. |
| Indexed reranker admission | **MEASURED — Draft** | [#851](https://github.com/LimiNode/agent-memory-cpp/pull/851) measures actual construction and retrieve paths, distinct from #850. No dispatch. |
| Compact Storage / Population Witness (#844) | **LOCAL EXPERIMENT / integration HOLD** | Revision-scoped prototype on the #771 base: 768/768 publications per compiler under unrelated commits. Not a liveness proof. Independent roster, restore and unknown writer remain separate concerns; no change to #844. |
| Product Search / release | **HOLD** | No production defaults, storage formats or public API changes are authorized by this research note. |

See the [live routing controls](r4-routing-evidence-ledger.md#live-replay-and-matched-routing-frontier-2026-12-20)
for the experimental boundary, inputs, replay commands and quality/cost comparisons.

### Review cut and preservation supplement (2026-12-20)

The GitHub file list for #818 at `c69b3e68` used `fc77aa51` (97 files).
The direct [comparison with the arithmetic base](https://github.com/LimiNode/agent-memory-cpp/compare/1682c0be6d183244401bb4eb4c32e19796cb8b0d...c69b3e68897b14658ee6013080a2a4ef7886160f)
is **16** files, all in `guides/experiments` and `tools/agent-memory-bench`.
All 81 additional paths, including 30 under `src/`, are unchanged relative
to that base. Do not remove the earlier changes from main. This supplement
only updates this note. Recheck the base and simulated merge before review.

The offline `2026-12-20-search-serving-v1` workspace adds `original-heads.zip`
(256,612,414 B, SHA-256 `efb551f2d0f9cc30233ebbd6e5d7a1313a9e09cfdc2919c95f905b77424c0768`).
It contains the other nine #203 heads, all 48 original scheduler files
(#217/221/223: 12/6/30) and six corresponding result/evidence records.
Use it **with**, not in place of, the previously preserved
`width16-original.tar.gz` (SHA-256 `1d1e6a8ccd9fd452bc89a634c662783927a5f3474a87833f970283a2a30e921d`).
The combined `original-heads.json` (SHA-256
`70a4ae4821573a5d186d3ebf288700b5a045f0d629b262429ead02b6e52f5d73`)
records 78 checked members. No corpus, training claim for the other widths,
or product model is added. Resolve the inputs per the routing ledger.

Additional native Windows guard-page probes (GNU 15.2 and MSVC 19.44,
Release, no contraction) exercised six widths and two impossible row
counts per width, including the first size above vector capacity. #771
threw 12/12 length errors on each compiler. Both #795 and #817 rejected
12/12 without throwing in **each** of the scalar and bound paths; a
wrong profile also failed before any protected input was read. These
are preflight tests, not promises about out-of-memory conditions.
On 8,193 deterministic 384D rows (seed 20261220, including a partial
AVX2 block), the original FP32 SIMD **pair** lookup agreed with scalar
pair lookup; #817's byte lookup agreed with the original four-accumulator
**byte** lookup. The two reduction policies differed on 6,505 scores.
Neither result asserts that the byte implementation dispatches to SIMD.
No independent approval follows from these author checks.
