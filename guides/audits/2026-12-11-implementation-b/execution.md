# Execution and limits

M = `f2045ba62a22bf5edb85a2e023d72f954190eae1`. Linux x86-64, GCC and G++ 14.2.0, libstdc++, C++17, CMake 4.5.1, Ninja 1.13.2, Git 2.56.1, Python 3.12.16. Flat libmdbx, mdbx-containers and Zstd were checked out by the three gitlinks in set 4 of [submodules.tsv](submodules.tsv). The isolated direct system Zstd control in [storage](storage/storage.md) is separate. Test directories and generated files were outside the tracked product tree. Only audit output and its fixtures are intended for this branch.

## Baseline execution

```bash
cmake -S . -B .build/check -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DAGENT_MEMORY_ENABLE_JSON=OFF -DAGENT_MEMORY_ENABLE_MDBX=ON \
  -DAGENT_MEMORY_ENABLE_ZSTD=ON -DAGENT_MEMORY_BUILD_TESTS=ON \
  -DAGENT_MEMORY_MDBX_DEPS_MODE=BUNDLED
cmake --build .build/check --parallel 3
ctest --test-dir .build/check --output-on-failure -j 2 --timeout 180
cmake --install .build/check --prefix "$PWD/.build/installed"
```

The Release cache used `-O3 -DNDEBUG` and project warnings ON. Examples, benchmarks and research tests were OFF. **125/125 passed**, no skipped tests in this configuration. The [named CTest results](checks/ctest.tsv) list tests per trial. A text search for runtime `assert(` and `_ASSERT(` in the tracked tests found no direct calls. Compile-time static assertions are present. This search cannot prove all negative or allocation controls ran in every other configuration. The extra qualification cases illustrate specific blind spots even on the passing baseline.

## Additional source trees

The identity calculations and conflicts are in [integration.md](integration.md). 48 of 52 direct trials with M and 23 of 24 stacked parent trials were clean. Trial trees can be re-created with `git merge-tree --write-tree` using M and the PR head in [heads.tsv](heads.tsv). Export to a fresh scratch directory, populate the flat dependencies at the indicated gitlinks and build there. Use the same CMake settings as the baseline with Zstd OFF for the following CTest trials. Do not materialize unresolved conflict trees as working sources.

| Source | Scope and interpretation |
| --- | --- |
| M + #735, `1d24f7181ed10e62b96db6cd7302a829660338f1` | Only the adapter and its test differ from M. Both files from the trial were compiled directly with G++ at O2, NDEBUG, MDBX enabled and linked before the M archive plus bundled dependencies. Repository candidate-adapter test passed. The separate paired case in CODE-301 establishes the difference against M. |
| M + #754, `a99354e88c8e473e39ecaf207e1bee66ab0260a0` | Release O3. 7/7 CTests passed for Knowledge, projection, manifest, persistent lexical candidates, snapshot retriever, Exact and Raw Markdown. Includes the #751 line. The later #770 verification work is separate. |
| M + #760, `e40a0aa2c015b014b7b6fb6c4e6a4c4e9f927850` | Release with `-O1 -DNDEBUG`. 5/5 passed for catalog, Holds, restart, cohabitation and durable record controls. The restart script uses separate child processes for reservation, CAS, catalog, finalization and release. This Linux result cannot clear the failed MSVC jobs. |
| M + #761, `9ec5661e4c1939855dd205a56dc74dd78e5d15ce` | Release with `-O1 -DNDEBUG`. 3/3 passed for exact source, store and admission. v3 captures a stored exact match. Eligibility observation and persistence are separate operations. It provides no atomic Current fence or cross-context transaction. |
| M + #766, `1d124e489c16912d47e1812a16f946cd229d220d` | The separate CMake trial stopped during configuration. Only the two new R2 implementation files differ under src. A focused G++ O1, NDEBUG, pthread, section-GC build of that implementation and the trial test linked to the M archive and pinned MDBX. The trial Python driver passed, including `native_broken_commit` at test lines 389–409. No CTest count is claimed here. |
| #716, `2a849c3b2f998af990caa789fad15e59b5382fba` | Standalone qualification CMake project, Release. 2/2 passed. Projection controls also ran explicitly. The original and instrumented runs had identical stdout SHA-256 `0239004cdac1472be1734a926d20c431c221b17927d5380064fcd5a1d17b5540`. The independent healthy-frontier check emitted the two different revisions to stderr. See CODE-002. |

Each CTest subset used only the corresponding named targets. Totals are deliberately separate because the suites overlap. [Runtime](runtime/runtime.md), [storage](storage/storage.md) and [search](search/search.md) include direct builds, proofs and expected failing controls. A nonzero outcome from a documented negative reproducer is distinct from a failing stock CTest.

### Profile and recovery checks

