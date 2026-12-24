# Research completion audit: R1, Search Serving and Personal Memory

Date: 2026-12-24. This is a status audit, not a production or merge decision.

## Scope

The audit covers only the research assignments for Search/R1 alignment and the
review of PRs #854--#856. Development-agent, MDBX Containers and ADELIA tasks
are explicitly out of scope.

## What is complete

* The R1/Search handoff is recorded in
  `2026-12-24-research-r1-serving-pm1-handoff.md`.
* The reviewed research heads are #854 `315c39f2e13ac12f231b59f15d6688c305770c2f`,
  #855 `5239e270a4a461b2a234b0c27ae59bdff64ae79d`, and #856's corrective
  head `2df57e843cc2c7b2775f8c83ec7389107cca0123`.
* #854 is an internal THQ4 kernel/test, #855 is a Search Serving lab, and #856
  is a PM1 evidence lab. None changes the production API or defaults.
* The PM1 Python suite passes **32/32** tests. The native PM1 boundary
  executable was rebuilt from the corrected research tree and its four PM1
  CTests passed. Two unrelated bundled MDBX example tests were not built.
  Python syntax checks for the Search Serving scripts also pass.
* Cleanup and canonical placement were completed earlier. The canonical source
  tree is `E:/_repoz/agent-memory-cpp`; research data is under
  `D:/_repoz/agent-memory-cpp`. WSL is running and has approximately 942 GiB
  free; no active stress run or VHDX compaction was disturbed.

## What is only frozen evidence

The Search Serving report and PM1 receipts preserve useful historical results,
including the INT8-to-FP32 transfer observation and cross-chat evidence tests.
The first replay attempt used a contaminated extraction directory and failed
with `unexpected files`; this was a procedure error, not evidence loss. The
original `Search-serving-review-20261220.zip` was then extracted byte-for-byte
to `D:/_repoz/agent-memory-cpp/recovery/search-serving-replay-20261224-clean`
and the official replay completed successfully. It verified 986 listed
members, 26 displayed tables/219 rows, 21 rejected mutations, 14,174 ordered
GNU/MS lists (including the new-build controls), two isolated NFCorpus
rebuilds, 48 budget comparisons, and the Windows controls. The replay receipt
digest is `2d66f94f52311f0fa6e74e2f9a121864990f513a7244ef10db113cc4ad85557c`.
This is restoration of original evidence, not a new timing campaign.

## What remains open

1. #854 and #855 remain Draft and require a fresh CI rerun after the prior
   macOS timeout; the gate must be green before any merge discussion. #856's
   README native replay path was corrected in `2df57e84`, but its new CI is
   still running and it remains Draft without independent GitHub approval.
2. The requested new Search Serving matrix (optimized Exact baseline, p50/p95/
   p99, first query/model load, cold/warm MDBX, shortlist widths through the
   historical ~5000 budget, relevance and tail-loss distributions) has not
   been executed as a new campaign.
3. The requested independent PM1 corpora (aliases, same-name users, attribution
   changes, competing claims/corrections, revocations/mute, nested SAY/QUOTE/
   NOT, and multiple unfinished stories) have not been added and qualified.
4. The native PM1 boundary control was independently rebuilt from the corrected
   research checkout. Its ordinary, 65-message, cached, and stored-support
   CTests passed; the requested 341/342/512 rows are exercised by the same
   runner's long-thread sweep. The two optional bundled MDBX example tests
   were not built and are excluded from this result.
5. Historical lexical/activation recovery (including #516/#517/#528 lineage,
   DecayPolicy, ACT-R, AR0/MVA-0 and Value of Read) remains an inventory and
   literature task; no new comparative evidence was produced in this batch.
6. Two deterministic research controls were added to Search Serving lab
   (`filtered_ann_control.py` and `activation_pool_control.py`) and executed
   locally. They cover 100/50/10/1% authorization populations, adversarial
   nearest denied records, explicit incomplete exhaustion, and shortlist versus
   expanded/separate activation channels. They are controls, not production
   qualification or defaults.
7. Search-continuity evidence is recoverable as two authenticated evidence
   packets, each with embedded `SHA256SUMS` matching `verification-final.json`.
   They intentionally omit raw vectors, model books, MDBX files and
   executables; the complete serving distribution still depends on the retained
   D: corpus. No replacement hashes were generated.
8. Independent review of #856 found no production/API/default regression. A
   local receipt audit matched all retained result hashes; external reviewers
   still need the separately retained evidence bundle to verify those files.

## Decision

The prior batch is **partially complete**: the handoff, classification, local
PM1 test verification and cleanup are complete; the qualification campaign and
independent review gates are not. Product Search, release and production
defaults therefore remain HOLD. No merge is authorized by this audit.
