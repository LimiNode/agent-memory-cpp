# Executable lexical quality baseline (2026-11-06)

**Status:** `EXECUTABLE_BASELINE_NOT_A_RELEASE_GATE`.

This Draft PR runs the manually authored
`independent_retrieval_quality_v1` fixture through the public
`ProjectionAwareLexicalRetriever` production path. The C++ runner imports every
fixture document through `MdbxResourceImporter`, executes every frozen query,
and records producer IDs and scores in a receipt. The Python evaluator then
computes Recall@5 and nDCG@5 only for complete judged retrieval queries.

The fixture remains independent of the retriever. `incomplete_qrels` is
excluded from aggregates; `judged_zero_relevant` is checked as a no-answer
control; actual scope leaks, permitted irrelevant hits, and no-answer failures
are reported as separate statuses. The business-niche query is marked
`NOT_AVAILABLE_EXHAUSTIVE_ENUMERATION` because a ranked top-K result cannot
prove exhaustive coverage.

The Original projection admits only source-grounded `title`, `heading`,
`body`, `code`, and `tags` fields. `summary` and `question` are derived views
and are not concatenated into Original. Documents whose `source_kind` starts
with `derived_` are excluded until a source-bound publication producer and
generation-aware admission path is available.

The stale-derived fixture is therefore reported as
`NOT_IMPLEMENTED_FRESHNESS_CONFORMANCE`; its `derived_revision` label alone is
not evidence of an admitted stale publication. Its stale-hit count is reported
as `NOT_EVALUATED`, not as a numerical zero. The separate executable
`agent_memory_mdbx_lexical_quality_freshness_conformance_test` exercises a real
source update (A@1 to A@2) through snapshot final admission and must pass
before stale-rejection claims are made.

Access control has a separate strict conformance executable,
`agent_memory_mdbx_lexical_quality_scope_conformance_test`. It imports public
and private resources, runs a public-scope query, and exits non-zero if any
cross-scope candidate is returned. The evaluator also classifies every
scope-mismatched document as `FAIL_SCOPE_LEAK` and exits non-zero when the
receipt contains an access violation. Permitted same-scope irrelevant hits
remain informational quality warnings.

The evaluator validates receipt scope metadata and rejects duplicate or
conflicting judgments and incomplete pools declared as complete. Explicit
no-answer and scope-contract violations make the evaluator exit non-zero;
permitted same-scope irrelevant hits remain diagnostic warnings. Incomplete
qrels remain explicitly excluded from quality aggregates.

The receipt records the exact fixture SHA-256, retrieval path, query IDs,
returned document IDs and producer scores, plus the exact CI source HEAD when
run in pull-request CI. The previous receipt's metrics (Recall@5 0.9286 and
nDCG@5 0.9696) are historical evidence from the old concatenated-field
methodology and must not be compared as equivalent to the corrected run.
This baseline does not claim persistent-index parity, derived-summary
retrieval, stable p99 latency, or production quality.

## Selected postings and four policies (2026-12-14)

