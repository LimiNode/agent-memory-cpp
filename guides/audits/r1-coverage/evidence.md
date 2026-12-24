# Evidence notes for the 2026-12-24 register

These are scoped observations, not new defaults or universal bounds. The
[heads table](heads.tsv) identifies branch inputs; the combined cuts are
in the [integration map](README.md). Historical notes can be absent on
main. Check them out by the recorded tree, not by a same-named local
checkout.

## What changed when exercised

- **PM1, #856 → #870.** At 65 messages even one source failed under
  a 64-output full fold. Select 1–64 unique nonzero IDs in one current
  snapshot; episode derivation still caps sources at eight and retains
  its original limits. Charge all work, do not memoize partial folds as
  complete, do not replace Current with exact historical reads. First
  and last on 64/65/341/342/512/1024, full-cache reuse, cumulative
  boundaries, correction during paging, tombstone, restore, ambiguous
  branch, reopen and shared readers/writer are distinct controls. At
  1024, two selected roots needed 1,551 output bytes vs 2,620,017 for
  full output in the fixture; cold traversal still visited 1,024 entries.
  At 4096 cold, the ordinary allowance honestly exhausted. A complete
  cache hit is not a guarantee of cold progress.
- **Early unpublished C1 point control, not #870 or final C1+.** Same generated histories,
  control tree `5c82a0e3299d73afec52b8f1b65ccf3b61b5a068`, point tree
  `b0ab502b8879478cad794c3afd76726ab135dea0`. Two roots at 4096 and
  16384 decoded two entries instead of 4097 and 16385; the extra entry
  in each oracle was a restore. The scattered control decoded 64 for 64
  selected roots. This counts decoded entries, not elapsed time or
  physical pages. Changed roots require their own chain work. Retain the
  strict oracle and missing-row controls. This composition includes a
  prospective managed port and private latest-reference format. No pin,
  migration or release decision follows.
- **Local generation and points.** The above point tree used global
  generation. Only the later composition `7c7afc9b` (tree
  `fc3a52782b54c40946515554cde2179577f9b955`) combines both directions,
  local generation and explicit page stops with the point API. On
  2048 origins plus eight edits each, two readers and one writer:
  726 selected pairs, 18 decodes each; 64 successful retries of old
  input tokens at the pinned generation, after 320 visits yielded
  refusal with no page or replacement token. The wide retry still
  decodes 18432 events. No long-history serving approval.
- **Slices and assessments.** A combined #887 and initial #895 selected
  only the second record but assigned citation bytes to retrieved index
  zero. Fixture 69 failed. #895 now passes the actual selection positions
  through the formatter, including reversed and empty views. #896 binds
  explicit reviewer decisions to exact propositions, rules and evidence.
  #897 demonstrates soft recall with a planner-only cue and a distinct
  unexpanded fallback. An arbitrary host callback cannot be inspected
  for omitted dependencies.
- **Proof work, #874.** A retry could spend a new allowance on a
  fallback scan within a page; the regression control first failed and
  now refuses without a partial answer. Each new call gets a new budget.
  A separate Boolean oracle exercises 144 time and permission combinations.
  A local no-memo contrast on the same 38-record diamond reduced callbacks
  from 524,287 to 71. Nine interleaved MinGW samples of the claim-search
  case had median 674,886 vs 535 microseconds. The peak 34-entry node
  estimate is not a whole-query allocator bound. Do not extrapolate these
  ratios to unrelated graphs or the durable service.
- **Analyzer #881 and scoring #882.** A mandatory science-only filter
  could let a fiction hit reach the reranker. The repaired engine applies
  filters before reranking and refuses unsupported terms. Separately, a
  punctuation-only document beside an otherwise valid document broke R1
  retrieval; it should contribute zero terms, not invalidate the request.
- **Portable names #876.** A C++17 consumer compared 65,536 occurrences
  across nine warm runs. With 16 long names the illustrative wire model
  was 4,546,560 bytes repeated vs 525,526 indexed. For 16 short names it
  was 483,328 vs 524,534; for 65,536 distinct long names 4,773,018 vs
  5,821,594. Model: u32 length plus bytes per name vs a u64 per occurrence
  plus u64, length and name per dictionary entry. Definitions common to
  both are excluded. This is not a measured MDBX footprint. With 16 long
  names, scanning pre-resolved IDs took median 50.1 microseconds vs 894.1
  for strings; resolving all through repeated descriptor registration cost
  21,098.5. Intern once where justified, not on every comparison.
