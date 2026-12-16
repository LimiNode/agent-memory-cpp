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
inference ran in that fixture.

## Independent reference-navigation holdout

Run `python -B tools/agent-memory-bench/adaptive_reference_holdout.py`
with Git commit `5f868beba8dcfcced86146e4b04d7dcfc42e71b0` locally
available. The [runner](../../tools/agent-memory-bench/adaptive_reference_holdout.py)
excludes all calibration sources. Among 112 other top-level guides
(2872682 bytes), a separate byte scanner identifies ordered
pairs without a direct citation and with exactly one two-hop middle.
Take the 64 lowest hashes of the endpoint names. Frozen task SHA-256:
`bf09c8fd857607feba011687b5702a55525c6e6a6d4a43f36d68ae24f40eea15`. No question cues,
ranking output or author-tuned query templates define these labels. This
tests a narrow question: given both endpoints, find and verify the middle.
It is **not** a blind natural-language QA or contradiction-detection set.

All methods see the same 488 unique directed links, revision bindings,
authority and caps per query (48 lookups, 384 postings, 768 expansion
steps, 4 distinct proof opens, 512 KiB). Every accepted link must match
its exact source offset and revision; open and verify all three Git blobs.
The derived arm additionally materializes 3798 two-link projections
from 3994 offline pairs. It pays two references per read, not free
evidence. Multi-query intersects entity results; role lookup uses the
outgoing projection and filters inbound targets. Sequential joins inspect
incidence; adjacency skips reverse links. Three steps of personalized
restart (0.15) or unnormalized spreading (0.5) prioritize first-hop
candidates before proof. Beam retains four by filename overlap, not by
the gold middle. Repeated edge visits are charged. Index construction,
sorting, set operations and memory are not query-time CPU estimates.

| Method | Verified | Unknown | Refused | Lookups / entries / steps | Opens / bytes |
| --- | ---: | ---: | ---: | --- | --- |
| adjacency | 64 | 0 | 0 | 272 / 2202 / 1816 | 192 / 9001708 |
| beam | 50 | 14 | 0 | 209 / 1675 / 1675 | 150 / 6791742 |
| multi_query | 64 | 0 | 0 | 128 / 1096 / 383 | 192 / 9001708 |
| original_derived | 64 | 0 | 0 | 64 / 128 / 0 | 192 / 9001708 |
| ppr | 42 | 0 | 22 | 2322 / 17180 / 16736 | 126 / 5372329 |
| reference_join | 64 | 0 | 0 | 272 / 4540 / 3827 | 192 / 9001708 |
| role | 64 | 0 | 0 | 128 / 769 / 222 | 192 / 9001708 |
| spread | 44 | 0 | 20 | 2229 / 16371 / 15962 | 132 / 5683458 |

Every method rejects denied or stale middles, modified source bytes, a
zero posting budget and absent targets. Separate N-ary controls preserve
schema, enclosing revision plus element identity, student versus school,
course, exclusive time boundary, conflicting alternatives and denial.
These are not new unit kinds. Navigation is not lineage or entailment.

Directed adjacency saves visits versus scanning incidence; it adds no
solved tasks here over ordinary references or two entity lookups. A
typed filter reads fewer entries still. Precomputed bridges shift work
to publication and invalidation. Iterative graph scores can spend the
allowance before proof; beam pruning can miss an otherwise reachable
source. No mandatory graph index follows. Longer unknown-endpoint paths,
real authorization readers, update costs, and independent semantic answer
quality would require a separate matched test.

## Disposition

- **REUSE** existing exact-input publication and separate relation channels.
- **EXTEND** the current search/evidence admission contracts only after a real
  reader composition proves authority, freshness and exact source opening for
  every required input. Keep contradiction and provenance independent of rank.
- **DEFER** new KnowledgeUnit kinds, a mandatory traversal backend and any
  default policy. Compare the mechanism on separately frozen technical tasks
  against Original, Summary, bounded graph and combined arms first.
