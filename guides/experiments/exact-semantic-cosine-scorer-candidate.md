# Exact Semantic: opt-in explicit cosine scorer

2026-12-11. This is the implementation follow-up to the
[#736 numerical controls](https://github.com/LimiNode/agent-memory-cpp/pull/736)
(executed source `c8ba332859bff528bd6c27e22f603729b7842c08`). The question was
whether the standalone arithmetic transfers to a bounded scorer without
changing the durable v1 raw-dot or existing in-memory result contracts.

The [implementation](../../src/agent_memory/index/ExactCosineScoringInternal.cpp)
receives a caller-supplied set of up to 1024 candidates of at most 4096 FP32
coordinates each. It uses scaled binary64 norms, a compensated binary64 dot,
and a binary64 division. A zero operand produces positive zero. It rejects
nonfinite coordinates, incompatible dimensions, repeated IDs and unsupported
FP state. Ranking and truncation use descending computed scores, then ascending
unsigned numeric IDs, without narrowing, clamping or epsilon. These caps
bound this arithmetic control, not storage, whole-query work, or allocations
elsewhere in a search operation.

The scorer is built only by an opt-in research test target, with no installed
header or call site in the existing indexes. The
[oracle](../../tests/index/explicit_cosine_scorer_oracle.py) computes integer
dot and squared-norm sums from the exact FP32 dyadics, bounds the square root
with rational intervals, and checks mathematical order by exact signed ratios.
The expected result is a maximum absolute error within `1e-12`, strict
score/ID order at every tested cutoff, and explicit refusal of invalid input.

Windows x64 Release, GNU 15.2.0 and MSVC 19.44.35228: both native runs passed
31 score checks across 10 fixtures, 13 refusals, one exact-cap acceptance and
four deliberate oracle rejections. Largest absolute interval error in each
run was at most `2.88e-15`. The cancellation fixture also checks the sign of
the residual, which is too small to be protected by the absolute tolerance.
At `2^-12` the near tie is separated; at `2^-26` the computed scores tie and
numeric ID order differs from exact mathematical order. This is numerical
evidence on these fixtures, not a rank guarantee at arbitrary resolution or
a throughput or retrieval-quality result.

## Replay

```powershell
$taskBuild = 'C:/tmp/am-search-cosine-scorer-replay'
cmake -S . -B $taskBuild -DAGENT_MEMORY_ENABLE_MDBX=OFF -DAGENT_MEMORY_ENABLE_JSON=OFF -DAGENT_MEMORY_BUILD_TESTS=ON -DAGENT_MEMORY_BUILD_RESEARCH_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build $taskBuild --config Release --target agent_memory_explicit_cosine_scorer_control agent_memory_exact_vector_index_test
ctest --test-dir $taskBuild -C Release -V -R 'agent_memory_(explicit_cosine_scorer_oracle|exact_vector_index_test)$'
```

## Descriptor proposal, not a persisted change

An immutable cosine generation should use a new version and an explicit
metric discriminator, not reinterpret the v1 raw-dot descriptor. Bind the
same model, recipe, dimension, projection identity and original FP32 encoding
to the generation, and additionally bind the cosine arithmetic policy:
scaled binary64 norms, compensated dot, binary64 output, positive-zero
policy and score/ID order. A reader must reject an unknown version, a metric
mismatch, or an incompatible arithmetic policy before exposing candidates.
Rebuild into a separate generation; demonstrate activation, reopen and
rollback against the untouched v1 generation before proposing any deployment.
