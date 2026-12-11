# Search and compact representation review

All main findings below use **M** = `f2045ba62a22bf5edb85a2e023d72f954190eae1`. Source paths start at the repository root. MDBX files are in `src/agent_memory/infrastructure/mdbx/`, lexical files in `src/agent_memory/lexical/` and vector files in `src/agent_memory/index/`. The probes are independent of any application or API review. The evidence uses normal inputs, GCC 14.2.0 on Linux x86-64, AMD EPYC 9V45, one compiler process at a time. No product code or checked-out PR was modified.

## CODE-301 · P1 · REPRODUCED · high confidence · lexical correctness

**Source and invariant.** M, `MdbxPersistentLexicalCandidateAdapter.cpp:136–151`, `generate_impl`. `FlatLexicalIndex.cpp:445–473` removes the last active posting and statistics. `MdbxPersistentLexicalIndex.cpp:684–713` deliberately persists the historical dictionary. The active corpus determines matches, while token identities may outlive documents. See `guides/persistent-lexical-index-foundation.md` and `guides/search-integration.md`.

**Observation.** Insert unit 1 containing beta and unit 2 containing alpha. Erase unit 1, close the store, reopen and search. A recognized beta token with no active statistics is treated as an inconsistent snapshot. Both TF and BM25 reject beta alone and alpha plus beta. A query for alpha alone returns one candidate. This rejects a valid whole window, including its still-live hit.

