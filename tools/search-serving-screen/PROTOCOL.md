# Search serving screen — frozen design, 20 December 2026

A research tool, not a release mode. Primary question: does a compact
full scan or an indexed route buy comparable quality for less request
time or fewer actual input bytes than exhaustive FP32? Keep explicit
exact requests exhaustive. No implicit training or rebuilding on read.

## Unseen transfer (freeze before computing retrieval results)

BEIR NFCorpus test, corpus and queries at
`b5026a0e96e8a7ac4f95f482a596389289d46269`, qrels at
`a451b3b26d3ae1358f259c1a3a4dd61fcea35a65`. Use all 323 distinct
judged queries over all 3,633 rows in corpus file order, no label-based
filtering or retuning. Graded nDCG@10 (exponential gain), first-positive
MRR@10, FP32 Top-10 overlap, counts and worst individual changes
(including drops >= 0.10 absolute). Tie by stable row. No claim that
the language model was never trained on these texts. Use the fixed
multilingual E5-small checkpoint, masked mean, 512 tokens, normalized
FP32, prefixes as in the December 14 screen, offline. Verify hashes and
check duplicate queries against the prior splits before testing. No
external calls from the runner. Do not rank with relevance labels.

- Exact dot, full INT8 cosine, full THQ4 ordinal interval ADC → FP32 at
  128 and 256; compare arithmetic separately from changes in Top-10.
- Bank8 (normalized centroid then up to seven exemplars), FF16 and FF32
  (same first-16 mean and posting order), frozen #203 heads, first 8
  bits with corpus medians. Primary refinement depth 64; full occupied
  table fallback **as a separate measurement**, never to fill an
  incomplete run. IVF256, fitted to documents only. Candidate caps 128,
  528, 1,024; exact final and THQ128 → exact. Report coverage before
  comparing scores. Optional additional arms are exploratory.
- Bag-of-words BM25 (k1=1.2, b=.75), and unweighted rank fusion (RRF
  constant 60, windows 128) with exact vectors, same judged rows.
- A mixed collection with extra German distractors is a separate stress
  case. Unjudged added rows cannot establish cross-language relevance.

## Performance screen

DE prefixes or explicitly declared fixed subsets, 100 / 1k / 5k / 10k /
50k / 100k / 250k / 500k / 1M. Larger only if resource limits permit.
No holdout claim on DE. Keep a fixed query slice selected without ranking.
Compare actual corpus Top-10 against exact on the same slice. Report at
least 95/98/99% teacher retention where met. Preserve incomplete results.
Explore additional sizes near measured crossovers, never extrapolate a
default. Distinguish a logical dot or page budget from end-to-end timing.

Compare historical references, RAM and real managed MDBX reads, with no
full application RAM copy on the MDBX scan. Pin for the whole call.
Time preparation, routing, read + scoring, final ranking, materialization
and total; separate open, fitting and update cost. Keep per-query data.
Measure working set, faults, process I/O and logical bytes independently.
Use rotated order and a discarded warm-up for warm timing. Requested
256 and 4096 byte geometry controls follow the Storage lab. Check a
concurrent unrelated writer and reject stale related input. Reopen is
not proof of a cold filesystem cache. Do not evict other workloads,
change machine settings or claim physical reads from logical bytes.
All synthetic stores are disposable, not a new persistent contract.
