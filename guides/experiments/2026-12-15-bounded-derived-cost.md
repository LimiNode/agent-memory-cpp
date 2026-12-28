# Bounded links: publication cost and independent question answering

2026-12-15, #824, frozen before opening the QA split. Extends the
[reference holdout](adaptive-evidence-bridges.md); neither benchmark
changes the Product reader. No new knowledge kinds, persisted schema or
graph backend. Only synthetic grants with pinned content in this test.

## Protocol

1. Replay all 64 pinned navigation tasks four times, in their original
   order, under the existing per-request limits. Charge serialized bytes
   and maintenance of role lookups, incident reference lookups, eager
   materialization of *all* two-link paths, on-demand materialization
   and a second-use promotion rule. A path is a hint, not a new source.
   Keep the same authority, exact spans, revision and proof checks on
   cache hits. Revoke a high-fanout root between rounds 2 and 3, exercise
   a replacement revision (same links, different bytes), and measure
   invalidation, rebuild, lookup, source opening and stale/denied refusals.
   Expect cheaper warm reads to trade for write amplification. Do not
   conflate logical record cost with MDBX bytes.
2. Independently sample HotpotQA (Yang et al., EMNLP 2018), distractor
   validation, HF `hotpotqa/hotpot_qa` revision
   `1908d6afbbead072334abe2965f91bd2709910ab` (CC-BY-SA-4.0).
   File `distractor/validation-00000-of-00001.parquet`, SHA256
   `c20b638ca82b21d04fe12e14ff417ad05153d4d215a65de54497fca4e972f7c6`.
   Select the lowest SHA256(UTF8(id)) 48 bridge + 16 comparison questions.
   Keep every selected task, including unsatisfied support. Sort the local
   paragraph pool by title, never use original rank, type, answers or
   supporting labels for selection of evidence. No corpus-wide search
   claim. Freeze top two paragraphs and at most eight full sentences per
   question. Measure all annotated supporting titles and sentences found,
   exact match and token F1 separately; require both support and exact
   answer for a joint success. Never credit uninformed Unknown.
3. Compare lexical-only, local model follow-up query, explicit title
   occurrence lookup, lazy/eager and second-use bridge materialization
   over exactly the same references. Include a closed-book control.
   Hypothesis: links can help some bridge questions; reuse on this short
   trace is unlikely to amortize background materialization. Do not tune
   using evaluation labels. Charge actual generation calls, prompt tokens,
   emitted tokens and wall time, including failed queries. Model-only
   knowledge, possible pretraining contamination and distractor selection
   preclude a claim of causality or generalization. No external API.
   Fixed greedy generation with Qwen/Qwen2.5-0.5B-Instruct (Apache-2.0)
   revision `7ae557604adf67be50417f59c2c2f167def9a775`, at most 24 new
   tokens per generation; CPU FP32. Weights and corpus stay outside Git.
   This isolated model control does **not** close the separate requirement
   for an approved live retrieval composition or real authority-bearing
   LLM tests.

## Measured publication and invalidation

On the frozen links, `adaptive_reference_cost.py` opens the same three
pinned blobs for every successful proof. **Every arm** answered 256/256,
768 blob opens and 36,007,546 opened bytes. This is path navigation with a
unique correct middle, not semantic QA. Source verification dominates
logical bytes; no cache is allowed to suppress it.

The common representation has 488 directed title-independent Markdown
occurrences (first distinct target per parent), 84,620 UTF-8 bytes plus
40,826 outgoing and 40,981 incoming posting bytes. One posting references
a parent revision and byte offset. Each record costs its compact JSON
length plus four bytes; no compression, allocator, page or transaction
claim. The online control reads the common incident index; the typed
control pushes direction to the first hop. Both charge every entry read.
Warm cache hits still prove both spans, versions and all three grants.

| Strategy | Bridge bytes at end | Entry visits | Lookups | Cache hits R1/R2/R3/R4 | Removed on edit |
| --- | ---: | ---: | ---: | --- | ---: |
| Online incident | 0 | 4384 | 512 | — | 0 |
| Typed direction | 0 | 3076 | 512 | — | 0 |
| Lazy | 51875 | 1259 | 418 | 0/64/47/64 | 17 |
| Second use | 51875 + 4383 popularity | 1900 | 546 | 0/0/47/64 | 17 |
| Eager | 3019395 | 512 | 256 | 64/64/64/64 | 567 |

A positive cache includes reverse postings for all three dependencies.
A miss pays one lookup before online traversal, within the original
limits. Second-use tracks pair keys independently of path versions; the
keys alone never authorize a hit. It loses here because the workload
repeats every pair, with no one-hit traffic. These numbers do not select
a general caching rule.

Before round 3, replace `canonical-content-storage-roadmap.md` (highest
incidence; 57,366 bytes after edit) without changing the links. Remove
37 incident references + postings (13,154 B), insert 37 re-bound rows
(13,154 B), including inbound version updates. Independently rebuild
and compare both orientations. The eager cache starts with 3,994 joins
and 3,798 positive paths. On replacement remove and rewrite 475,012 B
each, including reverse maintenance; 364 incident entries examined,
924 pair attempts. Lazy/second-use drop 14,871 B each and pay to recover
the 17 misses in round 3. No rebuild oracle is consulted to answer.

