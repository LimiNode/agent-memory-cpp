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

## Locked confirmation inputs (independent of the retrospective screens)

None of the above queries, transformed versions of them, or the 305 DE
queries are fresh evidence. Use the complete BEIR SCIDOCS test split
(first confirmation) and BEIR NFCorpus test split (second, still sealed).
No query-based sampling. Preserve CC BY-SA 4.0 attribution to the data
providers (Cohan et al., SCIDOCS; Boteva et al., NFCorpus; Thakur et al.,
BEIR); do not redistribute text or labels here. Independently of metric
results, abort on duplicate IDs, conflicts, uncovered test targets or
unjudged queries. Preserve negative judgments. Report this as evaluation
against supplied pools, not proof that unjudged rows are irrelevant.

- [scidocs](https://huggingface.co/datasets/BeIR/scidocs/tree/acebceec772628c6679d76d6cff30ad517d17f4e)
  corpus / query SHA-256 `e1855cbf47a19e4ff1fc870674c3c441bc5a32a76ecc151851d4452a9aa43a28` /
  `f9ad7adff7d396e652789de371f69b5a3adfa8f39e1f37fff728c231e7db3202`;
  [test](https://huggingface.co/datasets/BeIR/scidocs-qrels/tree/735ea1048e37b1ebce14c6dc3d33a5edaf66d3dc)
  Git blob `6d785925f7c2adefc567c9a4d21c32801382cbe7`.
- [nfcorpus](https://huggingface.co/datasets/BeIR/nfcorpus/tree/b5026a0e96e8a7ac4f95f482a596389289d46269)
  corpus / query SHA-256 `f2a1c0b570a5efdf23cfa36f5e573d062cc113c6e7251e22c69b323a33ea895e` /
  `edd2b878b8130fb3b5e3c4b9428ddc1e67fbd6eedf8ae099fca3b87838ba6b29`;
  [test](https://huggingface.co/datasets/BeIR/nfcorpus-qrels/tree/a451b3b26d3ae1358f259c1a3a4dd61fcea35a65)
  Git blob `615081e6e8a76050060caf45d23fe68342d8d360`.

Reserve before examining query text, qrels or results. The acquisition
step checks opaque bytes only. Do not spend the sealed splits to select
variants. Once the candidate set is frozen, run all queries with the
same pinned E5-small encoder, prefixes, suppression and precision as
the retrospective study. Exclude self IDs in the corpus. Use positive
labels for binary nDCG@10, stable lower corpus ordinal ties and separate
judged coverage. Reference: full FP32. Primary comparison: exhaustive
THQ -> 128 -> transferred TQ1+PQ8 and LSQ32, separately. Report 64/256/512,
direct, calibrated and near-tie arms as sensitivity only. Per corpus
mean nDCG@10 loss <= .01, worst <= .25, mean pre-final FP32 top-10
survival >= .95, no integrity or authority failures; missing is not pass.

For the retrospective **bounded** correction control: rerank at most
20 leading candidates in exact FP32 if any of the top ten adjacent
score gaps (including 10/11) is <= 0.001. Charge 1,536 bytes per read
when retained; evaluate a separate FP16 refinement at 768 bytes.
Neither is a bound on error below rank 20. Do not rewrite the gates.

## Extended lifecycle control

Start at the **recovered** final #830 ArguAna journal heads. Replay a
further 128 flushes of 256 events (a replacement on half the steps,
one new UID and one deletion per four events). Never restore a used
UID. Document-only, deterministic RNG 20261215. First and last quarters
draw replacement direction from the full document pool; middle half
from one fixed topic neighborhood selected using only the first document.
Blend independent real corpus directions for each new physical vector;
these edits have no semantic relevance labels. Preserve initial label
bytes. Infer only new versions at fixed geometry using frozen thresholds.

At checkpoints compare masked immutable base + fully scored visible
delta with bounded dirty-list repair, frozen IVF and FP32 top ten over
exactly the same live revisions. Measure overlap, costs, maximum cell
load, touched memberships, assignment skew (total variation from the
recovered histogram) and compaction effects separately. Audit every
flush, not only observed quality checkpoints. At the end build new
topologies separately and reject prior memberships. No automatic splits,
activation or release thresholds. Investigate (do not promote) a review
trigger: maximum relative to initial maximum >2, total variation >0.20
or mean teacher overlap drop >0.05. Drift is diagnostic, not revocation.

## Paired document-anchor sensitivity (not confirmation)

Before inspecting alternative anchor runs: hold the #829 pinned ArguAna
and Cranfield documents and three seeds fixed. Change ONLY pseudo-query
stride (16 original, 4, 1); retain the original nearest-neighbor and
mining recipe. All training is corpus-only. Pair the learned 8-bit and
256-cell spherical heads at 64 coarse cells/stream, mean-first-16 and
max-FF32, three streams. Sweep 128, 256, 512, 1024, 2048 and 5000; report
unreached targets explicitly. Measure teacher recall after coarse and
whole posting expansion, bit correlations, skew, within-cell cosine and
partition agreement adjusted for chance. Check real suppression before
building the teacher and counting emitted candidates. This changes
training exposure and compute, not just the sample identity. It is not
a new profile-selection set.

## Address-stage sensitivity: old arithmetic, new assignments

Post hoc to the FP32/THQ/TQ1 sweeps; specified before using the old
native runner on either reconstructed family. Accept a runner only if
all three complete archived CR01 orders (IDs **and** scores) reproduce
byte-for-byte. This checks coarse mean-of-up-to-16, per-coordinate
INT8, AVX2 AoSoA32, then maximum over per-row scaled INT8 FF32. It is
not a recovery of missing posting tails. Do not select a compiler by
its final retrieval quality.

For both new 16-bit families replay that same executable, quantization,
seed order, depths 8192 / 16384, 152 queries and triple-stream merge
to whole postings at 5000. Report actual work, teacher top-ten retention,
pairwise gained/lost teacher IDs vs new FP32 and prefix overlap. Keep
the other five target depths as diagnostics. Validate the INT8 writer
on the archived bytes before using it. Do not reinterpret #407/#410 as
an independent holdout or assume equivalent scores imply same visits.

## Can bounded verification avoid a wrong ordered top ten?

Additional diagnostic after seeing the fixed .001-gap failures. No
change to that control. Use **only** the frozen 64/128/256/512 windows:
flat on Cranfield and ArguAna, archived 5000 prefix on DE. Compare FP16,
INT16, INT8 cosine, TQ1+PQ8 and LSQ32 with original books. At build
time charge two additional bytes per code for a rounded-up FP16 L2
reconstruction error. At query time compare score intervals from that
error and the query norm. Refine the most competitive unresolved row
on overlap, retaining numeric tie order. Stop after 20 FP32 reads of
1,536 bytes; return **no** ranking on unresolved ambiguity.

Require zero wrong ordered lists among certificates. Count refusals
over **all** requests, calls including failures and maximum cost.
Compare to FP32 on that window, not corpus truth. This is a feasibility
test with retained originals, not a way to qualify a compact-only
profile, a bound for unverified input vectors, or a change to any gate.
Leave both independent splits sealed.

## Wider K1 sensitivity

After seeing the 18-bit spherical FP32 sweep recover 1520/1520 teacher
occurrences at 8192 cells, run a **separate retrospective control**.
Repeat the 16-bit K1 and FF32 matrix on both 18-bit memberships,
same three seeds, same coarse depth, six targets and whole posting
rule. Score all occupied cells (including the partial last stripe)
before choosing the top addresses; no independent top-K per stripe.
Verify every score against the same inverse. Report total K1 bytes
and fine visits; compare the fixed 5000-unique and 5000-raw budgets.
Compare final order on those whole postings using the same direct
and THQ-filtered C++ scorers. Do not select or qualify a profile on
this evidence or open either independent split.
