# Native compressed LSQ cascade result

Date: 2026-09-23
Status: `EXECUTED` / source-bound candidate-local gate

The direct C++ scorer was run twice for each packed Faiss LSQ payload over the
frozen 152-query R4 stream. The timed region contains THQ4 byte-LUT filtering
and direct compressed-code cosine scoring; no FP32 vector is materialized.

| arm | side bytes/doc | warm run | THQ p50/p95/p99 ms | codec p50/p95/p99 ms | total p50/p95/p99 ms |
| --- | ---: | --- | --- | --- | --- |
| LSQ32 | 36 (32 code + FP32 norm) | run 2 | 1.371 / 1.492 / 1.573 | 2.184 / 2.431 / 2.707 | 3.551 / 3.908 / 4.159 |
| LSQ48 | 52 (48 code + FP32 norm) | run 2 | 1.414 / 1.544 / 1.628 | 3.479 / 3.695 / 3.878 | 4.904 / 5.204 / 5.351 |

Independent audits pass for both arms. Ordered top-10 parity is `152/152`;
THQ top-128 set parity is `152/152`. The two ordered THQ differences are
ordering-only numerical/accumulation differences and do not change the
retained set or final top-10; equal-score identity was not independently
established. Candidate-local codec pages average `92.97` (LSQ32) and
`103.74` (LSQ48); shared-model pages are `3074` and `4610`. Hypothetical
row-aligned full-corpus codec pages are `8790` and `12696`, respectively.

The page audit uses packed row positions for the candidate-local payload and
counts only shared codebooks/centroids as model pages. It does not claim OS
page latency or full-corpus serving performance. The two reported runs are
`run1/run2 (warm-process diagnostic)`: inputs are loaded before timing, so this
is not a cold-storage or OS page-fault measurement. No production codec is
selected.

## 2026-12-14 internal static-library port

Starting base: `liminode/main` at
`ef99257a5039c64a4c60b0b4123b9967b5d29514`; synchronized with `main`
`5f868beba8dcfcced86146e4b04d7dcfc42e71b0` before final checks, with LSQ
source/test SHA-256 unchanged. This continuation ports one existing numerical
kernel; it does not rerun training, a codec bakeoff or the full 1M flat scan.

### Reuse and numerical boundary

`PackedLsq32ScorerInternal` reuses the repository-written, MIT-licensed
`native-full-corpus-codec-benchmark.cpp` THQ-byte/full-stage-LUT algorithm.
There is no imported Faiss implementation or mandatory Faiss dependency.
The model was previously trained offline; its bytes remain local and are not
committed or redistributed. Only a guard excluding the original `main` is
added to the old runner, so the bounded numerical control calls its actual
scoring function instead of copying that formula into a second control.
The original default runner/self-test remain available.

The [owner contract](../derived-representations-and-codecs.md#internal-lsq32-numerical-kernel)
defines the fixed model/profile digest and attached THQ96 + LSQ32 + norm4 row.
The model's 12,589,056 B and prepared query's 262,144 B are shared logical
table sizes, not allocator overhead or RSS. Query preparation performs the
full 32-stage codebook dot products; that cost is reported separately from
the 128-lookup-per-row scoring loop and is not hidden in timing labels.
Timing regions are not a matched speed comparison: native preparation starts
after ID mapping/query norm, whereas library preparation includes query
validation/norm. Native scoring owns a result vector and validates LUT entries;
library scoring validates all attached norms and writes caller-owned output.

The original full-flat runner narrows a `double` score to FP32 before heap
selection. This port returns `double` and leaves score/ID selection to the
caller. Replay checks both double and FP32-narrowed top10 over the supplied
128 rows, not global top10 over 1M rows. Zero-norm queries are rejected rather
than preserving the research harness's clamped zero-query behavior.

### Reproduction and bounded inputs

With C++17, JSON/MDBX/research tests OFF and tests ON, build
`agent_memory_packed_lsq32_scorer_test`, `agent_memory_sha256_test`,
`agent_memory_packed_lsq32_replay` and
`agent_memory_packed_lsq32_native_control`. The two replay tools are excluded
from default builds and are not CTest tests requiring private data.

`tools/agent-memory-bench/replay-library-lsq32.py` requires frozen `--payload`,
`--thq`, `--queries`, `--shortlists`, both `--library`/`--native` executables,
`--build-cache`, a common `--workspace` and a new per-run `--output-dir`.
It checks input/source hashes, verifies ordered full-payload IDs, selects only
the frozen 152 x 128 rows and binds query index + original document ID + exact
row bytes. Both executables consume the same small fixture; the native
control adapts local ordinals only, without changing code/model/norm bytes.
The script checks every score, finite values and both top10 precisions, and
rejects deliberate score-delta/NaN mutations.

The shared replay fixture is about 15.4 MB and is reused across compilers;
no duplicate 1M corpus/model or decoded document file is created. Raw output
stays under the caller-selected `<workspace>`. The compact receipt records
source/binary/build-cache identities and logical invocation placeholders;
absolute workspace and developer paths are not part of the proof.

### Results and remaining gates

The [source/binary-bound receipt](2026-12-14-library-lsq32-port.receipt.json)
records final synchronized-head Release controls:

| Check | GNU 15.2 | MSVC 19.44 |
| --- | ---: | ---: |
| Focused CTest | 2/2 | 2/2 |
| Independent coordinate-major scores / maximum error | 256 / 0 | 256 / 0 |
| Native/library scores / maximum error | 19,456 / 0 | 19,456 / 0 |
| Supplied-list double top10 exact | 152/152 | 152/152 |
| Supplied-list FP32-narrowed top10 exact | 152/152 | 152/152 |
| Library query preparation median / p95 sample, ms | 5.6347 / 6.3353 | 5.5616 / 6.0887 |
| Library top128 scoring median / p95 sample, ms | 0.0330 / 0.0604 | 0.0222 / 0.0445 |
| Successful batch allocations | 0 | 0 |

Both replay comparator mutations were rejected. The independent C++ comparator
also rejects NaN, Inf and a finite delta in row17; finite checks precede its
maximum-error reduction. Passing the same executable as both controls is
rejected before fixture reads. GNU installation excludes the internal header,
and the original standalone native runner's self-test still passes.

The independent unit oracle reconstructs coordinates
in coordinate-major order rather than using stage LUTs, covering 256 rows and
all values of every code byte. It checks model/profile identity, model/query
lifetimes and moved-from states, byte shape/row budget, unaligned LE norms,
invalid model/query/norm rejection, no partial writes on late-row failures,
norm sensitivity and row reordering. Successful batch allocations are counted.

Frozen supplied shortlists are previously exposed research data. The replay
does not validate their route, THQ prefilter, fresh qrels, persisted identity,
or the full-flat FP32 heap over all 1M rows. Single warm-buffer sample timings
are directional, not a speedup or stable p99 claim. Durable row authentication,
descriptor/publication admission, reopen/update/stale/crash/migration and
product integration remain separate gates. No default, LSQ48 or TQ1-only
implementation is introduced.