Outside the measured rounds, repeat every warm query denying each of
the three positions, changing the expected revision, or changing the
bytes under a fixed revision: 5 × 64 × 3 × 3 refusals. This includes
all 17 paths incident to the high-fanout document. The single mutation
is synthetic; no production grant service or revocation latency claim.
Also test removal of a last link, newly created adjacency and a shifted
endpoint. An earlier update kept an empty bucket after moving the only
outgoing link. The fresh-rebuild comparison now catches this case.

## Distractor QA with a local model

Protocol commit `fb672363`. Frozen sample digest
`2f27778c8104b3d57a814f90960fd611528691de73f51c427c3298020934126d`.
No samples omitted. Compare a lexical baseline (unique term overlap,
3× title hit), a second search prompted by an actual generated query,
and first-paragraph literal title occurrences with version and character
span checks. Absent a related second title, keep the lexical second choice.
This is **not** BM25 or open-domain retrieval. The methods never see the
reference answer or supporting labels during generation. The four link
methods see the same evidence; only their accounting differs. No
cross-question reuse: each local pool is private, even for equal titles.

| Arm | Titles | Sentences | EM | Mean F1 | Joint | Unknown | Calls | Tokens in/out | Generation s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Closed | 0 | 0 | 6 | .1061 | 0 | 46 | 64 | 5275/213 | 80.23 |
| Lexical | 13 | 12 | 9 | .1788 | 5 | 36 | 64 | 22943/222 | 210.57 |
| Follow-up | 13 | 11 | 10 | .1984 | 5 | 33 | 128 | 36087/1378 | 554.43 |
| Title | 20 | 19 | 8 | .1679 | 5 | 34 | 64 | 22091/234 | 210.56 |
| Lazy | 20 | 19 | 8 | .1679 | 5 | 34 | 64 | 22091/234 | 213.45 |
| Eager | 20 | 19 | 8 | .1679 | 5 | 34 | 64 | 22091/234 | 216.77 |
| Second use | 20 | 19 | 8 | .1679 | 5 | 34 | 64 | 22091/234 | 215.78 |

Counts out of 64, except calls and tokens. Titles/sentences require
**all** labeled supports, not precision. Joint = exact answer and all
support sentences, not the official joint F1; a provided passage need
not have caused the answer. No credit for empty or Unknown guesses.
Six correct answers without evidence were all comparison questions.

Title lookup changes the second paragraph 26 times. Relative to lexical,
it recovers support on eight questions, loses one, gains one joint answer
and loses one. Among 48 bridge questions, support goes 4→12, joint 2→3;
among 16 comparisons, support 8→7, joint 3→2. The follow-up search reads
1,280 paragraph records rather than 640, increases answer EM by one,
but has no joint improvement. These are exploratory paired counts,
not significance or pretraining-independent claims.

Eager: 5,760 title probes, 311 links, 70,944 JSON bytes written. Lazy:
576 probes, 45 links, 9,520 bytes. Second use: 576 probes, 1,644 bytes
of first-use title keys and no link writes. These are per-pool logical
records, not the navigation experiment's length-prefixed tuples. Each
link arm opens 68,842 rendered evidence bytes for the final answers,
versus 71,895 lexical and 71,432 follow-up. Token charges also include
the intermediate call. Time covers tokenization, CPU generation and
decode, excluding load, retrieval and grading. Concurrent workloads
and fixed arm order preclude a small-latency ranking.

**Decision:** keep typed references and a bounded positive cache optional.
The test motivates neither mandatory eager publication nor a new graph
engine. There is no live grant-bound semantic QA qualification yet.

## Reproduce

Python 3.11, pyarrow 26.0.0, transformers 4.57.3, torch 2.8.0,
tokenizers 0.22.2, safetensors 0.8.0; CPU, four Torch threads.
From the repository root with the pinned Git object available, use
fresh output paths outside Git. Only the explicit `--fetch` command
downloads files (curl). Set `HF_HUB_OFFLINE=1` for inference. No question,
token, generated answer or weight file is committed.

```text
python -B tools/agent-memory-bench/test_adaptive_probes.py
python -B tools/agent-memory-bench/adaptive_reference_holdout.py
python -B tools/agent-memory-bench/adaptive_reference_cost.py
python -B tools/agent-memory-bench/adaptive_qa_inputs.py INPUT --fetch
python -B tools/agent-memory-bench/adaptive_qa_eval.py INPUT RUN.jsonl
python -B tools/agent-memory-bench/adaptive_qa_eval.py INPUT RUN.jsonl --verify --expected-sha256 RUN_SHA
```

Record RUN_SHA when generating the log, before replay. Verification
rechecks the frozen inputs, order, prompts, evidence, work, lengths
and grades; it cannot attest that a model generated arbitrary external
text. The second complete run (table above) replayed against
`4d4ee354ca469e37ccd93b6581f6380966e7ee12adb70415c20b80fa2abed23d`.
The first used identical selection and prompts before adding the
first-use byte counter and breakdowns. All 448 records, including 512
model calls, matched after omitting seconds and that counter. Do not
count the repeats as extra questions. Aggregate only:
[receipt](adaptive-derived-cost.receipt.json).
