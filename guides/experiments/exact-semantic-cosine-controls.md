# Exact Semantic: bounded cosine numerical controls

Qualification of the [#722 descriptor proposal](exact-semantic-descriptor-proposal.md),
not qualification of a new descriptor. Executed source
`c8ba332859bff528bd6c27e22f603729b7842c08`; [source-bound receipt](exact-semantic-cosine-controls.receipt.json).

The [standalone C++17 control](../../tools/exact-semantic-cosine-controls/controls.cpp)
compares A (raw dot with sequential binary64 accumulation, matching durable
v1's arithmetic), B (scaled binary64 normalization rounded once to FP32,
then dot), and C (scaled binary64 norms, compensated binary64 dot, and
binary64 division). It scores the same FP32 vectors and ranks finite computed
scores descending, then numeric IDs ascending on exact equality. No epsilon,
score clamp, or score narrowing precedes selection. K=1, K=2 and full order
are checked. The existing [in-memory index](../../src/agent_memory/index/ExactVectorIndex.cpp)
is compiled unmodified as an additional FP32-score, `ChunkId`-ordered control.

The [independent oracle](../../tools/exact-semantic-cosine-controls/oracle.py)
decodes FP32 words as integers times `2^-149` and computes exact integer
dot and squared-norm sums. Normalized FP32 coordinates are checked by
comparing their exact rounding-cell midpoints with integer cross-products.
`isqrt` bounds the cosine denominator using 128 extra binary fractional
bits; rational intervals gate score errors without assuming anything about
`long double`. Sorting the exact signed squared cosine ratios also checks
mathematical order without a square root or score tolerance.

## Observed results

GNU/MinGW 15.2.0 Release: 9 matched fixtures, 27 query/candidate pairs
(81 A/B/C scores), 9 bounded-input refusals, one cap acceptance, and 3
oracle self-tests that detect corrupted rounding, score and top-1 records.
CTest passed 1/1; two additional processes produced byte-identical native
transcripts. Binary32/binary64, nearest-even and gradual underflow checks
passed. The upper-dimensional fixture scores both vectors at D=4096. The
1024/1025 controls exercise only cardinality admission with D=1; they are
not a 16 MiB storage or throughput test.

| Control | Result |
| --- | --- |
| Raw dot error | Largest observed absolute error was `1`, in the cancellation control; the `gamma_D * sum(abs(products))` bound passed. The bound is not a relative-accuracy guarantee. |
| B normalization and dot | All exported coordinates passed exact nearest-even checks for these inputs; worst accumulation error `1.75e-14` vs gate `1e-12`. B-vs-C residual at most `2.99e-8` vs gate `2e-6`. |
| C cosine | Worst interval error bounded by `2.88e-15` vs gate `1e-12`; the existing in-memory float output was within its separate `1e-6` gate. |
| Cancellation, extremes and zeros | Raw dot lost the `+1` exact dot residual at `FLT_MAX`; C retained signed cosine residuals of magnitude about `4.32e-78` and the correct order. B and the in-memory float output lost that order. D=1 subnormals and all-zero operands behaved as expected. |
| `q=(1,0)`, near tie at `2^-12` | A/B and the in-memory float output chose ID 2. C split the pair and chose ID 4, agreeing with the mathematical oracle; K=2 also verified the exact score tie between IDs 4 and 10. |
| `q=(1,0)`, near tie at `2^-26` | C computed `1` for both scores and chose ID 2. Exact cosine prefers ID 4. The score gate passes; deterministic order of computed scores is not mathematical rank parity at arbitrary resolution. |
| Input refusal | NaN/Inf on either side, D=0/4097, dimension mismatch, and missing vector were rejected in the numerical harness before scoring. No saved rows were read or corrupted by this experiment. |

B/C order changes were checked against pair-specific numerical error
bounds; the tolerance is never used to break a tie. The experiments do
not establish cross-platform bitwise equality or representative retrieval
quality. In particular, correct FP32 rounding of normalized coordinates
was observed on these inputs; it is not a proof against double rounding
for all inputs.

**Decision:** A remains the durable baseline and can advance independently.
B is a knowingly different approximation. C qualifies this small
arithmetic control, not a persisted cosine generation; adopting one needs
a demonstrated product requirement for cosine, a version/identity decision,
and independent immutable-build, reopen and rollback evidence. No existing
dot/L2 bytes, descriptor, API, route, or default changed.

## Replay

Use the executed source commit above in a clean worktree and a new build
leaf. No third-party C++ submodules or Python packages are needed.

```powershell
$taskBuild = 'C:/tmp/am-search-cosine-controls-replay'
cmake -S tools/exact-semantic-cosine-controls -B $taskBuild -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build $taskBuild --parallel 3
ctest --test-dir $taskBuild --output-on-failure
$taskSource = (git rev-parse HEAD)
python tools/exact-semantic-cosine-controls/oracle.py `
  "$taskBuild/exact-semantic-cosine-controls.exe" $taskSource `
  --retain-native "$taskBuild/control.tsv"
```

Replay checks numerics and order rather than assuming byte-identical
executables across builds. The native TSV and executable from the recorded
run remain local; the receipt retains their sizes and hashes.
