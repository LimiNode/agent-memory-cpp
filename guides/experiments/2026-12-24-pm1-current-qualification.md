# PM1 Current bounded-root qualification

Date: 2026-12-24

This is an independent qualification receipt for the bounded Current-root
change in PR #870. It is not a production-activation decision and it does not
replace the #699 performance criterion.

## Exact input

* PR: [#870](https://github.com/LimiNode/agent-memory-cpp/pull/870)
* head: `a61b0e06b7a2cc10178f72e7ff7f5b7b1b8f7902`
* implementation: `1033e16580c68b17bd1832817b229dba62b8d886`
* direct parent (documentation): `cc01d08a2c096fb0f28cacd54140db891653f293`
* base: `main` at `1682c0be6d183244401bb4eb4c32e19796cb8b0d`
* dependency: bundled libmdbx `0.14.4`, mdbx-containers `v1.0.0-714-gb28ce3a`

The tested worktree was `E:/_repoz/agent-memory-cpp/.worktrees/episode-roots`.
It was clean before the run. No source, schema, dependency pin, or CI change
was made during this qualification.

## Build

Compiler: MSVC 19.44.35228.0, Visual Studio 17 2022, x64, `Release`.

```text
cmake -S . -B tmp/pm1-870-build -DCMAKE_BUILD_TYPE=Release \
  -DAGENT_MEMORY_BUILD_TESTS=ON -DAGENT_MEMORY_ENABLE_JSON=OFF \
  -DAGENT_MEMORY_ENABLE_MDBX=ON -DAGENT_MEMORY_MDBX_DEPS_MODE=BUNDLED
cmake --build tmp/pm1-870-build --config Release --parallel 4
```

The configure and build completed successfully. Existing compiler warnings in
the repository and dependency headers were not promoted to failures.

## Focused replay

The following 23 tests were selected because they exercise the bounded Current
path and its neighbouring correction, recovery, episode, and concurrency
contracts:

* `agent_memory_conversation_current_cache_test`
* `agent_memory_conversation_durable_state_qualification_test`
* `agent_memory_conversation_durable_current_regression_test`
* `agent_memory_conversation_durable_correction_process_test`
* `agent_memory_conversation_durable_process_test`
* `agent_memory_conversation_durable_correction_test`
* `agent_memory_conversation_durable_correction_failure_test`
* `agent_memory_conversation_durable_native_failure_test`
* `agent_memory_conversation_durable_boundaries_test`
* the five `agent_memory_conversation_durable_failure_test_*` cases
  (create, composite_import, edit, tombstone, restore)
* `agent_memory_mdbx_conversation_durable_test`
* `agent_memory_conversation_current_runner_controls`
* `agent_memory_mdbx_conversation_episode_memory_test`
* `agent_memory_conversation_selected_roots_test`
* `agent_memory_conversation_selected_roots_cached_test`
* `agent_memory_mdbx_runtime_episode_memory_test`
* `agent_memory_episode_destination_process_test`
* `agent_memory_episode_destination_copy_test`
* `agent_memory_episode_host_serialization_test`

Command:

```text
ctest --test-dir tmp/pm1-870-build -C Release --output-on-failure \
  -R "agent_memory_(conversation_current_cache|conversation_durable_(state_qualification|current_regression|correction_process|process|correction|correction_failure|native_failure|boundaries|failure_test.*)|mdbx_conversation_durable_test|conversation_current_runner_controls|mdbx_conversation_episode_memory_test|conversation_selected_roots.*|mdbx_runtime_episode_memory_test|episode_destination_(process|copy)_test|episode_host_serialization_test)"
```

Result: **23/23 tests passed**, total test time 100.85 seconds.

As a broader regression check, the same build then ran the complete CTest
registration: **138/138 tests passed**, total test time 131.13 seconds. The
focused result above is retained because it identifies the bounded-root
contract explicitly; the full run does not widen that contract.

The exercised assertions include the 64/65/341/342/512 message boundaries,
first/last and scattered selected roots, both cache modes, cumulative source
budgets, correction/edit, tombstone, restore, ambiguous state, reopen, and
readers concurrent with a writer. The test suite also checks that a partial
Current fold does not publish an unverified prefix.

## C++17 API shape

The bounded route is deliberately a small extension of
`IConversationHistory`; it does not introduce a second Current service:

```cpp
#include <agent_memory/storage/ConversationStore.hpp>

const std::vector<agent_memory::EntryId> roots{
    agent_memory::EntryId{1}, agent_memory::EntryId{65}};
const auto read = history.read_current_roots(access, conversation, roots, limits);
if (read.status == agent_memory::ConversationReadStatus::Complete) {
    // In EntryId order. Complete can include Deleted and Ambiguous.
    // Check each live state and exact content/state references before use.
    consume(read.messages);
} else if (read.status == agent_memory::ConversationReadStatus::BudgetExhausted) {
    // Retry the same roots with a new call/frontier if the host permits it.
    retry_same_roots();
}
```

`read_current_roots` accepts 1–64 distinct nonzero roots. The episode recipe
still accepts at most eight. Each call observes one fresh frontier and returns
no continuation. A new call is not a retry pinned to the previous snapshot.
Do not substitute historical `read_exact`, or use a partial fold as evidence.

## What this establishes

The PR's selected-root route can validate requested roots at one Current
frontier without returning a complete output page. Episode publication is a
separate operation under the existing host serialization contract. It preserves the
existing fail-closed behaviour when the selected root cannot be established.
The result is a bounded access mechanism for the ConversationEpisodeMemory
caller, not a proof that arbitrary cold Current reads are constant-time.

## Fresh-process screen: ordinary pages only (corrected 2026-12-24)

After the replay, the standalone `conversation-current-screen` target was
rebuilt from the same #870 worktree and run against two newly authored,
verified fixtures. This is a small reproducibility screen, not the #699
long-session matrix and not a controlled OS cold-cache measurement. The
screen used cache capacity `0` with the build-time option
`AGENT_MEMORY_QUALIFICATION_CURRENT_CACHE=OFF`. The timing loop in
[the exact driver](https://github.com/LimiNode/agent-memory-cpp/blob/a61b0e06b7a2cc10178f72e7ff7f5b7b1b8f7902/tools/agent-memory-bench/conversation_durable_current_screen.cpp#L489)
calls `read_current` for frontier zero, **not** `read_current_roots`.

The executable SHA-256 was
`ffdd097251052d132fb85a4d8e9797faa99502447c5914b65dfaf60d2f646718`.
The retained `summary.json` files have SHA-256
`f21be1fd3335a3c600433d781c152f625ed70c650b6d5423b89a77fb71e3fe01`
(64 roots) and
`3445e1216bcdb6fc1e6e6afd4543ac760766186943b7e798cd9bb93414eb1a87`
(512 roots).

| roots | regime | page | fresh processes | warm repeats | fixture SHA-256 | open + first page p95 | warm sequence p95 | refused |
| ---: | --- | ---: | ---: | ---: | --- | ---: | ---: | ---: |
| 64 | `edit8` | 32 | 10 | 100 | `ae4af30f79ef0b79c38b8cb8581afedd976375b0afbaa234310e1ad057b490af` | 10.85 ms | 10.42 ms | 0 |
| 512 | `mixed` | 32 | 10 | 50 | `ff3d47cf26d6d3410f46d46da3e00f89506f39397fbd6030f88dd74384860507` | 11.37 ms | 95.90 ms | 0 |

Both fixtures passed the oracle before timing and were byte-identical after
the run. The 64-root oracle checked 576 canonical rows and 256 messages; the
512-root oracle checked 616 canonical rows and 1,433 messages. The reported
percentiles use sorted[floor(p × (n−1))], i.e. rank nine of ten for fresh
p95. The two sequences contain two and sixteen pages respectively, with
different edit patterns and repeat counts. These numbers measure neither
scaling at fixed workload nor selected-root latency. This correction
supersedes the interpretation at `81f45a6d`, not the original samples.

## Cross-check against the PM1 consumer

[PM1 at 2df57e84](https://github.com/LimiNode/agent-memory-cpp/tree/2df57e843cc2c7b2775f8c83ec7389107cca0123/tools/personal-memory-lab)
only corrects the native replay path compared with the earlier `296e4d8a`.
The original boundary test intentionally reproduces the old refusal.
For the fixed library only the expectations at publication and inspection
change in `storage.cpp`: expect a valid ID and one current, searchable hit
even when an ordinary 64-message page has a continuation. Same input
messages, limits, and historical checks. The review package includes both
the adapted consumer and this diff, not a replacement of the research PR.

GCC 15.2 MinGW C++17 Release, installed #870 and separately a relocated
combined package at `9383b94aef2bc5c0b153618948ac5008689e0c64`:
4/4 external CTests per configuration. Native replay matched all 80 BM25
orderings on supplied tokens (1,633 hydrations). Across ten conversations,
all 324 witness rows agreed: 81 current initially, 80 after editing 32,
79 after withdrawing 33, 79 on reopen. These are exact-reference results,
not semantic validation of arbitrary claims.

On both binaries the uncached **ordinary page walk** fit in 2,046 visits
at 341 messages but exhausted the cumulative 2,048-visit allowance at 342.
In contrast, **selected-root publication** still succeeded at 342, 384
and 512, with and without cache. These are different operations.

## What remains open

* Cold Current reconstruction is still linear in the visited history. The
  4096-event cold case remains intentionally bounded by the visit budget.
* The [separate lifecycle screen](2026-12-24-current-serving-matrix.md)
  distinguishes this pinned fold from both unpublished point prototypes.
  #699 remains open, including the cold edit8 miss and write-cost review.
* Corrections, tombstones, restore and branching are covered by the focused
  correctness tests, but no production activation or migration is authorized.
* ASan, TSan, DRD and related sanitizer campaigns were intentionally omitted.

Decision: **#870 is eligible for review of bounded-root correctness. Keep
production Current, Product Search, migration and release on HOLD**.
Rebuild static consumers after the history interface extension.
