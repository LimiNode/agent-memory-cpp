# Dependencies

## External Layout

Project-owned source dependencies live as flat Git submodules under
`external/`:

```text
external/
    libmdbx/
    mdbx-containers/
    simdcomp/
```

Do not add project-owned dependencies as nested submodules inside another
dependency just because the upstream project supports that layout. If a
dependency needs another dependency and both are owned by this checkout, keep
them as siblings under `external/` and pass targets through CMake.

## CMake Direction

Optional dependencies must stay behind CMake options and implementation
adapters. The core domain and contract layers remain dependency-free.

Preferred lookup order:

1. Reuse an already existing parent-provided CMake target.
2. Use a flat source dependency from `external/`.
3. Use an installed package when the selected dependency mode allows it.
4. Allow upstream fallback logic only as a last resort.

Avoid making `BUNDLED` a strict override over parent-provided targets. Parent
projects must be able to keep the dependency graph flat.

`AGENT_MEMORY_MDBX_DEPS_MODE` is forwarded to the source build of
`mdbx-containers` and controls how MDBXC provides libmdbx. It is not a strict
global selector for how `agent-memory-cpp` finds `mdbx-containers` itself.

## MDBX Chain

`agent-memory-cpp` owns these flat submodules for MDBX-backed storage work:

- `external/libmdbx`
- `external/mdbx-containers`

When `AGENT_MEMORY_ENABLE_MDBX=ON` and local source dependencies are present,
the build adds `external/libmdbx` first. `mdbx-containers` then sees the MDBX
target as parent-provided and exposes `mdbx_containers::mdbx_containers`
without creating a nested MDBX checkout.

Initialize dependencies with:

```bash
git submodule update --init external/libmdbx external/mdbx-containers
```

Use `AGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR` only as an override for a custom
`mdbx-containers` checkout. The default source checkout is
`external/mdbx-containers` when it exists.

Connection ownership, attached/shared MDBX contexts and transaction boundaries
are specified in
[`storage-backend-integration-roadmap.md`](storage-backend-integration-roadmap.md);
this dependency guide only owns the CMake lookup and flat-submodule topology.

### Provider copy qualification

The flat libmdbx pin is [v0.14.4](https://github.com/erthink/libmdbx/tree/v0.14.4)
(`a032e40c1c06eaf695a163cfc32d4a01ffb8b26c`). The previous development
snapshot `fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f` can report success for a
non-compacting copy that reopens without the expected tables. See the
[upstream fix](https://github.com/erthink/libmdbx/commit/a3e890aab2ed0e9bdab5ac36c385c45993b2a709).
Do not rely on such copies without independent content verification.
Changing the provider cannot recover missing contents in an existing copy.

For any substitute provider, run `agent_memory_mdbx_provider_backup_test`
with MDBX enabled. Separate read-only processes check two named tables in
normal and compact copies after the writer changes and closes the source.
This tests the provider, not a backup API for Agent Memory, CAS retention,
an online consistency guarantee, a migration or device-level durability.

## SIMDComp Benchmark Adapter

`external/simdcomp` pins `fast-pack/simdcomp` for the optional x86/SSE2
BP128 codec benchmark. It is not a core-library dependency and it does not
define the durable on-disk representation. Non-x86 builds retain the portable
scalar decoder and report that the SIMDComp treatment is unavailable.

Initialize it with:

```bash
git submodule update --init external/simdcomp
```

## Optional Unicode lexical lookup

`AGENT_MEMORY_ENABLE_UTF8PROC` is OFF by default. When ON, supply
`utf8proc::utf8proc` or install utf8proc 2.10+ and include the prefix in
`CMAKE_PREFIX_PATH` at build and consumption time. The static library links
the provider privately. No automatic download, submodule or provider headers
in public interfaces. Reproduction used the upstream
[v2.12.0](https://github.com/JuliaStrings/utf8proc/tree/79cdd5ab40c79afa559f689ffc13b76812dee1ac)
static package. Check its MIT and Unicode data notices when redistributing.

Parent integration check: configure `packaging/consumers/add_subdirectory`
with `AGENT_MEMORY_SOURCE_DIR` and `AGENT_MEMORY_TEST_UTF8PROC_SOURCE`
pointing to the two sources. Build and run the consumer. This intentionally
enables Agent Memory install rules but keeps the parent provider out of
all export sets. Installed static consumers still supply their own provider.

Use `UnicodeTokenizer::available()` to select explicitly. Construction
without the provider throws; it never silently downgrades an existing index.
The standard tokenizer remains the dependency-free default. The optional
adapter validates UTF-8, separates non-ASCII punctuation, symbols, spacing
and controls, reuses standard tokenization for code, paths and numbers and
normalizes original token spans. It is not full word or grapheme segmentation.
Opaque canonical text and original source byte ranges never change.

For general text prefer NFC with case folding. Compatibility folding (NFKC)
can merge distinct identifiers: select it only where explicitly intended.
For case-sensitive source turn off both Unicode folding and the existing
ASCII lowercase option. No transliteration, language detection, automatic
stemming or cross-script equivalence. Malformed UTF-8 throws before any
result is returned. Preserve the tokenizer fingerprint (including provider,
Unicode data and options) with derived indexes, and rebuild them on drift.

## Planned Optional Dependencies

Future optimization work may add optional dependencies, but each must stay
behind a CMake option and an adapter boundary:

- Zstd for text/chunk compression and benchmarked bucket compression.
- Eigen for zero-copy math views and scoring/reranking helpers.
- simdutf for fast UTF-8 validation and UTF-8/UTF-32 transcoding in tokenizer
  adapters. It is not a normalization, stemming, or search engine dependency.
- utfcpp as a lightweight scalar UTF-8 validation, conversion, and code point
  iteration fallback when simdutf is not needed or not available.
- ICU for Unicode normalization, case folding, locale-aware segmentation, and
  other heavyweight tokenizer behavior when the std-only tokenizer is not
  enough.
- Miniz/zlib or LZ4 only as later codec alternatives when justified.
- Xapian or PISA only as optional lexical search adapters or optimization
  references after the project-owned `ILexicalIndex` contract and in-memory BM25
  baseline exist.

Planned options should be introduced only with corresponding implementation:

```cmake
AGENT_MEMORY_ENABLE_ZSTD
AGENT_MEMORY_ENABLE_EIGEN
AGENT_MEMORY_ENABLE_SIMDUTF
AGENT_MEMORY_ENABLE_UTFCPP
AGENT_MEMORY_ENABLE_ICU
AGENT_MEMORY_ENABLE_XAPIAN
AGENT_MEMORY_ENABLE_PISA
```

Planned public feature macros:

```cpp
AGENT_MEMORY_HAS_ZSTD
AGENT_MEMORY_HAS_EIGEN
AGENT_MEMORY_HAS_SIMDUTF
AGENT_MEMORY_HAS_UTFCPP
AGENT_MEMORY_HAS_ICU
AGENT_MEMORY_HAS_XAPIAN
AGENT_MEMORY_HAS_PISA
```

Define feature macros consistently as `0` or `1` once the corresponding option
exists.

Do not make Eigen, Zstd, Unicode backends, or external lexical engines part of
dependency-free public contracts.

Persist source and chunk text as UTF-8 by default. UTF-32/code point buffers are
allowed as temporary tokenizer internals or benchmarked derived artifacts, not
as the default storage representation.
