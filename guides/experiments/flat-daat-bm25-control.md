# Flat DAAT BM25 control

December 2026; base `53301b1e`. Can a document-at-a-time (DAAT) merge keep
only a bounded top-K while preserving the complete term-at-a-time (TAAT)
BM25 scores and cutoff of the persistent lexical reference?

`FlatLexicalIndex` stores a numeric `KnowledgeUnitId` map per token, so
`postings()` returns strictly increasing unit IDs. On the inspected #808
HEAD `66471e97`, B1 likewise sorts postings by unit ID after selective
materialization. The adapter loops in query occurrence order, including
repeats; it adds one `float` contribution per eligible occurrence and
resolves equal scores by ascending unit ID. The DAAT control advances
one cursor per query occurrence (backing arrays are shared). It checks
eligibility before scoring each unit and adds contributions in the
original occurrence order. The worst-first heap stores at most K scores.
The scored-unit cap is not K and does not permit stopping at the first K.

The [fixture](../../tests/lexical/flat_daat_control.cpp) compares against a
term-at-a-time oracle that enumerates raw document tokens. Both use the
existing `bm25_term_score`, so this tests evaluation order and selection,
not an independent formula. In the nine-document fixture, 51 posting
occurrences are visited and seven eligible units are fully scored. The
denied unit would win if eligible. Retired and unknown terms consume no
visits. Equal scores span the cutoff with numeric IDs, including one above
32 bits; a near tie retains the score lead of the larger ID. The repeated
term fixture checks that sorting query occurrences changes the FP32 sum.
One-short visits and scored-unit limits independently refuse the operation
without releasing previously retained hits. An all-denied query still
charges the visits, but never scores a unit.

Windows x64 GNU 15.2 and MSVC 19.44 Release passed both focused CTests.
The DAAT target is absent when research tests are disabled.

This reference materializes the complete selected lists before DAAT and
does not bound that acquisition or prove any I/O or latency benefit. The
visit allowance counts processed occurrences, not cursor-head probes.
There is no partial posting window, pruning, persisted state, or product
gate change. Before a production comparison, use borrowed/streamed lists
under the same read frontier, keep acquisition caps, and preserve the
candidate window needed for later admission and hydration (not final K).

```powershell
$build = '.build/flat-daat-control'
cmake -S . -B $build -DAGENT_MEMORY_ENABLE_MDBX=OFF -DAGENT_MEMORY_ENABLE_JSON=OFF -DAGENT_MEMORY_BUILD_TESTS=ON -DAGENT_MEMORY_BUILD_RESEARCH_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build $build --config Release --target agent_memory_flat_daat_control agent_memory_flat_lexical_index_test
ctest --test-dir $build -C Release --output-on-failure -R '^agent_memory_(flat_daat_control|flat_lexical_index_test)$'
```
