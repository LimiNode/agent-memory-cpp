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

## Native build-to-query control beyond 4,096 rows

The [builder control](../../tests/index/r4_built_int8_control.cpp) composes the
exact published [#791](https://github.com/LimiNode/agent-memory-cpp/pull/791)
`623e2c6c74571d71b26b2fee8d6983b22a6631c5` and
[#789](https://github.com/LimiNode/agent-memory-cpp/pull/789)
`1dd9c6c79907f23116840f2221be268ce3570993` (local dependency merge `2b74e98e`).
It builds from 5,184 deterministic four-dimensional unit vectors and three
supplied per-document address assignments. K1 uses per-dimension signed INT8
quantization of address means. K16 uses the first 16 actual rows per address
in input order, in the existing biased INT8 + LE FP32-scale representation.
This prefix is a synthetic builder rule, not historical representative
training. The final-code table owns one signed INT8 code per document,
indexed by ordinal and bound to its sparse numeric unit ID. The input FP32
document vectors are released before either query.

Two fresh query directions each scan 192 K1 addresses and score 48 K16
representatives. The first opens three 81-member postings. One entire posting
is repeated: 243 visits yield 162 distinct ordinals. The second query has
tied K1 means in the winning direction, but K16 gives seed 2 the lead. It
opens only two postings and reaches ordinal 5,183. Both queries overshoot the
soft 161 target by one. The existing
shared cosine scorer reads 648 code bytes per query, and its top five match
the independent expected IDs and scores. The control checks the exact cap
and a one-short refusal for both posting visits and scorer code bytes. It
also checks duplicate unit IDs, zero vectors and over-cap input refusal.
The internal route document cap is raised to 8,192; per-query limits and
the K1/K16 arithmetic, tie order and fusion are unchanged.

A separate query with full per-stream refinement tests the historical soft
target size, not historical quality. It consumes 10,206 membership visits,
including repeated postings, and admits 5,022 unique documents. Test oracles
independently check the member set, the 22-document whole-posting overshoot,
and the final INT8 top five. A one-short posting, unique, or overshoot cap
refuses the entire window rather than skipping the posting or returning a
partial hit set.

Windows x64: GNU 15.2 Release and MSVC 19.44 Release (`/fp:strict` for the
route) each passed the three focused CTests below, with MDBX and JSON disabled.

All byte counts are logical work, not physical I/O or timed evidence. This
control builds and queries one in-memory generation, not a persisted seal,
canonical snapshot, trained R0 path, historical sidecar replay or quality
claim. The builder in this original 4D control was local to the test target.

```powershell
$build = '.build/r4-built-int8-control'
cmake -S . -B $build -DAGENT_MEMORY_ENABLE_MDBX=OFF -DAGENT_MEMORY_ENABLE_JSON=OFF -DAGENT_MEMORY_BUILD_TESTS=ON -DAGENT_MEMORY_BUILD_RESEARCH_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build $build --config Release --target agent_memory_r4_built_int8_control agent_memory_r4_three_stream_reference_test agent_memory_shared_int8_scoring_test
ctest --test-dir $build -C Release -V -R '^agent_memory_(r4_built_int8_control|r4_three_stream_reference_test|shared_int8_scoring_test)$'
```

## 384D internal builder for the typed storage experiment

The follow-up to [#807](https://github.com/LimiNode/agent-memory-cpp/pull/807)
`92b2f2844e51dd6d20ab11a21d6fc69f971dfc2d` moves the builder into the
research-enabled static library. The earlier 4D test body is replaced rather
than retaining a second implementation. The input is a population of finite
384D unit vectors, nonzero unique numeric unit IDs and three sets of supplied
address assignments. It builds K1 address means and K16 prefixes of actual
posting members in input order. The latter is not learned R0 or a replay of
the historical representative selection. The builder output holds the route
sidecars, IDs in input ordinal order and one contiguous signed 384-byte INT8
row per document. It retains neither document FP32 coordinates nor the
quantization scales of nonrepresentative rows. K1/K16 still carry their
small scale sidecars. No persisted profile or canonical admission is implied.

The revised 5,184-row fixture uses coordinates 0, 127, 255 and 383, including
negative signed codes in a separate two-row literal byte oracle. That oracle
also checks unsorted IDs, one above 32 bits, exact 384-byte stride, address
ordering, AoSoA32 padding and the K16 code bias. The 5,000-unique query retains
the earlier 10,206 visits, 5,022 unique rows and 22 overshoot, and scores
1,928,448 logical document-code bytes. These counts do not measure I/O,
hardware work or retrieval quality. The 384D test uses the same CMake and
CTest targets above; historical evidence at the pinned 4D HEAD is unchanged.

Windows x64 GNU 15.2 and MSVC 19.44 Release passed all three target CTests.
Only the route and builder compilation units need the strict FP flags. The
default configuration omits both units; the research-enabled install still
excludes their internal headers. The next consumer must supply the typed
canonical revisions and a scoped MDBX publication plan before durable use.

## Stage posting reads behind the native route

The staged control starts from [#809](https://github.com/LimiNode/agent-memory-cpp/pull/809)
`9bcc4cfd024e291167aaad58713e62ed2d8f2948`. It separates the K1/K16 route
parameters from the postings. The address descriptor keeps the declared
posting count but not the ordinals. The existing builder and in-memory input
shapes remain unchanged; the in-memory route validates its full partition,
splits out its owned postings and runs the same staged path.

Rank the three address streams first, without calling the posting reader.
During fusion, admit the next winning list against the remaining posting
budget before requesting it by numeric seed and address. The reader lends
an exact-length ordinal list, which can reuse scratch after traversal.
Unopened postings are not requested, even if they ranked above other lists
within a stream. A missing, wrong-length or invalid list is an error, not
exhaustion. The router validates admitted list lengths and visited ordinals;
its declared counts do not prove that the external lists cover the declared
population. The storage caller must provide a same-generation reader and
establish that full partition separately at activation.

The focused route control matches the memory path for all result fields and
checks a hand-enumerated sequence of `seed/address` calls. It includes a
completely duplicate posting, a changed winner on a second query, whole-list
overshoot, streams exhausted, and no next call on target or one-short posting
budget. The fixture refuses incomplete declared counts, wrong-length,
missing, duplicate and out-of-domain ordinals. The 5,184-row builder control
still checks the 5,000-unique target and shared INT8 ranking. This is a staged
read mechanism test, not MDBX I/O, learned routing, corpus completeness, or
query latency evidence.
