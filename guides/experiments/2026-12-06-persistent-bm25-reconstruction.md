# Persistent BM25 reconstruction experiment

Date: 2026-12-06. Baseline: `main@459244a44775453c73842c03fbe57db192a02b84`.
Scope: lexical candidate generation, not canonical admission, authorization,
hydration, relevance qualification, production activation or migration.
Measured source: `f1bca7752ee634d09a552c4fbf4c43c13a0ab6c5`.
[Compact result and raw receipts](2026-12-06-persistent-bm25-reconstruction.result.json).

## What is compared

| Arm | Implementation | Decision boundary |
| --- | --- | --- |
| B0 | Current production `MdbxPersistentLexicalCandidateAdapter::generate()`, backed by the real flat-v2 writer and snapshot decoder/replay | Retain as the matched reference, not a production-scale latency claim |
| B1 | Proposed query-selective decode without a complete in-memory index | HOLD: no slower/weaker surrogate; the decoder must validate the entire serialized value and preserve replay invariants |
| B2 | Research-only cache of a fully validated, immutable flat index and its own lexical frontier | CONDITIONAL for a workload with sufficiently stable snapshots, not a general production replacement |
| B3-full | Current seg-v2 writer and `MdbxSegmentedLexicalIndex::read_snapshot()` with the same candidate scorer | NO-GO as a read optimization for this measured profile; not a verdict on selective persisted-posting reads |
| B3 selective | Requested-token reads from existing persisted posting partitions | HOLD: no existing selective public read; need reviewed reuse of validated reader/partition evidence, not a second segmented engine |

B0 executes unchanged. The research-only [runner](../../tools/persistent-bm25-reconstruction/CMakeLists.txt)
extracts the exact pinned scoring body into its own build files for B2 and
B3-full and a separately instrumented B0 diagnostic. Extraction fails when
its input source digests drift. No comparator changes the ID tie-break, caps,
scorer or whole-scope `N/DF/length` statistic population. The measured query path
is the legacy lexical top-10, without a claim that `Complete` means exhaustive
authorized product results. The seg-v2 frontier's `PinnedSnapshot` is lexical
only; the experiment does not elevate it to a whole-product guarantee.

On B2 a cache hit requires a live read transaction verifying the native MDBX
snapshot ID of the retained entry in the same fixed environment and descriptor.
The benchmark owns that context; it performs no attachment or connection
replacement. The entry owns the index and frontier, never a transaction or
borrowed bytes. On a miss, the public flat adapter opens a separate transaction
for reconstruction. The prototype explicitly brackets it with fresh reads,
rejects any changed native ID without retry, and keeps the final read pinned
only while ranking. A concurrent reader owns its old view even after eviction;
one resident entry is not a hard aggregate memory limit for overlapping
in-flight readers and misses. A committed malformed replacement invalidates the
entry and must fail closed on reconstruction. A warm hit does not observe
silent or out-of-band media corruption; it is **not** a corruption-equivalent
replacement for rereading the durable value. Nor does an MDBX transaction ID
cover external grants, CAS or canonical publication coherence.

The B1 control inserts an exact duplicate off-query row using the actual
flat-v2 codec. Full replay counts it once and returns the same oracle results;
a conflicting duplicate is rejected. An optimizer cannot substitute serialized
row count for `N` or skip global validations simply because the row does not
match the query. A layout-preserving selective decode may reduce allocations
and postings construction, but the single KV value and complete validation
do not permit a selective physical read claim.

## Replay and correctness

```powershell
git submodule update --init external/libmdbx external/mdbx-containers
cmake -S tools/persistent-bm25-reconstruction -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build <build> --target persistent-bm25-reconstruction --parallel 3
ctest --test-dir <build> --output-on-failure
foreach ($units in 128, 512, 2048) {
    python tools/persistent-bm25-reconstruction/run.py --binary <runner> --output "<new-workspace>/size-$units" --sizes $units --samples 9 --timeout-seconds 240
}
```

Use the measured source commit in the receipt to rebuild; the runner refuses
measurements on another commit or with dirty inputs. The measured MinGW
configuration uses `<build>/bin/persistent-bm25-reconstruction.exe`.
The deterministic fixture contains no externally frozen data, embeddings or
qrels. Six queries cover rare/frequent terms, mixed terms, repeated terms,
missing terms and exact ties on varying document lengths (8, 12, 16, 20
tokens). BM25 uses `k1=1.5`, `b=0.75`; the measured arms all set the
candidate and per-term posting caps to the corpus size, the term cap to 32,
one scope, and output limit `K=10`. All three measured
arms are checked against independently computed double-precision BM25 using
the fixture's original tokens, full ordered windows and top-10 with exact ID
order, resource generation, revision and projection evidence, and score
tolerance `max(1e-6, 1e-5 × |reference|)`.

The deterministic control suite covers fresh-process reopen, targeted
replacement/erase, post-write rollback, a distinct MDBX context, four reading
threads with repeated cache eviction, an unrelated write, an explicit
commit between cache capture and validation, committed malformed bytes,
duplicate replay and an independent writer process. The combined
one-candidate/one-posting budget control reports `Truncated` and matches the
reference's visited count and first hit. It does not isolate a candidate-only
or term-only cap. B3-full uses the implementation's existing replay checks;
the deliberately mutated
payloads in this experiment exercise flat-v2, not seg-v2.

The benchmark is evaluation-rung 3 (component timing), with rung-1 contract
checks and a rung-2 exact oracle. It does not qualify end-to-end search (rung 4)
or the full operational lifecycle (rung 5).

## Measured result

