# Shared Raw Markdown corpus: BM25 and exact dot example

Date: 2026-12-10. Runner source:
`cc702f72a098f5cb558b82690d16984b6d889521`, based on
`9fc18c6cf0bd3fca37df127a03509bc39bc211da` from
[the real BM25 frontier study](2026-12-10-real-product-search-frontier.md)
([PR #724](https://github.com/LimiNode/agent-memory-cpp/pull/724)).

**GO for the bounded example only.** The
[`shared-corpus-lexical-and-exact-dot` control](../../tools/real-product-search-frontier/frontier.cpp)
uses the same Raw Markdown corpus, scope, table prefix and canonical unit
IDs for both paths. It verifies source bytes through the existing hydrator.
With two documents, BM25 favors the more frequent term at equal document
length; the independent dot oracle for `q=(1,0)` gives scores 1 and 2
and chooses the other document. A third document becomes the BM25 winner
when indexed in flat-v2. The old selected dot generation still returns the
same two exact scores, but the comparator detects missing canonical
membership and returns `IncompleteGeneration` with no bytes. Publishing
and activating the three-member generation restores a complete result for
this fixture; the new document's literal vector score is 3.

The combined replay passed **20/20 controls**: the 19 existing controls
(including the external-process write) plus the named shared-corpus control.
This is not qualification of arbitrary scopes, live authorization,
single-snapshot reads, hybrid fusion, or ANN. The vectors are literal, not
outputs of an embedding model.

## What ran

On Windows, MinGW GCC 15.2 compiled the single runner translation unit as
C++17 with `-O3 -DNDEBUG`. It linked against unchanged archives from the
original standalone CMake build. This revision was **not** rebuilt with
CMake or run in hosted CI. The Python runner exercised the newly linked
executable and kept the fixtures; output and fixtures used 3.81 MiB and
left 15.35 GiB free on the experiment drive.

| Artifact | SHA-256 |
|---|---|
| Reused `agent-memory/libagent_memory.a` | `b2f944aeae821170fbcadcc3d4f28083b2bf53824de4b78fcb68875c60ba0ce5` |
| Reused `_deps/libmdbx/libmdbx.a` | `7205eca48e13537919e2e9ffde24eea507330ce1e94baadd28c0ddfc93ef15a8` |
| Linked `shared_corpus_frontier.exe` | `0634600f6614115c0edaab42fbbabec89715f534937c457e09c89ac42386cf98` |

## Reproduce from source with CMake

Use the runner revision named above, the pinned submodules, GNU and Ninja
on PATH, and a fresh fixture path under a test-owned directory. Check the
disk reserve before building; the commands below create a normal CMake build.

```powershell
git submodule update --init external/libmdbx external/mdbx-containers
$sharedCorpusBuild = 'E:/experiment-builds/shared-corpus-frontier'
$sharedCorpusFixtures = 'E:/experiment-builds/shared-corpus-frontier-fixtures'
cmake -S tools/real-product-search-frontier -B $sharedCorpusBuild -G Ninja -DCMAKE_BUILD_TYPE=Release -DAGENT_MEMORY_ENABLE_JSON=OFF
cmake --build $sharedCorpusBuild --target real_product_search_frontier --parallel 5
python tools/real-product-search-frontier/run-controls.py "$sharedCorpusBuild/bin/real_product_search_frontier.exe" $sharedCorpusFixtures
```
