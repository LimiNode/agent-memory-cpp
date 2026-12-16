# Canonical three-mode serving bake-off

Status: `CHECKPOINT`; the serving receipts are source-bound and the strict
validator reports 21/21 downstream rows after identity/audit checks. The
historical Prototype-IVF route sweep is complete and the packed matrix has
been regenerated against the selected `256/32/5000` route. This is not yet a
product freeze: fresh untouched qrels and persistent MDBX gates remain
separate.

The compressed-codec program has three serving modes. They answer different
questions and must not be collapsed into one latency ranking:

| Mode | Execution contract | Question |
| --- | --- | --- |
| **Full-flat packed 1M** | 1M packed rows → native packed scorer → ordered top-10 | What is the cost of the codec/kernel without routing? |
| **Prototype-IVF / balanced cascade** | prototype-IVF coarse cells → candidate budget → THQ top-128 → packed final scorer → ordered top-10 | What does a cheaper coarse route provide? |
| **Modern R4 cascade** | R4 route (~5k candidates) → THQ4 top-128 → packed final scorer → ordered top-10 | What does the quality-oriented production path provide? |

The already-known `candidate-local` fixture (fixed top-128 IDs → final scorer)
is a component benchmark, not a fourth production mode. It remains useful for
diagnosing scorer cost, but cannot substitute for either routed cascade.

## Matched matrix

The frozen finalist set is INT8 control, LSQ32, LSQ48, TQ1, TQ1+PQ8,
PLSQ8x6x8 and RSLM1. PLSQ8x4x8 remains an optional low-byte control. Every
executed row must use the same 1M corpus, 152-query order, numeric IDs,
ordered tie rule, one warmup plus five measured repeats, nearest-rank p50/p95/p99,
and raw JSONL plus an independent audit.

| Codec | Bytes/doc | Flat 1M | Prototype-IVF cascade | Modern R4 cascade | Quality |
| --- | ---: | --- | --- | --- | --- |
| INT8 | 392 | **407.166 / 417.831 / 428.745 ms** | **0.7485 / 0.868 / 1.214 ms** | **0.7927 / 0.9357 / 1.151 ms** | exact reconstructed-cosine control; fresh packed decomposition pending |
| LSQ32 | 36 | **178.670 / 188.975 / 209.586 ms** | **3.386 / 3.782 / 4.046 ms** | **3.479 / 3.855 / 4.384 ms** | sparse-LUT scorer; historical qrels; fresh packed decomposition pending |
| LSQ48 | 52 | **228.908 / 241.341 / 254.029 ms** | **4.482 / 4.868 / 5.128 ms** | **4.596 / 4.976 / 5.430 ms** | sparse-LUT scorer; historical qrels; fresh packed decomposition pending |
| TQ1 | 52/68 | **238.600 / 246.370 / 258.653 ms** | **2.564 / 2.838 / 2.989 ms** | **2.511 / 2.853 / 2.963 ms** | exact reconstructed TQ norm; fresh packed decomposition pending |
| TQ1+PQ8 | 64/68 | **289.122 / 302.801 / 323.720 ms** | **2.773 / 3.108 / 3.554 ms** | **2.613 / 3.007 / 3.414 ms** | independent PQ8 replay; fresh packed decomposition pending |
| PLSQ8x6x8 | 52 | **177.522 / 199.755 / 218.113 ms** | **3.392 / 3.715 / 3.947 ms** | **3.106 / 3.565 / 3.802 ms** | packed + independent replay; fresh packed decomposition pending |
| RSLM1 | 52/56 | **245.586 / 261.116 / 272.168 ms** | **3.099 / 3.460 / 3.680 ms** | **3.058 / 3.481 / 3.827 ms** | faithful packed; fresh packed decomposition pending |

All 21 downstream cells now have source-bound packed receipts. These numbers
exclude route generation and MDBX I/O; they are not fresh-quality or product
selection evidence.

### Prototype route checkpoint (2026-10-02)

The selected deterministic route artifact is materialized at
`artifacts/prototype-ivf/route.manifest.json` with the candidate stream in
`artifacts/prototype-ivf/calibrated-256-32-5000.i4`; its structural receipt is
`artifacts/prototype-ivf/route.audit.json`. It uses the canonical 1M vectors,
25,000 training rows, spherical 256-cell k-means, 32 selected cells per
query, a 5,000-ID downstream candidate budget and score-descending/ID-ascending
posting order. The route is source-bound and reproducible. Packed THQ/final-
codec scoring and independent parity are now recorded for all seven
Prototype-IVF cells; quality decomposition remains a separate gate.

The historical calibration audit is recorded at
`artifacts/prototype-ivf/historical-calibration.json`. The selected point
reports mean exact FP32 Recall@candidate 0.9263, p05 0.7 and worst 0.4 on the
historical fixture. This is calibration evidence, not fresh qrels; fresh
quality and route-loss decomposition remain required.

