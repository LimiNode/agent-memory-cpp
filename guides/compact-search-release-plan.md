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

## Dependencies and scope

```text
                             +--> S: BM25 / Exact / canonical admission -------+
review six call shapes ------+--> C: THQ/ADC / shared compact scorers ----------+-->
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
| `ExactIndexSpaceDescriptor` | **Reuse** supported immutable FP32 dot/L2 v1 identity; it cannot advertise durable cosine or compact storage. **Extend** the review contract with a separate descriptor tuple for each compact route/layout, only after approval. Explicit binary64 cosine has separate numeric controls, not a persisted descriptor. |
| `SearchProjection`, revision-bound and persistent lexical candidates | **Reuse** full `ProjectionVersionRef`, unit revision, scope and exact resource generation/digest. The lexical observation is not the canonical proof. **Extend** the internal route lowering to preserve the same binding when a typed local ordinal is resolved from its immutable generation. Verified bytes and final K follow authoritative admission, CAS and T1. |
| Generation/frontier | **Reuse** non-reused generation, independently established canonical population and publication/transaction evidence. **Extend** for codebook, thresholds, membership and sidecars. Keep coverage (`Exhaustive`, `Approximate`, `Incomplete`, `Unknown` sketch) independent of operation success and accurate scoring on the visited set. Neither a full window nor exact rerank proves population coverage. |
| `ByteView`, `ByteBuffer` | **Reuse** explicit borrowing/ownership. Borrowed subranges require owner + generation lifetime; validate the descriptor, byte count and offset before use. An owned result must not carry views, MDBX handles, SIMD state or scratch. No new universal binary `std::string`. |
| Shared consumer shape | **New only as review sketch**: one selected profile, query envelope/operation budget, internal per-stage diagnostics and an omission-capable result review. Do not freeze new enums, bytes DTO, `SearchEngine` or installed surface. Backend-specific prepared query state stays inside the operation; the consumer supplies text or an embedding, not centroid/address choices. |

The compiled [fixture](../tools/compact-search-api-sketch/usage.cpp) exercises
BM25, exact dot/cosine, PR-IVF, Modern R4, THQ/ADC, and hybrid usage shapes. Route
evidence separates coverage, completion and score exactness. Rank comparisons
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
| Shared INT8 and packed finalists | [INT8 source-bound storage screen](experiments/2026-10-03-mdbx-packed-int8-prototype.result.json) targets `9bd438f310f70316853bd638db55282b2a39fe35`; 392 B logical rows with norm side data in the matched reconstructed-cosine control. Physical reads isolated with FP32 top-128, not routing. [Fresh packed quality](experiments/2026-10-03-fresh-packed-quality-and-layouts.md), receipt check-in `a49014f1a38c774940bd95f08c40074ee6ec026a`: LSQ32/48, PLSQ8x4/x6, TQ1/+PQ8, RSLM1 offer different code and model/codebook trade-offs. | **Choose shared reconstructed-cosine INT8 as the first native/persistence integration control**, not a production winner. Compare direct shared INT8 with THQ4 prefilter → the same INT8 final scorer under matched corpus and route; carry compact finalist alternatives only after deciding a material quality/footprint advantage with matched sidecars and training identities. No document FP32 in the compact serving index. |
| Layout / framing | [Z0](experiments/2026-10-04-mdbx-z0-compression-screen.md), receipt check-in `bfc0febd3d8881f81fd3d5add6c6c9b028014b0b`: offline native memory screen, best FP32 shuffle ~10.8%, INT8 ~4.0%, compact learned codes no savings in tested order. [Three-mode comparison](experiments/2026-10-02-serving-mode-bakeoff.md) and [R5 registry](experiments/2026-11-18-algorithm-research-sweep.md) are evidence maps, not acceptance. [R6 disposition](search-integration.md#r6-disposition-2026-11-21) remains historical. | Plain shared packed blocks and posting ordinals first. Compare row-KV, AoS/SoA/AoSoA or independent blocks only at a measured access bottleneck. No blanket Zstd switch. |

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
big-endian block ordinal in bytewise keys. Separate an active-pointer key
from generation-prefixed keys; a row family discriminator makes `{generation,
family, ordinal}` unambiguous. Match a decoded row to that full key and
profile before using any offset or ID. A candidate row set is:

| Family | Proposed contents | First checks |
| --- | --- | --- |
| Descriptor and progress | Scope/projection, model and feature identities, dimensions, score/rounding policy, counts and limits per family | Validate all sizes and products before allocation; repeated build input must match |
| Per-stream route parameters | PR-IVF centroids; or Modern R4 AoSoA32, K16 representatives and compatible learned model | Bind each block to stream, dimension and digest; do not reuse K32 weights as K16 evidence |
| Memberships | Ordered route-cell or route-address lists of shared numeric document ordinals | Bound per-list and total visits, include duplicates in work; preserve whole-list overshoot and distinct document counts |
| Canonical bindings | One ordinal-to-unit mapping with full unit/projection version and exact source revision reference | No duplicate ordinal or unit binding; prove coverage independently before an exhaustive claim |
| Shared code blocks | One contiguous logical code row per ordinal; optional separate THQ4 layer, no routing-seed copies | At D=384, 392 B/document for historical INT8 plus side data; optional 96 B for THQ4, 488 B combined, before key/index/model amortization |
| Seal and selector | Exact descriptor, ordered family counts and block digest set; active pointer changes only to a sealed generation | Reject missing, extra, malformed and swapped blocks; build/append failures never move selector |

Publish with a transaction that validates completion and advances the selector.
Build remains invisible to readers until selection. Pin the descriptor and
selector in the caller's T0; copy only bounded owned evidence needed past T0.
A new generation may replace a sealed one without relabeling its bytes. Test
reopen, interrupted build, fault before selector commit, old pinned readers,
delete/update with stale bindings and independent omissions. Retention and
reclamation must respect old readers and remain separate from canonical delete.
Never equate a generation-internal exhaustive scan with current-corpus coverage.

Begin with plain fixed-stride blocks. If a selected representation has measured
compressibility, compare the same block contents and access trace with
independent framed Zstd blocks. Bind both physical checksum and decoded digest
and cap decoded bytes before decompression. Verify an entire independently
sealed block, never call a partial frame read verified. Report logical payload,
side data, page/DBI overhead, bytes touched, decompression/scratch, reopen and
corruption behavior, not just compressed file size. The [#778 packaging control](https://github.com/LimiNode/agent-memory-cpp/pull/778)
tests installed/relocated MDBX+Zstd consumers; it does not qualify this layout or
select Zstd. These rows and operational checks are proposed, not implemented.

## Compile the review fixture

```text
cmake -S tools/compact-search-api-sketch -B <fresh-build-dir>
cmake --build <fresh-build-dir> --config Release
ctest --test-dir <fresh-build-dir> -C Release --output-on-failure
```

The fixture uses repository value-type headers and C++17 only. It tests
consumer shapes, exact-vs-approximate discrimination, optional diagnostics,
numeric ID separation and bounded byte views. It links no backend, installs
nothing, and emits no simulated retrieval or quality result.
