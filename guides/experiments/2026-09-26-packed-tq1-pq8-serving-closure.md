# Packed TQ1/PQ8 serving closure (2026-09-26)

## Question

Can the frozen candidate-local TQ1 + PQ8 research arm be served directly from
packed bytes, without reconstructing a `float[384]` document vector, while
preserving the canonical THQ top-128 and quality-gate rankings?

## Setup

The gate uses the canonical 152-query candidate stream, canonical THQ4 codes
and thresholds, the source-bound TQ1 payload, and the frozen strong PQ8 model.
The native C++ scorer builds query LUTs for THQ, packed TQ signs, and PQ8 ADC;
document rows contain packed signs, a residual scale, PQ8 codes, and a final
norm. Two layouts are measured:

| Layout | Persisted side bytes/doc | Purpose |
| --- | ---: | --- |
| final-only | 64 | THQ top-128 goes directly to final TQ1+PQ8 scoring |
| two-stage | 68 | additionally preserves the intermediate TQ norm for a TQ-only arm |

The logical per-document side payload excludes shared model state. The native
scorer model is 399,360 B (THQ centroids plus PQ8 centroids); including the
4,608 B THQ threshold table makes the shared cascade state 403,968 B. The
candidate-local artifact also carries a 4 B/document ID/indexing field that
is not part of a future row-aligned production payload.

This is candidate-local evidence (18,362 payload rows and 152 queries), not a
1M row-aligned serving benchmark.

## Result

The native scorer and independent audit passed for both layouts:

| Check | 64 B | 68 B |
| --- | ---: | ---: |
| THQ top-128 exact parity | 152/152 | 152/152 |
| final PQ8 top-10 exact parity | 152/152 | 152/152 |
| intermediate TQ top-10 parity | not persisted | 152/152 |

The materializer uses the canonical strict zero boundary (`rotated > 0`;
exact zero maps to the negative centroid) and has a regression self-test for
`-epsilon, 0, +epsilon`. Native input validation is fail-closed for offsets,
candidate IDs, strictly increasing payload IDs, finite model/sidecar values and
positive norms. Each replay has a separate native-run receipt binding the
runner, all input files, payload receipt, exact invocation and JSONL output.

An independent Python score replay covered all `152 x 128 = 19,456`
candidate scores per layout. Its fail-closed numerical contract is a frozen
`1e-8` maximum absolute error (finite values required); the observed maximum
was `7.93e-10` for PQ8 and `7.94e-10` for the 68 B layout's intermediate TQ
scores. The replay receipt also binds payload, native JSONL, queries, THQ
bytes, and the replay source SHA. These score checks are stronger than top-10
parity alone.

The 68 B run reports, for query 0, 4.42 ms THQ prefilter, 0.69 ms query
preparation, 0.13 ms top-128 scoring, and 5.24 ms total. These are single
warm-process directional timings, not production latency claims.

The repeated native receipts also provide a bounded comparison point over all
152 queries: the 64 B final-only layout has p50/p95/p99 of 2.8128/3.3195/
3.5893 ms total and 0.0716/0.0928/0.1210 ms for the top-128 packed scorer;
the 68 B layout has 2.7745/3.0412/3.1349 ms total and 0.0748/0.1004/0.1146
ms for the scorer. These numbers are candidate-local (the THQ input contains
about 5,020 candidates per query), host-specific, and are not full-corpus or
MDBX acceptance thresholds.

## Interpretation and limitations

Packed direct scoring is now a reproducible native control for this frozen
research arm. The 4 B layout difference is a real storage-layout ablation:
64 B is sufficient when no intermediate TQ ranking is required; 68 B is
needed when that ranking is part of the cascade. The payload and audit bind
the materializer, source files, payload hash, and native output hash.

The candidate stream is not the full 1M row-aligned payload, query timing does
not include mmap/page-fault behavior, and the scorer is not yet a public
`IVectorIndex` codec. Executed receipts additionally require separate source
and binary hashes plus a build manifest; source-only receipts are incomplete
for native serving claims. A follow-up must materialize all 1M rows and
collect repeated p50/p95/p99 plus encode/materialization throughput and
storage-page measurements. OPQ/direct ADC and native RSLM remain separate open
gates.

## 2026-12-14 internal static-library port

Starting point: `liminode/main` at
`ef99257a5039c64a4c60b0b4123b9967b5d29514`. The bounded question is whether
the already-qualified final-only native scorer can be reused by the static
library without changing its numerical profile, copying the corpus or adding
another public search API. No new training, codec bakeoff or quality trial is
part of this port.

### Disposition and contract