#### Fixed-width route generation corrective (2026-12-11)

The [Prototype-IVF runner](../../tools/agent-memory-bench/run-prototype-ivf-route.py)
still emits the existing little-endian int32 matrix: one row of
`min(candidate-k, document_count)` unique IDs per query, at most 8192 retained
IDs. If any selected posting union cannot fill its row, the run refuses before
writing the stream or manifest. It does not publish padding or an incomplete
successful receipt. Selection applies descending computed score and ascending
numeric ID before both per-tile and merged truncation.

`--max-postings-visited` caps selected memberships before traversal, counting
duplicates; `--max-candidates-scored` independently caps distinct documents
before vector reads. Both default to 262,144 per query. In a successful
manifest, `query_work` reports visited memberships, distinct candidates,
scored candidates, and retained IDs in input query order. The existing
`candidate_budget` field denotes the retention cap, not scoring work. These
are per-query selection limits, not limits on offline training, posting build,
centroid scoring, or process memory.

The runner's `--self-test` uses known axis-vector scores to exercise 60 tiled
selections and checks overlap, full rows, short/empty rows, and work refusals
before coordinate reads. A Windows CPython 3.11 CLI smoke (NumPy 2.4.6, FAISS
1.15.0) used eight 384-D documents along two opposing axes, a seeded
160-row perturbed training set and two queries. The full route matched the
expected IDs and work counts; short, visit-cap and scoring-cap invocations
returned nonzero and left outputs absent or unchanged. The structural audit
accepted both the new smoke output and the archived matrix. No historical
streams or receipts were regenerated; this does not establish historical
quality impact, current-corpus quality, or native adapter readiness.

#### Identical-row tile diagnostic (2026-12-12)

Independent Audit B (`ab55a79d`, `search/ivf_tile.py`) is reproduced by
[`check-prototype-ivf-tile-reproducibility.py`](../../tools/agent-memory-bench/check-prototype-ivf-tile-reproducibility.py).
The diagnostic invokes the unmodified scorer and candidate stream with
16,385 identical FP32 rows of width 384 and a seeded query. It reports the
requested one-thread policy, NumPy/BLAS build, tile size, FP32 result bits
and selected IDs. It exits 1 on observed tile dependence and 0 if the
control does not reproduce it; it is not a mandatory cross-platform test.

Windows CPython 3.14.3, NumPy 2.4.6, OpenBLAS 0.3.31.188.0, single-thread
environment request: one-row tiles select `[0, 1]` with bit patterns
`[1031990564, 1031990564]`. Tiles of eight or 16,384 select `[16384, 0]`
with patterns `[1031990564, 1031990562]`; the default candidate stream's
top-1 is `16384`. This is a difference in the computed scores, not a
failure of the tie comparator on equal scores. The magnitude of any
historical quality impact is unknown. A fixed reduction would be a
separate measured scoring policy, not a rewrite of archived evidence.

### Modern R4 refresh checkpoint (2026-10-02)

The fused source-bound ~5k candidate stream was rerun with one warmup and five
measured repeats for all seven packed finalists. Each arm records 760 raw rows,
packed payload provenance and ordered top-10 parity 152/152. The receipts are
under `artifacts/modern-r4-packed/`; the older `candidate148` predecoded rows
remain diagnostic only. Route generation, codec decode and MDBX I/O remain
outside the timed downstream scope.

The machine-readable checkpoint for this boundary is
[`2026-10-02-three-mode-bakeoff.inventory.json`](2026-10-02-three-mode-bakeoff.inventory.json).
It hashes the receipts and reports `21/21` only for the downstream evidence
inventory. It does not turn the matrix into a fresh-quality or persistence
result, and it is not a frozen product acceptance gate.

### LSQ scorer-equity correction (2026-10-03)

The earlier LSQ routed rows timed gather, full-LUT and sparse-LUT scorers in
one interval and therefore were not a fair production comparison. A separate
frozen-shell bake-off selected `sparse_lut` for both LSQ32 and LSQ48 by the
complete prepare+score+top-k total. Gather and full-LUT remain correctness
checks outside the timed interval. The four LSQ routed cells were regenerated
with one selected scorer; the selection receipt is
[`artifacts/lsq-scorer-bakeoff.json`](../../artifacts/lsq-scorer-bakeoff.json)
and the implementation-path manifest is
[`artifacts/three-mode-performance-paths.json`](../../artifacts/three-mode-performance-paths.json).

### Corrective evidence pass (2026-10-02)

TQ1 and TQ1+PQ8 are timed in separate native invocations. TQ1 uses the exact
analytical reconstructed-norm sidecar; it no longer reuses the PQ8 final-norm
denominator. Independent packed replays pass ordered top-10 parity 152/152 for
both modes and both routed shells. RSLM1 has an independent transform/UE7M9
replay with the same 152/152 parity. The Modern-R4 physical fused stream is
bound to the canonical candidate identity by
`artifacts/modern-r4-packed/candidate-identity.audit.json`.

