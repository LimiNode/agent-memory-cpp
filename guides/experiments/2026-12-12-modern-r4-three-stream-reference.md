# Modern R4: bounded three-stream K1/K16-max reference

Date: 2026-12-12. Baseline: `5febb349b4c412f9331796794e2090c7ce89ce89`.
Question: can a fresh dense query drive the historical three-stream
representative route without replaying precomputed query candidates?

## What this slice restores

The [historical native producer](https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/neuroute_r4_k1_coarse_refine.cpp)
scans signed INT8 K1 at `[tile][dimension][lane]` with per-dimension FP32
scales. It selects a coarse prefix and emits the maximum K16 dot per address
using representative bytes biased by 127 and one little-endian FP32 scale
per record. Its [historical fusion](https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/run-r4-k1-integrated-native-quality.py#L92)
compares the three stream heads by their computed scores, then by seed
position on equality. It appends each whole posting in original document
order, suppressing duplicates across seeds. The final posting may overshoot
the requested unique-candidate target.

The [native reference](../../src/agent_memory/index/ModernR4RouteInternal.cpp)
implements that exact stage structure with scalar AoSoA32 operation order,
in C++17 and without FAISS. It owns the provided sidecars after validation.
Each synthetic seed supplies numeric occupied addresses, representative
extents and a complete ordinal partition for the declared generation. The
reference accepts at most 384 dimensions, 1024 occupied addresses per
seed, 16 representatives per address and 4096 document ordinals. These are
fixture bounds, not scale or persistence proposals.

Query limits separately admit all K1 address scores, all selected K16
representative scores, raw posting entries (including repeated documents),
and distinct candidate work. The soft target never splits a posting.
A hard work or overshoot refusal returns no candidates; internal work
counters still report what happened. A short result from exhausted selected
streams is distinct from failure. Neither outcome proves exhaustive
retrieval of the canonical universe.

## Evidence and remaining stages

The [fixture](../../tests/index/r4_three_stream_reference_test.cpp) tests
99 real K1 addresses over three two-tile streams, a one-live-lane tail,
biased INT8 with non-unit FP32 scales, max across K16 through the final
slot, cross-seed score ties, a fully duplicate posting, and two fresh query
directions with hand-derived candidate order. At a seven-candidate target,
12 posting entries across five lists produce seven unique ordinals. A
four-candidate target admits the final whole posting and yields five
candidates; forbidding that overshoot, lowering the hard unique limit,
or exhausting a posting/representative/coarse budget refuses the result.
Additional cases reject malformed or incomplete supplied sidecars.
Windows x64 GNU 15.2.0 Release passed the focused CTest; MSVC
19.44.35228 passed the same control built with `/O2 /fp:strict`.

This is the historical **K1/K16-max routing subset**, not the complete
Modern R4 serving route. The historical producer above does not call
the separate learned R0 address model exercised by #773. Here, all supplied
sidecars have new deterministic fixture identities; no trained sidecar
or historical quality receipt was replayed. A live learned R0 path requires
binding its weights and on-query features to the intended K16 profile and
testing the resulting ranking independently. The final compact INT8 and
THQ4/ADC stages, matching quality and byte accounting, canonical source
binding, durable activation/reopen and SIMD deployment remain open.

```powershell
cmake -S . -B C:/tmp/am-r4-three-stream-replay -DAGENT_MEMORY_ENABLE_MDBX=OFF -DAGENT_MEMORY_ENABLE_JSON=OFF -DAGENT_MEMORY_BUILD_TESTS=ON -DAGENT_MEMORY_BUILD_RESEARCH_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build C:/tmp/am-r4-three-stream-replay --config Release --target agent_memory_r4_three_stream_reference_test
ctest --test-dir C:/tmp/am-r4-three-stream-replay -C Release --output-on-failure -R '^agent_memory_r4_three_stream_reference_test$'
```