**Control and disposition.** [Fixture](retired.cpp) and [output](retired.txt) use real MDBX. On the same M object files relinking the adapter from [#735](https://github.com/LimiNode/agent-memory-cpp/pull/735) at `b54c1eb08700ad645736d6e74b41fcf11781864d` changes the four failed cases to two complete empty and two complete one-hit windows. This isolated substitution does not qualify the entire PR stack. Reuse its independent posting-count check at lines 140–154. Missing statistics with active postings must still refuse. The PR tests cover post-erase and reopen at lines 270–299 and 552–575 of `tests/infrastructure/mdbx/mdbx_persistent_lexical_candidate_adapter_test.cpp`. The same guard is already in #739 at `b70a086f938209aaf049aef68d22b68209b305d8`, lines 136–150 of its adapter. Integrate once and require the regression against the selected final tree. **Block the affected persistent lexical search profile until present.** No DBI, layout or ABI change.

## CODE-302 · P2 · REPRODUCED · high confidence · finite dot-product cancellation

**Source and invariant.** M, `ExactVectorIndex.cpp:190–198`, `search`, and `VectorSimilarityComputer.cpp:36–56,81–113,140–165`. Dot products determine descending rank. Exact here also describes exhaustive traversal. The public interface does not prescribe a worst-case error bound.

**Observation.** With q = (1,1,1), x = (2²⁵,1,−2²⁵) and y = (0.5,0,0), both real dot products 1 and 0.5 are exactly representable in FP32. Intermediate float addition loses the 1 and returns finite 0, so the non-finite fallback never runs and y wins. Swapping the final coordinates restores x. [The linked implementation](score_probe.cpp) reproduced this with SIMD enabled by option and disabled at dimensions 3, 8 and 9, padding the extra coordinates with zero. [Results](score_probe.txt) cover all twelve rankings. The option alone does not prove the selected CPU backend.

**Action and scope.** Reuse the compensated path in this file or #769 for an explicitly stable reference dot, test order as well as score, and measure throughput before changing a default. Existing float ordering can change. No persistence or public type change is necessary. This concerns in-memory dot only. The durable profile specifies scalar double accumulation (`guides/index-lifecycle-roadmap.md:236–243`). Cosine in the in-memory index already uses compensation. Gate any claim of high-accuracy dot ranking, with no global preview block.

## CODE-303 · P3 · REPRODUCED · high confidence · BM25 resolution

**Source and invariant.** M, `Lexical.cpp:73–91`, `bm25_term_score`. The owner specifies positive Robertson IDF, positive scores for inclusion and 1e−6 absolute golden tolerance (`guides/persistent-lexical-index-foundation.md:402–416`). See `ExactLexicalIndex.cpp:195–205` and `MdbxPersistentLexicalCandidateAdapter.cpp:251–255`.

**Observation.** For tf = document length = 1 and N = df = total tokens = 8,388,608, the TF factor is 1. Floating-point addition rounds the argument of log to 1. The actual primitive returns 0 versus log1p(0.5 / (N + 0.5)) ≈ 5.96e−8. This passes an absolute tolerance check while failing a positive-contribution check. [Probe and boundary controls](score_probe.txt) exercise the public primitive directly. No multi-million-document index was built. The default flat-v2 cap of 100,000 active units excludes this case.

**Action and scope.** Add a positivity assertion to `tests/lexical/lexical_value_types_test.cpp:99–115`. Compute N−df in integer space after validating df, then use double log1p and explicitly round to the chosen score precision. Reuse the one shared primitive. Check rank compatibility and numeric goldens since low bits may shift. No schema impact or default release block.

## CODE-304 · P2 · REPRODUCED · high confidence · flat-v2 writer work

**Source and invariant.** M, `MdbxPersistentLexicalIndex.cpp:531–553,616–647`, `validate_input_limits` and `upsert`. The owner characterizes this as an O(N) read-modify-write prototype (`guides/persistent-lexical-index-foundation.md`, bounded flat baseline). A second factor is present in dictionary validation.

**Observation.** While holding the writable transaction, every incoming occurrence scans the historical dictionary with find_if. D entries and T repeated copies of its last token require D×T equality checks even when the operation is idempotent. [The real-store probe](writer.cpp) creates 4,096 fixed-width tokens, erases the source, adds two active units and alternates unchanged upserts of 2,048 copies of the first and last token. Publication sequence stays constant. Comparison counts are 2,048 and 8,388,608 respectively. [Wall-time samples](writer.txt) after one discarded pair, 11 observations per arm, show medians of **1.99 ms and 15.18 ms**. These are local end-to-end upsert durations. Physical I/O, contention, RSS and prospective speedup were not measured.

**Action and scope.** Preserve the input limits before replay. Check the canonical dictionary ordering once and reuse lower_bound with the map comparator (`FlatLexicalIndex.hpp:292`, `FlatLexicalIndex.cpp:431–439`), or merge sorted unique input terms with the ordered dictionary. Preserve repeated TF and historical allocator state. Test a full dictionary, one new token, repeats, and unchanged publication. No new index, ABI or bytes. Resolve before claiming linear writer work or scaling this profile. B1 selective read does not fix writer cost.

## CODE-305 · P2 · STATICALLY_PROVEN · high confidence · exact generation replay

**Source and invariant.** M, `MdbxExactIndexGenerationStore.cpp:121–133,328–360`. The generation contract requires uniqueness, complete binding validation and completion checksum, with 1–1,024 rows and up to 32 per append (`guides/index-lifecycle-roadmap.md:52–79`).

**Observation.** On every append, a fresh set is populated by fetching and decoding all prior rows, including copied bindings and FP32 vectors. For N divisible by batch size b, this requires N(N/b−1)/2 additional row decodes inside writable transactions. With N = 1,024 and b = 1 this is 523,776 prior rows. At b = 32 it is 15,872. At 384 dimensions the corresponding FP32 portions alone total 804,519,936 and 24,379,392 logical bytes. These are source-derived counts, independent of page caching. On first completion, `load` already computes the completion bytes at lines 266–286, then `complete` serializes and hashes the rows again. This is separate from the necessary later activation and pin checks.

**Action and scope.** Batch up to 32 where possible. Reuse the computed completion in the same transaction after confirming byte-equivalent canonical encoding, preserve all row validation, and instrument append/complete separately. A persistent membership side index would require another layout and recovery decision. Avoid it without measurements. No contract violation of the current bounded reference or required migration. Revisit before raising caps. Pin still validates and owns the selected generation. Query still checks current evidence before scoring and sorts all eligible envelopes before K (lines 381–409). A bounded winner heap with identical ordering could limit retained envelopes after eligibility checks.

## CODE-306 · P2 · REPRODUCED · high confidence · ADC test discrimination

**Source and invariant.** [#771](https://github.com/LimiNode/agent-memory-cpp/pull/771) `f04b30b8c4a17298b53f7583307a2cc1b2779cfa`, `tests/index/thq4_interval_adc_test.cpp:45–63`, `Thq4IntervalAdcInternal.cpp:89`. Scoring must match each ordinal to its own coordinate's prepared cost.

**Observation.** The clamped-distance oracle uses five identical query coordinates and five equal ordinals per scored row. A separate packed byte check includes mixed symbols but never scores that row. Both isolated test mutants, reading ordinal zero's coordinate for every dimension or using only the first prepared table, pass the original test. [An independent mixed row](adc_mixed.cpp) uses bytes e4 02, q = (1,0,3,0,−1) and thresholds (−1,0,1). The squared terms sum to 4+0+4+1+1 = 10. The unchanged implementation scores 10. The two mutants score 22 and 5 ([results](adc_check.txt)).

**Action and scope.** Add this mixed row to the existing clamp oracle and a second row with independently varied thresholds before promoting the ADC scorer. Keep the equality, 16 thermometer pairs and padding controls. The tested scorer produced the correct value. This is a qualification gap only, without build or format impact.

## CODE-307 · P3 · REPRODUCED · medium confidence across platforms · tiled PR-IVF arithmetic

**Source and invariant.** M after #767, `tools/agent-memory-bench/run-prototype-ivf-route.py:33–56,81–97,103–143`, `bounded_document_scores` and `build_candidate_stream`. The implementation orders equal computed scores by smaller ID before both truncations. Reproducibility of scores across tile shapes is a distinct question.

**Observation.** The repository self-test passes. With NumPy 2.3.5, OpenBLAS 0.3.30 and one BLAS thread, [16,385 identical FP32 rows of width 384](ivf_tile.py) give IDs 0,1 with one-row tiles and 16,384,0 at the default 16,384-row tile. K = 1 through the actual candidate stream selects 16,384. [FP32 bit patterns](ivf_tile.txt) differ by two units between the singleton tail and first full tile. Different reduction shapes can distinguish identical documents. The lexsort tie fix still works for bit-equal scores. The seed and backend matter.

**Action and scope.** Add an identical-row tail control and record the numeric backend and tile policy in research receipts. If cross-tile reproducibility is required, benchmark a fixed reduction order and test it before truncation. Preserve historical candidate streams and their original measurements. No native product or schema change, research only.

## Coverage, reuse and boundaries

| Route | Inspected boundary | Decision |
| --- | --- | --- |
| Lexical | M `MdbxPersistentLexicalIndex.cpp:400–412,744–754` replays all units. `MdbxPersistentLexicalCandidateAdapter.cpp:251–270` ranks then limits only for legacy generate. #734 `f042c1bf3b079eba1f86a93f0d67497844b0e6ad` supplies the transaction capture base. #739 keeps scope-wide statistics while materializing selected postings. | REUSE the full-window scorer and demand B0/B1 parity including retired terms. Treat the #739 18-cell pilot as prior evidence. No physical selective I/O or independent benchmark replication claimed. |
| Segmented | M `MdbxSegmentedLexicalIndex.cpp:1777–1817,1896–1903` rebuilds the bounded v1 baseline, with separate incremental validation dispatch. | KEEP distinct layouts and boundaries. A lexical pin alone cannot certify canonical freshness. No physical migration or rerun of segmented conformance. |
| Exact | M `MdbxExactIndexGenerationStore.cpp:224–253,394–405` rechecks canonical data under one read and invokes the required predicate inside the transaction. The owner explicitly bars reentry. #741 `d57ae64ddc10f95ffb4594c1aed5f2b617d394d3` retains double raw-dot or negative squared L2. | KEEP explicit host restrictions and separate ChunkId/float vs unit-ID/double ranking. REUSE #769 arithmetic for compatible policies only. No full T0 composition or callback stress run here. |
| PR-IVF | #768 `3ed47a8113ef8944ad2adef0469889733ffede78`, `PrIvfReferenceInternal.cpp`, validates generation membership, separately charges raw postings and distinct candidates, checks current bindings before scoring, and exposes generation-relative coverage. | KEEP as bounded FP32 reference. The native test passed here. Full-cell coverage is limited to this generation. #767's per-query stream cannot become the persistent index. |
| Explicit cosine | #769 `e4fcdc41e3232434743c9e3676bcc5963a5f40e9` supersedes #756 for reuse. Its private shared primitives keep legacy precision choices distinct. | REUSE normalized geometry where contracts agree. Local oracle passed 31 scores, 13 input/environment refusals, four rejected mutations, maximum absolute interval error ≤ 2.88e−15. |
| THQ and final score | #771 packs four ordinals per byte, strict greater-than edges and zero odd-tail padding. At 384 dimensions raw THQ4 needs 96 B/doc, thermometer 144 B/doc, INT8 384 B/doc, FP32 1,536 B/doc. | KEEP ordinal L1 distinct from XOR and interval ADC distinct from cosine. Combined THQ4 plus INT8 starts at 480 B/doc versus 384 for direct INT8. A single FP32 threshold table adds 4,608 B. Physical generation, codebooks, postings, representatives, revisions and storage overhead still need a measured inventory. |
| Modern R4 | #773 `f426a8971b9f972cde165eeb144a664e7951c362` documents a live single-seed control. #772 `fc77dc523b4e1376ac27f0e5cffc84e73285bc72` records parallel release-program intent on a separate branch. | KEEP the three-stream routing, final compact scorer, matched quality and total-footprint gates open. No new bakeoff, promotion, or default. R5 closure records and `guides/search-integration.md` preserve historical R6 ADC KEEP_CURRENT and conditional synthetic MultiProbe results. Historical artifacts were not replayed. |

The compact program must still meet `guides/thq-north-star.md`. The assignment of work to a release program is separate from acceptance. The narrower Markdown preview has its own gate. No direct performance or freshness comparison can be inferred from independent pilot timings.

## Reproduction

Run from this directory in Bash. Set MROOT to a clean M checkout with pinned libmdbx and mdbx-containers. Set ADCROOT to the #771 source checkout. ADAPTER735 is the absolute path to the candidate adapter .cpp at the #735 SHA. The MDBX scripts print their fresh temporary paths and leave those isolated files for inspection. Run each command independently. On the affected sources, the score, retired and tiled controls intentionally exit 1 when their reference condition fails.

```bash
bash score_probe.sh "$MROOT"
bash retired.sh "$MROOT"
bash retired.sh "$MROOT" "$ADAPTER735"
SOURCE=writer.cpp bash retired.sh "$MROOT"
bash adc_check.sh "$ADCROOT"
python3 -B "$MROOT/tools/agent-memory-bench/run-prototype-ivf-route.py" --self-test
OPENBLAS_NUM_THREADS=1 python3 -B ivf_tile.py "$MROOT"
```

The additional #768 and #769 checks were direct links, not CTest or full-tree builds. Candidate implementation and test files came from their listed PR SHAs, common dependency sources from M. Both used GCC 14.2 with `-std=c++17 -O2 -DNDEBUG -Wall -Wextra -pedantic -ffp-contract=off -ffunction-sections -fdata-sections -Wl,--gc-sections` and candidate includes first. For #768 the test is `tests/index/pr_ivf_reference_test.cpp` with `PrIvfReferenceInternal.cpp` and domain Identifiers, KnowledgeUnit, SearchProjection and Sha256. For #769 use `tests/index/explicit_cosine_scorer_control.cpp`, ExactCosineScoringInternal and its matching ExactVectorIndex implementation, plus IVectorIndex, VectorSimilarityComputer, Identifiers, Metadata, MetadataFilter and embedding_types. Invoke `tests/index/explicit_cosine_scorer_oracle.py` with the resulting executable path. A first partial #769 link omitted support objects and was superseded by this complete focused link. Neither test exercises a production deployment.
