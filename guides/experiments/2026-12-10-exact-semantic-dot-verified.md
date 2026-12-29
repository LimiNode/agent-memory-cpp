# Exact Semantic dot with verified Raw Markdown bytes

Date: 2026-12-10. Baseline: `main@07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`.
Executed clean source: `18fa3ddd54e722c02e8d86fbc5ba5676cedd2e30`.
See [source-bound receipt](2026-12-10-exact-semantic-dot-verified.receipt.json).

## Question and setup

Can an existing durable dot result be linked to the exact retained source
bytes, while refusing release after an intervening generation switch or
when a new canonical member has no embedding in the selected generation?
This is a standalone bounded research fixture, not a production route.

The probe reuses the [Raw Markdown generation fixture](../../tests/infrastructure/mdbx/exact_generation_fixture.hpp),
the [stored exact dot generation and admission](../index-lifecycle-roadmap.md#opt-in-exact-semantic-integration-slice-2026-11-22),
and the [authoritative article hydrator](../../src/agent_memory/infrastructure/mdbx/MdbxAuthoritativeArticleHydration.hpp).
In one owned continuously open MDBX environment, it captures a native read
ID before pinning/querying the selected generation, then calls the hydrator
for the highest-scoring admitted result and captures a fresh native read ID
before release. The inner operations use their existing separate bounded
transactions and return owned values. No read transaction spans CAS I/O.
An intervening commit makes the outer fixture discard pending bytes; actual
CAS checks remain necessary and separate.

All active canonical units in this tiny known scope are expected to have
vectors. Compare the entire fixture scope's eligible canonical ID set with
all admitted hits before hydration. This checks more than the selected
generation's self-reported cardinality but is **not** a production coverage
oracle. It uses separate component read calls, bounded here by the same
short-ID bracket; it does not install a whole-query shared transaction or
prove visibility for concurrent changes to an external policy. The required
host predicate is constant-true **fixture data**, not authorization.

## Executed result

GNU/MinGW 15.2.0 Release built the standalone executable with
`-std=c++17` and pinned bundled MDBX. Three separate processes exited 0;
8 checks passed. Winners and scores are fixed independently of the
retriever by the analytic dot inputs and Markdown source-range fixtures.

| Scenario | Observed |
| --- | --- |
| Create/reopen, stable selected generation | Both processes select `selected-a`, verify the resource and return 31 exact Markdown bytes at score 4. Each process has equal T0/T1 IDs; absolute IDs are not compared across environments or process lives. |
| Active generation changes after inner hydration final check | `selected-a` hydrates internally; one committed activation changes T0/T1 (145 → 146). Outer fixture returns zero bytes. In the next stable call `selected-b` returns the different expected source at score 4. |
| New canonical member missing from selected generation | IDs stay equal (202 → 202) and both old ranked rows still admit. Set coverage is insufficient; report non-complete before hydration, return zero bytes. After explicit build/activation with that member, it wins at score 8 and returns its 27 bytes. |
| Source supersedes between ranking and hydration | Inner admission rejects old source provenance; the outer read ID also changes. No bytes returned. |
| CAS corrupt, no MDBX write | IDs stay equal (145 → 145). Hydrator reports `CasCorrupt`; no bytes returned. |

Opening a new process is a current-to-current fixture control only; the
existing store constructors run before the bracket. This does not claim
read-only open without transactions, crash recovery, migration or stable
native ID across reopen. The result is **GO** for the test seam, native-ID
bracketing **CONDITIONAL** in the bounded same-open fixture, and a product dot
vertical **HOLD** pending producer coverage, real authorization, safe result
shape and the chosen production validation protocol. No user-facing traces,
top-K refill/cancellation policy, latency, representative quality or release
qualification are claimed. No cosine change; the cosine investigation and
existing installed dot/L2 evidence have distinct scopes.

## Reproduce

From the experiment worktree, use the executed source and a fresh output leaf
under a directory you own. Retain the output, including negative fixtures.

```powershell
git submodule update --init external/libmdbx external/mdbx-containers
$taskBuild = 'E:/_repoz/agent-memory-cpp/.build/exact-semantic-dot-verified'
cmake -S tools/exact-semantic-dot-verified -B $taskBuild -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build $taskBuild --target exact-semantic-dot-verified --parallel 3
$taskOutput = 'E:/_repoz/agent-memory-workspaces/exact-semantic-dot-verified-v1-replay'
New-Item -ItemType Directory -Path $taskOutput
$taskExe = "$taskBuild/bin/exact-semantic-dot-verified.exe"
& $taskExe create "$taskOutput/roundtrip"
& $taskExe reopen "$taskOutput/roundtrip"
& $taskExe controls "$taskOutput/negative-fixtures"
```

All commands should succeed; the negative fixtures pass only by observing
the specified refusal. No production source, schema, package or CI
configuration changed. Raw transcripts and the measured executable stay
local; the compact receipt binds the input blobs, archives and outputs.