Run `bash /absolute/path/to/checks/profiles.sh` in the extracted source roots for #747 and #762 with the flat pins. [The fixture](checks/profiles.cpp) uses a shared host with 4 KiB pages, 40 DBIs, distinct table prefixes, one logical store name and two issued incarnations. Scope, stream, batch and sequence coincide. Names contain zero and high bytes. Two workers launch via a shared start signal. Both profiles commit different bytes, reject a foreign qualified reference, foreign anchor and foreign pin, resolve their own history and preserve results after full context recreation. The original pin fails on reopen. Both versions passed. This checks composition for these histories. It gives no assurance of simultaneous instruction overlap, admission of duplicate host-issued identities, expanded DBI capacity, or protection from host misuse.

#762 `be38713be037dff756af33b76471e5fb804e0f6e` was also exercised with its own `MdbxDurableRecordStore.cpp`, `DurableRecordStore.cpp`, headers, native test and Python driver, linked to M for unchanged supporting symbols and pinned MDBX. G++ O1, NDEBUG, section garbage collection, pthreads. Its `tests/infrastructure/mdbx/check_mdbx_durable_record_store.py` completed, including fresh processes, precommit exit controls, lost acknowledgment and competing writers. Repeating [record_limits.cpp](runtime/record_limits.cpp) on this same combination confirmed **CODE-202 still reproduces**, as do the 64/65 receipt boundary and the 254/255 scale cut. The two input ceilings remain observationally different despite a passing parity suite.

In #762 the recovery reducer holds borrowed request names and receipt pointers. `DurableRecordStore.cpp:137–218,306–354` keeps the request and protected state alive through finish. `MdbxDurableRecordStore.cpp:993–1043` constructs the ordered receipt vector before reduction, fills it before taking addresses, and finishes before destroying the vector or read transaction. The stored last pointer has a live owner along those paths. Cross-process test success is not a device or power-loss test.

### Sanitizers and controls

- ASan + UBSan used `-std=c++17 -O1 -DNDEBUG -g0 -pthread -fno-omit-frame-pointer -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined -fno-sanitize-recover=all`. AMCE compiled its stock test with domain ExternalObjectRef, Conversation, conversation_codec, Artifact, Metadata, KnowledgeUnit, Resource and Sha256. AMXR compiled its stock test, ExternalObjectRef and Sha256 with the M archive supplying additional support. Both completed without sanitizer diagnostics with `ASAN_OPTIONS=detect_leaks=0`. LeakSanitizer could not start under the host tracer. Leak detection is unqualified. An initial direct AMXR link missing supporting types was replaced with the working archive link.
- AMCE reported 20 independent literal goldens, 2,796 truncations, 20,872 bounded mutations and the 32 MiB absolute frame case. AMXR reported 1,448 single-bit variations, 181 truncations and 12 trailing-byte cases. These are repository controls. No independent sustained fuzzing campaign was run.
- TSan used the same optimization and frame settings with `-fsanitize=thread` alone on `tests/storage/durable_record_store_test.cpp`, DurableRecordStore, ExternalObjectRef, KnowledgeUnit and Sha256. Exit 0 with no TSan report. CODE-201 explains why the scheduling assertions leave a gap.
- Linux GCC was the only locally exercised compiler. No local MSVC, MinGW, Clang static analyzer, clang-tidy, cppcheck, full sanitizer matrix, power interruption, large ANN sweep, full-corpus timing, RAM or device-I/O profile was performed. No full fresh post-migration, OS-specific durability or production activation decision follows.

### Binary probes and package control

From this branch with the M archive available, run these probes outside the library target.

```bash
p=guides/audits/2026-12-11-implementation-b/checks
g++ -std=c++17 -O2 -DNDEBUG -Isrc "$p/encode.cpp" .build/check/libagent_memory.a \
  -Wl,--wrap=_ZN12agent_memory35serialize_external_object_ref_bytesERKNS_17ExternalObjectRefE \
  -o .build/encode
.build/encode
g++ -std=c++17 -O2 -DNDEBUG -Isrc "$p/postings.cpp" .build/check/libagent_memory.a -o .build/postings
.build/postings
```

For CODE-003, let P be the prefix containing the installed pinned MDBX provider and wrapper. The first consumer configure is expected to fail. The second is a diagnostic control with a separate build directory and an existing host Zstd CONFIG package.

```bash
cmake -G Ninja -S packaging/consumers/mdbx-installed -B .build/consumer \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.build/installed;$P"
printf 'find_package(zstd CONFIG REQUIRED)\n' > .build/control-zstd.cmake
cmake -G Ninja -S packaging/consumers/mdbx-installed -B .build/withzstd \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.build/installed;$P" \
  -DCMAKE_PROJECT_INCLUDE="$PWD/.build/control-zstd.cmake"
cmake --build .build/withzstd --parallel 2
.build/withzstd/agent_memory_mdbx_installed_consumer
db=$(mktemp -d)/q.mdbx
.build/withzstd/agent_memory_conversation_durable_installed_consumer create "$db"
.build/withzstd/agent_memory_conversation_durable_installed_consumer verify "$db"
```
