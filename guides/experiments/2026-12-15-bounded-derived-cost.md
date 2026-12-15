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
