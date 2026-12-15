# Reconstruction controls, 2026-12-15

Research only, scheduled as a separate user-requested investigation, not
activation of the next native wave. Keep #407/#410 and the gates in the
[routing ledger](r4-routing-evidence-ledger.md) unchanged. Never call a
retrained model the recovered layout. No tuning on evaluation labels.

1. Record hashes of training vectors, pinned recipe, normalization and
   assignments. Compare archived alternative heads and the pinned training
   procedure with the historical occupied counts, representative membership
   and complete posting evidence where available. DE-25k: frozen 153 training
   IDs only. DE-1M: document medians only. The 152 excluded IDs are retrospective
   controls, not a new confirmation. Keep feature bytes and query order fixed.
2. Train 12/14/16/18-bit heads with 2026082701..03, full output (no truncation).
   Compare learned and spherical at common occupied budgets, identical mean
   K16, FF32 rule, lower-ordinal ties, K1 shortlist 1024/4096/8192/16384
   capped by population, streams 1/2/3, targets 128/256/512/1024/2048/5000.
   Separate clipped prefixes from whole last postings. Report actual visits,
   duplicates, skew and stage survival. PR-IVF is a separate baseline.
3. At 16 bits and three streams, compare coarse FP32/THQ/TQ1+PQ8 and fine
   INT8/FP16/FP32. Compare compact final scorers on identical THQ 64,128,
   256,512 IDs, plus FP32 within and outside each shortlist. Record score
   error, top-10 overlap, boundary flips and per-query nDCG@10 loss vs paired
   FP32 (mean, p95, p99, max, fraction >0.05), including improvements. Report
   separately corpus transfer and document-only calibration. Count resident
   bytes and optional high-precision reads, including refinement near ties.
4. Reserve a **new dataset** for independent confirmation. Prior ArguAna,
   Cranfield and DE queries, subsets and transformations are not independent.
   No route is promoted by this screen. A missing input or unexecuted arm
   is not a pass. No automatic topology rewrites or default changes.
