# Compact serving follow-up: frozen questions, not a product gate

20 December 2026, #852 after `ecca052d`. Standalone research only. No
installed type, file format, dependency pin, index build on read or default.
Preserve the previous measurements at `ab877bb2` and the chain359 controls
at `ecca052d`. The latter's blocked, optimized FP32 path is the reference;
report any further improvements separately. Keep deployment decisions on hold.

## Input separation

- Screen: the existing 152 MIRACL DE development queries, E5 DE-1M document
  order, model and threshold identities from #829 and #852. Already exposed;
  use the old 32 for development, the rest for paired diagnostics. No further
  tuning on test-b. It has no relevance judgments here.
- Additional judged transfer: BEIR SciFact, HF BeIR/scifact
  `b3b5335604bf5ee3c4447671af975ea25143d4f5` (corpus and queries) and
  BeIR/scifact-qrels `2938d17dc3b09882fdb8c12bbbe2e2dc0e75a029` (test).
  Use the entire test split, no reranking policy chosen by those labels.
  Same pinned multilingual E5 small, templates, pooling, truncation,
  stable length batches and normalization as prepare_nf.py. Transfer the
  German books and thresholds, no tuning on held-out topics. Record missing
  positives or exclusions, if any. This tests query/domain transfer, not
  scaling of the German ANN topology. Do not redistribute text or models.
- Separate local federation experiment: previously seen NFCorpus, or a
  disjoint calibration/evaluation partition fixed before fitting. Test
  overlapping unequal shards and incompatible sources; never fuse raw
  scores across different scoring spaces. Keep label-based calibration
  independent of the evaluation labels. Explicit per-source failures.

## Comparisons and controls

- Exhaustive FP32 vs FP16 (F16C to FP32 accumulation), direct INT8,
  INT8 to original, THQ4 ordinal interval ADC to original and each of
  FP16, INT8, TQ1, TQ1+PQ8, LSQ32, PLSQ8x4, PLSQ8x6 and RSLM1.
  Use the same candidate IDs within a cell. Fix the score contract per
  column, total order by descending score then ascending row, ten results.
- Separate route cap, output of ADC (32, 64, 128, 256, 512, 1024, 2048,
  5000 or all available if shorter), and final K. Include the whole ANN
  pool without ADC. FF32 A8192/16384 with a hard 5000 and IVF2048
  (small hard 5000 for matched direct control and high coverage 393216)
  anchor the previous screens. Do not equate hard 5000 with a group-complete
  historical prefix. Broader sizes may be quality-only; time promising
  points on actual compact-only MDBX with no original vector column,
  fallback or document file at query time.
- Report FP32 Top-10 hits after routing, after ADC, and finally, exact
  ordered matches, nDCG@10 (exponential gains) and MRR@10 separately.
  Relative to both matched FP32 and exhaustive FP32: query-level wins,
  ties, losses, drops of at least 0.10, p05, worst IDs and loss histograms.
  Report non-monotone changes. No semantic equivalence test or universal
  winning budget. Never count multiple sizes on the same query as
  independent judgments.
- Validate native results against direct/scalar decoding or frozen
  per-query results, including ties, partial blocks, malformed/short
  payload and missing models. Bind actual models and row identities.
  No claims from a same-width but differently trained model.
- Separate open, loading, first call, warm p50/p95/p99 and long sessions.
  Account for centroids, postings, representatives, duplication, model
  tables, scratch and process memory in isolation. Distinguish logical
  payload, exposed bytes, named active pages, file size, process counters
  and whole-drive observations. A partial touch is not a cache flush.
- For layout and updates compare individual rows, groups 4/8/16/32/64/128
  and efficient page fits. Test split and co-located base/side, grouped
  and ungrouped reads, pages 256/4096 where available, updates, delete,
  recreate, concurrent snapshots, reopen. Recheck eligible-range
  crossovers on efficient layouts. No extrapolation to unavailable
  random access patterns, access control or machines.
- Local publication experiment only: prepare outside the writer,
  revalidate the exact source incarnation/revision, membership, model
  and predecessor inside it; patch the current block, verify siblings
  and required changes, abort on disagreement. Check competing changes,
  ABA, membership and model invalidation, rollback, progress amid
  unrelated writes, stale completeness and reopen.
- Lifecycle: distinguish fixed-model maintenance, approximate reassignment
  and retraining vs exact re-encoding. Do not invent a migration source.
  No release-2 codec sweep, shared Storage change, integration or promotion.

Use the current [owner contracts](../../../guides/derived-representations-and-codecs.md)
and [federation roadmap](../../../guides/federated-retrieval-roadmap.md).
Any deviations, missing data or failed controls belong in the results.

## Engineering confirmation after the exploratory screen

The original timings include overlapping local jobs. Keep those results.
Use the same closed inputs for a separate, serialized host run. This is
an engineering repeat, not new independent quality evidence.

- Use the optimized batched FP32 (21 and 128 rows), FP16, INT8 and
  INT8-to-FP32 control. Prefix timings use 32 topics and 20 sizes; full
  sessions use the 152 exposed topics, three passes for direct scans.