[Scoring contract](../persistent-lexical-index-foundation.md#shared-policy-experiment-2026-12-14)
· [receipt](selected-lexical-policies.receipt.json) ·
[native screen](../../tools/lexical-research/selected_lexical_screen.cpp)
· [independent matrix](../../tools/lexical-research/compare_selected_lexical.py).

**Question.** Can the same bounded TF/DF lists support alternative policies,
and does document-at-a-time (DAAT) agree with term-at-a-time (TAAT)?
This is an opt-in comparison of internal scoring **after** tokenization,
posting selection and production of the eligible ID set. It is not the
public retriever above. Both traversals materialize and order all positive
eligible hits, not just K winners. Their complete counts, IDs, FP32
scores and posting visit counts must agree before the top 100 are saved.
No threshold pruning, Product admission, MDBX reads, CAS or T1 are timed.

Use k1=1.2, b=0.75, plus delta=1, L delta=0.5 and F title/body
weights 2/1. Binary relevance; suppress explicit -1 rows and ArguAna
self matches. For Cranfield preserve both empty records (including the
judged one) in N. Preserve the ArguAna row without tokens. Five of 1406
ArguAna queries reference absent targets: the
[frozen parser](https://github.com/LimiNode/agent-memory-cpp/blob/ebe525a3f64fae03f45ccc1c87d37dac08a4fe87/tools/agent-memory-bench/r4_screen_inputs.py)
rejects any other missing set before evaluation. This reuses the #829
population, not a second untouched split. Technical R2 has eight queries
(seven with positives, one no-answer); collapse positive grades to binary.
The 1889-document R3A collection still has no independent qrels here.

| Policy | R2 nDCG@10 | Cranfield 225 nDCG / Recall@10 | ArguAna 1401 nDCG / Recall@10 | Worst nDCG drop vs BM25 (C / A) |
| --- | ---: | ---: | ---: | ---: |
| BM25 | .91241 | .40474 / .37570 | .45847 / .73804 | 0 / 0 |
| BM25+ | .91241 | .37864 / .35595 | .41123 / .67523 | .30008 / .69897 |
| BM25L | .91241 | .38389 / .35861 | .41995 / .68594 | .23464 / .68454 |
| BM25F | .91241 | .41735 / .39184 | .45195 / .72805 | .23464 / .50000 |

The exhaustive FP64 SciPy reference builds term matrices from the emitted
native normalized tokens; it is **not** an independent tokenizer. It
compares support size, visits, top-100 scores and top-10 order. Use error
relative to max(1, observed score), tolerance max(2e-6, 2 × query token
count × 2^-24). No top-10 position changed. Below 10, Cranfield had
two changed positions for F, ArguAna 12/2/8/12 in table order. Do not
infer top-100 equality or a universal numerical guarantee. F helps one
collection and hurts another. No policy change is justified.

The separate #535 body-only regression uses its own k1=1.5 and
delta=1, includes repeated terms and F reducing to classic: 44 comparisons.
The [control test](../../tools/lexical-research/test_selected_lexical_screen.py)
also checks four manual aggregates and twelve negative mutations.
For the manually judged technical fixture, run 12 queries over nine
Original title/body rows, **not** the complete role set above. N/DF include
private rows, with eligibility per query. All four policies get Recall@5
.92857 and nDCG@5 .96959 on seven complete queries, no no-answer violations
or out-of-scope hits. No freshness conclusion. In total: (8+225+1401) × 4
+ 44 + 12 × 4 = 6628 paired native comparisons per compiler.

### Measured walker time

MinGW 15.2 Release, Windows, shared host, one sample per ArguAna query per
walker and policy, rotating order. Milliseconds p50 / p95 / p99 across
different queries, **not** a stability claim. Both walkers made 753750934
posting visits per policy (repeated query tokens included). The F timings
also include a linear pass checking the borrowed split, outside this visit
count. Candidate materialization, validation and sorting are included.

| Policy | TAAT ms | DAAT ms |
| --- | ---: | ---: |
| BM25 | 453.90 / 919.86 / 1270.71 | 79.12 / 144.78 / 193.71 |
| BM25+ | 445.10 / 903.97 / 1296.65 | 77.67 / 143.81 / 195.81 |
| BM25L | 444.31 / 916.43 / 1248.55 | 78.33 / 143.84 / 197.87 |
| BM25F | 635.58 / 1285.16 / 1738.38 | 107.40 / 198.75 / 269.19 |

The result favors investigating DAAT on this workload, not switching
the installed walker. Before that, compare the complete bounded Product
operation including construction, memory limits, denied leaders,
revalidation, retained windows and the ordinary short-query distribution.

### Reproduce

Build the opt-in target with tests, MDBX and
`AGENT_MEMORY_BUILD_RESEARCH_TESTS=ON`; use the project-pinned
mdbx-containers, with the [usual MDBX provider](../build-and-test.md).
The small CTest needs no external data, NumPy or SciPy. Full screen:
Python 3.11, NumPy, SciPy, PyArrow; supply the pinned parser above
and its original four files (no embeddings required). Use a new directory
under the [workspace root](research-workspace-layout.md) on each run.

```text
cmake --build BUILD --config Release --target agent_memory_selected_lexical_screen
ctest --test-dir BUILD -C Release -R agent_memory_selected_lexical_controls --no-tests=error --output-on-failure
python -B tools/lexical-research/compare_selected_lexical.py --work DIR --binary EXE --source SOURCE --input-reader READER --receipt DIR/result.json --manual
python -B tools/lexical-research/compare_selected_lexical.py --work DIR --binary EXE --source SOURCE --input-reader READER --receipt DIR/check.json --manual --verify-against DIR/result.json
```

The last command checks the saved inputs, files and metrics **without**
running the binary again. Keep its original receipt and executable.
The MinGW producer preceded the `--manual` switch; its manual control
was executed and replayed separately. Verify that historical receipt
without the switch. New runs can include all four collections at once.

### Walker order control (fixed before the paired run)

In the original harness the policy index was (query + slot) mod 4,
but walker order was (query + slot) mod 2. Thus each formula *always*
ran one walker first. Do not treat this as balanced measurement.

On the same ArguAna inputs, take the midpoint ordinal
floor((2i + 1) × 1401 / 256) of each of 128 equal strata, i = 0..127.
Repeat every four-query block in place. Keep policy slot and eligibility
constant for each repeated query, flip the two walkers after every full
rotation and record the actual first walker. Require identical positive
support, measured visits, scores and order within each pair, the same
saved top-100 rows as the original full run, and 128 first positions per
walker **per formula**. Compare medians by position, not a pooled p99.
This is a post-hoc order sensitivity control on known data. It cannot
establish cold-cache, live authorization or end-to-end performance.
