# MDBX #335/#336 downstream corrective qualification

- Date: 2026-11-27. Status: qualification in progress; no merge or activation.
- Base: `agent-memory-cpp@8a092d515f99ed34e50ffbc7642cd2fb80e4ef8d`.
- Dependency pin: `mdbx-containers@b28ce3a969ccde427e699cbb3ece74d35acc08c5`.
- Owner: [dependency policy](../dependencies.md), [historical installed
  consumer](../index-lifecycle-roadmap.md) and [durable conversation
  contract](../conversation-durable-physical-contract.md).

## Question and exact change

Does the merged pin preserve the existing MSVC bulk-retrieval fix and remove
the reproduced successful-diagnostic allocations without weakening coordinated
admission, rollback or uncertain-outcome retry?

Merge receipts are #335 `dc814252ad0c85fc5542ac211ec70f7033760394` and #336
`b28ce3a969ccde427e699cbb3ece74d35acc08c5`. The latter contains original #335
HEAD `c2a2326273a3d85f29283e2cd34942c7b8d72cbd` as an ancestor. Its only
production changes against common base `4ab32b5e...` are concrete-container
`db_load` deduction, lazy `check_mdbx(int, const char*)`, and stack-owned
`Transaction pending` before the manual guard/control-block allocation.
Regression additions cover bulk retrieval and diagnostic/transaction allocation
with sync ON/OFF. `external/libmdbx` remains
`fc8b8e4697e0ef8b2cd5aee1f2d9fb0974fc665f`.

## Historical-consumer guard