- For THQ to FP32, INT8 and PQ, compare a direct mapped block with an
  owned 512-row buffer. For the larger IVF pool compare sorted point
  gathers with a cursor sweep. Run each pair in ABBA order. No mapped
  pointer outlives its callback. Report both the copied bytes and result
  parity. Include a separate PQ page-size control.
- For PQ, INT8 and PLSQ8x6 measure all eight cuts including 5000 on
  scan, IVF393216 and FF32 A8192 (32 exposed topics). A later cut does
  not necessarily improve approximate quality. Treat the full FP32
  oracle as separate from both relevance judgments and timing samples.

## Prefix indexes: secondary investigation

For each retained prefix of 5k, 10k, 20k, 50k, 100k, 250k and 500k, bind
the previous population-specific IVF and three R4 posting lists. Rebuild
the packed K1 and FF32 views using the historical recipe. Compare direct
optimized FP32 and INT8 with THQ128 to FP32, INT8 and PQ. Match each
cascade to a cursor over that physical collection. For IVF, try 12.5%
and 39.3216% of N (floor, not a probe count), sweep and grouped gathers.
For FF32, cap A8192 at the available addresses and consume up to 5000
unique documents. Mark any underfill as failure. Measure open, load,
first call and repeated use separately.

Use the exposed DE topics. Compare retention and ordering against the
exact population-specific FP32 teacher. This is not a relevance test:
prefix restriction can remove judged positives. Report all measured
points. Screen at 99% and 95% retention with warm p50/p95 gains against
both direct and compact scans as diagnostics, not service thresholds.
No dispatch by N alone; also require the specific usable representation
and index, a matching population and enough reuse to amortize load.
After the 20k prefix direction reversed with block size, include **both**
21-row and 128-row optimized FP32 layouts in the standalone comparisons.
Require gains against both. This is a follow-up, not a held-out test.

## Exhaustive residual control

Separate the full *router* pool from an exhaustive scan of the entire
population. Apply all six residual finals directly to every document, no
ADC shortlist or FP32 original on the serving path. Require ordered parity
on GNU and MSVC and compare physical scans of co-located planes against
the resident single-row oracle. TQ1+PQ8 uses the #827 batch scorer here.
Transfer uses the same books. Retain the original grids separately.

## Post-hoc replica diagnostic

The overlapping NFCorpus fixture strongly rewarded replica multiplicity
under RRF. Retain the first copy of each member in physical order, use
the resulting disjoint 2650/680/303 shards and the same depths, local
budgets, embedding, calibration partition and fusion formulas. Check
that a single best replica vote now equals RRF. Local IVF assignments
can also change with the partition: compare against the **same-list**
best-vote control, not just the new run. No new tuning.

## Host sensitivity

The serialized confirmation coincided with other work on the host;
the 128-row original scan showed substantial drift across passes.
Preserve the complete run. Repeat all five scalar-column / INT8
cascade controls, both widths of THQ to FP32 and INT8, and both
split PQ base widths on 4 KiB pages (152 topics). Include both FP32
baselines again, CPU time relative to elapsed time, and host-wide
activity. Keep both timings; no filtering by speed. Treat this as a
test of engineering stability on one machine, not additional quality
evidence or a fixed acceptance threshold.

Run the same process-local 64 MiB limit as the original 15-profile
screen on the four newly timed 128-row base layouts, 32 topics.
The cap is not a storage-device or system-cache control.

## Post-hoc four-level distance control

The resident thermometer result motivates a narrower question: can a
mapped ordinal column supply exactly the same Hamming ranking without
materializing a 144-byte thermometer? No new cuts, output representation,
or training. On DE, SciFact and NFCorpus, use the same 96-byte codes
and a fixed shortlist of 128. Compare interval ADC and integer ordinal
L1 (not raw ordinal XOR), followed by FP32, INT8 and TQ1+PQ8. Use the
split 42/21 or 42/63 layouts and all topics on both builds, in one
ADC/L1/L1/ADC sequence per database. Record first call separately
and remove that same topic from all four warm arms. Compare every
ordered shortlist with the separately packed thermometer / interval
reference, ADC finals with the original audit, and every final across
passes and compilers. Keep final and shortlist teacher survival,
relevance, tail regressions, timing tails and paired time differences
separate. No route, stage, selective range or revised default.

## Follow-up to the 128-row control: INT8 only

The DE GNU L1→FP32 full scan was faster than the routed candidates
above. Test one compact-only path (THQ4 ordinal at 42 rows and INT8
at 21, 4096 B pages), no new fits. Compare L1→INT8 at the original
eight widths on every question of each of the same three datasets,
one ascending and one descending pass per fresh process; cap at the
population. Use the complete independent thermometer rankings down
to 5000 and the binary32 INT8 oracle to verify every final. Separate
the 128 setting from any post-hoc tradeoffs. These queries are seen.

At 128 only, repeat the earlier 20 accessible DE prefix sizes on
the 1M database (first 32 topics). Compare with the **two** earlier
FP32 widths in **both** series plus a fresh exact 21-row control.
This tests directly enumerable ranges, not sparse ACLs. Use the same
pairing and tail diagnostics and report both builds. A fast pass of
this control does not validate Auto, the new policy or new defaults.
