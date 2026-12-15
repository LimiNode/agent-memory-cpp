# Selected BM25 cost and correctness controls (2026-12-15)

Private Draft of #833. No default, persisted schema or release change.
Profile **before** choosing a traversal. Use the fixed #833 input digests:
the eight R2 technical requests and 32 ArguAna stratum midpoints as
long controls. Also run 32 short title/topic-style probes (first three
words, no quality claim). Report DAAT and TAAT above *the same* selected
posting window. Classify dictionary/unit stats, eligibility, revision
comparison, IDF, scoring, field validation, candidate construction and
sort. Record the clock floor and retain an uninstrumented matched wall
control. Do not interpret timings under instrumentation as latency.

Preserve repeated-term float accumulation order, charged visits (including
denied rows), immutable revision binding, zero/unsupported/budget outcomes
and full pre-admission retention. For any alternate traversal compare
entire responses against the independent TAAT/DAAT and the existing
reference before measuring savings. A final top-K comparison may only
truncate **after** admission. Prohibit threshold pruning until it has
scorer-, corpus-epoch- and field-specific conservative numeric bounds.
