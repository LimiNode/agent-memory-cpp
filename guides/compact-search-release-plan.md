# Compact Search release program and API review

Owner decision (2026-12-11, search integration baseline `aea038651054833d499c6dfe4208517ceb8cab1e`):
Modern R4, PR-IVF, THQ/ADC, compact document codes and their storage/framing
qualification are in the current release program. Their first profile may be
opt-in. Running behind another component is not an implicit deferral to the
next release; omission from the program needs a separate owner decision.
This changes work order, not a release capability, milestone guarantee,
installed ABI, default, schema or migration approval. Existing Product Search
and coverage work continues. The historically qualified Markdown-only preview
remains narrow and its [release gate](markdown-technical-preview-release-candidate.md#decision-boundary)
remains separate. No tag or activation follows from this decision.

Owner clarification (2026-12-14): include a bounded incremental lifecycle
and BM25, BM25+, BM25L and opt-in field-aware BM25F in this program.
Use historical artifacts as controls; optimize and requalify new
compositions under their own identities. The required outcome is not
byte-for-byte restoration of the old German layout. The [lexical
foundation](persistent-lexical-index-foundation.md) owns field and scorer
semantics. No independent product capability follows from these targets.

## Dependencies and scope

```text
                             +--> S: BM25 / Exact / canonical admission -------+
review bounded call shapes --+--> C: THQ/ADC / shared compact scorers ----------+-->
                             +--> R: PR-IVF and real Modern R4 routing ---------+   matched
agree generation identity --+--> P: physical rows, immutable publication -----+   integration
                                                                                   -> quality
                                                                                   -> release review
```

S, C and R implementation can proceed in parallel; the shared contract must
be reviewed before binding budgets, result semantics and persistent identity
in one installation. P can prototype a physical layout without selecting a
public API. Exact FP32 supplies independent scoring and quality controls, not
an architectural base class or a prerequisite for native routing work. It may
serve as a separately selected exact profile. BM25 cache/writer optimization
is not a dependency of Modern R4. Hybrid follows a working bounded composition
and reviewed fusion; Runtime Core and Artifact Storage ownership stay separate.

## Reuse, extend, or defer a new contract

| Surface | Decision and boundary |
| --- | --- |
| `RetrievalQuery`, `RetrievalResult` | **Reuse** text, optional input `Embedding`, filters and requested K. Keep legacy result as a compatibility surface; it cannot encode unobserved coverage, typed revision evidence or omission of diagnostics. Do not overload K with probe, admission or rerank limits. |
| `VectorSearchQuery`, `VectorSearchResult`, `IVectorIndex` | **Reuse** isolated FP32 exact control, not a backend base class. Current records own FP32; current results use `ChunkId` and float score. A shared compact route must not reconstruct FP32 or narrow an exact double score to fit these types. |
| `IBinarySignatureIndex` | **Reuse** for its packed binary/Hamming contract; it does not represent packed ordinal L1, asymmetric ADC, codebook state or a cascade. No new method on it in this slice. |
| `ExactIndexSpaceDescriptor` | **Reuse** supported immutable FP32 dot/L2 v1 identity; it cannot advertise durable cosine or compact storage. **Extend** the review contract with separate space, logical layer, physical layout and qualified generation identities. Do not change the existing exact wire format. Explicit binary64 cosine has separate numeric controls, not a persisted descriptor. |
| `SearchProjection`, revision-bound and persistent lexical candidates | **Reuse** full `ProjectionVersionRef`, unit revision, scope and exact resource generation/digest. The lexical observation is not the canonical proof. **Extend** the internal route lowering to preserve the same binding when a typed local ordinal is resolved from its immutable generation. Verified bytes and final K follow authoritative admission, CAS and T1. |
| Generation/frontier | **Reuse** non-reused generation, independently established canonical population and publication/transaction evidence. **Extend** for codebook, thresholds, membership and sidecars. Keep coverage (`Exhaustive`, `Approximate`, `Incomplete`, `Unknown` sketch) independent of operation success and accurate scoring on the visited set. Neither a full window nor exact rerank proves population coverage. |
| `ByteView`, `ByteBuffer` | **Reuse** explicit borrowing/ownership. Borrowed subranges require owner + generation lifetime; validate the descriptor, byte count and offset before use. An owned result must not carry views, MDBX handles, SIMD state or scratch. No new universal binary `std::string`. |
| `EmbeddingModelInfo`, `Embedding` | **Reuse** model metadata and dense query values. **Extend** external input with a checked space identity (including model and preprocessing digests), not a size check. Multiple inputs are optional; model choice, LUTs, transforms and scratch are not parts of a routine `RetrievalQuery`. |
| Shared consumer shape | **New only as review sketch**: configure a profile before passing a common query, authority and one operation envelope. Keep coverage on successful owning results; a refusal cannot carry hits. Reuse typed provenance and verify revision/source evidence at the existing boundary. Do not freeze new enums, bytes DTO, `SearchEngine` or installed surface. |

The compiled [fixture](../tools/compact-search-api-sketch/usage.cpp) uses one
unchanged query with BM25, Exact Dot, Exact Cosine, PR-IVF/THQ/TQ1,
Modern R4/THQ/TQ1+PQ8, Modern R4/INT8, compact flat LSQ32 and BM25+compact Hybrid.
It checks malformed layer dependencies, changed generation/incarnation, and
same-dimension inputs with different model or preprocessing digests. A
two-space Fusion control checks that two instances of one codec use distinct
layer IDs and both require a qualified query input. The
derived-source result shape is not a ConversationEpisode retrieval test or a
replacement for that line's exact-source contract. Route evidence separates
coverage, completion and score exactness. Rank comparisons
use finite scores, descending score and ascending canonical ID without epsilon.
Use the complete tuple locally, across blocks and globally; otherwise post-sort
cannot recover the smaller ID lost at a cutoff. Hybrid keeps route-local scores
and coverage, joins on canonical ID plus matching versions, and uses an explicit
fusion rule rather than sorting unrelated route scores together. Route work must
be charged against one operation envelope with sublimits for routing, membership,
unique candidates, scoring, rerank, decoded bytes and source verification. Sketch
values are not policy grants, work reservations or qualification of that API.
In particular, hybrid components cannot each spend a copy of the full budget
or independently pick an authority or T0/T1 frontier; orchestration must prove
that participating views are compatible before fused results are released.

## Evidence and recommended first candidates

Source pins below identify inspectable repository inputs or a named receipt's
target. A source/check-in pin is not a replacement for an archived executed
binary, fixture manifest, raw receipt or training digest. Where an exact
executed revision is not stated, preserve the receipt identity and recover the
missing execution binding before promotion. Start with small mechanism tests,
not a new matrix-scale ANN bake-off.

| Line | Reusable source and evidence | Promotion gate |
| --- | --- | --- |
| PRR / PR-IVF | [Fresh route](experiments/2026-10-03-fresh-routed-and-persistence-followup.md); frozen runner source `bd2350763f9dd371b5bc91abb5ee4e9b4b6e7359`. Spherical offline training, centroids and posting memberships, normalized scoring and original FP32 rerank. 305-query nDCG@10 `0.6597` vs exact `0.6724`; no compact final proof. [#742](https://github.com/LimiNode/agent-memory-cpp/pull/742) `387c72694aa1da05d7005d5094814239cea1f2c1` records the unordered tile cutoff fault: `[0,0,1,1]`, K=1 yielded ordinal 3 instead of 2. | Keep old receipts. Fix and independently verify ties at local, cross-block and final selection, then port first bounded native routing adapter; original FP32 rerank is a control, not compact storage. |
| Real Modern R4 | [Historical native end-to-end route](experiments/2026-08-31-neuroute-r4-native-end-to-end.md), audited runner source `88a33546c7099276845c3539297025dd36fb0070`: frozen NeuRoute state, INT8 representatives, learned R0, shortlist/address/posting route, Hamming/ADC and exact final rerank. Preserve seeds, model, representative layout, address/posting artifacts and hashes. The [matched finalist wave](experiments/2026-10-03-native-flat-and-r4-finalist-wave.md) `9bd438f310f70316853bd638db55282b2a39fe35` measures downstream stages on frozen candidates; the [fresh R4-shaped surrogate](experiments/2026-10-03-modern-r4-fresh-replay.result.json) is three-seed IVF, not canonical R4. | Reconstruct the historical route inputs and accept a new query against an already built index. Route, cap overshoot, deduplicate memberships, score and rerank natively. Restore absent canonical model/THQ sources before a fresh quality claim; do not time frozen candidate replay as search. |
| THQ4 / ordinal / ADC | [Packed gate](experiments/2026-09-11-native-packed-thq-adc-gate-result.json) records harness compile, external run pending; native [kernel source](../tools/agent-memory-bench/native_packed_thq_adc_benchmark.cpp) at `9bd438f310f70316853bd638db55282b2a39fe35`. Threshold-qualified ordinals are 96 B at D=384, versus 144 B thermometer. Ordinal L1 is equivalent to thermometer Hamming; XOR/POPCNT on two-bit ordinals is not. Interval-squared ADC is query-conditioned; [progressive and ADC evidence](experiments/2026-09-19-thq-adc-production-shaped.md) is not a deployed stage. | Recover exact threshold equality/packing convention and operand order, seal training and thresholds, validate malformed/tail/padding cases, then scalar-oracle vs optimized score/order across compilers and bounded batch scratch. Progressive pruning needs parity under the same total cutoff order. |
| Shared INT8 and packed finalists | [INT8 source-bound storage screen](experiments/2026-10-03-mdbx-packed-int8-prototype.result.json) targets `9bd438f310f70316853bd638db55282b2a39fe35`; 392 B logical rows with norm side data. [Fresh packed quality](experiments/2026-10-03-fresh-packed-quality-and-layouts.md), receipt check-in `a49014f1a38c774940bd95f08c40074ee6ec026a`: LSQ32/48, PLSQ8x4/x6, TQ1/+PQ8, RSLM1 were compared as native research arms. | **Reuse INT8 as a direct control. Port TQ1/+PQ8 and LSQ32 now** from their native research kernels; retain LSQ48, PLSQ8x4/x6 and RSLM1 as separately tracked ports. Bind codebooks/transforms, shared bases and norms explicitly. No original FP32 document vectors in the compact serving index. |
| Layout / framing | [Segment sweep](experiments/2026-09-30-native-mdbx-segment-sweep.md) and [finalist storage bake-off](experiments/2026-10-04-mdbx-finalist-storage-bakeoff.md) already cover sparse access at scale. [Z0](experiments/2026-10-04-mdbx-z0-compression-screen.md), receipt check-in `bfc0febd3d8881f81fd3d5add6c6c9b028014b0b`: FP32 shuffle ~10.8%, INT8 ~4.0%, no savings on tested packed finalist code layouts. | **Reuse** access traces and plain packed baseline. **Qualify** sparse final-code Row-KV or independently verified small blocks against the current 64-row baseline only with current generation binding, integrity and end-to-end costs. Do not repeat the 16–4096 sweep or add blanket compression. |

### Historical controls and release evidence (2026-12-14)

| Historical control | Current boundary | Next disposition |
| --- | --- | --- |
| [K1, three streams, A=8192/16384](experiments/2026-09-15-r4-k1-seed-pareto.md): historical FP32 teacher survival about 0.9928/0.9974 | [#813](https://github.com/LimiNode/agent-memory-cpp/pull/813) proves experimental reopen with a different RP-sign5 population and route. The historical seed sweep replays the earlier native order: K1 averages a prefix of 16, but refinement uses the available FF32 (up to 32 actual-document farthest-first representatives), not a 16-row cap. Learned K8/K32/R0 and the explicit K16-max control are separate lines. | **Recover** exact topology/model/materializations and freeze the original stream. Qualify FF32 replay and K16-max separately. If unavailable, **qualify** a faithful builder with new generation identity; do not relabel an RP-sign5 fixture. |
| [THQ North Star](thq-north-star.md) and [FastScan v3](experiments/2026-09-21-thq-fastscan-v3.md) | [#815](https://github.com/LimiNode/agent-memory-cpp/pull/815) is a persistent INT8 comparison, not a determination that shortlists 16/32/64 or block32 are optimal. | **Port** routed doc-major byte-LUT and compare at the historical ~5000 → THQ128 → final10 control. Keep dense SIMD a separate access mode. Report routed work, verified bytes and pages, not only scores. |
| [TQ1+PQ8 closure](experiments/2026-09-26-packed-tq1-pq8-serving-closure.md), [LSQ](experiments/2026-09-23-native-compressed-lsq-result.md), [PLSQ](experiments/2026-10-02-native-plsq-packed-cascade.md), [RSLM1](experiments/2026-10-02-native-rslm1-packed-cascade.md) | Native research kernels are not installed library scorers. Historical side bytes are not standalone footprint: TQ1+PQ8 uses a 64-byte final-only row and a 96-byte THQ base at D=384, before models and bindings. | **Port** rather than reimplement; require independent score/order parity, malformed input refusals, bounded query state, source/license review, and read-path integration with qualified layers. |
| [305-to-152 query lineage](experiments/2026-09-24-canonical-query-lineage.receipt.json) | The receipt proves row identity, not selection independence. Neither all 305 queries nor their 153-row complement can be called untouched holdout. #815's two-query overlap is not judged quality. | **Qualify** on an independently sourced/audited evaluation split. Record digests of training population, tuning and evaluation IDs, qrels, scoring policy and candidate budgets before opening held-out outcomes. If that is unavailable, report only reproduction or tuning evidence. |

For matched quality, run exhaustive FP32, exhaustive compact, routed candidate
survival, routed FP32 rerank, THQ128 → FP32, and THQ128 → compact on the
same queries, model identities and tie rules. The frozen historical routes
are reproduction controls, not native search timing. Choose using qrels
nDCG@10 with paired per-query deltas and confidence intervals; record p05,
minimum and worst-query loss alongside recall and teacher overlap. An
agreed margin and an audited split are prerequisites to a release claim.

On the representative-count distinction, the pinned
[#407 runner](https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/run-r4-k1-aosoa-cascade.py#L133-L147)
passes the stored address counts to the native refiner, and the
[materializer](https://github.com/LimiNode/agent-memory-cpp/blob/880398e59ba636d7e8ded9c74b647779938a9739/tools/agent-memory-bench/materialize-neuroute-r4-representative-codec.py#L89-L97)
caps the farthest-first store at 32. The representative count is not the
floating-point width or the size of the mean used by K1.

Release evidence is cumulative, not inferred from a green fixture:
historical research → native kernel → library implementation → persistence
tested → Product integrated → quality qualified → release eligible.

## Persistence, safety, and promotion gates

- One immutable generation binds scope/projection, model/recipe, dimensions,
  metric/normalization, thresholds or codebook/model digests, code width,
  endian/bit order, row stride, sidecars and completion witness. Keep the
  canonical revision-qualified binding separate from numeric local ordinals.
  `UnitOrdinal`, `PrototypeId` and routing addresses are distinct, fixed-size
  local types; lossless external maps stay authoritative and no numeric hot
  path encodes keys as strings. Validate ordinal bounds, unaligned/tail
  accesses, padding bits and multiply/add overflow. Values never borrow a
  slot in an old or replaced generation after its owner ends.
- Store one shared code per unit/generation; postings contain numeric
  memberships, not per-seed copies. The generation exists before a query.
  A query-specific scratch buffer or precomputed candidate slab is not a DBI
  or persistent format. Require bounded create/build/activate/open/reopen,
  partial publication/corruption refusal, replacement and rollback, stale
  projection/source exclusion, old-generation isolation, update/delete and
  recovery. Approve physical storage/DBI budget separately; v1 exact bytes
  and existing defaults are unchanged.
- Lossy encoding, lossless frame compression, storage framing, logical
  decoded digest and physical encoding identity are separate. Reuse the
  existing [FramedZstdCodec](../src/agent_memory/storage/FramedZstdCodec.hpp)
  where suited; its range decode is `UnverifiedPartial`, not whole-artifact
  integrity. A nominated block profile must prove bounded decompression and
  decoded sizes, truncated/corrupt/mismatched dictionary rejection, offsets,
  verification and plain fallback. Keep Artifact Storage/provenance under
  its current owner and use [codec-neutral identity](derived-representations-and-codecs.md#codec-neutral-vector-contract)
  and [retention principles](compression-is-intelligence-roadmap.md#decision-relevant-retention).
- First qualify small counterpart/negative fixtures with independently
  enumerated membership, ties, duplicate reads, skew, empty probes, budget
  caps, stale generation and exact source byte checks. Then freeze sources,
  binaries, corpus/qrels and model inputs for fresh **qrels nDCG@10**;
  preregister baseline and quality margin, and record recall, candidate
  survival and exact teacher overlap separately. Run full native end-to-end
  p50/p95/p99 and phase costs (prepare, route, score/rerank, canonical
  admission, CAS/T1), persistent file and mapped/resident memory footprint,
  reads/pages, startup/reopen/recovery and build/update cost. No large run
  until the native paths, independent quality protocol and disk budget exist.
  Advance by independently reviewed implementation PRs, integration checks
  and an explicit release decision; full historical results stay immutable.

## Candidate physical layout for owner review (2026-12-12)

Start with one optional ordered MDBX DBI per configured compact index
namespace, modeled on the separation in `exact_index_generations`, not on its
v1 wire format. This is a proposed worktree profile: no DBI name, schema
version, or C++ API is allocated here. One new named DBI would take the
expanded numeric example from 89 to 90 DBIs and from 16 to 15 free slots at
`max_dbs=105`. This needs an explicit profile/capacity decision before opening
the DBI, not a change to the library limit. See [the DBI manifest](dbi-manifest.yaml).

Use a bounded, fixed-size generation ID with no reuse and an unsigned
big-endian block ordinal in bytewise keys. Separate the active pointer from
the generation selector and immutable blocks. The logical address
`{generation, layer, family, ordinal}` resolves through the selected root,
not by assuming each generation owns a new physical copy. Validate the
immutable identity **and** the proof of that resolution before exposing bytes. A candidate row set is:

| Family | Proposed contents | First checks |
| --- | --- | --- |
| Descriptor and progress | Scope/projection, model and feature identities, dimensions, score/rounding policy, counts and limits per family | Validate all sizes and products before allocation; repeated build input must match |
| Per-stream route parameters | PR-IVF centroids; or learned addresses, mean-K16 coarse rows and FF32 actual-document references; independently chosen packing | Bind each block to stream, dimension and digest; do not reuse K32 weights as K16 evidence |
| Memberships | Ordered route-cell or route-address lists of shared numeric document ordinals | Bound per-list and total visits, include duplicates in work; preserve whole-list overshoot and distinct document counts |
| Canonical bindings | One ordinal-to-unit mapping with full unit/projection version and exact source revision reference | No duplicate ordinal or unit binding; prove coverage independently before an exhaustive claim |
| Encoded layers | One logical row per ordinal per representation; independent access layouts, no routing-seed or shared-base copies. Route and final scorer need not use the same representation. | Bind codec/version, model digests, dependencies, layout and independently verified row/block directory. Preserve logical row identity on physical relayout; mint a new materialization identity. |
| Seal and selector | Exact descriptor, ordered family counts and block digest set; active pointer changes only to a sealed generation | Reject missing, extra, malformed and swapped blocks; build/append failures never move selector |

Publish with a transaction that validates completion and advances the selector.
Build remains invisible to readers until selection. Pin the descriptor and
selector in the caller's T0; copy only bounded owned evidence needed past T0.
A new generation may replace a sealed one without relabeling its bytes. Test
reopen, interrupted build, fault before selector commit, old pinned readers,
delete/update with stale bindings and independent omissions. Retention and
reclamation must respect old readers and remain separate from canonical delete.
Never equate a generation-internal exhaustive scan with current-corpus coverage.

Keep plain storage as a baseline. Use block-oriented routing and ordered numeric
postings, doc-major THQ gather, and qualify Row-KV or small verified blocks for
sparse final scoring. At scale, do not load a flat one-digest-per-row seal for
every query; bound the verification directory and preserve generation
membership when reading an individual value. If a selected representation has measured
compressibility, compare the same block contents and access trace with
independent framed Zstd blocks. Bind both physical checksum and decoded digest
and cap decoded bytes before decompression. Verify an entire independently
sealed block, never call a partial frame read verified. Report logical payload,
side data, page/DBI overhead, bytes touched, decompression/scratch, reopen and
corruption behavior, not just compressed file size. The [#778 packaging control](https://github.com/LimiNode/agent-memory-cpp/pull/778)
tests installed/relocated MDBX+Zstd consumers; it does not qualify this layout or
select Zstd. These rows are not an approved installed layout.

## Composition and incremental release gates (2026-12-14, review only)

This refines the existing [bounded branches](knowledge-base-roadmap.md#71-retrievalplan-cross-stack),
[execution](retrieval-execution-roadmap.md) and [space](federated-retrieval-roadmap.md)
contracts. No second planner or general DAG is proposed. Coverage stays
**Contract only** for Hybrid and **Roadmap only** for generic role-aware
retrieval; codec-neutral representation remains contract/research. No
promotion of existing experimental PRs follows from a sketch.

1. **Intent.** SearchRequest owns RetrievalQuery and the bounded branch
   subset of RetrievalPlan. A QueryVariant supplies text, transformer and a
   weight, not a new grant. Retain the original; require unique IDs, earlier
   parents and checked aggregate limits. M0/M1 still use the original only.
   M2 can add rewrites, decomposition, HyDE and navigation-conditioned inputs;
   correlation is not corroboration. The fixture models candidate limits;
   full token/time/I/O checks remain required in real execution.
2. **Lowering.** One configured arm binds a branch to a named index, input
   space, route, optional filtering stage and internal scorer. Resolve that
   collection against the independent physical manifests in the same T0.
   A re-used index has exactly one generation. A different index can have a
   different generation. Recheck all dependencies at T1, including unselected
   leaders. Compare incarnation, generation, profile **and** manifest. A
   replacement layout needs a new materialization even at equal logical width.
3. **Inputs and execution.** A residual consumes exactly its declared earlier
   THQ layer. Equal dimensions, row size or codec name do not establish the
   space, producer, model artifacts, transform, ordinal recipe or thresholds.
   A compatible base is stored once; deliberately duplicated hot routing
   copies need a measured benefit and separate accounting. Prepared-query
   reuse additionally requires the same branch, query bytes, metric and LUT
   recipe. No embedding, projection fallback or physical layer is guessed.
   The example checks equality against a separately retained input, not
   cryptographic verification. Bind the complete selected profile, not
   just a valid storage shape: replacing the producer, scorer or reranker
   limit must fail even when physical sizes are unchanged. The one-use
   selection is local to the fixture;
   only the trusted host can issue grants, bind descriptor bytes and police
   replay. Never authorize from a fixture digest.
4. **Budget and release.** Charge postings, unique visits, duplicate work,
   score rows, bytes and evidence opens cumulatively. Check each simultaneous
   live set of model, scratch and prepared-query memory against capacity,
   including overlapping arms. The example uses serial stages; real concurrency
   requires one reservation owner. A soft target is not an overshoot cap.
   Candidate, THQ, optional *external* semantic rerank, hydration and final K
   limits differ. Preserve exact ResourceRevisionRef and the complete typed
   derived publication and its ordered inputs; navigation and external references
   alone are not verified evidence. No borrowing past the synchronous read.
   Keep the existing strict CAS/T1 path. Discovery can open evidence separately
   only with an explicit future policy, never by calling unopened hits hydrated.

The fixture adds original lexical+dense, rewrite dense, HyDE in another space,
decomposition lexical and derived typed-reference arms in one operation. It
rejects missing/wrong THQ dependencies, cycles, space/input substitutions,
filter changes, mixed selectors, stale grants and overspend. Real backend,
deadline, authority and performance proofs remain separate.

### First incremental slice, not a new format

Follow [index lifecycle](index-lifecycle-roadmap.md), [targeted replacement](resource-reindexing.md)
and [optimization](optimization-roadmap.md). Separate encoder/space,
codec/model, frozen topology, ordered membership revision and physical
materialization. Cold start with a bounded exact flat base. Insert, replace
or tombstone by publishing a small immutable delta with the canonical change.
Search the pinned base plus every visible delta under one allowance; mask
superseded ordinals **before** cutoffs, keep exact revision/source checks and
fail incomplete if the overlay cannot be covered. Fresh rows use frozen
parameters and a searchable flat delta until routed. Trigger maintenance
before fan-in, visibility or read budgets fail. Compaction compares the
frontier, incorporates later changes or retries, and preserves old readers.
Never apply a new median or threshold interpretation to old memberships.
A new routing publication can reuse centroid-independent document codes.
Centroid-relative residuals require the identical bound centroid or recoding.

First prototype a batched authenticated page directory, keeping the flat
control and comparing page sizes, tree fanout and COW costs. Immutable
block digests bind incarnation, family, layer, profile, schema, ordinal/range
and bytes; membership in the exact ordered set is bound by the generation
root. Seal closed immutable groups with bounded work, validate every expected
range and count before publication, and switch only the validated root in a
short fenced transaction. A reused subtree must remain reachable through
the new root. Refuse missing, extra, malformed or swapped rows, not just
count drift. Measure physical pages, bytes, writer hold, restart, old-reader
and per-edit costs at dense, routed 5000 and sparse 128, clustered and
uniform; never choose from asymptotics alone.

### Promotion order and measurable stops

| Priority | Candidate and dependencies | Minimum evidence before promotion |
| --- | --- | --- |
| P0 | Current-main #734; #755 → #770; coordinate #784 and #785 independently | Exact-head CI and Packaging including macOS, scoped review and actual post-base diff. Preserve every install exclusion; no aggregate preflight merge. |
| P0 | Activation identity → generation directory → delta visibility | Qualify the dependency before changing its pin. Zero stale-reader accepts including renew without a writer. Zero wrong/missing/extra accepted at publication. No full digest scan per sparse query. Compare 1M, two layers, interrupted staging and write amplification with flat; no hidden full re-encode per edit. |
| P0 | Authoritative publication and Product admission | Keep full census and strict CAS as fallback unless every import, mutation, lifecycle, projection and sync path advances the independent scope frontier. Demonstrate omitted leader, ABA, interrupted publication, relevant and unrelated commits. Report p50/95/99 for build, visibility and concurrent queries; host SLO approval still required. |
| P1 | BM25 family over shared TF/DF and postings | Match exhaustive BM25, BM25+ and BM25L for repeats, ties, zero TF, length and parameter boundaries; BM25F needs field-aware SearchProjection statistics and role/schema review. DAAT/TAAT are execution controls. Do not reuse WAND upper bounds between formulas without proof. |
| P1 | Native routing and shared packed scoring | Keep mean-K16 → FF32, K16-max, learned K8/K32/R0, RP-sign5 and IVF surrogate separately identified. Cross dedicated/shared/cached representatives with compact K1, FF and final scoring; direct and THQ64/128/256. Verify each model artifact, numerical order, all-in cost and independent qrels before selecting. 384 B direct INT8 is not the 392 B cosine profile. |
| P1 | Typed relations, not mandatory graph storage | Reuse [structured retrieval](structured-data-retrieval-roadmap.md) and exact source evidence. Compare ordinary, role-aware and bounded joins with adjacency, PPR, spreading and beam over identical facts, authority and charged work. Require independent evidence for a new index; not a Compact release dependency. |

These are work items, not additions to the default release. Only an
explicit follow-up decision may change defaults, physical formats, migration
policy or installed ABI.

### Decisions from the matched controls (2026-12-14)

The following are choices for the **next implementation**, not permission
to install the probes, adopt a new on-disk format or merge a synthetic base.

- **Read lifetime.** [Transaction activation](https://github.com/LimiNode/mdbx-containers/pull/338)
  distinguishes renewed guards even at identical handle and snapshot.
  Prefer it to a reusable raw handle. Keep borrowed reads inside T0,
  fail if the activation or live owner changes, and keep the dependency
  pin until independent acceptance. A scope-local callback is an alternative
  only if it cannot leak a reader. Activation is not a publication fence.
- **Sparse integrity.** Prototype [eight-way copy-on-write proofs](https://github.com/LimiNode/agent-memory-cpp/pull/825)
  with **two rows per leaf**. At 1M live slots and two layers, staged
  size fell from 340 to 252 MiB vs single-row leaves. Spread 128 / 5000
  cost 333,384 / 7,811,520 B **including** fetched neighbours and proofs,
  vs 333,600 / 7,805,904 B. Interior edits wrote 4,173–4,533 logical KV
  bytes. Keep single-row, flat, 32-way and 64-row scan controls. Test
  the target workload and writer tail again; this is a private synthetic
  probe, not a schema decision. Start with **both** 4,096 puts
  and 512 KiB per stage. Certify outside the final writer; fence the
  cut-over against all relevant intervening changes. Bound builder RSS,
  outstanding versions, backpressure and safe reclamation before Product.
- **Population.** [T0/T1 audit](https://github.com/LimiNode/agent-memory-cpp/pull/826):
  all old root identities survived three in-scope additions across the
  tested sizes. Even eleven DBI stamps changed for imports in another
  scope. Neither test proves completeness. The strict 128-row cap is
  physical: 62 Chunks occupied 127 rows; one more even outside that
  scope took it to 129 and forced refusal. This is a fixture limit,
  not a capacity guarantee. Require an independent scoped
  publication sequence and authenticated ordered canonical membership,
  matched derived coverage and an unbroken delta chain. Any writer gap
  requires full census or refusal. Keep strict CAS before K. A future
  discovery profile may return unverified IDs only under its own grant.
- **Updates.** [Frozen stream](https://github.com/LimiNode/agent-memory-cpp/pull/830):
  retain published addresses, even on the same weights (batch shape
  changed old addresses). Prefer small visible flat deltas, explicit
  revision masks and fenced compaction. Check the last committed selector
  after process cuts on either side of commit, including replacement.
  Recheck quality at every maintenance threshold. On the final edited
  sample R4 delta / dirty / fresh median survival was .861 / .838 / .898;
  none warrants automatic local rebalancing. These are storage probes;
  any library implementation must follow the agreed MDBX owner boundary.
- **Kernels.** Review [TQ1+PQ8](https://github.com/LimiNode/agent-memory-cpp/pull/819)
  and [LSQ32](https://github.com/LimiNode/agent-memory-cpp/pull/823)
  independently for internal use. The [packed Product control](https://github.com/LimiNode/agent-memory-cpp/pull/827)
  uses one 96 B THQ base plus 64 B PQ side. A standalone cosine TQ1 side
  needs 48 B signs, 4 B scale **and its own** 8 B norm here; the PQ norm
  is not interchangeable. LSQ48, PLSQ and RSLM1 remain native controls.
  Do not promote the Product dependency assembly.
- **Routes.** [Original layout audit](https://github.com/LimiNode/agent-memory-cpp/pull/818)
  and [new matched screen](https://github.com/LimiNode/agent-memory-cpp/pull/829)
  are separate. Do not infer the original memberships from representatives.
  Use the new document-trained address identity and hold out the next
  acceptance set. On ArguAna changing only the coarse stage to THQ retained
  .935 vs .937 for FP32, changing only the fine stage retained .847.
  Test a shared prefilter plus higher-fidelity fine stage before paying for
  routing copies. At least .95 pre-final teacher survival, at most .01
  mean and .25 worst nDCG@10 loss per corpus vs FP32, and zero identity
  failures are minimum research checks. No compact-only arm cleared both
  corpora; FP32-backed controls are not compact-only release candidates.
- **Lexical.** Test three policies over the same posting/statistics view;
  add a bound field split for BM25F rather than a fourth index. Require
  TAAT and DAAT to agree on all eligible hits and scores, independent
  top-ten replay and explicit missing/stale-field rejection. On Cranfield
  the two-role profile changed mean nDCG@10 from .405 to .417, but on
  ArguAna it fell from .458 to .452. Keep defaults and review field
  storage separately; visits are not proof of Product latency.
- **Typed links.** The [reference holdout](https://github.com/LimiNode/agent-memory-cpp/pull/824)
  reached 64/64 by role lookup, ordinary multi-query and adjacency on
  the same relations. Use bounded typed references now. Require either
  additional verified closures or a material cost win under equal work,
  authority and source evidence to justify a dedicated graph index.
  Documents, composite elements and n-ary facts need no mandatory triples.
  At this cut no generative model had been measured; see the later
  [component handoff](#component-handoff-2026-12-16).

Contingencies stay independent: an approved private numerical kernel
does not qualify persisted search; a complete immutable directory cannot
attest a current source; a successful short run does not establish a host
p99. Require host-approved limits for reader/writer latency, peak live
memory, mapped file and retention before enabling a Product profile.

## Integration after the substrate gate (2026-12-16)

Use the [post-#831 review](experiments/2026-12-16-search-promotion.md)
for the latest frozen queue, paired workflow checks and the distinction
between independent components, managed local builds and Product.
The earlier cuts below are retained for audit. The executable evidence
does not authorize a new dependency, release, format or search default.

## Integration cut (2026-12-15 15:49 UTC)

[All 137 open proposals](experiments/search-queue-2026-12-15.tsv) after #799
and #785 reached main (`3a24d614cf53eeaacb8bce79210e02bdc2cbf91c`,
tree `b661fd0e`). This is **not** a merge instruction. Review and workflow
states were sampled, not locked. The table deliberately includes the head
of this proposal *before* adding the snapshot. No self-certification.

- 11 independently promotable components: #771 -> #795 -> #817; #819
  and #823 separately; #769, #788-790 and #792 as isolated changes;
  #802 with its portability owner. Recheck each diff against then-current
  main, especially after admitting its predecessor. These do not wait
  for Product Search. A class is not a passed gate.
- 24 dependency, 10 Product-profile and 7 release blocks. No new public
  API, format, dependency pin, data migration, configuration or default.
- 81 evidence-only and 4 superseded. Preserve the controls (notably #818,
  #824-826, #829-830 and #833) individually, without importing preflight
  stacks. External rows describe search dependencies only.

`current_base` is the remote tip, not the last recorded GitHub base.
`stacked_on` is the maximal open-head frontier in its ancestry outside
main. Check `extra_ancestors` even for a clean PR. All merge bases are
retained. Compare statement fingerprints with the merge base (both sides
of the criss-cross in #800 require the explicit base-tip comparison).
`exact_runs` lists GitHub check counts by run for the sampled SHA, including
queued, skipped and duplicate-workflow checks. Inspect runs and required
gates again immediately before promotion; skipped is not executed.

Run the [offline checker](../tools/compact-search-api-sketch/verify_queue.py)
from a full clone containing the pinned heads and bases:

```text
python -B tools/compact-search-api-sketch/verify_queue.py --history --substrate
```

Local run: 2,976 commits; all 137 graph and #831 fingerprint rows agree.
The check also pins the TSV digest; it cannot re-attest GitHub Actions or
approve a PR. Missing objects are errors, never evidence of a clean cut.

### Reader handoff and independent probes

- #734 `907bc4fb`: lexical owner, 4/4. #755 `b8a0fa91`: artifact owner
  overlap, 4/4. #770 `71cf55f0`: 7/7. Keep both internal-header install
  exclusions. Composing #784 `688e7f30` gives the same tree as the
  Runtime owner (`faf24e929c1923b5e9b4c6eed52aeb8d7b811432`). Do not
  stamp either side eligible based on this alone.
- #802 `39261fe2`: 109 behind; 3/3 signature probes and install on
  local composition tree `df59b925`, not an update to its branch.
- MinGW Release and install on the isolated #771/#795/#817 chain and
  #819, #823 passed one focused CTest per head. The API sketch below also
  passed MSVC Release. These are component checks, not publication proofs.
- Release still requires zero inventory. Main has 322 tokens. #734 adds
  14 and #755 adds 24; #770 also has fingerprint churn. Do **not**
  authorize the unconverted heads. For the managed overlap include the
  Artifact/Holds work through #840, not a second table wrapper. In the
  lexical adapter reject foreign, inactive, wrong-thread, **writable** or
  zero-snapshot transactions before reading: a bounded mapped reader
  legitimately supports writer guards; search must not rank uncommitted
  state. Leave caller ownership intact after rejection.
- Local qualification only: #840 `25561c22` plus #734 `907bc4fb`
  with the managed lexical conversion above, and #784 `688e7f30`, against
  unmodified mdbx-containers #348 `0ce67643`. Original local conversion
  failed the writer test. The guarded one (local tree
  `b74a2a8fea6431d618625f4d044d192ea9261b07`) passed 9/9 and
  install, including Holds exact size and catalog process interruption.
  The process test timed out on a contended volume, then passed in
  8.87 s on local scratch with the same 90 s limit. #831 release scan:
  zero production markers on this combination only. Neither upstream
  approval nor published code for that conversion is implied. Keep the
  managed patch pending explicit dependency admission.

## Integration refresh (2026-12-16 04:54 UTC)

[139 open heads](experiments/search-queue-2026-12-16.tsv) on main
`fc77aa510ec90f7ab3fd68fe36675ba5afecb298`, tree `389d87fb` after #845.
As above, use `verify_queue.py --history --substrate` (3,073 commits;
scanner #831 at `c400440d`). Both frozen cuts pass. This one includes
18 changed heads and two new dependency blocks: #843 scoped M0 membership
and #844 compact layout. Both are private, off by default. Keep the two
writer profiles separate: a valid directory write can invalidate coverage
and a valid primary write can force a complete directory revalidation.
No automatic reconciliation, dependency update or release approval.

* 11 independent components, 26 dependency, 10 Product-profile and 7 release
  blocks, 81 evidence-only and 4 superseded. No unresolved threads at the
  sample. Of 139 rollups, 16 failed; none of those 16 is promoted.
* Checked all 52 run IDs on #734, #755, #769–772, #788–790, #792, #795,
  #802, #817–819, #823–827, #829, #830, #833, #843 and #844 against the
  GitHub run endpoints. Every head had successful CI and Packaging;
  both CI runs for #770 were on attempt 3. Skipped jobs are counted
  separately. This does not test experimental configurations by default.
  The offline checker joins the [run sample](experiments/search-runs-2026-12-16.tsv)
  to the queue by head, PR and run ID. It requires both workflows, not
  just any two green checks. It cannot re-attest GitHub. All 15 in-memory
  perturbations were refused, including duplicate CI instead of Packaging,
  a different SHA, a pending check and an unresolved independent review.
* All eleven independent cuts have no new production markers or extra
  preflight heads. Ten contain current main, including #771 → #795 → #817
  (review in order) and independent #819 and #823. #802 is 113 behind;
  its merge tree is `c68477a4`, not a new portable-head approval.
  Recheck every new head against its actual target. Do not merge a
  temporary composition or promote the branch containing this table.

### Managed readers on the backup provider

The published #734 and #755 still add 14 and 24 native tokens. #770
changes five fingerprints in each direction. All are four commits behind
main even though #770 is current against #755. The qualification below
is a **local tree**, not those three heads. Do not resolve the two upgrade
script conflicts by importing all of #840 or dropping #845.

1. Start at `fc77aa51`. Merge #734 `907bc4fb` with its two-file managed
   conversion: validate local, active, read-only and nonzero snapshot
   before one bounded mapped read, keep borrowed bytes within the callback,
   check wrong-thread rejection followed by valid reuse. Tree `e0042df1`.
2. Isolate only the catalog key-size change of #839 `5aab1778`. Compose
   #755 → #770 at `71cf55f0` with the metadata-only delta
   `dbd3a242..a055325c` and private-header check `7fa8c563..25561c22`
   from #840. No Holds, dependency gitlink or upgrade-script edits.
   The intermediate unconverted tree has 343 tokens; do **not** land it.
   Require managed metadata and the snapshot/namespace checks already
   at the metadata boundary. Keep Raw verification separately reviewable.
3. Before/after #784 `688e7f30`, trees
   `28a68d9de327ffe7567f009fbde60bd7622b6c2b` and
   `3f5f6ed4c0c64c553f0ee01b9bcf2ce8c1740a97`, 319 tokens each
   (zero additions, three removals relative to 322 on main).
   This is **not** the zero-debt release check.

Final tree, SYSTEM libmdbx 0.14.4, external qualification checkout of
mdbx-containers #348 `0ce67643`, Ninja Release, tests and research on;
JSON, examples and Zstd off. MinGW 15.2 and MSVC 19.44 each passed
11/11: header self-sufficiency, file CAS, provider backup, lexical index
and adapter, Raw Markdown Product, ConversationEpisode, catalog and its
child process, verified artifact and authoritative article hydration.
159 installed headers byte-identical across compilers, none internal.
This tests no new access grants. Leave the managed conversion unpublished
until the dependency is accepted. Repeat with that pin and owner review.

### Component handoff (2026-12-16)

These are scoped decisions, not a change to the frozen queue above.
A PR that supplies an experiment need not be the PR to promote.

* **Internal scorers:** review #819 and #823 separately and THQ
  #771 → #795 → #817 in order. A codec can be useful on a fixed
  candidate set without proving recall, access or current source bytes.
* **Discovery:** [the joined read](https://github.com/LimiNode/agent-memory-cpp/blob/2c75920ae7872d4f6c5bf2a0ae4338b14e5a4b24/guides/experiments/2026-12-15-scoped-population.md)
  exercises 256 whole Raw Chunks (515 physical records), not one
  million search results. The denied top document changes the winner
  from DE ordinal 54 to 8006 on both packed and hybrid controls.
  [The directory](https://github.com/LimiNode/agent-memory-cpp/blob/9d9f7639aefe9e389dfaa470db1d4fec5253bfd5/guides/experiments/2026-12-15-managed-compact-directory.md)
  authenticates immutable codes, not this pairing. Its six 1M images
  met the warm 5000 → 128 targets with verified cached parents on the
  earlier provider. An intervening write still costs a full directory
  revalidation before editing. Keep the two writers separate. Require
  owner agreement, trusted incarnation/retention and an admitted
  managed substrate before persistence or Product promotion.
* **Lexical:** share arithmetic with [the Product comparison](https://github.com/LimiNode/agent-memory-cpp/blob/506a2c2b4b2dbc98f02d78bcf89162e4361c75e0/guides/experiments/2026-12-15-selected-walker-profile.md),
  not permission to use global statistics. No consistent winner in the
  full walk with source checks. Keep BM25F out of the flat execution
  profile until versioned fields are independently bound. No change to
  the strict physical census or CAS-before-K. Review BM25, Exact and
  Hybrid independently of ANN.
* **ANN and updates:** [reconstructed routing](https://github.com/LimiNode/agent-memory-cpp/blob/36b82d7ab8e548d7762405acf2ecf03bcee0125a/guides/experiments/2026-12-15-r4-matched-routing.md)
  is not the lost #410 membership. At 8,192 addresses per stream and
  5,000 unique candidates, learned/spherical emitted teacher survival
  was .99868/.99671 on the retrospective DE screen. With matched FF
  and raw posting caps it was .995395/.996053. Do not select by one
  budget. Keep the [precision gates](https://github.com/LimiNode/agent-memory-cpp/blob/36b82d7ab8e548d7762405acf2ecf03bcee0125a/guides/experiments/2026-12-15-r4-matched-precision.md)
  and confirmation sets unchanged. After [128 flushes](https://github.com/LimiNode/agent-memory-cpp/blob/36b82d7ab8e548d7762405acf2ecf03bcee0125a/guides/experiments/2026-12-15-r4-retention-drift.md),
  R4 plus delta retained .88594 vs repaired .86719, but examined
  more candidates. No automatic rebalancing.
* **Related knowledge:** the [independent QA control](https://github.com/LimiNode/agent-memory-cpp/blob/aa15519b248cf51d2cfaf567f81cf57c86f17e94/guides/experiments/2026-12-15-bounded-derived-cost.md)
  made 512 local generation calls on 64 questions. Title links
  supplied all support sentences on 19 vs 12 for lexical and 11 for
  follow-up, but each scored 5 joint successes. Lazy bridges used
  51,875 logical bytes vs 3,019,395 eager in the *separate* reference
  navigation task. Keep role hints separate from grants. Neither a
  mandatory graph store nor qualification of a live LLM path follows.

### Evidence without the Product stack

A green stack does not authorize promoting its base. In a clone containing
the commits below, run `python -B tools/compact-search-api-sketch/verify_queue.py --evidence-tree`.
The optional check writes Git **tree objects only** via a temporary index.
It must reproduce `395d4f5f2b254a9081988ea85993a42dce81a23d` over
`906923e8870083828b3739e4f6640633530f7d3e` with 97 distinct paths.
No checkout, real-index edit, ref update, network access or merge. Use
`git diff --stat 906923e8 395d4f5f` to review it. The normal queue check
does not reconstruct any trees.

| Source | Select | Paths |
| --- | --- | ---: |
| #830 `36b82d7a` (includes #818 and #829) | experiments and tools since merge base | 64 |
| #824 `aa15519b` | same | 16 |
| #825 `9a2bb61a` | same | 7 |
| #833 `2f05062d` | only added experiments and lexical Python controls vs #821 `f311eb2d` | 10 |

No CI, root CMake, public or private library sources, tests, owner guide
or gitlink edits. The #825 standalone probe is a historical control, not
the managed directory. Full #833 would bring in Product code and has
five conflicting paths. Do not use that merge as an evidence import.

## Internal execution check (2026-12-15)

Require a branch to fund all its arms, not just its largest arm. Original
must contribute an executed first-stage route. A layer needs an explicit
binding to an index incarnation, generation and ordinal map. Reuse across
indexes is legal only for the same map, space and compatible recipe. Scorer
parameters remain independent of encoding. Test two distinct dimensions,
stale manifests, an absent Original route, an overdrawn branch, a denied
leader and a globally winning document outside the fused shortlist.

The executable path is an in-memory discovery control only: BM25 and exact
FP32 retrieval, bounded RRF, then one optional candidate-constrained FP32
rerank. No arbitrary graph, raw score fusion, persisted state, external
model invocation or source disclosure. Refuse unsupported profiles. Keep
the wider shape controls; do not infer Product qualification from them.

The [execution owner](retrieval-execution-roadmap.md#fusion-contract)
defines one-based rank fusion over independently admitted pools. This
research control implements that narrow discovery step, not the full
H0 evaluation, evidence opening or a production trace. Leave Hybrid
and RRF in the [coverage table](retrieval-roadmap-coverage.md) at
contract-only for Product. The two plan names in this experiment
lower roadmap vocabulary; there are no public C++ types to replace.

Boundary check: build the execution code into the static library only
with research tests enabled. Link the same small consumer separately,
both from the repository and as a standalone subproject. Require an
undefined discovery reference in the consumer object, its definition
in the research archive, no definition in the ordinary archive, and
no private header installed. Earlier the indexes lived in the archive
but discovery itself had local linkage in the usage example.
Keep fixture digests, example result shapes and assertions out of the
library. No storage or provider dependency.

Fixture grants represent an independently selected small window (up to
256 rows); no caller selects access through the request. Match scope,
Original, all projection version fields, grant, generation and frontier
before indexing, even for an unselected candidate. Compute local BM25
statistics only on admitted bodies. The decimal chunk key is local to
these legacy exact controls: map all scores back to numeric IDs before
truncation. Do not equate this with the persistent Product BM25 corpus.
Refuse metadata filters and unimplemented arms. Only candidate/scored-row,
logical vector/text, lexical term probes, identity, trace and ID-buffer counters
are exercised, not allocator capacity or deadlines. Discovery returns a
ranked window, never verified hits; final K still belongs after evidence
opening.

Vector substitution control (2026-12-16): the former bare layer map
accepted a swap of the D=3 rows for allowed ID 2 and denied ID 1
(exit 86). Freeze per-layer bindings separately from mutable payloads
and access grants. Check producer and selected ordinal map, then the
unit-keyed projection version, content hash and SHA-256 of exactly
the expected FP32 byte count before indexing. Reject stale, missing
or changed bindings (87–92). Neither the denied row nor the globally
best but unselected Cosine row needs its final vector. The example
uses 48 logical code bytes for digesting and the same amount again
for scoring (3 × D2 and 2 × D3). A 95-byte allowance funds only the
first dense arm; 96 passes with zero left (93–94).

This checks an independently held fixture against row substitution.
The host still owns its immutable snapshot: the digest is process-local
(host float representation), not a portable format, authentication of
the producer or evidence of correct model inference. This example does
not detect a coordinated replacement of payload and trusted evidence.

Flat generation membership (2026-12-16): removing unit 3 **and**
its grant used to return the same exhaustive order as an explicit
denial, despite a four-row independent manifest (exit 104). Before
reserving the first score, require the full ordered key set of every
selected FP32 layer to match the grant partition, including denials.
Compare projection version and content, and require a nonempty digest.
Check a same-count ID substitution, a stale unselected revision and a
missing denied digest (105–107). Only actual candidates must supply
vector bytes. A new no-match corpus gets new bindings. This is bounded
metadata comparison, not another corpus walk or an authentication of
the host.

A postings-only request has no FP32 manifest. Dropping the highest
scoring row and its grant used to give a false exhaustive result
(exit 119). Require a separately published copy of the exact selected
index generations and their common membership (ID, projection version,
content hash). With matching rows but a newer selected index, a
membership-only check still passed (exit 125). Check both. An explicit
empty publication is different from a missing one; a replacement ID,
stale version or changed content, even on a denied record, refuses
before a score reservation (120–124). Changing only the grant is legal.
For a hybrid, require all selected FP32 manifests as before; the same
partition comparison applies if the host also supplies postings evidence.

This is a **bounded window** held independently by the selection owner
for the example. It is not a new persisted postings format, a work
estimate for transferring the window, or evidence that the publisher
did not omit a canonical record. That requires an independent physical
census or a separately qualified owner such as the #843 experiment.

Generation handoff: a new approved generation number and a new window
header used to admit the **previous** vector bindings (exit 110).
A producer and an unchanged ordinal map do not identify a publication.
Require each FP32 layer's independent evidence to name the exact set
of installing generations before any score reservation. Reuse the
same generation comparison as for selection, including incarnation,
profile, manifest, mapping and installed layer IDs. Refuse each stale
variant (110–113). The same D=2 layer can back two Dot indexes even
with the owner set reversed. Refuse a duplicate replacing an owner,
a missing owner or an extra duplicate (114–117). Two arms still pay
for two scoring passes: six rows, not five (118). This binds the
consumer's independently
retained evidence, not the authenticity of host-supplied descriptors.

For a supported query with limit zero, consume and validate the selection
once, then return an empty order and no branch ranks without probing the
population. Coverage is Unknown, not Exhaustive. The previous code failed
on a zero work budget (exit 84). Positive limits still apply only after
source opening: they must not restrict the discovery order prematurely.

For the four-row control, ID 1 is denied. Original BM25 [2,3] and D=2 Dot
[3,2] tie under RRF60; D=3 Cosine ranks [3,2], **not** global winner 4.
Coverage is approximate. With ID 3 also denied, both remaining documents
reach Cosine, which ranks [4,2] exhaustively in that window. Seven scored
rows cannot fund the former 3+3+2 work. Both MinGW and MSVC Release pass.
Model parameters, grant values, source revisions and ordinals here are
fixture inputs, not cryptographic or persistent proofs.

The internal discovery result retains every clipped list, in the
resolved arm order, even after Cosine. Its one-based ranks are the
actual inputs to RRF, not a second ranking inferred from the final
order. For the example check the original floats independently:
BM25 `log(1.6) × (5/3.725, 2.5/2.725)` for the *admitted* N=3,
DF=2, length sum 5; Dot (2,1); Cosine (√(2/3), √(1/3)).
Empty stages keep their positions. Never expose a score, grant or
diagnostic to an external caller on that basis.

Charge 16 logical output bytes per (ID, score, rank) and 8 per final
ID. The previous code returned an order even with a short allowance
(exit 95). Six trace entries plus two IDs need 112 bytes; three
seven-ID lists without reranking need 392. One byte less refuses
the whole operation in both cases. This counter measures logical
output only, independent of temporary ID peaks and allocator overhead.

Statistics population is part of the scoring contract. A paired
control uses bodies 1=`alpha alpha alpha`, 2=`alpha`, 3=`beta`,
query `alpha alpha beta`, k1=1.2, b=.75. With all grants Classic
returns 1,3,2. Deny 1 and this admitted-only index must return **2,3**
(2 ln 2, ln 2), even at request K=1. Reusing the original N, DF
and lengths would put **3** ahead of 2. That second behavior is
intentional in #833 only with separate population and environment
permission. There the same reversal between filtering and rebuilding
also holds for Plus and L. Pin both population authority and the
statistics epoch before composing the walkers. This fixture has no
authority for a global-statistics mode.

The second control runs two lexical branches with identical positive
sets before Cosine. Neither is truncated, but neither visits ID 4 at
the Cosine stage. The previous fixture incorrectly reported exhaustive
coverage (regression exit 58). Now require **all admitted IDs** to
reach the downstream scorer before claiming that coverage, even when
the upstream union is empty. The shared budget still charges both
visits to the same candidate; attempting 3+3+2 with 7 leaves 1 unspent.

The logical ID peak includes previously retained rankings and the
larger of the uncut fusion order and the current input plus its maximum
output. For the example, Dot needs 2 retained + 3 input + 3 output
IDs. The final Cosine window also reaches eight IDs, including its
provenance. 63 bytes formerly passed (exit 74); now 64 are required.
This models live elements of order vectors, not their allocations,
maps or the underlying indexes. `Postings` in this exact lexical
control means each term probe on each admitted row, including misses
and repeats, as in `ExactLexicalIndex::score_record`. With three
documents a two-probe limit used to pass (exit 76). The two identical
lexical arms require six probes in total; with five, the second is
refused before scoring. Not a claim about a persistent posting walk.

RRF60 here is equal weight and **bounded** to the admitted per-arm
lists. With three genuine Dot rankings, IDs 2, 7 and 10 receive the same
multiset of one-based ranks (1, 2, 7). Binary64 addition formerly put
10 ahead of 2 (exit 79). All six arm permutations must yield
`2,7,10,4,3,6,5` in the fixture. Use a common denominator equal to the
product of 61 through 316 and compare unsigned numerators before the
numeric ID tie break. Each factor is below 512 and 16/61 < 1, so 72
32-bit words suffice. The reference table costs 72 KiB once plus 288 B
per distinct fused score, outside the ID-only metric. This is a small
offline control, not a proposed production accumulator.

Independent MinGW check: interpret the words most significant first,
divide by that product and compare with Python `Fraction(1, 60 + r)`
sums. Every rank 1..256 alone and repeated 16 times, plus 8,192
lists from `Random(161226)` (draw length with `randrange(1,17)`, then
that many `randrange(1,257)` ranks), matched exactly: 8,704/8,704.
An exact sum of clipped lists is still not full-pool fusion.

In the shape checks a named index has one route, embedding space and
topology identity in the selected generation. A different permitted
R4 address recipe (TQ1+PQ8 raw dot and shared FP16 FF32 instead of THQ
and INT8) needs a new selection, even with the same final layer.
Reject mixing PR-IVF and R4 on one generation (regression exit 61),
an absent fine-stage parameter identity or two models under the same
index name. PR-IVF has no FF32 stage. These are binding checks, not
execution of ANN by this sample.

The private shape check must reject unknown branch derivations,
physical layouts, routes, prefilters and coarse/fine scoring modes,
even when the active profile and selection repeat the same value.
An unrecognized route is not an alias for a flat scan. These are
in-memory enum controls, not a persisted encoding.

Validate embedding spaces even when the caller, active plan and
selection agree. Require known metric and pooling values, the same
1..65,536 dimension and model/recipe identity checks for layers and
external inputs, and a real branch with the exact source text on each
input. Bound dimensions before scanning coordinates. A request may
carry a valid embedding unused by a lexical-only selection; it must
not smuggle in an unbounded or unbound auxiliary vector.

Controls: a repeated invalid pooling value passed before validation
(exit 154); with only layers checked an unconsumed 65,537-element
vector still passed (156). A valid 65,536-element control is accepted.
Also reject dimension zero, unknown metric, a missing model digest,
a non-existent branch and a mismatched text. These are input checks,
not allocator limits or support for every metric in every scorer.

For a positive limit, check **every** executable FP32 arm against its
space before inspecting member grants or charging any work. A Dot
reranker in a Cosine space must refuse as an unsupported profile even
when earlier lexical arms would find nothing or lack budget. Consume
the one-shot selection on refusal. This is an execution rule, not a
restriction on the wider shape-only routing study.

The old late check consumed work with a full allowance (control 164)
and reported a budget failure with zero allowance (163). Both cases
now reject before charging, and the same selection cannot be reused
(165). A Cosine first-stage arm in a Dot space is refused even with
missing grants (166). MinGW and MSVC Release: 7/7 research, 6/6
ordinary and 1/1 standalone checks each, 159 identical installed
headers across all four root builds.

### Two-level candidate fusion (2026-12-17, private experiment)

Keep the original flat, one-vote-per-arm control. Optionally partition all
discovery arms exactly once by zero-based profile position. No nested plans,
empty groups, downstream arm, gaps, or reused positions. At each level use
identity for one input and an explicit merge rule otherwise. Resolve ties by
numeric ID **before** clipping. A group contributes one new one-based rank
per retained ID at the outer level, not every local vote. Bind membership,
order, both policies and all caps to the one-shot selection. Group output and
the merged candidate window have independent limits (1..256). An optional
last exact arm sees only a bounded prefix of that window. Never cut to K
here: source checks, deduplication and final K remain downstream.

Keep local scores and ranks, each clipped group order, the merged order
before reranking and the final discovery order. Charge each input rank at
both levels, all retained IDs and the uncut order scratch to the same
operation. No budget or grant resets. Any truncation makes coverage at most
approximate; refusal returns no identities. An independently selected
FP32 source must be pinned and verified even when its model, index, codec
and route match another source. No implicit fallback to a resident copy.

Regression: for lexical [2,3,1] and dense [1,2,3], a second identical
dense arm changes flat [2,1,3] to [1,2,3]. Grouping the dense family
must preserve [2,1,3] via the real discovery call with either arm count.
This only controls family vote multiplicity, not statistical independence.

The private sketch has two multi-input controls, independently bound to
each group and to the outer merge. RRF60 is additive: each listed channel
votes, **including** copies. A duplicate in a mixed group can therefore
change its single outgoing order. BestRank keeps the lowest one-based rank
of each ID across inputs, breaking ties by numeric ID. Its merge is
idempotent: taking a minimum twice cannot affect the rank, the order before
clipping or a downstream reranker on the same window. No inference about
channel identity is made from agreement on one query. This policy also
discards evidence of consensus; it is not a new default.

The mixed [2,3,1] / [1,2,3] group, with and without a second [1,2,3],
emits [1,2] at quota two under BestRank; a separate outer quota of one
retains [1]. Both executions are approximate and the copy still costs
three scoring rows and three votes. Tests also vary either policy alone:
reusing selection evidence across the change fails before spending a
budget. This experiment adds no public types, recursive execution or
authority to combine different embedding coordinates or read generations.

The three-arm grouped example charges nine scoring visits, 9 + 6 fusion
votes (the flat version charges nine), 216 logical output bytes and a
peak of 144 ID bytes. Each bound minus one refuses. Single-input identity
also charges one visit per row. The original implementation failed the
group test (exit 204); a grouped-only vote ledger still missed the flat
charge (223). With both group quotas set to one the two leaders 1 and 2
tie, so a merged quota of one must retain 1. A separate two-ID rerank
sees [2,1] and returns [1,2], preserving the earlier [2,1,3] order.
The source control selects a detached layer by digest, cross-checks its
independently published identity and verifies the selected FP32 bytes
for every scored row. This is a second in-memory input, not a provider
API, an authorization decision, or permission to serve persisted scores.
BM25F and routed ANN remain shape-only here.

### Admitted flat formulas (2026-12-16, private experiment)

Use the existing in-memory flat posting and statistics store for Classic,
BM25+ (positive Lucene IDF) and BM25L on the admitted Original bodies
only. Bind k1, b and the explicit nonnegative finite delta for Plus and
L, in addition to the scorer identity. No fields inferred from text,
no global-statistics permission, no new public API or persisted index.
Keep the independent Classic exact index as an oracle. Reuse a single
operation-local flat view across these arms. All arms must pay the same
conservative row, term-probe and body allowances as before, even for
misses, repeated terms and reuse. No new physical posting charge claim.

Require actual execution at K=1 of all three over the same snapshot,
including multiple arms on the same index, unequal lengths, denial,
unknown and repeated terms, all-denied and no-match responses. Compare
Classic with the exact implementation (same floats), Plus/L with
independent formulas, and check the whole ordered positive lists before
fusion. Refuse parameter substitution, invalid deltas, insufficient
shared budgets, overflow and field-aware execution. No fallback to
Classic if a requested scorer is unavailable.

Within one arm compute one list of contributions per **distinct**
present term. Replay those values in query order (not a weighted or
grouped sum). For IDs 10 and 2 use identical bodies `alpha beta beta`;
ID 1 supplies `alpha`. Five interleaved repetitions of `alpha beta`
must retain all matches, the numeric ID tie break and the Classic
reference score. Test also with a one-hit candidate allowance.

The original validator accepted a Plus arm without the options (exit
126); validation alone left the real call unsupported (129). Now all
three execute. For `alpha absent alpha beta` with k1=1.2, b=.75 and
delta 2 over the three admitted bodies above, the lists before fusion
are 1,3,2 (Classic and Plus) and 3,1,2 (L). A budget of 36 logical
probes succeeds, 35 fails before the last arm. In disposable MinGW
builds sorting the terms before accumulation failed the interleaved
test (145); dropping repeats failed the earlier baseline (108).

MinGW and MSVC Release: 7/7 research and 6/6 ordinary focused CTests
each (the boundary set below plus the flat index and lexical value
types), plus 1/1 standalone each. The 159 installed headers matched
the preceding install byte for byte per build. Neither private header
is installed. The discovery symbol appears only in the two research
archives. The [variant arithmetic](../src/agent_memory/lexical/Bm25VariantsInternal.hpp)
is shared with #833, **not** its ranking population, grants, or field
layout. The per-arm contribution lists are scratch, not retained
between calls and not counted as logical ID buffers. No latency claim.

### Episode and mixed-source boundary

The window additionally pairs the Original projection with an active
Chunk envelope. Match ID, revision, scope and primary text. Refuse
derived units, ConversationEpisode, Summary (including Runtime), Relation
and non-Original projections even with an otherwise matching single grant.
The first negative test returned exit 51 before the guard. Both Release
compilers now pass. Never infer access to every historical input from a
role match, a current Chunk grant or a search score. This is a conservative
compatibility check, **not** an episode reader or an authority implementation.

Only revision-bound Original text is accepted: one M0 source, a valid
envelope and a matching recipe-v2 content hash both on the row and
the host grant. This covers the resource generation even if the caller
keeps the unit revision and rehashes the replacement. Previously the
extra source and replaced generation were admitted (exits 67 and 69).
These checks do **not** read CAS or verify the source independently.
Also reject a zero resource generation before scoring, matching the
[root input check](../src/agent_memory/infrastructure/mdbx/MdbxResourceFrontierSnapshot.cpp).
Recompute both the Chunk hash and the matching grant with generation
zero on the winning document. The prior control still returned an
order (exit 83); the new one refuses without charging a scored row.

The variable-length identity material (scope, primary, resource ID,
preview, superseded IDs, projection fingerprint) consumes the operation's metadata
allowance once per row, denied rows included. The fixture uses 188
logical bytes. Using 187 previously reached scoring (exit 72); now it
refuses before scoring. The subsequent lexical pass charges the body
again. Neither number is an allocation bound. Adding one superseded
ID on the denied row formerly allowed 195 bytes (exit 80); now it
requires 196. Charge eight bytes per ID and check the M0 decoder's
1,024-ID ceiling before validating duplicates. At 1,024 the fixture
needs 8,380 bytes; at 1,025 it refuses even with 8,388.

Empty-stage validation
also matters: when neither lexical branch contributes a row, a Dot
reranker on the Cosine space must still refuse. A valid empty shortlist
retains approximate coverage over a non-empty admitted population.

Separate storage composition (not code on this branch): combine the
#843 / #844 controls at `af9ab0dd` / `7b1310e6` with
[#835](https://github.com/LimiNode/agent-memory-cpp/pull/835) at
`e72fafdb`, using managed upstream #348 + #350. With both experiments
enabled, CTest `episode_|exact_source_publication_fixture` plus the six
scope/directory/store/frontier tests passed 12/12 on MinGW 15.2 Release.
The role fixture checks four independent grants, and refuses an entire
window when CAS for a later candidate is one byte short, before final K.
No automatic promotion of the mixed-source recipe.

MSVC 19.44 Release passed the other 11. At this cut the unmodified
exact-source fixture failed C2512 on Candidate at lines 753/761.
Explicit returns there alone exposed the same issue for Result in
`search_window`. Moving the three local structs and their two status
aliases out of the function template in a private copy compiled and ran
against the same library. Keep the unmodified MSVC case **blocked** for
the episode owner; the private run is not an upstream pass.

## Compile the review fixture

The [implementation](../src/agent_memory/retrieval/BoundedDiscoveryInternal.cpp)
and [private DTOs](../src/agent_memory/retrieval/BoundedDiscoveryInternal.hpp)
are separate from the [example and controls](../tools/compact-search-api-sketch/usage.cpp).
From a repository build, enable both `AGENT_MEMORY_BUILD_TESTS` and
`AGENT_MEMORY_BUILD_RESEARCH_TESTS`, build the target
`agent_memory_bounded_discovery_test` and run the matching CTest.
The standalone project below opts in locally:

```text
cmake -S tools/compact-search-api-sketch -B <fresh-build-dir> -DCMAKE_BUILD_TYPE=Release
cmake --build <fresh-build-dir> --config Release
ctest --test-dir <fresh-build-dir> -C Release --output-on-failure
```

The fixture uses the C++17 static library. It tests
consumer shapes, exact-vs-approximate discrimination, optional diagnostics,
numeric ID separation, representation dependencies, exact generation binding
and a shared operation allowance. It installs nothing and emits no Product
retrieval or quality claim.

Boundary results (2026-12-16): MinGW and MSVC, Release, JSON/Zstd/MDBX
and examples off. On each compiler 1/1 standalone, 5/5 research and
4/4 ordinary focused CTests passed. The four common controls are
retrieval contracts, hybrid reranker admission and the exact lexical
and vector indexes. Inspect the installed archive with `nm -C` or
`dumpbin /linkermember:1` and the usage object with `nm -C` or
`dumpbin /symbols`. Both research objects reference the discovery
function externally. Each research archive defines it once, each
ordinary archive zero times; the four installs have 159 byte-identical
headers each and no internal headers.

On the embedding-space correction both Release compilers additionally
run the lexical value types and flat lexical index tests (7/7 research,
6/6 ordinary, 1/1 standalone each). All four header sets match the
preceding build. Repeated the MSVC checks from fresh Ninja directories:
31 dependencies on the implementation object and 24 on the usage
object in the research and standalone builds. Exclude an incremental
MSVC run with zero recorded dependencies from these counts.