The historical route gate is complete. Fresh qrels remain closed until the
route/configuration manifest is frozen and all fresh candidate streams are
regenerated from untouched inputs.

The completed historical sweep covers all 48 declared points. The strongest
historical candidate-recall point was `nlist=256, nprobe=32, budget=5,000`
(mean Recall@candidate 0.9263, p05 0.7, worst 0.4); the current 256/4 route
was only 0.6447 mean with p05 0.1 and worst 0.0. These are exact-FP32
candidate-recall diagnostics on the historical query fixture, not fresh qrels.
The packed Prototype-IVF receipts are now bound to the selected
`a983347f...` stream; the prior `f281...` receipts are retained only as
historical evidence.

Completion is checked separately by
`tools/agent-memory-bench/validate-three-mode-completion.py`. That validator
is intentionally strict: it requires all seven mandatory finalists in all
three modes, raw/audit bindings and independent ordered `152/152` parity. It
fails if any packed row loses those bindings.

The fresh untouched qrels gate is now open and the exact 305-query oracle plus
fresh Prototype-IVF route diagnostics are recorded in the 2026-10-03 notes.
The remaining quality gate is fresh packed `THQ4 → codec` decomposition for
each finalist; the canonical Modern-R4 fresh route/model bundle is still
pending. No fresh packed-codec Pareto/product winner is claimed until those
replays are complete.

## Execution contract

1. Freeze codec payloads, THQ4 payload/query codes, route manifests and query
   order before timing.
2. For flat mode, scan all 1M packed rows and score directly from the packed
   representation; no FP32 document reconstruction in the timed path.
3. For Prototype-IVF, bind a deterministic prototype/centroid manifest,
   `nlist`, training prefix, seed, cell assignment, candidate budget and
   posting order. Record coarse-routing, candidate materialization, THQ,
   final-score and total timings.
4. For Modern R4, bind the R4 candidate stream and execute the same THQ4
   top-128 implementation used by the production control before final scoring.
5. Preserve ordered top-10 IDs for every query and compare against an
   independent reference scorer where the representation permits it.
6. Publish bytes/doc with code payload, sidecars and amortized shared models
   separately. Do not count candidate-local timings as end-to-end latency.

## Acceptance and dependencies

| Milestone | Dependency | Minimum benchmark | Acceptance | Risk |
| --- | --- | --- | --- | --- |
| M1: unified R4 refresh | packed payloads and frozen R4 shell | all finalist arms, 152 queries, 1+5 repeats | raw coverage, ordered parity, independent audit, one percentile contract | old and new harnesses are not directly rankable |
| M2: Prototype-IVF packed route | prototype manifest and packed corpus payloads | at least one declared budget plus full finalist matrix | route/THQ/final/total timings and candidate recall against exact oracle | coarse route can hide quality loss or duplicate work |
| M3: fresh quality | M1/M2 freeze; untouched queries/qrels | Recall@K, nDCG@10, MRR, worst-query/p05 | no codec selection before qrels and route regeneration pass | historical 152 may overfit configuration |
| M4: persistence | 2–3 Pareto survivors only | finalist-specific MDBX warm/cold/reopen/rebuild | bytes, pages, p50/p95/p99, publication and recovery checks | storage layout can reorder the Pareto frontier |

The existing `native_thq_ivf_bakeoff` and older IVF notes remain historical
diagnostics because they use scalar/FP32 reranking and a different timing
contract. They are useful for route hypotheses, not evidence for this matched
codec matrix.

### 2026-12-12 fixed-reduction diagnostic

The audit replay additionally evaluates a row-local binary64 pairwise tree
for dot product and squared norm. Pairings are fixed by the dimension, not
tile size; scores round to FP32 after division. The 16,385 identical rows
returned `[0,1]` with bits `[1031990564,1031990564]` at all three tile sizes.
On one Windows NumPy 2.4.6 run, at tile 16,384, scoring the fixture took
0.131 s versus 0.044 s with the historical reduction. These are single
diagnostic samples, not stable latency estimates or a release recommendation.
For new document-rerank qualification, select
`--document-reduction binary64-row-pairwise-v1` explicitly and retain its
`document_reduction_policy` in the new manifest. Verify the replay with
`check-prototype-ivf-tile-reproducibility.py --require-fixed`: it reports the
historical result but gates the opted-in policy, including the candidate
stream cutoff. The legacy default and previous receipts are unchanged.
This policy assumes fixed query coordinates and candidate IDs. It does not
qualify query normalization, centroid training/scoring, posting assignment,
or cross-platform route quality. No historical quality loss is inferred.
