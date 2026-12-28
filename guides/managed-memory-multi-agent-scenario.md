# Multi-agent managed-memory scenario

`examples/multi_agent_memory.cpp` is a deterministic C++17 integration smoke
test for the managed-memory vertical slice. It models three principals working
on one project:

* agent A publishes and corrects a task and updates instructions;
* agent B accepts the task, is rejected when it tries to edit instructions,
  then resumes from a rebased view after A's correction;
* agent C publishes an independent review.

The scenario uses `ManagedMemoryFacade` over one
`InMemoryCanonicalContentStore`. The facade stores only scoped bindings and
revision references; canonical text remains in the content store. Host policy
decides which principal may edit each named block. A stale B revision must
return `Conflict`, and the denied instructions edit must return `Denied`.

The example also records three host-owned action receipts in
`InMemoryDurableRecordStore`. These receipts are deliberately separate from
the facade's alias snapshot: operation receipts and cross-store atomicity are
host persistence responsibilities, not an implicit second text store.

## Local reproduction

From a clean checkout, configure without optional backends and build the two
scenario targets:

```powershell
cmake -S . -B .build-scenario `
  -DAGENT_MEMORY_BUILD_TESTS=ON `
  -DAGENT_MEMORY_BUILD_EXAMPLES=ON `
  -DAGENT_MEMORY_ENABLE_MDBX=OFF `
  -DAGENT_MEMORY_ENABLE_JSON=OFF
cmake --build .build-scenario --target `
  agent_memory_multi_agent_memory `
  agent_memory_multi_agent_memory_scenario_test
ctest --test-dir .build-scenario -C Debug `
  -R agent_memory_multi_agent_memory_scenario_test --output-on-failure
```

The executable prints the final task, review, and receipt count. The test does
not require MDBX, JSON, an LLM, or a second storage architecture.

## Scope boundary

This is an application-level vertical slice, not a claim that the facade
already provides durable binding metadata or durable operation receipts. A
host that needs process-restart durability must persist
`ManagedMemoryFacade::snapshot_bindings()` and its retry receipts using the
chosen durable backend, then restore and validate them after reopening the
canonical store.