Windows 10.0.26100, Xeon E5-2696 v3 (18 cores / 36 logical), approximately
128 GiB RAM; MinGW GNU 15.2.0, C++17 Release `-O3 -DNDEBUG`, libmdbx
0.14.2.239 at `fc8b8e4`, mdbx-containers at `b28ce3a`. Query timings used
one reader with no concurrent writer, and rotated the arm order. No OS cache,
frequency, affinity or background host isolation was imposed. Fresh-process
read results are not cold OS-cache measurements; open/build latency is logged
separately. B2 was primed before warm trials, then returned confirmed hits;
fresh trials are B2 misses. The mixed and repeated arrays each have nine
samples per arm/query/size. Fresh has one sample per cell. Nearest-rank
percentiles on these samples are descriptive, not stable tail estimates or
independent user requests.

Repeated-query median (ms, rare and frequent term separately):

| Units | Query | B0 | B2 hit | B3-full |
| ---: | --- | ---: | ---: | ---: |
| 128 | rare | 0.978 | 0.019 | 1.874 |
| 128 | frequent | 1.095 | 0.125 | 1.891 |
| 512 | rare | 4.068 | 0.057 | 7.021 |
| 512 | frequent | 3.873 | 0.583 | 6.980 |
| 2,048 | rare | 14.270 | 0.196 | 27.096 |
| 2,048 | frequent | 16.354 | 2.341 | 29.920 |

With 2,048 units, fresh-process rare queries took 16.064 / 15.947 / 33.521 ms
for B0 / B2 miss / B3-full. The corresponding frequent queries took
19.221 / 30.998 / 38.526 ms; one sample per cell cannot establish a typical
miss penalty. The separate warm mixed-query medians at the same size were
12.365 / 0.153 / 25.076 ms for the rare term and 15.113 / 2.173 / 27.636 ms
for the frequent term. Per-arm fresh-process peak RSS maxima across six
queries were 13.23 / 13.24 / 19.82 MiB at 2,048 units; these are whole-process
peak working sets, not estimates of retained cache bytes.

The separately instrumented 2,048-unit rare query read 367,913 logical
flat-v2 value bytes. Its 16.202 ms wall sample included 0.161 ms for the
combined MDBX lookup and value copy, 2.757 ms decoding (including 0.807 ms
dictionary/unit validation), and 10.939 ms constructing/replaying the index.
Posting-prefix materialization, BM25 arithmetic and sort/limit took
0.017 / 0.017 / 0.050 ms. These are scoped timers, not an exhaustive
partition of query time; decoding and validation are nested, and
`KeyValueTable::find()` exposes a copy-producing lookup, not separate MDBX
and copying timings. Traversal/candidate bookkeeping also occurs outside the
posting-prefix timer. Inlining from the source extraction and timer overhead
make these timings diagnostic only, never the B0 latency denominator. B3-full
logical read bytes and physical query page reads were not separately measured.

| Units | Arm | Cumulative initial insert (s) | One replacement (ms) | One erase (ms) | MDBX file length (MiB) |
| ---: | --- | ---: | ---: | ---: | ---: |
| 128 | B0 | 0.155 | 1.855 | 1.876 | 16 |
| 128 | B3-full | 0.228 | 2.176 | 1.896 | 16 |
| 512 | B0 | 1.543 | 5.049 | 5.196 | 16 |
| 512 | B3-full | 1.632 | 7.311 | 4.463 | 16 |
| 2,048 | B0 | 20.368 | 18.783 | 23.171 | 304 |
| 2,048 | B3-full | 20.020 | 20.593 | 15.820 | 192 |

There was one real indexed write transaction per initial unit. B2 uses B0
unchanged for publication and file storage. MDBX reported the same allocated
size as the listed file length, with 256-byte database pages in this
configuration. The 2,048-unit session counters logged 17,731 / 68,166
copy-on-write pages (B0 / B3-full); they are not physical write-amplification
measurements, and allocated file length includes unused/growth space.

All 1,026 uninstrumented query samples and 18 phase diagnostics passed
oracle comparison. The CTest control suite passed 1/1; each recorded size run
replayed 13 named lifecycle/control outcomes plus the executable budget and
concurrent-eviction assertions. The raw report retained all six query
distributions per arm, and an audit recomputed the medians and checked 162
artifact hashes. 8,192 and 32,768 units were **NOT RUN** under the 4 GiB
experiment allocation: the write path and geometry already grew markedly at
2,048. 131,072 units were **NOT RUN**, also beyond the default flat-v2 cap of
100,000 active units. No larger-size latency is inferred.

## Disposition

- **B0 — GO as control**. Most of the instrumented rare-query work was full
  reconstruction. Retain the current implementation as the denominator.
- **B1 — HOLD**. Establish one shared replay-preserving decoder seam and
  quantify allocations avoided even while scanning the full payload. Do not
  claim that the duplicate-row control rules out all designs.
- **B2 — CONDITIONAL**. A hit removed the rebuild and preserved the lexical
  contract in this fixture. A miss still paid reconstruction; unrelated
  commits invalidate this conservative witness, and warm per-hit media checking
  is absent. Next: read/fill from one backend-owned snapshot, bound in-flight
  allocation as well as retained entries, and measure hit/miss/refill rates
  under mixed writes before selecting a product cache contract.
- **B3-full — NO-GO as a read-side optimization of this profile**. Full
  reconstruction plus segmented integrity checks took longer in the matched
  read comparison. **Selective B3 — HOLD** until a native bounded
  term-partition read is reviewed, including off-query integrity/completeness
  semantics. These results do not reject the layout or establish a write-locality
  conclusion for a different workload.

The isolated experiment is **IMPLEMENTED / TESTED**. It is not
**INTEGRATED** as a product retrieval path, **QUALITY_QUALIFIED**, or
**RELEASE_ELIGIBLE**. No production source, default, schema or dependency pin
changed.
