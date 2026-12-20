# Follow-up: check the eligible-count crossover on other dev topics

Freeze after the 32-topic scope screen, before expanding it. The same
152 German dev topics have already been seen at 1M in the full-scan
and routing comparisons. They are **not a blind collection**. Here,
reserve positions 0–31 solely for a parity check against the older
scope screen. Report on positions 32–151, not previously used to
locate the eligible-count crossover. No test-b input or new tuning.

- Existing 1M fixture, 4 KiB, FP32 block 1. Same managed header revision
  and GNU toolchain as the original scope timing. Extend the allowed
  dev schedule to suite `scope`; no change in scoring, filtering or DB.
- Preselected eligible counts: 750, 1000, 1250, 1500 for the mapped
  crossing and 12500, 15000, 17500, 20000 for the resident one. Measure
  both paths at all eight, in that order. One process per condition,
  RAM first. Keep 152 warm-up queries per arm and five rotated passes.
  Score Exact and signed INT8 → FP32 at 128; include THQ128 and THQ256
  as secondary diagnostics. Retain all calls.
- Primary pair: median of 120 per-topic differences of five-pass medians
  (INT8→128 minus Exact). Bootstrap the topics 10000 times with seed
  20261220. For a repeatable advantage in this follow-up require the
  upper descriptive 95% endpoint below zero, **all five** pass medians
  lower, lower pooled p95 and at least 99% FP32 position retention in
  the new 120. Keep topic win counts, p99 and the worst recall loss.
  These are exploratory criteria, not release gates or multiple-testing
  adjusted confidence. No extrapolation across hardware.
- Check every ordered list and score against the matched RAM arm,
  the earlier 32 against the original scope results. This concerns an
  addressable range, not application access control or semantic quality.
  A non-monotone result or failure at a suggested threshold is evidence;
  do not replace it by the best repeat or add new budgets.
