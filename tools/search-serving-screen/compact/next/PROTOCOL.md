# Compact continuity and held-out Search — 2026-12-21

Measurement plan before computing scores. Research only; no release
selection, no library defaults or shared pins. Parent #852 at
`644aacf47cbe57534c0eda7c4355a4cb3c62456d`. Pre-existing DE dev,
DE test-b, ArguAna, Cranfield, SciFact and NFCorpus are exposed, not
new holdouts. Do not select or refit models on query outcomes.

## Fixed controls

- BEIR FiQA test: 57,638 documents, all 648 judged queries, all 1,706
  relevance records. Sort query IDs, keep source order of passage
  rows. Pinned BEIR data and E5 settings in `fresh.py`. No corpus or
  query text in receipts. Check domain-transfer sensitivity, not a
  claim of temporal isolation from the encoder's pretraining.
- DE-1M: the first 256 distinct test questions from GermanQuAD in
  SHA-256 order of NFKC/case-folded, space-normalized UTF-8 question,
  breaking ties by source row, after excluding all MIRACL DE dev and
  test-b exact text matches. Keep the same 1M documents, DE books,
  frozen assignments and transforms as #852. **No relevance claims**:
  GermanQuAD labels do not identify MIRACL passages. Check the exact
  vector ordering, not the original GermanQuAD answer task.
- K=10; normalized multilingual E5 small, same pooling, maximum length,
  dimension and prefixes as #852. Compare exhaustive optimized FP32,
  F16C→FP32 and INT8, then **independently** interval ADC (routed
  byte LUT) and thermometer Hamming on B with those compact finals
  and TQ1+PQ8. Use 128 for continuity and 512/1024/2048 as the primary
  widths; do not retune by corpus. Measure direct INT8 order equality,
  intersection, dropout by stage, FP32 order, nDCG/MRR and ≥.10 tails
  (when judged), worst queries and exposure to ties.
- Physical Auto diagnostic: compare the same eligible prefixes with
  both exact block widths and direct INT8. Fix the 20 previous sizes,
  32 DE dev timing topics and first 32 fresh GermanQuAD topics. Report
  each width separately. Require lower warm median, p95 and negative
  upper paired 95% bound (also show p99). Apply two quality screens
  against same-prefix direct INT8: exact order on every query or ≥99%
  aggregate position overlap. Also show FP32 hits, worst case and
  failures. Never interpolate a universal policy from this experiment.
- P0: replay the same historical **conditional** and full-collection
  denominators; separate pool, prefilter, scoring, norm/dot convention,
  encoding, source fit vs transported vs target fit. Use 25k training
  documents sampled without replacement from FiQA by seed 20261221
  (no labels or evaluated queries), keeping track of overlap with
  retrieved documents. Include fixed-model and refitted threshold/base
  controls. RSLM1 has no independently fit residual book. Preserve
  failures and assignment batch order. Separate native and oracle paths.
- P3: compare archived fine prefixes 16 and 32 with 1/2/4/8 and
  smaller representations, same ordered postings, A8192/A16384,
  5000 unique documents, same final. Compare IVF and unindexed
  searches including L1, not just route-only times. Bound all memory
  of an isolated environment, verify cache pressure or mark it open.
  A guest read is not proof of a physical device read.
- P4: fix calibration to the old every-fifth NFCorpus split. Hold
  originals and queries fixed, duplicate a source with explicit replica
  identity. Require invariance to an exact replica for the protected
  policies and retain unprotected RRF as the negative control. Do not
  silently equate overlapping documents and replicas.

Independent review of ADC is outside timing, and no experimental
policy is admission to Product Search, #843, #844 or release.
