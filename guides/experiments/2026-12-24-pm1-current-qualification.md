# PM1 Current bounded-root qualification

Date: 2026-12-24

This is an independent qualification receipt for the bounded Current-root
change in PR #870. It is not a production-activation decision and it does not
replace the #699 performance criterion.

## Exact input

* PR: [#870](https://github.com/LimiNode/agent-memory-cpp/pull/870)
* head: `a61b0e06b7a2cc10178f72e7ff7f5b7b1b8f7902`
* implementation parent: `1033e165`
* base: `main` at `1682c0be`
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
* the four `agent_memory_conversation_durable_failure_test_*` cases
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
    // messages are in EntryId order and contain no partial view.
    consume(read.messages);
} else if (read.status == agent_memory::ConversationReadStatus::BudgetExhausted) {
    // Retry the same roots with a new call/frontier if the host permits it.
    retry_same_roots();
}
```

`read_current_roots` accepts at most 64 distinct roots. It returns no
continuation and never turns a partial fold into a published prefix. The host
must decide whether a retry is appropriate; the library does not silently
switch to an unpinned current generation or to historical `read_exact`.

## What this establishes

The PR's selected-root route can validate and publish requested roots at one
Current frontier without requiring a complete output page. It preserves the
existing fail-closed behaviour when the selected root cannot be established.
The result is a bounded access mechanism for the ConversationEpisodeMemory
caller, not a proof that arbitrary cold Current reads are constant-time.

## What remains open

* Cold Current reconstruction is still linear in the visited history. The
  4096-event cold case remains intentionally bounded by the visit budget.
* No fresh long-session latency/RSS campaign was performed here; #699 remains
  the required comparison against cache and long-session behaviour.
* Corrections, tombstones, restore and branching are covered by the focused
  correctness tests, but no production activation or migration is authorized.
* ASan, TSan, DRD and related sanitizer campaigns were intentionally omitted.

Decision: **accept #870 as a qualified bounded-root research/implementation
delta; keep production Current, Product Search, migration and release on
HOLD**.
