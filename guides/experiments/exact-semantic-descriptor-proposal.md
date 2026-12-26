# Exact Semantic descriptor: raw dot, normalized dot, or cosine

Status: research proposal against `2b7aff0daedb7f492552b3432b20665277841459`
([#722](https://github.com/LimiNode/agent-memory-cpp/pull/722)). No new run,
descriptor selection, persisted change, or product activation is reported.

## Options on matched inputs

Use the same original FP32 coordinates, query/candidate IDs, eligible set,
and K in each arm. If different norms are intentional model signal, A and
C answer different questions; disagreement is not a numerical failure.

| Arm | Coordinates and score | Intended role |
| --- | --- | --- |
| A — raw dot | Original IEEE binary32 coordinates. Widen before multiplication; accumulate products sequentially in binary64, unchanged from durable v1. | Compatible control; preserves magnitude, not cosine. |
| B — normalized dot | Apply a scaled binary64 L2 norm to each nonzero candidate and query, divide in binary64, round each normalized coordinate once to binary32 (nearest, ties to even), then use A's binary64 dot. Retain the original FP32 inputs in the pilot. | Approximate cosine; FP32 normalization can alter scores and ordering. Any persisted B would need an explicitly distinct identity and normalization profile. |
| C — explicit cosine | Original FP32 coordinates. Use scaled binary64 norms and a compensated binary64 dot of widened products; divide by the norm product in binary64. Keep binary64 scores through selection. | Candidate when actual cosine scores or ordering are required. No persisted descriptor is approved. |

All three order by score descending, then `KnowledgeUnitId` ascending on
exact score equality. No epsilon comparator, pre-sort FP32 score narrowing,
or silent clamp. For B and C, either all-zero operand gives `+0`; do not
divide by zero or substitute a cutoff for a small nonzero norm. An empty
retained input is missing data, not a zero vector. Reject nonfinite input
before publication/scoring (`InvalidInput`) and corrupted saved coordinates
before ranking (`Corrupt`); wrong dimensions are `Incompatible`.

## Proposed numerical gates (not measurements)

- **A:** Compare to an independent exact dyadic dot over original FP32
  coordinates. With binary64 round-to-nearest and `u = 2^-53`, require
  absolute error at most `gamma_D * sum(abs(x_i * q_i))`, where
  `gamma_D = D*u/(1-D*u)` (plus any explicitly bounded oracle rounding).
  Widened FP32 products are exact in binary64. The bound is absolute, so a
  cancellation case may expose poor relative accuracy without violating it.
- **B:** Separately check transformation/rounding and the dot: compare the
  latter to an independent dot over the *actual* normalized FP32 inputs
  with absolute error `<= 1e-12`. On a preregistered matched corpus require
  `abs(B-C) <= 2e-6`; record rounding error and the B-vs-original-cosine
  residual separately from accumulation error.
- **C:** Require absolute error `<= 1e-12` against an independent
  higher-precision cosine on the original inputs. Use exact FP32-derived
  sums with sufficiently precise square root and division, or another
  oracle with bounded rounding; do not assume `long double` is wider than
  `double`. The `1e-6` check in #714 is for the existing float-output
  control, not this proposed binary64 score contract.
- **Ranking:** Assert hand-derived exact ties, separated pairs and cutoffs
  (`K=1` and K straddling a tie). Report B/C inversions only as diagnosed
  near ties if the oracle gap is no larger than the sum of the two relevant
  per-result error bounds, including B's normalization error. Tolerances
  judge the evidence, not the runtime order. For `q=(1,0)`, A ties
  `a=(1,0)` and `b=(1,2^-12)`; B can also round the first normalized
  coordinate to 1, whereas C separates them. Give `b` the smaller ID to
  expose the top-1 change. With `b=(1,2^-8)`, B and C should both prefer
  `a`; A still ties.
- **Boundary cases:** Include signed zeros, smallest FP32 subnormals,
  `FLT_MAX`, mixed-scale and finite cancellation, NaN and infinity at
  input and in saved rows, dimensions 1 and 4096, and retained counts
  1024 (accepted) and 1025 (rejected). Record FP settings; do not qualify
  a numerical build with fast-math or flush-to-zero enabled. Keep the
  1024-row cap: at D=4096 it is 16 MiB of coordinate payload alone, not
  a whole-store or RSS measurement.

## Evidence and persisted compatibility boundary

- [#635 numerical frontier](2026-11-16-exact-vector-numerical-frontier.md)
  compares FP32 lanes and multiple binary64 reductions with a compensated
  long-double reference. Finite cancellation is invisible to a nonfinite-only
  fallback; its tolerances do not select a durable scoring contract.
- [#714 cosine boundary](https://github.com/LimiNode/agent-memory-cpp/pull/714)
  (executed `90471d81`, report head `1f5d598c`) records 14/14 fixture checks,
  including distinct dot/cosine ranks, ties, zeros and rejection of unsupported
  durable descriptor values. The [in-memory implementation](../../src/agent_memory/index/ExactVectorIndex.cpp)
  supplies arithmetic precedent, not a durable C implementation: it narrows
  to float and orders ties by `ChunkId`.
- [#722 verified bytes](2026-12-10-exact-semantic-dot-verified.md) uses A
  (executed `18fa3ddd`): 8/8 checks over three processes including reopen,
  with negative generation, coverage, provenance and CAS controls. This
  is fixture evidence for dot-to-bytes, not authorization, product coverage,
  migration, or a cosine result.

The [MDBX v1 implementation](../../src/agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.cpp)
accepts only `dot`/`negative_squared_l2`, `normalization=none`,
`fp32-le-v1`, 32 scalar bits, dimension `1..4096`, and `Original`.
The exact descriptor also binds model, recipe and scope. The private
`<prefix>_exact_index_generations` DBI uses length-framed little-endian
index/generation keys with row role and ordinal. Rows bind unit ID, unit
revision, canonical binding, coordinate count and exact little-endian FP32
bits. The completion record binds the encoded descriptor and ordinal rows
by SHA-256, with a separate binding frontier. Limits remain `1..1024`
retained rows, `1..32` rows per append, and 65,536 bytes per binding.
Equal row width does not make normalized coordinates equivalent to v1
inputs or let cosine reinterpret an existing dot identity. Never relabel
an installed generation or rewrite its v1 bytes/checksums in place.

**Decision:** A remains the v1 baseline. Evaluate C if the caller needs
cosine semantics; consider B only if the caller accepts an approximation
and a matched comparison justifies it. Schema/version, DBI, builder/API,
migration and product rollout remain **HOLD**. A later proposal must obtain
approval for descriptor identity and version, use a separately built
immutable generation, fail closed on unknown tuples, and demonstrate
old/new reader compatibility or explicit refusal, reopen and rollback.
It must also separately establish release safety, authorization and
producer coverage; the numerical gates cannot establish those properties.
