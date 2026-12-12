# Flat-v2 selective materialization pilot

Date: 2026-12-06. B1 implementation `43aeadde9eecd8d231b163e5a23fc370cdc39a6f`
over transaction-bound capture `f042c1bf`. Measured driver/source at
`198ebc38b1aaafc8a03949856163d3f8242026cb`.

**Result:** B1 reduced constructed postings and warm wall time in all 18
tested cells without changing the rank order, scores, or candidate bindings.
It still admits the whole value. Keep the public default on B0 until the
opt-in slice has been reviewed and the result replicated on a wider corpus;
this pilot is not product admission or a physical selective-read result.

## Compared paths

- **B0:** S1 owning, caller-transaction capture with full replay, then the
  production bounded scorer. This is not the historical #713 timing path.
- **B1:** the same caller transaction, native value view, decode/admission and
  scorer; construct just requested-term postings and matching unit evidence.
  The collection population and lengths are still whole-scope.

Both used BM25 with untruncated candidate windows, with candidate/posting caps
set to each fixture's population. The workload covers `rare`, `common`, two
different terms, a repeated term, an absent term, and ties. Read-only MDBX
connections used private byte-identical copies of the retained #713 databases
at 128, 512 and 2,048 units. No fixture was rebuilt. Both the original and the
private value files passed whole-file hash checks before and after each cell.
The runner created no 8,192-unit case.

The independent preflight checked 18 paired cases against closed-form corpus
counts and BM25 arithmetic, including complete ordered windows and revision
bindings, then required exact FP32 score equality between arms. CTest for the
adapter and persistent index passed 2/2. Correctness checks ran separately
from timing. The 1,152 timings are 32 repetitions per query per arm: each
pair used the same already-open read transaction, with alternating order per
query. The timer includes capture, tokenization, ranking, and destruction of
the materialized view; it excludes transaction opening and reporting.

## Work and timing

Representative cells (milliseconds, p50 / nearest-rank p95):

| Units | Query | B0 p50 / p95 | B1 p50 / p95 | Postings built B0 / B1 |
| ---: | --- | ---: | ---: | ---: |
| 128 | rare | 0.936 / 1.055 | 0.229 / 0.270 | 360 / 8 |
| 128 | common | 1.053 / 1.268 | 0.402 / 0.460 | 360 / 128 |
| 128 | repeated | 1.096 / 1.192 | 0.472 / 0.516 | 360 / 192 |
| 512 | rare | 3.769 / 4.194 | 0.904 / 1.049 | 1,440 / 32 |
| 512 | common | 4.200 / 4.777 | 1.563 / 1.932 | 1,440 / 512 |
| 512 | repeated | 4.367 / 4.885 | 1.881 / 2.045 | 1,440 / 768 |
| 2,048 | rare | 14.354 / 15.867 | 3.488 / 4.111 | 5,760 / 128 |
| 2,048 | common | 15.983 / 17.628 | 5.915 / 7.939 | 5,760 / 2,048 |
| 2,048 | repeated | 16.741 / 18.243 | 7.129 / 8.192 | 5,760 / 3,072 |

At 128/512/2,048 units, **both arms** admitted 22,852/91,444/367,913 logical
value bytes, 128/512/2,048 rows and 1,792/7,168/28,672 token occurrences.
These are complete-value input sizes, not counts of memory-byte accesses or
physical I/O. Candidate visits still match: the 2,048-unit repeated query
visits 5,120 postings in both arms, although B1 builds only 3,072 distinct
postings. The absent arm also validates all rows; its B1 builds zero postings.

Final peak working set, one fresh process per size and arm over all six
queries: B0/B1 7,323,648/7,159,808 bytes (128); 8,269,824/7,630,848 bytes
(512); 12,062,720/9,736,192 bytes (2,048). The last cell already had peaks of
8,949,760/8,953,856 bytes after database open. The numbers include executable,
runtime, and mapped pages. **Allocations were not measured**; these process
high-water marks cannot attribute savings to specific allocation sites.

Windows 26100, MinGW GCC 15.2.0 Release, C++17, pinned MDBX dependencies;
Xeon E5-2696 v3 (18 cores, 36 logical CPUs reported). No build processes were
seen at the start and end of the successful run; this was not continuous
isolation. Warm synthetic repeated samples from one corpus family are not
independent production requests or a tail-latency guarantee. The fixed
vocabulary, one machine, no contention or admission/CAS path, and one process
footprint observation per cell limit inference. A growing-vocabulary and
realistic query-mix check can distinguish wider gains from this fixed-shape
pilot before making a default or storage-layout decision.

## Reproduction and evidence

Build the [standalone target](../../tools/flat-v2-selective-read/CMakeLists.txt)
from a clean measured worktree with its pinned submodules. Then run the
[driver wrapper](../../tools/flat-v2-selective-read/run.py); pass the retained
`persistent-bm25-reconstruction-v1` as `--historical` and a fresh output
directory on a volume with at least the 14 GiB reserve plus fixture space.

```powershell
cmake -S tools/flat-v2-selective-read -B ../flat-read-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ../flat-read-build --target flat-v2-selective-read --parallel 2
python tools/flat-v2-selective-read/run.py --binary ../flat-read-build/flat-v2-selective-read.exe --historical 'C:/research/persistent-bm25-reconstruction-v1' --output 'C:/research/flat-v2-selective-read-run' --repetitions 32 --include-2048
```

The measured Windows link reused the unchanged `agent_memory` and `libmdbx`
archives from the clean write-phase build `72bae6c040ba6507588316b9a1d39b0c0b2ba476`.
The two changed MDBX lexical translation units and the driver were compiled
fresh; the baseline diff and archive hashes were checked. The raw receipt
binds those archive/CMake hashes, the frozen database hashes, the exact
executable, all timings, and footprint observations. The first attempt was
discarded when the regular writable environment open changed the private
file's hash; the measured source uses MDBX read-only open and preserved the
private file bytes. See the [result receipt](flat-v2-selective-materialization.result.json).
