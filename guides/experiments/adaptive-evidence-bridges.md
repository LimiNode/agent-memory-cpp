# Exact-input bridges and bounded semantic traversal

Date: 2026-12-14. Source baseline: `5f868beba8dcfcced86146e4b04d7dcfc42e71b0`.
Status: **executed synthetic mechanism control**, not a retrieval or storage
qualification. This is the offline/online comparison referenced by
[Linked Derived Knowledge](../linked-derived-knowledge.md) and extends the
questions in the [Task Closure protocol](2026-10-15-task-closure-evidence-opening.md).

## Question and setup

Can a derived projection surface two complementary pieces of technical
evidence in a fixed discovery window without being counted as an independent
source? Can bounded semantic traversal recover an additional contradiction
without treating lineage, source evidence or supersession as semantic edges?

Run from the checked-out repository with Python 3.9+ (standard library only):

```text
python -B tools/agent-memory-bench/run-adaptive-evidence-bridges.py
```

The [fixture](../../tools/agent-memory-bench/run-adaptive-evidence-bridges.py)
defines a synthetic, static, single-scope corpus with a selector description,
a redundant overview, and a format restriction. Lexical discovery selects two
candidates by query token overlap and exact reference order. It reads no oracle
outputs. A one-source Summary repeats the selector; a two-source bridge is
searchable and names both exact source revisions. Both only contribute source
roots, not their claims or additional votes. Semantic traversal is breadth-first
through its own channel, to depth two, from the discovery window. Combined
retrieval can find the same source by both paths and opens it once.

All arms use one operation allowance (64 logical metadata observations, six
semantic edge visits, four root openings). Typed adjacency lookups, exact
reference checks and failed/repeated edge targets have explicit charges. The
task supplies required aspects, not source IDs or expected outputs, to the
post-opening assessment. The independent, hand-written oracle checks exact
candidate order, opened roots and outcomes. `FINISHED_WINDOW` means the declared
bounded work finished; it says nothing about documents outside the window or
about answer correctness.

## Result

| Arm, clean case | Evidence assessment | Metadata | Edges | Unique openings |
| --- | --- | ---: | ---: | ---: |
| Original only | Unknown | 5 | 0 | 2 |
| Original + Summary | Unknown | 8 | 0 | 1 |
| Original + exact-input bridge | Sufficient in window | 10 | 0 | 2 |
| Bounded semantic expansion | Sufficient in window | 10 | 2 | 3 |
| Bridge + semantic expansion | Sufficient in window | 15 | 2 | 2 |

- Advancing a source revision without changing the dependent projection
  drops the stale bridge. An explicit historical read opens only the retained
  old revision. The explicit supersession lookup finds the replacement but
  cannot repair an outdated input binding or enter the semantic channel.
- A denied or missing root drops the whole dependent projection, including
  the case in which its other root would be readable. An explicit historical
  lookup also cannot open a denied root.
- The contradictory audit is visible in the combined arm and yields
  `CONTRADICTORY`. Bridge-only sees the two required aspects but misses the
  audit and labels its own window sufficient. Thus local aspect coverage is
  not proof that the corpus offers no counterevidence.
- One-unit metadata, typed-edge and opening caps independently refuse the
  operation without emitting the partial candidate/evidence set. The positive
  semantic cycle terminates. Combining the derived and semantic paths does not
  double-count a shared input as independent evidence.

These are logical work counters, not measurements of bytes, latency, memory,
indexing, or provider use. The hard-coded, inspectable corpus is a mechanism
fixture, not calibration, a hidden evaluation split, or proof of policy
profitability. No actual product search, MDBX or CAS access, LLM judgement or
inference ran. PPR, spreading activation, beam search and a real-corpus
comparison are **NOT_RUN**: their execution, independent oracle and applicable
dependency/authorization-aware candidate readers are not supplied by this
fixture. The real-pilot design must separately log offline bridge build/update
cost and online expansion/opening cost.

## Disposition

- **REUSE** existing exact-input publication and separate relation channels.
- **EXTEND** the current search/evidence admission contracts only after a real
  reader composition proves authority, freshness and exact source opening for
  every required input. Keep contradiction and provenance independent of rank.
- **DEFER** new KnowledgeUnit kinds, a mandatory traversal backend and any
  default policy. Compare the mechanism on separately frozen technical tasks
  against Original, Summary, bounded graph and combined arms first.