- **Usage #886.** A parameter called half-life is not the time constant
  of `exp(-t/h)`: at h the latter gives 0.367879 rather than 0.5. The
  normalized policies define their own endpoint and half-value tests.
  Two histories with nine uses and the same last time gave identical
  0.730259 in the bounded control, but a full-history log-sum of power
  decays with exponent 0.5 differed (-1.9053 vs -1.25865). This is
  deliberate information loss. An eight-event tail can also miss mass.
  [Spacing models](https://doi.org/10.1207/s15516709cog0000_14) motivate a
  control, not a mandatory event log or a claim about human behavior.

## Search: do not inherit an experiment's conclusion by filename

- #516 defined the independent sparse and lexical ladder, #517 its smoke
  runner, #528 C++ parity. #534 was a classical comparison, **not** field
  ownership. #560 used synthetic sparse weights. The BGE-M3 pilot remains
  insufficient evidence for actual inference. #573 is matched C++ work,
  #598 an executable judged baseline, #665 isolates top-k selection and
  #683 adds an optional persistent candidate path. #821 compares exhaustive
  DAAT, not WAND. #833 compared four corrected policies on shared postings:
  F vs Classic nDCG@10 was .41735 vs .40474 on Cranfield and .45195 vs
  .45847 on ArguAna. F cost over twice the median dense walk, not necessarily
  twice the complete query. Keep the classical control.
- On combined tree `50edd9b72f5a5e717d261961b78285c213f61aba`, the
  [repository fixture](../../../tools/lexical-research/fixtures/independent_retrieval_quality_v1.json)
  had nine judged positives, two no-answer cases and one incomplete query
  excluded. A separate mixed language control used seven positives and
  two negatives. An untrained 128-dimensional token-hash probe is **not**
  a learned model. No untouched evaluation split here. On the first set
  Recall@3 stayed .94444, but unthresholded vector/RRF abstained on neither
  negative. Fixed dense floors .1/.3/.5 let RRF abstain twice at the cost
  of Recall@10 going from 1 to .94444. On the mixed control, Unicode
  lexical Recall@3 rose from .5 to 1. A .5 floor lowered RRF MRR from 1
  to .92857. No selected production threshold.
- With #888 on tree `964b2ba7f26a059ba6a6552db63cc38d57e9b4aa`, 16 routes
  per set, full-width Hamming then cosine matched both exact ordered
  vector and hybrid lists across 20 queries each. Restricting to three
  candidates reduced vector Recall@3 from 1 to .71429 on the language
  control. Multi-probe still compared the entire tiny population.
  Packed bytes exclude scratch and posting lists.
- [#855, frozen federation control](https://github.com/LimiNode/agent-memory-cpp/blob/5239e270a4a461b2a234b0c27ae59bdff64ae79d/guides/experiments/2026-12-20-search-serving.md#federated-control-not-a-second-api)
  used three environments. Mixed RRF nDCG at depth 128 with overlap
  was .0871; retaining one strongest replica vote gave .2437. Deduplication
  **after** fusion cannot undo extra votes. Distinct lexical/vector
  channels and replicas of one ranked list are different. On other
  workloads teacher retention and relevance also diverged. The historical
  709/709 INT8 → FP32 control is not a universal bound.
- [#824](https://github.com/LimiNode/agent-memory-cpp/pull/824) replay:
  64 known-endpoint bridge tasks over 112 guides and 488 edges. Adjacency,
  role and reference join each recovered 64; beam 50, spreading 44, PPR 42.
  Retain abstentions. In the four-round maintenance control, 256/256 is a
  **different** fixture. Logical lazy/eager bytes were 51,875 vs 3,019,395.
  No implication of autonomous open-world completion.

## Compact publication: reproduce the negative control too

Rebuilt #844 (`bf22fb04`; only documentation differs from `faafa76e`)
on the exact historical managed tree
`64f99970d3109967d44fe8dc32eb4ec5d7777e06`, SYSTEM libmdbx 0.14.4,
MinGW GCC 15.2 Release. Both normal tests passed. The injected writer
failure had to fail. Three waves each ran one paced and two burst controls,
128 attempts each. Independent recomputation from raw traces verified
writer counters, pin crossings, selector writes, refusal streaks, reads
and quantiles.

| Writer | Commits | Publications | Outcome |
|---|---:|---:|---|
| Paced | 94 | 342/384 | Some unrelated changes still refused |
| Continuous | 13,829 | 0/768 | All six runs had 128 consecutive refusals |

All runs recovered after the writer stopped. Every refresh still checked
170 blocks. The original 0/768 spanned two compilers; the new 0/768 is
a separate single-compiler observation. A missing successful latency is
not a fast zero.

The separate local-owner prototype (`b789ce41`, pinned containers)
published 768/768 with 28,569 unrelated commits and a barrier in every
attempt. Median writer call 1.4252 ms, p95 7.2803; excludes encoding and
waiting. Its two cooperative owners and one table omit the directory,
population and arbitrary-writer obligations. A local row can remain valid
when an unobserved posting is absent, or after a coherent old restore.
This is **not** an A/B latency comparison or a fix for #844. Preserve the
refusal and require same-writer dependency validation plus scope coverage
and restore rules before any replacement becomes eligible.

The separate bounded control `3dde145a` reuses #844's original directory
and complete walk. For 193 rows it validates the selector and all 170
blocks in the publishing writer. Geometry must fit **both** 256 reachable
blocks and 65536 bytes of keys and values including the selector. Three
waves, identical binary, 128 attempts each: paced original 346/384 vs
bounded 384/384; continuous original 0/768 vs bounded 768/768, with
7907 and 7163 unrelated commits respectively. Both deliberately failing
writers failed. The new continuous successes had run-level p95 from
11.75 to 43.35 ms. This measures a selector refresh, not activation,
replacement, fairness, large-index liveness or general publication.
The original path and #844 remain unchanged.

## What to repeat

The later combined tree `7488f2f6` built with the same options and
passed 147/147 Release CTests. A relocated find_package consumer repeated
the ES/RU admission checks (382 assertions), four Unit-selection fixtures
and a separate RU/EN delivery example. The last used 12 processes and
196 checks: a seven-edit group and retry, planner-only denial, exact
multiline spans, independent support after erasure, retained revocations,
a closed disposable copy opened in restored mode and a new instance.
This tests the R1 fork, not a live backup algorithm or removal of external
bytes. Two focused tests on `6d22640d` then also exercised #897.

For the clean combined local tree in the [map](README.md), C++17
MinGW/GCC 15.2 Release, bundled pinned MDBX, utf8proc 2.12.0 and JSON
3.11.3 enabled: 147/147 CTests. Install, build the MDBX installed-consumer
project, write Revision and Conversation fixtures, relocate the installation,
build a fresh consumer and verify the same fixtures, then run episode,
copy and host controls. No substitute for hosted cross-platform CI, an
independently judged consumer campaign or release authorization. No
additional special instrumentation campaign was part of this review.

## Integration qualification, 24 December follow-up

Still at the main baseline. The IDs and original requirements in this
register did not change. Only S02 moved (RESEARCH_ONLY → PARTIAL).
Evidence names below identify paths in the companion integration review
packet; commits labelled local are reproducible controls, not upstream
merges. Historical observations above are not silently replaced.

### Queue and consumer boundary

- P02: #870, installed and independently replayed at `a61b0e06`.
  Preserve the 64/65/341/342/512/1024/2048/4096 cases. Selected Current
  roots are not a free historical lookup or a general pagination fix.
- X08/P02: compose #870, #802, #866 and #867 on main with the actual
  deltas (11, 1, 3 and 2 files). Tree
  `01f618ce8ea492d43da874d342a6bdc93da6e562`, 144/144 CTest. Adding
  #901 gives `2acf1ccb8c1726775774fb1c740b5f5dea6a0e46`, 144/144
  and 74 installed invocations across two prefixes, including both
  intentional exits 24. See queue/clients.py. No hosted gate waiver.
- Two local compositions include #895–897, the #899 logic and #900.
  Pinned `16617c48b1da9f50621dfa50bc4c9ced54f2ea85`, tree
  `68c330dc7748d7cf875a77944e2f8674c57c3def`, and managed
  `441d4e1846aabf466d219d86c5ad8a324d30b733`, tree
  `a83fb21c603f619aa965138a2ad3a38c33be5131`: MinGW C++17 Release
  148/148 each. DBI and ratchet checks. 322 native references in eight
  production files vs zero respectively. Same gitlinks; build override
  mdbx-containers #361 `a3a3a469c4b318e3dcb6e31f937d92746bcbe0d6`
  only on the latter. Repeat on the real accepted pair. No adoption.
- #901 conflicts textually with the managed callback. Reproduce the
  regression before transferring the lifetime rule, not the native call.
  Local follow-up `6fd4adf10c86f612527b489653596c39bc28a9c9` on
  `441d4e18`: previously failing focused test passes, 148/148 CTest and
  zero production references. This is not a new pin or the final #839.
- D06–08: independent external durable-record consumer, plus #875
  adapter on ADELIA `30a27a22e4163e505ee7b6cae04667b7dd6d3186` and
  separately installed session on `622f2b487c38d2cb0432a9db5bc1c65123ff5490`.
  1/1 and 2/2 on each SDK. Delayed ACK after a newer publication, both
  directions; no append, stable data file. In adelia/switch.py a session
  started on one SDK finishes on the other exactly once; retries do not
  change data. Not a default change or qualification of all host behavior.

### Current and compact search

- V07/P03: #699 originally asked for a screen, not an open per request.
  Long-lived context and DBIs, short transactions and local cursors.
  The original 215.1263 ms p95 includes opening; the first page on an
  open instance was 3.9156 ms. In 210 further fresh processes the normal
  HDD arm spent 94.7174 ms p95 in native open and 0.2870 ms in Store
  construction. No forced eviction. Separate SSD series, 2048 × 8:
  P4-4/C1/F first page 185.266/5.722/3.588 ms, same explicit budgets,
  different providers, lower-order quantile. See current/RESULTS.ru.md.
  Preserve +27.15% writes and 5/6 F/P4 balanced p95 ratios over 1.25.
  Sampled non-data-file working set ≤8.676 MiB on 32768 × 0, not a bound.
  #901 releases skipped-revision scratch only. F `7e0eb538` still decoded
  18432 frames per old page after corrections; retry with the **original**
  token on no progress. A new null-token request is not a pin.
- S02: #898 `4610d689` validates active Original chunk membership,
  resource/recipe bytes and local ordinals, layout, incarnation, selector
  and all blocks in a reader. Compare the four contributing tables and
  selector before the first write. Unrelated commits can cross a refresh:
  64/64 at 32768 chunks, 9519 neighbor commits. Writer wait/hold/full
  refresh p95 37.2631/0.9150/114.6377 ms. Changes within a watched DBI can
  still refuse. Keep the #843 broad invalidation counterexample. No claim
  for external content, every layout, arbitrary writers or fairness.
  See compact/RESULTS.ru.md and peer-ordinal/PEER_REVIEW.ru.md.

### Knowledge, retrieval and optional state

- P04/P05/P07 and R20–22: knowledge/relations.cpp exercises a 17-record
  group, roles, nested assertions, guarded slots and independently supported
  meaning changes across the two SDKs. views/replay.py checks 1560 deliveries
  over 78 cuts. At 32 units, one revision recomputed 31/496 distances.
  Cached distances need a trusted scope; keep live admission and flat fallback.
- R22: #899 `f5686962`, terms/fields.py and append.py. 144 fresh workers
  checked storage, indexing and Hybrid results. At 4 KiB pages and long
  names, plain / first 112 / frequent 112 / all occupied 2826240 / 4816896 /
  2273280 / 2408448 bytes. 720 extension trials, 360 competing writers.
  Not a universal space or latency win. Keep release field decisions open.
- Q06–07: #900 `5bafa94a` supplies only optional numerical state.
  6144 traces, top-ten set agreement 60/94/96 out of 96 at 8/16/32
  components. Separate host controls: activation/assign.cpp,
  guarded/control.cpp and issued/process.py. 100000 synthetic pairs
  yielded 80000 rows and 30476800 active bytes in the mixed 256-byte-page
  profile. Not a ten-million-pair run. In feedback.py, delivery alone
  never created state. A deliberately mistaken host recording views as
  uses reduced nDCG@10 from 0.84359 to 0.82967 by the third pass.
  The stronger external issued/bound.cpp keeps the raw table private;
  another 36 process phases passed, including 20 abrupt exits. Application
  authority is still required: the counter is not an identity credential.
- Q08–14: real offline multilingual-e5-small, MIRACL RU development subset
  (1024 documents, 64 queries, 188 positives), no personal judgements.
  Control and local `dac354ad`, 448 matching shared rows. Adding approximately
  31 unrelated sparse hints to a 32-candidate shortlist improved overlap
  with the fully adjusted control from 0.4375 to 0.9531 but **reduced**
  judged nDCG@10 from 0.7541 to 0.5726. Independent paired replay preserved
  the negative result. No new default. See activation/qa_verify.py.
  Separate language/analyzed.cpp (seg-v2) and conditional.cpp
  (`efe95068`, 128 replace/erase races) are index experiments, not R1 serving.