| Existing component | Disposition |
| --- | --- |
| Repository-written `native-tq1-pq-direct-benchmark.cpp` candidate-gate kernel | PORT transform, packed LUTs and reduction order to internal compiled library code |
| Root MIT-licensed C++ source using only standard-library includes | REUSE; no external TurboQuant or Faiss implementation copied/linked |
| Frozen 64 B payload and original native JSONL | REUSE read-only for source-bound replay; no model/payload is committed or redistributed |
| Original runner and independent Python replay | KEEP as historical independent controls; not a second production path |
| TQ1-only and LSQ32 | NOT PORTED; alternatives retain prior research status, not reopened bakeoffs |
| MDBX, encoder/training, model admission from durable descriptors, fresh R4/qrels | QUALIFY SEPARATELY; not supplied by this kernel |

The owning numerical/layout contract is in
[derived representations and codecs](../derived-representations-and-codecs.md#internal-tq1pq8-numerical-kernel).
Two internal classes have concrete ownership roles: the model validates and
owns centroids plus the profile digest; the query owns query-specific LUTs and
rejects mismatched batches. The header is excluded from installation. No
codec registry, virtual dispatch, public Query/Hit/Response DTO, FP32 document
reconstruction or new default is introduced.

The hot loop reads 96 B THQ plus 64 B final code and performs 152 LUT lookups
per row, a TQ scale multiplication and cosine division. It does not scan 384
document floats. The row cap bounds both input bytes and scoring work; all
sidecar checks run before output writes. Model admission and query preparation
are separate from scoring and are not hidden in the per-row measurement.
Byte counts are logical payload/table sizes, not allocator overhead or RSS.
Admission deliberately rejects zero cosine queries and negative residual
scales; the old research harness allowed these inputs. The port claims parity
on the admitted profile, not identical behavior for all harness inputs.

### Reproduction

Configure the usual C++17 static-library tests with JSON/MDBX/research tests
disabled. Build `agent_memory_packed_tq1_pq8_scorer_test`,
`agent_memory_sha256_test`, `agent_memory_asymmetric_binary_signature_scorer_test`
and the local `agent_memory_packed_tq1_pq8_replay` target. Run CTest for those
three test names. The replay target is not a CTest test requiring private data.

`tools/agent-memory-bench/replay-library-tq1-pq8.py` takes `--payload`, `--thq`,
`--queries`, `--native-reference`, `--executable`, `--build-cache` and a new
`--output-dir`. It refuses changed frozen source hashes, repacks only the
selected rows, invokes the library-linked executable and compares every score
and final top10 against the frozen original native output. Its comparator
also rejects an intentional score delta and NaN. Full invocations, source and
binary hashes, CMake cache identity and raw output hashes are retained in the
compact receipt beside this note. Raw replay inputs/outputs stay outside Git
under `E:/_repoz/agent-memory-workspaces/2026-12-14-library-tq1-pq8-v1/`.

### Results and limitations

The [source/binary-bound receipt](2026-12-14-library-tq1-pq8-port.receipt.json)
records both Release runs on Windows 11 / Xeon E5-2696 v3:

| Check | GNU 15.2 | MSVC 19.44 |
| --- | ---: | ---: |
| Focused CTest | 3/3 | 3/3 |
| Independent decoded-vector scores | 256/256 | 256/256 |
| Independent oracle maximum absolute error | `1.67e-16` | `1.67e-16` |
| Historical native scores / maximum absolute error | 19,456 / `0` | 19,456 / `0` |
| Historical final top10 exact queries | 152/152 | 152/152 |
| Warm query preparation median / p95 sample, ms | 0.3082 / 0.4256 | 0.5058 / 0.5462 |
| Warm packed top128 median / p95 sample, ms | 0.0308 / 0.0551 | 0.0268 / 0.0324 |
| Successful batch allocations | 0 | 0 |

Both comparator mutations (`+1e-3` score, NaN score) were rejected. A GNU
`cmake --install` check confirmed the internal header is absent. Existing
warnings outside this change remain in the broader library build; the new
scorer produced no compiler warnings. The test oracle
independently decodes packed coordinates and applies an O(n^2) Walsh matrix
inverse; it does not call the serving butterfly or LUT construction. Its 256
mixed rows exercise every value of each packed byte and compare cosine scores.
It also tests model/profile identity, model/query lifetime independence,
unaligned LE payloads, zero/NaN/infinite query rejection, malformed sidecars,
byte sizes, row budget and no partial writes on validation failure. Zero
residual scale is accepted. An allocation counter covers successful batch
scoring; exact duplicate scores are independent of batch boundaries.

The historical 152-query replay is previously exposed candidate-local
evidence, not fresh or independent qrels. Supplied THQ shortlists are reused,
so this run verifies only the final scorer, not THQ filtering or historical
Modern R4 routing. Timings are one warm-buffer pass on the local host, not
stable p99, cold-MDBX behavior, speedup over another implementation or a
production acceptance threshold. Persisted row authentication, reopen,
update/stale handling, crash recovery, migration refusal and product-path
retrieval remain unimplemented in this slice.
