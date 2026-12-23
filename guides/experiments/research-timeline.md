# Research timeline and merge ledger

This document is the navigation index for the long-running retrieval research
stack. It is deliberately a narrative timeline, not a copy of raw benchmark
reports. Individual experiment notes remain the source for setup and numbers;
Evidence Releases remain the source for large reproducibility bundles.

The historical backlog `#176--#310` is now closed: every unique experiment is
landed on `main`, or its PR is explicitly closed as superseded, duplicate,
gated-off, or protocol-only.  The objective remains to preserve negative
results, corrections, and exact commit provenance rather than silently rewrite
earlier measurements.

## 2026-12-23 — revision profile, installed C++17

**CORRECTED**: [#864, scope of a missing premise](2026-12-23-revision-native.md#scope-of-a-missing-premise).
An unrelated role must not block an answer. The new measured tree
`029973bc` replaces `46bda5c6` for current decisions. Paired checks favor
current postings; a historical scan sometimes wins for very few hits.
No routing threshold or permanent historical index follows from this.

**CORRECTED**: [#864, incomplete history](2026-12-23-revision-native.md#lost-historical-support).
The earlier proof tests missed a false resolution of a historical dispute.
An unavailable premise is not evidence against a competing claim.

[Native serving and proof lifetime](2026-12-23-revision-native.md) —
**ACTIVE**: keep rebuildable current postings and request-local historical
resolution. Repeated validation of one shared edge and the first write to
a fixture copy confounded two benchmarks. Compare like-for-like admission
before deciding on versioned postings. This is not Conversation Current.

## 2026-12-23 — attribution correction

[Three counterexamples](2026-12-22-attribution.md#correction-and-decision-2026-12-23)
supersede the old legacy-address and history assumptions.
[Diagnostic and confirmation controls](2026-12-23-decision-controls.md)
separate instruction, schema, format and candidate order. **NEGATIVE
EVIDENCE** for automatic decisions. No claim about the release profile.

## 2026-12-22 — attribution, after PM1

[Attribution lab](2026-12-22-attribution.md) — **CONFIRMED** on synthetic
inputs: the fixed-account PM1 baseline cannot represent a one-message
reassignment. **NEGATIVE EVIDENCE** for automatic decisions in the small
local-model pilot. **CORRECTED**: the optional versioned reverse projection
was a research hypothesis, not a requirement. See the [native controls](2026-12-23-revision-native.md#scope-of-a-missing-premise);
no production activation, new schema or replacement for PM1 follows.

## Status vocabulary

- **ACTIVE** — an open hypothesis or a result that still drives product work.
- **CONFIRMED** — reproduced result with a bounded interpretation.
- **NEGATIVE EVIDENCE** — the tested hypothesis failed; the result remains useful.
- **CORRECTED** — the original observation remains in history, but its method or
  interpretation was fixed by a later PR.
- **SUPERSEDED** — a later experiment is the canonical result for the same
  question. The earlier PR is retained when it adds provenance or narrative.
- **PROTOCOL** — preregistration/contract only; no measurement claim is implied.

`SUPERSEDED` does not mean “delete”. A PR is closed without merge only when it
is a duplicate with no unique evidence or provenance after its canonical parent
has landed.

## Preservation closure (2026-10-14)

The historical research preservation pass is complete for Git-tracked source
bytes. The [provenance closure and gap ledger](2026-10-14-provenance-closure.md)
links PRs #503 and #506, their manifests, the 34-path divergent audit, and the
receipt limitations in one place. It distinguishes byte-preserved source from
experimentally reproducible evidence: missing datasets, qrels, and raw
receipts remain explicit gaps and are not reconstructed from prose.

## Evidence and merge rules

For a measurement PR with substantial raw output:

```text
freeze code and contract
  -> reproduce result
  -> evidence validator passes
  -> verify archive SHA-256 and bundle-root SHA-256
  -> verify exact measured target commit and scope
  -> merge with a merge commit
  -> publish stable evidence/<line>-vN release
  -> link the release from the note and this index
```

Draft releases are staging only. Do not call a draft public evidence. Do not
put large generated JSON, ZIPs, or database files in Git.

Stacked PRs are landed bottom-up. Merge the base without deleting its branch,
retarget the child to `main`, wait for mergeability and CI, then continue. Do
not squash a research stack when existing Evidence Releases bind exact commit
SHAs; preserving the commit graph is part of the research provenance.

Before the first merge, maintain a machine-readable ledger with at least:
`PR`, `head_sha`, `base_ref`, `base_sha`, research line, predecessor/successor,
experiment notes, evidence state and hashes, interpretation status, unique
commits/files, and the final merge/close action.

## Narrative timeline

### Wave 1: NeuRoute semantic-address formation (`#176--#199`)

```text
#176 direct learned semantic address
  -> #177 tests whether the learned pool is actually selective
  -> #178 query-only / centroid-free objectives
  -> #179 shared document/query encoder
  -> #180 local centroid refinement cost
  -> #181 normalization audit and v2 protocol
  -> #182 v2 result
  -> #183 collision diagnosis
  -> #184 dynamic false-positive mining v3
  -> #185/#186 French external check
  -> #187/#188 Japanese external check
  -> #189 alignment diagnosis
  -> #190/#191 training sanity
  -> #192/#193 native MDBX cost
  -> #194/#195 relevance-aware v4
  -> #196/#197 exact-E5 ablation
  -> #198/#199 scale transfer and corrected hardware-popcount
```

This is the origin of the routing question. The early negative results must be
kept because each one narrows the next hypothesis. In particular, #184 already
contains a completed German dynamic-mining result; its PR description must not
remain a preregistration-only claim. #193/#195 timings are historical
non-authoritative timings after the later shift-loop correction.

### Wave 2: representation, codec, scale, and provenance (`#200--#220`)

Land the short stacks in their existing order:

```text
#200 -> #201    #202 -> #203    #204 -> #205    #206 -> #207
#208 -> #209    #210 -> #211    #212 -> #213    #214 -> #215
#216 -> #217 -> #218 -> #219 -> #220
```

`#220` is a retrospective provenance repair. It binds qrels, query IDs,
document IDs, prepared manifests, and result inputs by exact bytes. Evidence
for #201/#205/#207/#211/#213/#217/#218 should be published only in the
post-#220 receipt form; the audit reported no numerical or product decision
changes.

Landed merge ledger for this wave:

| PR | Merge commit | Status |
| ---: | --- | --- |
| #205 | `ba9f219b63b5f6df03fb831ff84e1d2f3c2475c1` | CONFIRMED |
| #206 | `9acf371ec625799b8f5110b7475c29873fad0665` | PROTOCOL |
| #207 | `20b50b3a1cd6e011b869b49fbf6b3a82cfb0f33b` | CONFIRMED/CORRECTED |
| #208 | `c71ffe09eae0b20c10bb60e77327f75be88adbac` | PROTOCOL |
| #209 | `5d759374630b41856f1d00d1246e9667d0bfb5e6` | NEGATIVE EVIDENCE |
| #210 | `657c97d24eaa0089cfbef887dedca8e2dec9243e` | PROTOCOL |
| #211 | `816a14692b547f80b487548f0bab378d42c7a514` | NEGATIVE EVIDENCE |
| #212 | `31132da669bb7739b518a92ee48f4e5001c38d83` | PROTOCOL |
| #213 | `dfce7d96567a8e1084dc8676da37c71080f8f44a` | NEGATIVE EVIDENCE |
| #214 | `d70ad2f39349a823188486af4438f91390e96176` | PROTOCOL |
| #215 | `a68ff35f769a70a3f95a6e43766aa8745547b001` | CORRECTED/CONFIRMED |
| #216 | `4b651b8b93fc6c361bfe113267193cad0b133c48` | CONFIRMED |
| #217 | `5ecab75b63141c24386847edd083d2a0543ba46e` | NEGATIVE EVIDENCE |
| #218 | `83a97db069c554c7ade705a03b5c2fe940998458` | NEGATIVE EVIDENCE |
| #219 | `567797bf8555d11c986913445588eae5a8379bed` | CORRECTED/NEGATIVE |
| #220 | `dd36bc17389ebc40ed21d584c7d574f9c7ce33c2` | CORRECTED/CONFIRMED |

### Wave 3: scheduler to representation bottleneck (`#221--#238`)

```text
#221 -> #222 -> #223 -> #224 -> #225 -> #226
      -> #227 -> #228 -> #229 -> #230 -> #231
      -> #232 -> #233 -> #234 -> #235 -> #236
```

The causal story is: scheduler/state explanations are insufficient; static
query-dependent relevance is the bottleneck; single-centroid routing fails at
1M; multi-prototype helps; learned reranking remains limited by representation
ambiguity; full-resolution summaries and R3c provide the useful correction.

`#237` is retained as an explicitly **post-hoc exploratory** result. The
every-seed activation gate in #236 was closed because `validate_parent()` did
not check a license bit. A correction commit must say that #237 licenses no
confirmatory or production continuation. `#238` keeps ancestry and corrects the
SOAR formula description.

### Wave 4: dense R4 and physical execution (`#239--#266`)

```text
#239 actual-document substrate
 -> #240 fine-grained interactions
 -> #241 teacher-selection failure
 -> #242 K32 saturation
 -> #243 conditional coverage
 -> #244 physical codec
 -> #245 layout
 -> #246 fused scorer
 -> #247 batching
 -> #248 mmap
 -> #249 lossless-compression failure
 -> #250 native end-to-end
 -> #251 zstd/vbyte negative result
 -> #252 nonlinear INT5
 -> #253 physical mixed INT5
 -> #254 memory pressure
 -> #255 INT5 anatomy
 -> #256 nonlinear final-INT5 transfer failure
 -> #257 physical final store
 -> #258 INT5 kernels
 -> #259 query-path audit
 -> #260 final-rerank ceiling
 -> #261 storage/execution separation
 -> #262 full-R4 correction
 -> #263 dense-policy closure
 -> #264 actual-R4 codec reopen
 -> #265 actual-R4 representative codecs
 -> #266 K8 codec frontier
```

The central correction is #262: earlier 10--12 ms figures were measured after
shortlisting; full R4 is roughly 73--82 ms because global K8 costs about
63--69 ms. This is a scope correction, not a deletion of the earlier result.

Required pre-merge wording/receipt fixes: #243 production-selection claims,
#250 qrels and latency labels, #253 qrels plus the `u64` offset sidecar in the
physical footprint, #254 “one-host Windows working-set pressure”, #258 remaining
benchmark asymmetries, and #266 qrels/checkpoint receipts plus
“tested implementation ceiling” wording.

### Wave 5: shortlist generators (`#267--#275`)

Land the negative router experiments in causal order:

```text
#267 -> #268 -> #269 -> #270 -> #271 -> #272 -> #273 -> #274 -> #275
```

Together they show that the problem is not simply a missing obvious learned,
hierarchical, prefix, binary, or MIH generator. #269 is the important positive
quality turning point: prototype-IVF removes the old global K8 scan while
retaining the K32/R0 narrowing architecture. Its serving cost and native
in-process implementation still require measurement.

### Wave 6: semantic-anchor branch (`#276--#279`)

This branch intentionally reuses the older `#228` multi-prototype substrate;
its Git parent need not pretend to be #275. Retarget it to `main` after the
canonical parent lands, then preserve:

```text
#276 -> #277 -> #278 -> #279
```

`#278` corrects the selection bias in #277’s conditional `r95` (the corrected
unconditional figure is about 73.75 rather than 48.56). Keep #277 and mark that
metric superseded by #278.

Lineage status after clean-main retargeting:

```text
#276 GATED OFF / CLOSED (planning-only ceiling; no unique measured evidence)
#277 SUPERSEDED BY #317 (stacked form; canonical clean-main continuation)
#278 SUPERSEDED BY #318 (stacked form; canonical clean-main continuation)
#279 SUPERSEDED BY #319 (stacked form; canonical clean-main continuation)
```

The original PR links remain historical references; #317, #318, and #319 are
the canonical landed links. Measured receipts for #267--#275 plus this
lineage mapping are archived in [Evidence release
`evidence/neuroute-lineage-wave-267-275-v1`](https://github.com/LimiNode/agent-memory-cpp/releases/tag/evidence/neuroute-lineage-wave-267-275-v1).

### Wave 7: selector capacity and codec-family work (`#280--#292`)

```text
#280 -> #281 -> #282 -> #283 -> #284 -> #285 -> #286 -> #287
      -> #288 -> #289 -> #290 -> #291 -> #292
```

The research story is literal address-selector failure, latent-code and shared
binary metric attempts, hard-negative/listwise follow-ups, and finally the
training-coverage audit. #285/#286 remain historical diagnostics; #287 records
that 89.89% of prototype codes were untouched, the hard-negative encoder was
reinitialized, and the entropy interpretation was invalid. #290 is a correction
to earlier RaBitQ/BBQ-like calculations, not a silent replacement.

Correction-chain status:

```text
#285 SUPERSEDED/CORRECTED BY #287 (historical asymmetric codebook diagnostic)
#286 SUPERSEDED/CORRECTED BY #287 (historical listwise utility diagnostic)
#287 CORRECTED (coverage, initialization, and projection-init replay)
```

Canonical clean-main merge lineage:

```text
#280 -> #322 (1fc1dee)   #281 -> #323 (a929854)
#282 -> #324 (736b989)   #283 -> #325 (72d0480)
#284 -> #326 (49815b2)   #285 -> #327 (13c3749)
#286 -> #328 (e459e3f)   #287 -> #329 (359b9b5)
#288 -> #330 (9c061b0)   #289 -> #331/#332 (d741241, 4044c75)
#290 -> #333 (c050c68)   #291 -> #334 (b99e25d)
#292 -> #335 (c91d3f7)
```

The original stacked PRs are retained as historical references. #289 is
complete only after corrective restoration in #332; #290 is authoritative at
#333. #285/#286 remain historical/superseded diagnostics, while #287 is the
corrective audit. Merge status does not imply production activation.

### Evidence archive: NeuRoute binary-reference wave #280--#292

The compact archive is published in [Evidence release
`evidence/neuroute-binary-reference-wave-280-292-v1`](https://github.com/LimiNode/agent-memory-cpp/releases/tag/evidence/neuroute-binary-reference-wave-280-292-v1).
It contains one deterministic receipt/result pair and the corresponding notes
for every PR in the range; raw DE-1M stores, checkpoints, and generated
databases remain excluded.

- Measured research head: `c91d3f73c99bffeff992b13cc16fab6998ef7dc9`
- Archive SHA-256: `a7d8be172ee8d8e758559de1470ae459b7c446aaa33720e7de9d4de2f10af41f`
- Bundle-root SHA-256: `878c58ebaadee35d55738f53602805a8fe6c01d370b07c110a011fd9e2189afa`
- Archive builder was run twice with identical bytes; the fail-closed
  validator passed twice.
- Receipt statuses: #280/#281 `VALIDATED-EXISTING`; #282/#284/#289/#290/#291/#292
  `SOURCE-BOUND`; #283 `PROTOCOL-ONLY`; #285 `HISTORICAL`; #286
  `SUPERSEDED`; #287 `CORRECTIVE`; #288 `DERIVED-NOTE`.

Source-bound and protocol-only members preserve measured artifacts and
correction lineage but are not independent replay claims or production
authorization.

### Wave 8: document tail, THQ, and routing bakeoff (`#293--#300`)

The former evidence-status note is retained as the pre-release audit record;
the public release above supersedes its temporary “no public release” status.

The canonical clean-main landings for this wave are now:

The temporary status has now been superseded by the Evidence release recorded
below (`evidence/neuroute-document-thq-wave-293-300-v1`).

- #293 -> #339, merge `64ac043ddeb40e176ad906c8bf339d5da63f6523`;
- #294 -> #340, merge `1fc55b30d9952de599c3885a53fd8c718bfdfe51`;
- #295 was superseded by the overlapping #294 baseline and closed without
  losing a unique result;
- #296 -> #341, merge `b8154b208032eb1686f8345146fe6fdf8002294e`;
- #297 -> #342, merge `913321392db5e853e042e6685fed0e437e71fafc`;
- #298 -> #343, merge `a645d293b6b14f2e7ad710bff6a68f70128201a8`;
- #299 -> #345, merge `25ee8e1f6a63f608c08f9b40f6618fb8c41b81d6`;
- #300 -> #346, merge `950330c5e5f374a1b97a9f403f7a066e10a0f582`.

The original stacked PRs remain in GitHub history. #293/#294/#296/#297/#298/
#300 were closed as superseded by their clean continuations; #295 was closed
because its specialized baseline was already canonical in #294.

Interpretation status after correction:

- #293: **LANDED / BOUNDED**. Tail and native timing claims remain directional;
  the raw sign-208 native control is not trained ITQ/ADC, FP16 is on-the-fly,
  and no production activation is licensed.
- #294: **LANDED / BOUNDED**. THQ quality evidence is retained; native rows are
  fixed Gaussian-threshold kernel controls, not fitted production encoders.
- #296: **LANDED / BOUNDED**. Contiguous payload and selector/kernel results are
  synthetic directional evidence, not end-to-end serving authorization.
- #297: **LANDED / PROTOCOL-ONLY**. Independent teacher-cache materialization is
  still required before any LTHQ benchmark result can close the study.
- #298: **LANDED / CORRECTED**. The former residual-IVF label is replaced by
  `float_ivf_exact_document_control`; the residual identity is exact FP32
  scoring, not compact residual K8.

Historical methodology constraints retained by this wave:

- #293 quality/tail aggregation remains bounded to its authoritative qrels,
  query/document ID, rank-file, and prepared-manifest inputs;
- its FP16 row is an on-the-fly conversion loop, not a persisted FP16 store;
- the native 208-bit timing control is raw sign, not a trained ITQ transform or
  ADC implementation;
- per-record heap allocations are a microbenchmark layout, not physical serving
  evidence;
- #294 THQ quality is valid, while native hard-coded Gaussian thresholds measure
  a payload XOR/POPCNT kernel only. Production query encoding needs the fitted
  per-coordinate thresholds; native fixed-threshold rows are not fitted
  production encoders.

The corrective kernel/layout frontier #295 -> #296 and protocol #297 have now
landed through the clean continuations above. Read #299 under matched
candidate-work budgets.
The #298 correction is landed: the residual identity is exact FP32 scoring.
The exact-document control is now named `float_ivf_exact_document_control`;
it is not a compact residual codec.

`#300` is the canonical landed broad head for the RP-THQ/PCA/THQ-IVF/cosine-LSH
follow-ups. Its tie-safe discrete top-k implementation, matched-byte raw
THQ4-384 versus orthogonal control, and five-seed Gaussian RP-THQ replay are
recorded in the landed notes. Gaussian RP-THQ remains a research locality
hypothesis; no physical index or production activation is licensed.

### Evidence archive: NeuRoute document/THQ wave #293--#300

The deterministic compact archive is published in [Evidence release
`evidence/neuroute-document-thq-wave-293-300-v1`](https://github.com/LimiNode/agent-memory-cpp/releases/tag/evidence/neuroute-document-thq-wave-293-300-v1).
It contains one receipt/result record for every PR in the range, the canonical
notes, and retained compact source-bound artifacts. Large vector stores,
checkpoints, and generated databases are excluded.

- Measured research head: `906ff7fc062e443a1c5bc6eabbaf593699af16d8`
- Archive SHA-256: `fb8cdaa203a96d7a44d14f0cf2d280eb1fc975b8ccf655b7a8e0848266906d5e`
- Bundle-root SHA-256: `30b8bf991a3debff9fc327838493b3503b179e59cdc9da376432dda252d2a0c5`
- Builder produced identical bytes on two runs; the fail-closed validator
  passed on both archives twice.
- Statuses: #293/#294/#296/#300 `SOURCE-BOUND`; #295 `SUPERSEDED`;
  #297 `PROTOCOL-ONLY`; #298 `CORRECTED-PROTOCOL`; #299
  `SOURCE-BOUND-CORRECTED`.

Source-bound and protocol-only members preserve historical measurements and
correction lineage; none is an independent replay claim or production
authorization.

### Historical backlog closure audit (`#176--#310`)

The final audit on 2026-09-10 found no open PR in this range.  Each item is
either represented by a landed canonical commit in the wave ledger or has an
explicit GitHub closure reason.  Correction links (#253→#312, #285/#286→#287,
#289→#332, #290→#333, and #298→#343) remain recorded above; Evidence releases
record their measured heads and immutable hashes separately.

`#310` had the same research head as #300 and was a narrower duplicate. It is
now closed as **SUPERSEDED** by #346 with an explicit
“no unique changes lost” note.

### Wave 9: current independent/archive branches (`#301--#304`, `#309`)

- **#301** is currently a preregistration (contract + note), not completed
  calibration evidence. Either keep that honest title/status or add training,
  ITQ pre/post controls, rank-weighted teacher recall, iterative re-mining, and
  an independent evidence writer.
- **#302** is valid science and should retain the nuanced interpretation:
  single-centroid representation loses relevant-only information at 1M, while
  global class imbalance is an additional product bottleneck. After canonical
  ancestors land, merge only its unique delta; otherwise close as superseded.
- **#303** is a historical nonlinear prototype baseline. Its discrete top-k
  helper needs tie-safe selection before any numeric claim is rerun. Prefer
  archival/superseded status after #284--#287 unless it contributes unique
  evidence.
- **#304** is a useful rotated-product diagnostic, not a completed result. Fix
  explicit Faiss seeding (fresh runs must produce identical artifact SHAs), then
  compare raw, random-orthogonal, PCA/whitened, and OPQ (`m=8`, `nbits=2/4/8`)
  routing arms. Do not interpret OPQ reconstruction error as routing evidence.
- **#309** is closed as **SUPERSEDED / DUPLICATE** (no merge). Its three
  commits attempted to restore the historical calibrated weighted-Hamming,
  ADC-guided probing, and correlation-balanced-band implementations, but the
  same research is already canonical in merged #123, #124, and #125. Those
  later continuations contain the hardened evaluator contracts and published
  evidence receipts; landing #309 would reintroduce an older stacked snapshot
  and create no unique evidence.

## Active research after the backlog

The current product/research priorities are:

```text
RP/orthogonal THQ locality
  -> float prototype-IVF
  -> compact THQ/scalar document cascade
  -> true local residual IVF
```

Before a physical MIH or directional index, close the representation gates:

1. tie-safe and multi-seed RP-THQ replay;
2. matched-byte raw/orthogonal/PCA/ITQ controls;
3. native contiguous-payload scan and query encoding with stored thresholds;
4. candidate-mass/bytes/latency measurements for any selective ordinal index.

Any future routing comparison must bind the same queries, teacher, qrels,
candidate/bytes budget, deterministic tie policy, and (when random) multiple
seeds. A positive result without these controls is diagnostic, not a product
decision.

## Landed merge ledger through #257

The dense R4 wave is now landed on `main` as individual merge commits. The
research heads, measured commits, and merge SHAs are retained in GitHub; the
following compact ledger records the merge boundary used by subsequent review.

| PR range | Merge SHAs (in order) | Status |
| --- | --- | --- |
| #221--#228 | `286d69d8`, `735a073c`, `854865bc`, `3b8d60f2`, `9ca11cbc`, `a3bfc019`, `a1ae2d6d`, `cfd5572e` | landed; see wave notes |
| #229--#238 | `ded2a241`, `e690f145`, `48936a34`, `e6eb54c3`, `7d8fe581`, `808371ba`, `da924043`, `5ad06af3`, `810ad610`, `3d06f68e` | landed; mixed confirmed/corrected/negative statuses above |
| #239--#243 | `2d34c735`, `96b84d21`, `052bb3aa`, `d24c2a59`, `9bfbf3ab` | landed; R4 representative coverage |
| #244--#257 | `947bde05`, `bbbf1299`, `dda5a956`, `d288f0ca`, `cc0c6c4d`, `5c91e616`, `7c575ca0`, `c5035939`, `249cc9e4`, `6e867fe2`, `3c9e4580`, `fef4739a`, `351001c9`, `b5868150` | landed; codec/layout/pressure/final-rerank closure |

Evidence publication is tracked separately from merge status. A merged PR is
not considered an archived evidence release until its validator, archive SHA,
bundle-root SHA, measured head, and stable release link are recorded.

### Evidence archive: NeuRoute R4 wave #244--#257

The complete compact receipt set for the fourteen landed R4 experiments is
archived in [Evidence release `evidence/neuroute-r4-wave-244-257-v1`](https://github.com/LimiNode/agent-memory-cpp/releases/tag/evidence/neuroute-r4-wave-244-257-v1).
The archive contains each experiment note plus its result/evidence receipts;
raw DE-1M stores and generated databases remain outside Git and Releases.

- Measured/corrective head: `a82a7e2a97181f68c6e82ce416c4b264ada9e0d0`
- Archive SHA-256: `2f3a63cafcc945b9cdc110760302df9a859e290fd20662938f913edb38319703`
- Bundle-root SHA-256: `bd3646791832b325d02be23085448ccd12499bce4bdfa0cd032a6522d1f35176`
- Scope: PRs `#244--#257`; accounting correction #312 is included in the
  measured head and separately recorded as `CORRECTED`.

### Landed merge ledger after the R4 Evidence wave

The subsequent dense-path stack was retargeted and reviewed against `main`
after each predecessor landed. Fresh CI was run after every retarget (including
an explicit head trigger where the source commit itself was unchanged).

| PR | Merge SHA | Reviewed scope |
| --- | --- | --- |
| #258 | `3a83c995c812065890944b9acfc7f99dea899764` | nonlinear INT5 kernel frontier |
| #259 | `43fa0c6fd543391117747d7febeca8d92f095a4a` | dense performance audit |
| #260 | `804139680042459658f006a80d7e36cf4de59860` | final-rerank implementation ceiling |
| #261 | `515762dd1a06e6bd6a33d2a2269a9b02a99312a3` | storage/execution separation |
| #262 | `e1ab317ffaae122f4ee94c2a966da50b72ffe89a` | full R4 versus external ANN |
| #263 | `2111d6f4419453e485baacf1d1b3961b36a22d32` | conditional dense-policy closure |
| #264 | `ecfa1361336d33c8e030df32ecf0903fc5d03599` | actual R4 final-codec frontier |
| #265 | `40c5af6f49316c2a2729461bc58c5e5199e693ae` | actual R4 representative frontier |
| #266 | `efae643db29fc9d09775a1fbe7460b17bb79571f` | K8/K32 codec and prefilter closure |

These merges preserve the research commit graph (no squash and no branch
deletion). Their Evidence receipts remain subject to the archive rule above;
merge status alone does not imply a production activation.

### Evidence archive: NeuRoute dense wave #258--#266

The compact receipts for the nine landed dense-path PRs are archived in
[Evidence release `evidence/neuroute-dense-wave-258-266-v1`](https://github.com/LimiNode/agent-memory-cpp/releases/tag/evidence/neuroute-dense-wave-258-266-v1).
The archive contains experiment notes and validated result/evidence receipts;
raw DE-1M stores, generated databases, and executables remain outside Git and
the release asset.

- Measured head: `efae643db29fc9d09775a1fbe7460b17bb79571f` (#266)
- Archive SHA-256: `84bb44712850bac66411040fffbb33a31ca4eec1b74b1a6fd1bc038adf6c8ea9`
- Bundle-root SHA-256: `7f3883ffd82a4016da9c7e66eb90d46977616e4a913f66d0f17b0dfe780939e4`
- Interpretation statuses: #258 `CONFIRMED/NEGATIVE`; #259--#261
  `CONFIRMED`; #262 `CORRECTED/CONFIRMED`; #263 `CONDITIONAL CLOSURE`;
  #264 `DIAGNOSTIC`; #265 `PHYSICAL FOLLOW-UP`; #266 `TESTED CEILING`.

### Post-backlog THQ4 flat gate (2026-09-10)

The first post-backlog replay corrects the interpretation of the earlier
orthogonal result. On the frozen DE-1M fixture, raw full-dimensional THQ4-384
already reaches `.999342` teacher survival at top-256 and `1.0` at top-1k;
arbitrary orthogonal/Hadamard rotation is not the causal requirement. PCA is
materially worse (`.984868 @256`), while ITQ remains close to raw (`.996711`).
Five orthogonal seeds remain stable (`.998421 +/- .001289 @256`, all `1.0 @1k`).

This is exhaustive plain-Hamming representation locality, not LSH, MIH, an ANN
index, or production activation. Concrete partial-sphere/radius-one
enumeration remains negative; the open hypothesis is a coordinate-aware
ordinal multi-index that can enumerate top-1k--5k below the optimized flat
scan. See [the post-backlog gate note](2026-09-10-rthq-postbacklog-gate.md) and
its compact result receipt. `production_activation: false`.

The absolute-geometry follow-up records teacher `dH` p50 `322`, top-256 cutoff
p50 `383`, and cutoff-shell p50 `25` (max `43`). At K=1k the shell p50 is `91`,
and at K=5k it is `445`. A fused integer histogram selector reduces the native
flat reference to `20.994 ms/query` throughput-derived p50 versus `32.295 ms/query` with
`nth_element`. These are the locked geometry and cost gates for the ordinal
multi-index experiment; they do not authorize an index or production path.

The first full ordinal-index oracle (#356 research continuation) tested exact
per-block ordinal-level sums for `m=8/12/16/24/32` on all 152 semantic queries.
Mean unique candidates ranged from 267k to 911k, with @256 teacher survival
from `.3362` to `.9638`; the 91%-of-corpus `m=32` arm still trailed flat
THQ4's `.9993`. This closes only the exact block-sum key as a low-work
candidate generator. Packed subvector keys and ordinal multiprobe remain open;
ordinary bit-MIH is the next matched control. See the
[ordinal-sum oracle note](2026-09-10-ordinal-sum-index-oracle.md) and compact
receipt. `production_activation: false`.

The #356 ordinal oracle receipt was subsequently corrected for tie-safe
cutoff-shell selection. A full 152-query replay produced the same qualitative
negative result and a new result/source hash; the earlier receipt numbers are
historical and superseded by the corrected receipt.

The matched ordinary bit-MIH oracle (#357 continuation) tested exact buckets
and radius-one probes at 48, 72, and 144 byte-aligned bands. The useful
frontier remains unfavorable: 72x16-bit radius-one reaches `.9632` mean
@256 survival with 319k candidates and `.7` worst-query survival; 48x24-bit
radius-one reaches only `.2717` with 9.9k candidates; 144x8-bit exact already
touches 965k candidates. This closes only the tested exact-bucket/radius-one
schedule, not classical cosine-LSH or richer multiprobe. See the
[bit-MIH oracle note](2026-09-10-bit-mih-oracle.md) and receipt.

The #357 bit-MIH receipt was subsequently corrected after replacing the
argpartition-based selector with a tie-safe cutoff-shell selection and
replaying all 152 queries. The collision/probe frontier and negative scope
were unchanged; the corrected receipt supersedes the historical hash.

### #359 THQ-ADC interval-distance oracle (2026-09-11)

The exhaustive THQ-ADC replay tested continuous query-to-level interval
distances against the legacy raw THQ4-384 packed-Hamming/ordinal-L1 control on
all 152 semantic queries.  Interval L1, squared interval, and train-IQR-
normalized variants each reached `1.0 @256` teacher survival (worst query
`1.0`), versus `.999342` mean / `.9` worst for plain Hamming.  At `@64`, the
means were `.996711`, `.997368`, and `.996711` versus `.989474`; squared
interval also reduced mean teacher-rank p95 from `26.99` to `16.60`.

The packed-Hamming row here is a historical control, not the canonical
interval-squared THQ4 production scorer.  This is a representation/ranking
result only: every arm remains an exhaustive
scan and the Python timing is diagnostic.  It licenses a follow-up candidate
generation oracle using continuous margins, but no ANN index, MDBX backend, or
production activation (`production_activation: false`).  The compact receipt
is `2026-09-11-thq-adc-oracle-result.json`; the raw report is outside Git.

### #360 packed ordinal-subvector multi-sequence oracle (2026-09-11)

Exact packed 2-bit ordinal subvectors and radius-one coordinate probes were
tested at widths 8, 12, and 16 on all 152 semantic queries. The useful
frontier remained negative: width-8 radius-one reached `.271711 @256` with
9,885 mean candidates and zero worst-query survival; wider subvectors were
nearly collision-free and recovered essentially no teachers. This closes only
the tested exact/radius-one packed schedules, not richer ordinal multiprobe or
cosine-LSH. See the packed multi-sequence note and compact receipt.
`production_activation: false`.

### #361 weighted collision voting (2026-09-11)

With the packed width-8/radius-one union held at 9,885 mean candidates,
collision-count, inverse-frequency, and rank-decay voting all reduced
top-256 teacher survival relative to exact ordinal rerank (`.0697`, `.0368`,
`.0388` versus `.2717`; worst `.0`).  The tested weighting controls are
negative and do not license an index.  Richer learned/calibrated voting remains
open; `production_activation: false`.

### #362 packed two-bit THQ flat benchmark (2026-09-11)

Packed ordinal storage reduces THQ4 from 144 B to 96 B/document while
preserving exact ordinal-L1 results (`1.0 @256` on eight semantic queries;
exact equality checked on the first two). Python lookup-table decode timing
is diagnostic only (p50 3.10 s/query); native SIMD/tiled throughput remains an
open implementation gate. No production codec replacement is licensed.

### #363 progressive/VA-style THQ scan oracle (2026-09-11)

The original #363 result is `INVALID/SUPERSEDED`: its checkpoint loop skipped
224 coordinates and the purported 384-coordinate score used only 160.
The corrective v2 replay processes every coordinate exactly once and asserts
final-mask equality. On all 152 queries, squared THQ-ADC with query-adaptive
ordering leaves mean active fractions `.8254 @128`, `.2288 @160`, `.02140
@192`, `.003320 @256`, and `.000883 @320`. This is positive algorithmic
evidence for a native block-transposed/vertical implementation, not a latency
or production claim.

### #364 independent cosine-LSH baseline (2026-09-11)

The original #364 `.05 @256` result is `INCOMPLETE/SUPERSEDED`: it combined
exact-bucket generation with hash-Hamming reranking and used eight queries and
one seed. The corrected five-seed, 152-query replay separates union recall,
exact cosine rerank, and hash diagnostics. Exact-bucket union recall averages
`.2009` (seed range `.1454--.2579`) at 24k--75k mean candidates, with zero-
recall worst queries. Exact cosine preserves the union targets; hash-Hamming
retains only `.0368--.0513`. Table entropy spans 5.71--10.87 bits and the
largest bucket has 165,777 documents. Exact-bucket Gaussian LSH is negative;
margin multiprobe and cross-polytope remain open. `production_activation:
false`.

### #365 post-backlog current baseline and receipt audit (2026-09-11)

The post-backlog batch is complete through #364. Eight compact receipts cover
#359--#364, including corrected v2 and retained historical receipts; the
fail-closed audit requires schema/family fields, frozen-fixture/runner/raw
hashes, query count, protocol, and an explicit `production_activation: false`.
Current status: interval-distance
ranking is a positive flat control; packed ordinal schedules and simple weighted
voting are negative at low work; the original Gaussian-LSH evaluation is
superseded by its separated generator/rerank replay; packed two-bit THQ is
exact at 96 B/document. No ANN/MDBX route or
production activation is licensed. External raw reports are not committed;
their hashes and the raw-artifact policy are recorded in the receipts. See the
current-baseline note and audit receipt.

### Native packed THQ-ADC gate (2026-09-11)

The native C++ packed THQ-ADC harness is now wired as
`agent-memory-native-packed-thq-adc-benchmark`.  It compares the 144 B
thermometer scan with a derived 96 B packed ordinal scan and interval ADC,
reporting separate p50/p95 scan timings and teacher survival.  This is a
measurement gate only: the frozen DE-1M payload is external and the native run
is pending artifact availability.  Existing Python locality results are not
reinterpreted as native throughput.  `production_activation: false`.

### Ordinal PQTable-style best-first oracle (2026-09-11)

The follow-up `run-ordinal-best-first.py` enumerates occupied ordinal block
states by additive query-conditioned cost using a genuine multi-sequence heap,
rather than the earlier radius-one schedule. It intersects postings for each
complete state tuple and reports candidate work and teacher survival under a
bounded state budget. This remains an in-memory oracle; DE-1M execution,
physical bytes/pages, and production activation are still gated.

Its corrective revision also evaluates interval-squared ADC costs, uses sorted
posting ranges, and records empty-tuple/intersection work. The LSH margin
oracle was likewise corrected to normalize planes and enumerate cumulative
single/two-bit perturbations. Neither has a frozen DE-1M result yet.

### Cosine-LSH margin multiprobe oracle (2026-09-11)

The margin follow-up keeps independent Gaussian tables fixed and orders
single-bit bucket flips by `|r_i·q|`, reporting candidate mass and teacher recall
for several probe budgets. It is deliberately separate from hash-Hamming
reranking and remains an in-memory oracle; cross-polytope LSH, physical pages,
and production activation are not claimed.

### Dynamic-cutoff progressive THQ-ADC oracle (2026-09-11)

The privileged full-search cutoff from #367 is complemented by an exact
runtime-cutoff runner. It seeds a kth-best threshold from a fully scored warmup
prefix, then prunes later documents only when their nonnegative partial ADC
score exceeds the current threshold. Active and fully evaluated fractions are
recorded at all checkpoints. External DE-1M execution and physical layout
measurements remain pending; no production activation is claimed.

### THQ physical-frontier wave 1 (2026-09-12)

The first physical-frontier follow-up covers four controls on the frozen
THQ4-384 fixture: immutable Block-Min presence metadata, a deterministic
packed-code-prefix physical-order surrogate, bitmap/range tile selection with
secondary AoSoA layouts, and an integrated coarse-tile → exact THQ-ADC cascade.
Block-Min presence-mask bounds are safely computed but skipped no document-ID
tiles/blocks in the smoke replay; the code-prefix control did not improve
teacher tile locality; and
1k–50k tile budgets had zero teacher recall in the eight-query smoke.  These are
negative logical-oracle results, not MDBX/page-latency claims.  No historical R4
mapping or teacher IDs were used to synthesize an index, and production
activation remains forbidden.  See
`2026-09-12-thq-physical-frontier-wave1.md` and its two receipts.  IMI and
SPANN-like layouts remain deferred to wave 2.

The follow-up joint-bound diagnostic initially contained an upper-tail LUT sign
bug and global block-coordinate indexing bug; its first receipts are superseded.
After correction, pairwise (384 B/tile)
 bounds are zero for 99.95% of tile/query pairs (median two unique values/query);
 4-way (3,072 B/tile) bounds are distinct for every tile but rank teacher tiles
 near random (median rank 1,034.5, p90 1,824.9).  This narrows the negative result to the current occupancy summaries
and coarse selector, not to bitmap/range storage or semantic routing in general.
See
`2026-09-12-thq-joint-bound-diagnostic-result.json` and
`2026-09-12-thq-joint4-bound-diagnostic-result.json`.

### THQ index wave 2: IMI and SPANN-like controls (2026-09-12)

The first wave-2 oracle evaluates fixed three-coordinate THQ signature
postings (64 SPANN-like cells) and a 64×64 inverted multi-index over two
three-coordinate subspaces. On an eight-query smoke, the SPANN-like surrogate
reached mean teacher recall 0.75 only at ~493k candidates (`L=32`), while the
corrected IMI reached 0.10 at ~6.8k, 0.15 at ~28.1k, and 0.2125 at ~56.9k
candidates (`L=256`). These are bounded signature controls, not semantic
R4/SPANN implementations; no payload rerank, MDBX page measurement, or
production activation is claimed. See `2026-09-12-thq-index-wave2.md` and its
receipt.

Correction note (2026-09-12): the initial IMI receipt used uint8 arithmetic for
Cartesian cell IDs and is superseded. The corrected runner uses int32 and
asserts `cell(63,63) == 4095` and `0 <= cell < 4096`. For SPANN requests above
64, receipt bookkeeping reports the effective 64 touched postings. Corrected
IMI recall remains specific to two disjoint three-coordinate subspaces.

### Full-dimensional semantic posting oracle (2026-09-12)

The initial #382 receipt is retained as a **superseded hybrid control**: it
used Euclidean-trained, unnormalised centroids with raw-dot routing and was
not cosine K-means. The corrected replay reports separate L2 and
normalised-spherical arms at `K=512`, replication `r=1/2/4`, and
`nprobe=1..32`, with explicit norm, timing, index-footprint, and
teacher-cell-rank diagnostics. At `r=4,nprobe=4`, mean candidates/recall are
`42,303/.8579` (L2) and `41,590/.8559` (spherical); neither reaches the
`.995 @ 50k` generator gate. This remains in-memory generator-only evidence:
teacher IDs are evaluation-only, and no THQ rerank, MDBX backend, R4/K8/K32
implementation, or production activation is claimed. Full K and
candidate-budget convergence sweeps remain open. See the corrected experiment
note, compact receipt, and fail-closed audit.

### Semantic routing scale and verified R4 budget gate (2026-09-12)

The frozen DE-1M scale pilot tested full-dimensional MiniBatchKMeans routing at
`K={1024,2048,4096}` and replication `r={1,2,4}`. Generic semantic routing
is a **NO-GO** for the `.99 @ 50k` gate in this tested pilot: the best
whole-posting row (`K=1024,r=4`) reaches mean recall `.9230` at 50k and `.9638`
at 100k, with a non-trivial tail. This is not a ceiling for every possible
K-means training regime. A verified model-ranked replay of three materialized
R4 seeds is stronger at the same small budgets (`.899/.902/.904` at
5k/10k/20k), but its frozen 1024-address
shortlist exhausts at about 21k candidates and reaches only `.904` recall.
This is a generator comparison only: posting-entry counts are logical complete-
posting proxies, not MDBX/OS page or latency measurements; no payload rerank or
production selection is licensed. See
`2026-09-12-semantic-routing-scale-r4-gate.md`, both compact receipts, and
`audit-semantic-routing-scale-r4-gate.py`.

### THQ4 classical 152-query codec-function gate and ML sanity diagnostics (2026-09-18)

The corrected replay is bound to the canonical fused R4 candidate receipt and
is explicitly a codec-function quality gate: residual codes are formed from
FP32 candidate rows during replay, not read from a persistent side-code store.
Candidate FP32 and `THQ4 -> FP32` have identical top-10 IDs on all 152 queries
(teacher overlap `.9928`); direct INT8 is `.9895`, RSLM4 `.9697`, RSLM3 `.9658`,
and the qrels nDCG@10 means are `.6542`, `.6570`, `.6593`, and `.6540`,
respectively.  These are bounded NumPy/Faiss quality results, not native or
storage measurements.  RSLM4 is included as a control after the earlier
RSLM3/RSLM4 ranking inversion observation.

The independent ML sanity gate shows a random-initialized linear AE32
approaching the PCA32 reconstruction MSE on 10k held-out documents
(`8.8166e-5` versus `8.8062e-5`, a `.12%` gap).  This checks optimization of
an exact-FP32 residual bottleneck only; it does not test THQ4 one-hot residual
prediction.  On a query-disjoint 120/32 candidate-shell split, the
zero-initialized residual teacher decoder lowers score-MSE below centroid and
ridge, but does not improve held-out top-10 overlap (`.866` versus `.872` for
centroid).  The result is a bounded score-calibration negative, not a claim
that learned latent or teacher-distillation methods are impossible.

See `2026-09-18-thq-classical-ml-gates.md`, the three compact evidence files,
their receipts, and `2026-09-18-thq-r4-classical-ml-gates.audit.receipt.json`.

### THQ score-only side-code gate (2026-09-18)

The follow-up gate changed the target from vector reconstruction to direct
scoring. RSLM3 direct LUT scoring matched its reconstructive scorer on all
152/152 queries (maximum score error `2.39e-7`). Refined THQ-SDC controls gave
teacher overlap `.9020/.9375/.9454` at 1/2/3 bits per coordinate. A
query-weighted low-rank INT8 coefficient control captured `77.2%` to `95.5%`
of training score-error energy at ranks 8--64, but reached only `.8658` teacher
overlap at 64 B and did not approach direct INT8. This is a bounded negative
for the tested analytic basis, not for learned ADC in general. See
`2026-09-18-thq-score-codec-gate.md` and its compact SHA-bound receipts.

### THQ score-weighted block/PQ-like ADC gate (2026-09-18)

The original receipt mixed Mahalanobis-trained codebooks with Euclidean symbol
assignment and is superseded. The corrective replay uses the same transform for
both operations, adds a rate-matched 2/4/8-bit grid at 8/16/32 B side budgets,
and evaluates both the full shell and `THQ4 top128 → ADC`. On held-out queries,
the 32 B nDCG values are `.6983/.6800/.6794` for 2/4/8 bits per block. The
2-bit and 4-bit families improve with side budget while the 8-bit family
degrades, so there is no uniform cross-bit rate frontier. The 32 B/2-bit arm is an inconclusive
survivor: its held-out nDCG is `.698282`, but paired bootstrap CIs for deltas
versus direct INT8 and RSLM3 include zero. The remaining arms do not establish
a quality improvement over those controls.
Non-norm stage-local top-10 lists exactly match full-shell lists for all 152
queries. The exact-source-norm +2 B control remains only a negative control for
this ADC, not evidence against learned norm correction. See
`2026-09-18-thq-learned-adc-gate.md` and its corrected SHA-bound evidence.

### THQ ADC convergence, OOF controls and pairwise correction (2026-09-19)

The production-shaped ADC48 replay was repeated with a 25k training sample,
20 Lloyd iterations and four restarts per fold. On the identical
`R4 → THQ4 top128 → scorer` boundary it reached nDCG `.647401`, below the
FP32/INT8/RSLM4 controls (`.654201/.656991/.659320`); paired deltas were
`-.006800/-.009590/-.011919` with bootstrap intervals crossing zero. The
single-init `.649128` result is therefore not a stable-fit improvement.

The pairwise teacher-loss runner was corrected from a mislabeled 32B/2bit
claim to its actual 48B/3bit (144 B total) protocol. A 10%-of-initial-loss
reconstruction regularizer, shuffled mini-batches and three seeds were added,
with direct-ADC parity below `7.2e-7` before training. Corrected OOF nDCG is
`.639432` (per-seed `.640683/.642764/.634850`), and 1016/1024 transformed
centers are unused after hard-assignment updates. This is a bounded negative
for the tested pairwise optimization, not a theorem about learned ADC.

Both results have independent source-replay audits and are recorded as
quality-only reference evidence; no native latency or production codec choice
is licensed. See the stable/pairwise corrected notes and receipts dated
2026-09-19.

The cutoff-aware teacher-top32 control was also replayed with the same seeded
shuffled folds. Its nDCG is `.645956` (paired delta `-.008244` versus the
shuffled FP32 control, CI95 `[-.022850,+.006192]`), so the earlier `.654264`
contiguous-fold number is retained only as a fold-assignment control.

The next planned wave is deliberately split: faithful persistable RSLM2/3/4,
THQ-pattern-conditioned residual codes at 32/48 B, and independent
RaBitQ/TurboQuant/NEQ residual controls. Retrieval-aware training and native
materialization remain conditional on those classical gates. See
`2026-09-19-next-score-codec-wave.md`.

### Persisted packed residual evidence and scorer taxonomy correction (2026-09-20)

The RSLM, scalar-conditioned, and joint-conditioned packed gates are now
closed as source-replay evidence: their committed audits are `PASS`, include
`source_replay: true`, bind the result and runner hashes, and account for the
candidate-ID mapping in complete candidate-union footprints.  The packed
round-trip contract is also exercised by CI.  These changes close the
evidence/storage issues from #431/#432; they do not add a new quality or
latency measurement.

Several older notes used “THQ4 Hamming” as shorthand for a separate
Gaussian-threshold packed-Hamming control.  That wording is corrected here and
in the affected notes: canonical THQ4 uses interval-squared ADC.  The old
binary and local RaBitQ/BBQ-like results remain valid bounded controls on their
original fixtures, but a matched R4 comparison of canonical THQ4, pinned
RaBitQ-RR-1, and BBQ-block-1 through the same final rerank is still open.  See
`2026-09-20-thq-scorer-taxonomy-and-binary-gap.md`.

### Full Faiss RQ32/RQ48 replay (2026-09-21)

The canonical 25,000-row document-only fit and full 152-query
`R4 -> THQ4 top128 -> reconstructed cosine top10` replay is now executed
for three fixed clustering seeds. RQ32 nDCG ranges from `.651069` to
`.659922` (mean `.655891`) at 128 B total; RQ48 ranges from `.648379`
to `.651655` (mean `.650457`) at 144 B. RQ48 consistently has lower
reconstruction and score error and higher candidate/teacher overlap, but its
nDCG delta changes sign across seeds. The single best RQ32 run is therefore
not a stable frontier claim.

The independent audits rebuilt THQ top-128, summed persisted codebook vectors
without `faiss.decode`, and reproduced all 304 top-10 rows and metrics for
each seed. Faiss assignment itself remains hash-bound rather than independently
reproduced. The predeclared seed-`20260921` RQ32 arm advances to the native
finalist gate, conditional on the still-open faithful RSLM comparison; no
production codec or serving latency claim is made. See
`2026-09-20-thq-faiss-additive-acceleration.md` and the three
`2026-09-21-thq-faiss-rq-seed*.audit.json` files.

### Faithful binary follow-ups and native finalist preparation (2026-09-22--23)

The source-bound binary follow-up wave fixed the interpretation of the
matched 52-byte controls.  Faithful RSLM1/2/3/4 replays, normal-mode
TurboQuant controls, and the native predecoded finalist orchestration were
recorded as bounded evidence with independent provenance.  RSLM1 became a
real source-faithful reference arm rather than a missing implementation
placeholder.  The native result is deliberately limited to the frozen THQ4
top-128 shell: compressed decode, cold/page-fault behavior, and full 1M
materialization remain separate gates.  See
`2026-09-22-faithful-binary-followups.md`,
`2026-09-22-native-complete-cascade.md`, and
`2026-09-23-native-compressed-cascade.md`.

### Codec closure protocol and external-family boundary (2026-09-25--26)

The closure protocol froze the evidence ladder, source revisions, storage
accounting, and stopping rules.  QINCo2 was retained as a non-commercial,
bounded undertrained research control; its short replay does not establish
convergence, occupancy quality, or a production choice.  SAQ remains a
hardware-gated external lane.  The protocol separates algorithmic closure
from the fresh-query and native-serving product gates.  See
`2026-09-25-codec-closure-protocol.md` and
`2026-09-26-qinco2-corrective-replay.md`.

### Source-faithful RSLM1 and codec-function diagnostics (2026-09-27--28)

RSLM1 materialization and quality replay closed the missing official-source
arm at 52 B side / 148 B THQ cascade.  OPQ, QINCo2 epoch-4, Rust TurboQuant
normal-mode parity, and native finalist notes were corrected to distinguish
executed bounded evidence from convergence and serving claims.  The LSQ
convergence attempt that exceeded the host wall budget was preserved as a
terminal deferred-compute record, not silently converted into a negative
result.  See the dated `2026-09-27-*` and `2026-09-28-*` notes.

### Fidelity closure and frozen finalist manifest (2026-09-29)

The paired LSQ25/50 run is recorded as training-budget/annealing-schedule
sensitivity, not a continuation convergence proof.  PLSQ8x4x8 and PLSQ8x6x8
are bounded practical controls; the latter passed an independent persisted
decode/ranking audit over all 152 queries.  Compact result/audit artifacts,
external model/code hashes, and storage accounting were frozen in
`2026-09-29-fidelity-artifact-manifest.json`.  The fresh-evaluation manifest
freezes the canonical DE-1M, multilingual-e5-small revision, R4/THQ
identities, and the rule that fresh queries, qrels, and candidate streams are
opened/regenerated only after the freeze.  Product selection is still
pending fresh qrels and a full 1M native serving benchmark.

### TQ1+PQ8 receipt correction and Pareto transition (2026-09-30)

The candidate-local TQ1+PQ8 serving evidence was re-bound to the current
execution-receipt contract: runner source, runner binary, build manifest,
payload, native JSONL, queries, THQ, thresholds, and offsets are all
hash-bound.  The current native candidate gate was re-run with the
hash-bound runner binary and canonical 762,082-record candidate stream, then
the current replay runner and current audit runner were executed on its
152-query JSONL.  Their full schema outputs are committed beside the receipt.
The replay binds both its own source and
the imported TQ reference module.  It reports 19,456 scores, maximum PQ8
score error below `1e-8`, and exact THQ top-128/PQ8 top-10 parity.  The older
reference audit remains explicitly historical and is not used as the current
execution audit.  This closes a provenance gap, not a new quality experiment.
The next decision is therefore Pareto/product evaluation across quality,
storage, query latency, insert, rebuild cost, and portability rather than a
single historical nDCG winner.

### First real serving baseline for the product phase (2026-09-30)

The current native build was run over the complete 1M-document THQ4/INT8
materialization and the 152-query control fixture.  Warm in-memory means were
417.694 ms/query for direct linear INT8, 96.2208 ms/query for the THQ cascade
with linear rerank, 618.174 ms/query for direct power-0.625 INT8, and 96.4203
ms/query for its cascade.  These are real full-corpus native measurements,
not candidate-local timings, but they still exclude MDBX I/O, cold faults,
write/update/rebuild work, and fresh qrels.  The result is a Gate-B baseline,
not a codec selection.  See
`2026-09-30-native-full-corpus-serving-control.md` and its compact result.

### Production-kernel normalisation control (2026-09-30)

The follow-up keeps the same 1M materialisation and 152-query fixture but
removes the scalar-control asymmetries: bounded THQ top-128 selection, a common
ordered top-10 output contract, page accounting outside the timed region,
per-query warmup, fixed-seed arm randomisation, and p50/p95/p99 summaries.  The
single-host AVX2 control measured 235.907 ms mean (234.046 p50) for direct
INT8 top-10 and 92.9262 ms mean (92.0117 p50) for THQ bounded top-128 followed
by INT8 top-10.  These are still bounded in-memory kernel measurements: ten
timed repeats after two warmups, no pinned NUMA/affinity, no MDBX, no cold/restart or write lifecycle,
and no fresh qrels.  They are not a codec ranking or production selection.
See `2026-09-30-native-production-kernel-control.md` and its compact result.

### Physical MDBX serving layout gate (2026-09-30)

The first persisted-serving bakeoff used the same frozen 1M THQ4/INT8 payload
and 152-query candidate fixture. A row-per-document MDBX table took 308.345 s
to materialize and occupied 553,648,128 bytes; a 4,096-row segment/blob table
took 1.795 s and occupied 486,539,264 bytes. On sparse 128-candidate payload
reads, row KV measured 0.329/0.886/1.125 ms warm p50/p95/p99, while the segment
layout measured 136.977/163.316/185.366 ms. Both layouts reproduced the
ordered top-10 for all 152 queries. A separate lifecycle smoke passed update
visibility, tombstone preservation, and committed generation publication.
This is physical payload-serving evidence, not a full THQ scan, cold-cache
restart test, concurrent update/rebuild test, fresh-quality gate, or codec
selection. See `2026-09-30-native-mdbx-serving-layout.md` and the two compact
JSON receipts.

### Audited production-kernel normalization v2 (2026-09-30)

The in-memory THQ/INT8 control was rerun with query preparation and individual
score/top-k/rerank stages inside the measurement contract. INT8 now accumulates
in AVX2 registers and the dense THQ path uses a persistent block32 layout. An
initial pair-LUT implementation was rejected after changing the top-128
boundary on 2/152 queries; the accepted byte-LUT gather path preserves ordered
top-128 parity on 152/152. The independent JSONL audit also established
152/152 AVX2/scalar INT8 ordered top-10 parity, maximum absolute score error
`1.37091e-6`, and correct code-plus-scale page accounting. Query-median totals
were 106.403 ms for direct INT8 and 83.717 ms for THQ→INT8. This remains a
normalized THQ/INT8 control, not a comparison of the frozen codec shortlist or
a winner claim. See `2026-09-30-native-production-kernel-normalized-v2.md` and
the v2 audit receipt.

### Corrective evidence pass (2026-09-30)

The production-kernel audit now has a fail-closed synthetic fixture: malformed
query order, duplicate IDs, short THQ top-128, false parity, and broken stage
totals are each rejected. The receipt records a predeclared score-error
tolerance contract and machine-readable environment/run configuration; an
optional frozen-manifest check binds known THQ, threshold and query hashes.
The C++ self-test additionally packs 37 synthetic THQ documents into a padded
block32 layout and compares every logical score with the doc-major unrolled
scorer, keeping the padded tail outside the logical count.

The historical MDBX layout receipt remains reference-grade. An independent
receipt auditor and the MDBX lifecycle smoke are now registered in CTest, and
the CI MDBX benchmark job builds and runs the lifecycle target. This improves
coverage and provenance but does not retroactively turn the 4,096-row layout
into a complete segment sweep or prove crash/concurrent-rebuild semantics.

### Matched native finalist serving wave (2026-09-30)

The frozen top-128 candidate shell was replayed through one native
THQ4-to-ordered-top10 contract for LSQ32, LSQ48, PLSQ8x6, TQ1, TQ1+secondary,
RSLM1, RSLM3 and RSLM4. Every arm reproduced ordered top-10 for 152/152 queries;
compact p50/p95/p99 totals and payload hashes are in
`2026-09-30-native-matched-finalist-serving-wave.result.json`. The payloads
were predecoded and the scope remains serving-kernel only: this is matched
evidence, not decode-throughput, MDBX, fresh-qrels or codec-winner evidence.

### MDBX segment sweep harness (2026-09-30)

The MDBX serving runner now accepts an explicit segment-row parameter and uses
native uint32 MDBX_INTEGERKEY ordering. A sweep harness covers 16, 32, 64,
128, 256, 512, 1024 and 4096 rows per segment, with compact machine-readable
receipts and parity checks. The completed 1M-document run materialized all
eight profiles and reproduced ordered top-10 parity for 152/152 queries in
each profile. The re-keyed replay warm p50 ranged from 0.9155 ms (16 rows)
through 113.6379 ms (4096 rows); p95 ranged from 1.5765 ms through 148.1682
ms. Materialization
fell from 19,516.215 ms to 1,453.676 ms, while the split final-code projection
occupied 402,653,184 bytes for every segment size. The timed reader uses
bounded fixed arrays and insertion top-k; the independent fail-closed receipt
auditor replays raw timing samples and the expected-ID checksum. This closes
the bounded physical segment-size gate, but not cold-cache/recovery, concurrent
update/rebuild, full routing, or fresh-quality gates.

On 2026-10-01, the compact-code MDBX materializer was exercised across
1,024-1,000,000 document batches on a synthetic 1M payload. Durable commits
decreased from 977 to 1 while the 402,653,184-byte footprint stayed constant;
this is materialization evidence only and does not claim publication or query
quality. The consolidated cross-stage status is in
[`codec-evaluation-report.md`](codec-evaluation-report.md).

### Packed finalist scorer closure (2026-10-02)

The native scorer wave was extended beyond the earlier LSQ controls. Persisted
PLSQ8x4x8/8x6x8 payloads now have a direct packed-codebook scorer with exact
152/152 ordered parity and codec-only p50 0.3801/0.5377 ms respectively. The
official RSLM1 candidate-union symbols, UE7M9 scales and C4D/FWHT transform
also have a direct transform-domain packed scorer; it reproduces the frozen
RSLM1 top-10 for 152/152 queries (codec p50 0.8042 ms, p95 1.1402 ms, p99
1.2950 ms). The
existing TQ1/PQ8 packed gate is now linked from the same consolidated matrix
with its repeated 64/68-byte layout timings. Independent fail-closed audits,
C++ self-tests, CTest and the R4 CI harness cover all three families.
These are still candidate-local packed gates: full 1M row-aligned payloads,
MDBX layouts, cold/restart lifecycle and fresh untouched-qrels remain separate
product gates.

### Final flat and matched-R4 evidence corrective pass (2026-10-02)

The finalist refresh closed the remaining receipt-contract inconsistencies in
the native flat/matched-R4 wave. INT8 matched-R4 timings now use the same
nearest-rank percentile replay in the committed receipt and independent audit;
RSLM warmups are excluded from both raw samples and the executable summary.
PLSQ8x6x8 full-flat output was replayed by an independent NumPy packed scorer
from the AMPLSQF1 payload and matched the native ordered top-10 for 152/152
queries. The raw JSONL, audit receipts, source hashes and reference hash are
committed under `artifacts/` and summarized in
[`2026-10-03-native-flat-and-r4-finalist-wave.md`](2026-10-03-native-flat-and-r4-finalist-wave.md).

This closes the evidence-contract gap for the completed rows, but does not
close the product program: native 1M packed payloads are still needed for
TQ1/TQ1+PQ8/RSLM1 flat rows, all finalists need one unified matched-R4
methodology, and finalist-specific MDBX, cold/recovery/concurrent-publication,
and fresh-qrels gates remain pending. No codec winner or acceptance threshold
is inferred from this corrective pass.

### Canonical three-mode serving matrix (2026-10-02)

The serving comparison is now normalized into three distinct modes: full-flat
packed 1M, Prototype-IVF/balanced routed cascade, and Modern R4 cascade. The
fixed-top128 scorer remains component evidence rather than a fourth production
mode. Existing flat and R4 receipts are linked in the consolidated codec
report; no packed Prototype-IVF receipt currently exists, so that column is
explicitly `pending` rather than filled from decoded/scalar historical IVF
experiments. The matched protocol, dependencies and acceptance gates are
recorded in [`2026-10-02-serving-mode-bakeoff.md`](2026-10-02-serving-mode-bakeoff.md).

### Three-mode evidence inventory (2026-10-02)

The first source-bound inventory for the canonical bake-off is committed as
[`2026-10-02-three-mode-bakeoff.inventory.json`](2026-10-02-three-mode-bakeoff.inventory.json)
and generated by `validate-three-mode-bakeoff.py`. It uses the common one
warmup/five-repeat, nearest-rank percentile and numeric-ID ordering contract,
hashes every evidence file that is actually present, and emits
`PENDING_SOURCE_REPLAY` instead of inferring a result from decoded or legacy
measurements. The inventory is intentionally `PARTIAL`: no packed
Prototype-IVF receipt exists yet, several finalists still lack a full-corpus
packed payload, and the R4 rows are not yet one unified harness generation.
This is an evidence/provenance checkpoint, not a codec ranking or product
selection.

The optional PLSQ8x4x8 low-byte control was also rescanned under the same
one-warmup/five-repeat contract (p50/p95/p99 148.6951/162.0236/178.5959 ms).
Its raw rows and structural audit are committed, but the existing independent
AMPLSQF1 replay is specialized to the 8x6x8 payload shape; therefore this row
remains structural-only until an 8x4 reference auditor is added.

### Source-artifact recovery checkpoint (2026-10-02)

The recovery pass inspected the available TQ/RSLM and THQ artifacts. TQ1 and
TQ1+PQ8 payloads are candidate-union artifacts with 18,362 rows, and the
RSLM symbols are likewise candidate-union materializations; neither can be
expanded to a 1M row-aligned serving payload without the original document
vectors. The canonical THQ receipt records the required document-vector hash
`d4f67ebe91faa159eaaeb7884281ad0d0057c27cdb67c4007f260c6442636007`, but the
the corresponding source file was absent from the fresh research worktree.
The validated source was recovered read-only from the original workspace, and
the inventory records its external path and exact hash.

The source was subsequently recovered from the validated DE-1M workspace and
used to materialize a full 1M TQ1 packed table. The receipt
`artifacts/tq1-full.materialization.receipt.json` binds the document, train,
threshold and THQ hashes; the payload is 52 bytes/document. This advances TQ1
from missing-source to `MATERIALIZED_PENDING_NATIVE_SCORER`. No flat latency or
quality claim is made until a native packed scorer, raw timing receipt and
independent replay are complete.

The first native TQ1 full-flat scorer used an unnormalised `dot / ||q||`
ranking and is superseded. The corrective scorer now computes the canonical
reconstructed-cosine denominator analytically from the THQ base, packed signs,
the shared inverse rotation and the row scale, outside the timed query path;
the payload remains 52 bytes/document. Under the common one-warmup/five-repeat
contract it reports p50/p95/p99 of 238.600/246.370/258.653 ms. The independent
packed replay uses the same canonical reconstructed-cosine reference and
matches ordered top-10 for 152/152 queries. The corrected raw/audit/result
artifacts supersede the earlier dot-compatible receipt; TQ1 is no longer in
the blocked full-flat source list, while TQ1+PQ8 and RSLM1 remain open.

### PLSQ8x6x8 full-flat replay (2026-10-02)

The source-bound AMPLSQF1 PLSQ8x6x8 payload was rescanned over the full 1M
corpus with one warmup and five measured repeats. The native runner reported
p50/p95/p99 of 177.5215/199.7548/218.1127 ms. Raw per-query rows and a
structural audit are committed under `artifacts/`; an independent NumPy
packed replay reproduced ordered top-10 for 152/152 queries. This closes the
PLSQ8x6x8 full-flat evidence row under the common contract, but does not imply
that its latency is comparable to legacy rows until the remaining finalists
are refreshed, and it does not close Prototype-IVF, fresh-qrels or MDBX gates.

### TQ1+PQ8 full-flat replay (2026-10-02)

The frozen strong-pq PQ8 codebook was applied source-faithfully to all 1M
document residuals, producing a 64-byte/document payload (48-byte TQ signs,
4-byte scale, 8-byte PQ codes and 4-byte persisted final norm). The native
full-flat scan under one warmup and five measured repeats reports
p50/p95/p99 of 289.122/302.801/323.720 ms. An independent packed replay of
the same reconstructed-cosine contract matches ordered top-10 for 152/152
queries. This closes the TQ1+PQ8 full-flat row; RSLM1, Prototype-IVF,
unified R4 refresh and fresh-qrels remain open.
### Faithful RSLM1 full-flat replay (2026-10-02)

The official RSLM1 symbols and UE7M9 inner/outer scales were materialized for
all 1M documents. Because the outer scale is a relative correction rather than
a cosine denominator, the serving ablation persists an explicit 4-byte final
norm sidecar (56 B/doc total) and keeps that cost visible. The packed native
scan reports p50/p95/p99 of 245.586/261.116/272.168 ms under one warmup and
five measured repeats. An independent replay through the faithful Python
decoder matches ordered top-10 for 152/152 queries. This closes the RSLM1
full-flat row; the three-mode route and fresh-quality gates remain open.

### LSQ32 full-flat replay (2026-10-02)

The frozen 32-byte LSQ payload was rescanned over all 1M rows with the common
one-warmup/five-repeat contract. Native p50/p95/p99 are 178.670/188.975/209.586
ms, and the independent packed decode/ranking replay matches ordered top-10 for
152/152 queries. This replaces the prior summary-only LSQ32 flat row; LSQ48,
Prototype-IVF, unified R4 refresh and fresh quality remain open.

### LSQ48 full-flat replay (2026-10-02)

The frozen 48-byte LSQ payload was rescanned over all 1M rows under the same
one-warmup/five-repeat contract. Native p50/p95/p99 are 228.908/241.341/254.029
ms, and the independent packed decode/ranking replay matches ordered top-10 for
152/152 queries. This closes the LSQ48 full-flat row; INT8, routed modes and
fresh quality remain open.

### INT8 full-flat control refresh (2026-10-02)

The INT8 control was rerun over the full 1M corpus with the same one-warmup,
five-repeat and nearest-rank contract used by the packed finalists. Native
p50/p95/p99 are 407.349/412.041/415.342 ms; an independent scalar packed
replay matches ordered top-10 for 152/152 queries. This replaces the older
mixed-generation flat control row and completes the full-flat 7/7 matrix.

### Prototype-IVF route checkpoint (2026-10-02)

A deterministic source-bound Prototype-IVF route was materialized from the
canonical 1M document vectors using 25,000 training rows, spherical 256-cell
k-means, four selected cells and an 8,192-posting bound before selecting 5,000
downstream IDs. The route manifest and int32 candidate stream are committed
under `artifacts/prototype-ivf/`. This is a routing-only checkpoint: no codec
row is promoted until packed THQ/final scoring, raw timing, independent
ordered parity and quality decomposition are generated against this frozen
stream.

### Unified Modern R4 downstream refresh (2026-10-02)

LSQ32, LSQ48, TQ1 and RSLM1 were rerun through the same frozen candidate148
stream and THQ4 top-128 shell with one warmup and five measured repeats. Each
arm has 760 raw rows and ordered top-10 parity 152/152 against the independent
FP32 cosine replay used by the harness. The resulting receipts are committed
under `artifacts/modern-r4-refresh-v4/`. The measurements are intentionally
scoped to matched downstream R4 with predecoded payloads; route generation and
codec decode are not included.

### Modern R4 provenance and Prototype-IVF quality checkpoint (2026-10-02)

The physical `candidate148` record stream used by the diagnostic downstream
refresh is not byte-identical to the canonical `candidate.flat.bin`. The
independent identity audit decodes the leading numeric ID from both layouts
and proves ordered per-query identity for 152/152 queries. The receipt is
`artifacts/modern-r4-diagnostic-v5/candidate-identity.audit.json`; differing
physical hashes remain recorded and do not promote the predecoded refresh to
packed serving evidence.

The first route implementation exposed a material bug: the 8,192 posting
bound was applied by raw ID order before scoring, destroying nearest-neighbor
coverage. The route was regenerated after applying the bound by coarse score.
The corrected teacher-ID calibration reports mean top-10 coverage 0.6447368,
p05 0.1, and a 0/10 worst query. This remains calibration evidence, not a
Recall@K claim, because teacher IDs are not an independently recomputed exact
full-corpus oracle. The receipt is `artifacts/prototype-ivf/quality.audit.json`;
packed codec serving and exact quality decomposition remain open.

The Modern R4 diagnostic auditor was strengthened to replay nearest-rank
p50/p95/p99 directly from each raw JSONL timing stream and fail closed on a
receipt mismatch. The committed diagnostic receipt was regenerated with that
canonical timing contract; this fixes evidence consistency only and does not
change its predecoded-FP32 scope.

### Packed LSQ routed/component rows (2026-10-02)

The native LSQ candidate runner initially overflowed the Windows stack because
its THQ dot lookup table was copied as a large stack array. The table is now
heap-backed. LSQ32 and LSQ48 were then measured using their full-corpus packed
payloads on the frozen Prototype-IVF route, whose pages contain 5,000 IDs.
Those LSQ32/LSQ48 routed cells use one warmup, five measured repeats,
canonical THQ top-128 and independent packed Python replay (`152/152`). The
`candidate148` artifact is already 128-wide; its packed run is retained as a
top-128 component diagnostic, not a full Modern R4 serving row. The strict
completion inventory therefore advances from 7/21 to 9/21.

### Packed PLSQ Prototype-IVF row (2026-10-02)

The full-corpus PLSQ8x6x8 payload was materialized into query-local packed
pages after the frozen 5,000-ID Prototype-IVF route. The native scorer now
accepts both 4-byte route IDs and 148-byte candidate records, runs one warmup
plus five measured repeats, and the independent packed audit recomputes THQ
selection and PLSQ scores. Ordered top-10 parity is 152/152. This advances the
strict serving inventory to 10/21; the 128-wide `candidate148` Modern R4
component remains diagnostic.

### Packed three-mode serving matrix completion (2026-10-02)

The frozen Prototype-IVF route was completed for the remaining packed arms:
INT8, TQ1, TQ1+PQ8 and RSLM1. Each receipt contains 760 raw rows (152 queries,
one warmup and five measured repeats), nearest-rank timing fields and an
independent ordered top-10 replay with 152/152 parity. The INT8 audit was
corrected to reproduce the native float32 reconstructed-cosine contract rather
than an unnormalised float64 dot product.

For Modern R4, the earlier 128-wide `candidate148` fixture was not promoted.
Instead, the source-bound fused candidate materialization (5,000--5,099 IDs per
query) was converted to offsets and all seven packed finalists were run through
the same THQ top-128 downstream shell: INT8, LSQ32, LSQ48, TQ1, TQ1+PQ8,
PLSQ8x6x8 and RSLM1. Every row has raw JSONL, audit receipt and ordered parity
152/152. The strict completion validator now reports 21/21 serving rows.

The routed rows remain downstream serving evidence: route generation, packed
decode materialization cost and MDBX I/O are outside the timed scorer boundary.
The TQ1 routed arm uses its persisted analytical reconstructed-norm sidecar;
TQ1+PQ8 uses its own persisted final-norm sidecar. These are scorer-contract
bindings, not fresh-quality claims. Fresh untouched qrels and finalist-specific
MDBX layouts remain later product gates.
### Corrective three-mode evidence pass (2026-10-02)

The prior `21/21` checkpoint was audited for methodology rather than promoted
to a final freeze. TQ1 and TQ1+PQ8 are now separate native timing invocations;
TQ1 uses an analytical reconstructed-norm sidecar and TQ1+PQ8 uses its own
persisted final norm. Independent packed replays pass ordered top-10 parity
152/152 for both routed modes. RSLM1 now has an independent faithful
transform/UE7M9 replay (152/152). Prototype LSQ receipts carry the correct
mode/family, and the Modern-R4 fused physical stream is bound to the canonical
candidate identity by `artifacts/modern-r4-packed/candidate-identity.audit.json`.

The strict completion validator now checks mode, codec, family, candidate-stream
hash, metric contract, raw/audit SHA bindings, independent replay status and
semantic candidate identity. Its `21/21` result is a serving-evidence
checkpoint, not a product freeze. Historical Prototype-IVF route calibration
is complete over the declared nlist/nprobe/candidate-budget grid, including
exact FP32 Recall@candidate and teacher coverage. Fresh qrels remain closed
until the route/configuration manifest is frozen and untouched candidate
streams are regenerated; no codec winner or MDBX finalist is selected from
this checkpoint.

The historical sweep is now materialized at
`artifacts/prototype-ivf/historical-calibration.json` (48/48 grid points,
exact FP32 candidate recall plus teacher coverage). The best historical point
was nlist=256, nprobe=32, candidate budget=5,000 (mean 0.9263, p05 0.7,
worst 0.4), while the prior 256/4 route measured 0.6447 mean, p05 0.1,
worst 0.0. The seven packed Prototype-IVF receipts are now regenerated against
the selected `a983347f...` stream; the prior `f281...` stream is retained only
as historical evidence.

### LSQ scorer-equity correction (2026-10-03)

The first routed LSQ receipt was invalid for latency ranking because gather,
full-LUT and sparse-LUT implementations all ran inside one timed interval. A
frozen-shell bake-off measured each implementation separately with one warmup
and five repeats, including prepare, score and top-k. Sparse-LUT was selected
for both LSQ32 and LSQ48 by total latency; the other implementations remain
parity checks outside the production timing interval. The four LSQ routed rows
were regenerated with that single scorer. This corrects latency comparability,
but does not claim fully optimized SIMD kernels; fresh qrels and MDBX remain
separate gates.

### Fresh qrels and packed MDBX prototype (2026-10-03)

After merge commit `9bd438f3`, the untouched canonical DE-1M bundle was opened
for the first time. An exact FP32 reference over all 305 queries and 1,000,000
documents reports mean nDCG@10 `0.6723946081` and mean MRR `0.6938856135`; the
full source hashes and per-query raw rows are bound by
`2026-10-03-fresh-qrels-exact.result.json`. This is an oracle ceiling only:
route, THQ and codec losses have not been mixed into it.

The same fresh query order was used for a prototype INT8 MDBX physical-layout
run. Exact-oracle top-128 candidates isolate storage reads, while the native
runner measures exact reconstructed cosine with one complete warm-up pass and
five measured repeats. Row KV measured `0.2249 / 0.2840 / 0.3479 ms`
(p50/p95/p99) at 512 MiB; 4,096-row segment blobs measured
`116.8782 / 141.5308 / 151.5041 ms` at 384 MiB. Ordered parity
was `305/305` for both. These are prototype read-amplification numbers, not
Prototype-IVF/R4 or product-winner evidence; see
`2026-10-03-mdbx-packed-int8-prototype.md`.

The fresh `256/32/5000` Prototype-IVF replay then ran on all 305 queries. It
achieved mean route Recall@128 `0.862807`, mean nDCG@10 `0.659746` and mean
MRR `0.692147` with an exact FP32 rerank. The route stream is source-bound by
`2026-10-03-fresh-prototype-ivf.result.json`; this is route-quality evidence,
not packed-codec timing. A fresh three-seed Modern-R4-shaped prototype route
also ran all 305 queries (`nlist=256`, `nprobe=8`, 5,000-ID fusion): mean route
Recall@128 `0.812628`, mean nDCG@10 `0.645591`, mean MRR `0.686523`. Its receipt
is explicitly `PROTOTYPE_EXECUTED_CANONICAL_PENDING`: the historical NeuRoute
R4 model/layout and packed THQ scorer are not present, so this diagnostic is
not promoted to canonical Modern-R4 evidence. The finalist page model is
recorded separately in `2026-10-03-finalist-layout-model.result.json`; RSLM1
remains `EXTERNAL_NOT_FOUND` until a verified full-corpus packed source is
available.

After #463 merged, the provisional historical profile screen was corrected in
`2026-10-03-provisional-historical-profile-screen.md`. The complete historical
nondominated set includes LSQ32, PLSQ8x6x8, TQ1, LSQ48 and INT8; RSLM1 is
historically dominated by TQ1. Representative presets remain LSQ32 (`compact`),
TQ1 (`routed-balanced`) and INT8 (`routed-speed`), while PLSQ is retained as a
flat-throughput contender and LSQ48 as a historical-quality contender. These
are not product winners; no finalist is eliminated before fresh packed-codec
decomposition and real MDBX measurements.
