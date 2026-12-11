# R2 retained-history scale characterization

Status: **characterization only**. This experiment does not change the R2
format, work limits, integrity contract or production defaults. It measures
the current experimental `MdbxDurableRecordStore` admission path and records
the bounded refusal frontier.

## Question and method

The R2 writer verifies every expected-head stream from sequence 1 in the same
write transaction. For one stream and one record per batch, this should produce
quadratic cumulative verification work. The dedicated
`agent_memory_mdbx_durable_record_scale_test` creates a fresh 4 KiB-page MDBX
profile, appends batches with a four-byte binary payload, and reports elapsed
time inside `append_batch()`, excluding proposal construction and host-side
digest computation. The caller retains the last confirmed head rather than
calling `head()` before each append. It does not impose a latency threshold; the numbers are local
directional evidence, not a serving target.

The scale runs use a finite 4,096-work-item ceiling and request the full
history. Four-byte payloads isolate the row-charge mechanism. A separate 4 KiB
opaque payload approximates a larger checkpoint by size only; it is not an
ADELIA checkpoint or a calibrated size distribution. The `bounded_work_refusal`
run uses `max_guard_rows = 512` to
show that work exhaustion is a semantic refusal rather than a reason to raise
the default budget.

## Result

One local Windows x64, MinGW/GNU 15.2 Release run, MDBX ON, JSON OFF,
libmdbx `fc8b8e4`, `mdbx-containers` `b28ce3a`, 2026-12-11 (CTest 2/2):

| mode | payload | requested | committed | terminal status | cumulative append time | final call |
| --- | ---: | ---: | ---: | --- | ---: | ---: |
| scale | 4 B | 32 | 32 | `Committed` | 23.7 ms | 0.74 ms |
| scale | 4 B | 64 | 64 | `Committed` | 50.5 ms | 0.91 ms |
| scale | 4 B | 128 | 128 | `Committed` | 138.2 ms | 1.43 ms |
| scale | 4 B | 256 | 256 | `Committed` | 362.0 ms | 2.12 ms |
| size sensitivity | 4 KiB | 256 | 256 | `Committed` | 2,345.1 ms | 18.39 ms |
| work refusal | 4 B | 256 | 254 | `ResourceLimit` | 383.4 ms | 1.94 ms |

At 256 four-KiB records, the following probes ran after filling the journal, in
one process without a cache reset. Work ceilings are the first successful
values found by varying each dimension independently while holding the other
at its default. They count charged key/value bytes, not page traffic, bytes
copied, or allocation/RSS.

| probe | elapsed | minimum work items | minimum work bytes |
| --- | ---: | ---: | ---: |
| `head` | 17.67 ms | 516 | 1,141,219 |
| late `read_exact` | 14.54 ms | 516 | 1,141,219 |
| late `lookup_commit` | 14.18 ms | 517 | 1,141,378 |
| `resolve_frontier` | 14.39 ms | not measured | not measured |
| history, pages of 16 | 132.82 ms | not measured | not measured |
| duplicate batch verification | 15.18 ms | not measured | not measured |

The points are consistent with increasing retained-history verification cost,
but they are not a benchmark of another backend or a proof of a specific
latency constant. In the exact one-guard/one-record-per-batch shape the write
path charges `2N + 5` work items before a new admission with `N` prior
records: two metadata gets, one duplicate receipt probe, one head get, one
record and one receipt per prior member, and one end-of-stream seek. At 512
items, append at `N = 253` can charge 511 and succeeds; append at `N = 254`
needs 513 and refuses. At the default 16,384 items, the same count projects
refusal at `N = 8,190`, absent earlier byte or other quota exhaustion. The
default-scale boundary was **not run**. Linux, MSVC, sanitizers,
actual ADELIA checkpoint payloads, allocation/copy counters, reconciliation
timings and cross-process scale are also **NOT RUN**.

## Reproduce

Configure the project with `AGENT_MEMORY_BUILD_TESTS=ON`,
`AGENT_MEMORY_ENABLE_MDBX=ON` and `AGENT_MEMORY_ENABLE_JSON=OFF`, providing
the pinned MDBX dependencies. Build `agent_memory_mdbx_durable_record_scale_test`
and `agent_memory_mdbx_durable_record_recovery_fixture`, then run:

```sh
ctest --test-dir <build> -R '^agent_memory_mdbx_durable_record_(recovery_fixture|scale_test)$' -V
```

## Decision

Do not increase `max_guard_rows` mechanically and do not add a cache or
materialized checkpoint on this evidence. First measure a representative
ADELIA history and define whether the required integrity profile permits a
qualified segment/checkpoint witness. Any optimization must preserve the
distinction between membership verification and historical guard verification.