The first #705 packaging run (HEAD `59aaa817e30651da0e9f493002a97e97bbd63f35`,
[run 45908535999](https://github.com/LimiNode/agent-memory-cpp/actions/runs/45908535999))
refused before building the historical consumer: the exact external-tree pair
was not audited. This is the intended fail-closed dependency guard, not a
detected persistence incompatibility.

The new directional audit is strictly historical OLD tree
`b949d6822582edc1f445837442b91aabf5093ac6` ->
`f5679c6faf286af65e637301aed320c4e433f918`, with only the exact
`mdbx-containers` gitlink changed. It does not admit arbitrary dependency
updates, altered libmdbx, reversed/incremental transitions or added entries.
`tools/test-exact-generation-upgrade.py` retains old controls and adds explicit
merged-pin controls. Historical replay remains `HISTORICAL_ONLY`, never
numeric migration/activation evidence.

## Observed and outstanding checks

At the initial dependency HEAD, [CI 45908536006](https://github.com/LimiNode/agent-memory-cpp/actions/runs/45908536006)
passed its Linux MDBX lane (116/116 CTests), native MSVC Release/Debug lanes,
MDBX-off platform lanes and CI gate. Packaging installed MDBX/minimal consumers
passed; the historical guard refusal above kept that workflow unsuccessful.
The MSVC Debug allocation-injection suites intentionally skip unsafe checked-STL
injections; a passing Debug job is not evidence that those injections ran.

Exact final-head CI/Packaging, direct allocation counts, GNU local durable
fault/process/concurrency repetition and Linux ASan/UBSan are pending. Existing
tests retain before/after-state validation and idempotent retry even if this
particular post-native-commit allocation disappears. Lost acknowledgment,
process termination, native device errors and power loss remain distinct.
No native device/power-loss result, database migration, valuable-v1-data
inventory, production activation or full bundled-dependency MSVC claim is
made by this corrective pin.

## 2026-11-30 exact-head focused qualification

This follow-up supersedes the pending focused checks above. The tested source
and tests are unchanged at #705 HEAD
`31b7f709e73468c84957b5cde47080de79c2223b`; dependency pins remain `b28ce3a9`
and `fc8b8e46`. No implementation change, test weakening, wider dependency
exception or native transaction bypass was needed. Independent review and the
owner's guarded merge/post-main verification remain separate acceptance steps.

Host: Windows 11 Pro 10.0.26100, Xeon E5-2696 v3; GNU/MinGW 15.2.0 and MSVC
19.44.35228. The sanitizer lane uses WSL Ubuntu, GNU 15.2.0, Linux
`6.18.33.2-microsoft-standard-WSL2`. All three builds use flat pinned dependencies,
MDBX ON and JSON OFF. The normal bundled MSVC build succeeds locally here;
the earlier local bundled-build problem was not reproduced on this tree.

| Executed check | Result |
| --- | --- |
| GNU/MinGW Release, selected durable + bulk-retrieval CTests | **9/9 PASS**, 26.37 s |
| MSVC Release, same selection | **9/9 PASS**, 24.09 s |
| Linux WSL Debug, ASan+UBSan, same selection | **9/9 PASS**, 27.61 s; no sanitizer findings |
| Exact dependency's unmodified diagnostic/lifecycle fixture, sync subsystem OFF/ON | **2/2 PASS** each on GNU/MinGW and MSVC Release |
| `py -3 tools/test-exact-generation-upgrade.py` | **6/6 PASS**; exact directional guard retained |
| Hosted CI [45911170929](https://github.com/LimiNode/agent-memory-cpp/actions/runs/45911170929) and Packaging [45911170930](https://github.com/LimiNode/agent-memory-cpp/actions/runs/45911170930) | Both completed SUCCESS; each reports exact HEAD `31b7f709` |

The nine-test selection is `conversation_durable_{failure,correction_failure,
process,correction_process,native_failure,correction,boundaries}_test`,
`mdbx_conversation_durable_test` and `mdbx_dependency_bulk_retrieval_test`, all
with the `agent_memory_` prefix. It repeats all-before/all-after raw-state
checks, fresh reopen, replay/conflict, six explicit correction rollback hooks,
acknowledged crashes, contended admission/CAS and actual MDBX_BUSY observation.
It does not substitute a return-code-only test for durable state verification.

| Lane | Create failures / precommit | Composite import failures / precommit | Correction failures / precommit | Commit-boundary allocations |
| --- | --- | --- | --- | --- |
| GNU/MinGW Release | 18 / 18 | 53 / 53 | 29 / 29 | 0 |
| MSVC Release | 21 / 21 | 103 / 103 | 61 / 61 | 0 |
| Linux GNU Debug + ASan/UBSan | 21 / 21 | 103 / 103 | 61 / 61 | 0 |

Each tested ordinal propagates an actual `bad_alloc`; precommit failures leave
all three tables/counters unchanged and retry without consumed identities.
MSVC previously measured create 23/import 105/correction 63 allocations,
including one complete-after boundary exception per operation. The present
matrix no longer observes that successful post-native-commit diagnostic
allocation. The independent direct fixture additionally arms the first
allocation failure around successful commit/rollback/read-only reset and
observes zero C++ allocations, with both optional sync-subsystem settings.
Error-code/text and injected commit-error/lifetime checks also pass.

Create/import largest requests remain 434/2771 bytes. Cumulative newly requested
C++ bytes are 1598/25458 (GNU Release), 1886/29586 (MSVC Release), and
1825/28913 (Linux GNU Debug). These are allocation-request counters, not measured
peak live heap, RSS, malloc/mmap, device or latency distributions. Removing one
observed allocation is not a portable promise of zero allocations on every
commit/error/delivery path. Uncertain outcome, all-before/all-after validation
and idempotent replay remain intact; lost acknowledgment is still not rollback.

Builds are retained under canonical `.build/dependency-705-{gnu,msvc,linux-asan}`;
direct diagnostic builds use the `-{gnu,msvc}-diagnostic` suffixes. Raw configure,
build and verbose CTest logs plus `manifest.json` are in
`.artifacts/dependency-705-20261130/`. The manifest records exact SHA-256 values
for the six result logs and the two local reproducer inputs. The Linux command
is `wsl -d Ubuntu -- bash /mnt/e/_repoz/agent-memory-cpp/.tmp/dependency-705-qualify-linux.sh`;
the script records full flags, targets and the CTest regex. It enables
`-fsanitize=address,undefined -fno-omit-frame-pointer` for C/C++, `-g1`,
libmdbx `ENABLE_ASAN=ON`/`ENABLE_UBSAN=ON`, leak detection and halt-on-error;
no sanitizer suppression is used. The direct diagnostic wrapper references the
unmodified dependency fixture and already-built exact libmdbx, not a patched
copy. Preserve these local producer inputs and logs before generated-build
cleanup. CTest wall times above are qualification durations, not benchmarks.

P4-4 Current performance/semantics, the 65,537-admission scale gate, genuine
device/native I/O failures, power loss, valuable-v1-data inventory, migration,
activation and release are **not qualified by this dependency-only receipt**.
MSVC checked-STL Debug allocation injection remains excluded as documented;
the Release matrices above execute every reported injection ordinal. No merge
was performed by this qualification pass.
