# Modern R4 compact candidate composition: synthetic control

Date: 2026-12-12. This is a functional C++17 control, not a reconstruction of
the historical population or a quality, throughput, or deployment receipt.
The prospective dependency tree pins three exact sources:

- [#791 three-stream K1/K16-max route](https://github.com/LimiNode/agent-memory-cpp/pull/791):
  `e3b0e1a9a9cec8aea08d03a23f20227f17a19cd7`.
- [#789 shared reconstructed INT8 cosine](https://github.com/LimiNode/agent-memory-cpp/pull/789):
  `eb8e3f2b2bb64d490b80eee88bbe9ccbaf74946a`.
- [#771 packed THQ4 interval-squared ADC](https://github.com/LimiNode/agent-memory-cpp/pull/771):
  `5ab8c76b21dba0095f6a7e045ab96f2399473362`.

The [fixture](../../tests/index/r4_compact_matched_composition_test.cpp)
builds the same seven document ordinals into three synthetic, independent
posting partitions. It encodes one INT8 and one THQ4 representation per
document. Each of three new queries executes the native route once and
verifies all seven ordinals occur exactly once. Both arms consume that
same route result and use the exact same INT8 final scorer:

- A: route, then score all candidates with reconstructed INT8 cosine.
- B: route, select by increasing THQ4 interval-squared ADC (numeric unit
  ID ascending at equal cost), then score only that shortlist with the
  same INT8 cosine.

The tiny integer coordinate set permits exact INT8 representation at scale
one. An independent exhaustive cosine oracle on the original coordinates
checks the unfiltered order, not candidate count alone. With a keep-all ADC
shortlist, both arms give the same order and final scores. A one-row
shortlist preserves both axis-query leaders but loses the third query's
leader: `[7,1,0]` and `[1,1,0]` occupy the same THQ interval, so ADC selects
the lower ID 1, while exact cosine and A select ID 6. This is an intentional
visibility control for prefilter loss, not an estimate of fixture-independent
recall. It must not be hidden by averaging.

For these 3D inputs, A scores seven INT8 codes (21 code bytes); B scores
seven THQ4 codes (7 code bytes) and one INT8 code (3 code bytes). The
fixture holds two representations in B (4 raw code bytes per document,
versus 3 in A). These are counted code bytes, not file or allocation
measurements. The proposed 384D profile must separately account for
392-byte INT8 control rows and 96 additional THQ4 code bytes per document
(488 combined), plus model, layout and publication costs. Acquisition,
threshold preparation and postfilter sorting are not free or timed here.

The control rejects undersized limits in each arm, malformed packed padding,
missing INT8 codes, invalid ordinals and router refusal without releasing a
partial comparison.
The fixture produces and queries THQ codes with one model instance; it does
not qualify cross-profile identity, trained learned-R0 routing, canonical
publication coverage, host authorization or source-byte release. No archived
candidate streams, old receipts, final production backend, defaults or schemas change.

On Windows x64, GNU 15.2.0 Release passed the matched control and all three
dependency controls (4/4 CTest). MSVC 19.44.35228 passed the same matched
control compiled with `/O2 /fp:strict`. Both runs disabled MDBX and JSON.

```powershell
cmake -S . -B C:/tmp/am-r4-compact-replay -DAGENT_MEMORY_ENABLE_MDBX=OFF -DAGENT_MEMORY_ENABLE_JSON=OFF -DAGENT_MEMORY_BUILD_TESTS=ON -DAGENT_MEMORY_BUILD_RESEARCH_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build C:/tmp/am-r4-compact-replay --config Release --target agent_memory_r4_compact_matched_composition_test
ctest --test-dir C:/tmp/am-r4-compact-replay -C Release --output-on-failure -R '^agent_memory_r4_compact_matched_composition_test$'
```
