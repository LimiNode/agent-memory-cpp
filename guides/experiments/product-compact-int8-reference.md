# Product Compact: direct INT8 reference

This reference asks whether the durable Modern R4 INT8 path can use the same
source release checks as Product BM25, Exact Dot and Hybrid. It does not
qualify a default layout, a release API, or the quality of the router.
The private Product Compact reference is built only with MDBX and
`AGENT_MEMORY_BUILD_RESEARCH_TESTS=ON`. The ordinary MDBX build does not depend
on the R4 builder or router.

The local preflight (`4d1e5cb5`) composes Product Hybrid #816 (`3ed03186`)
and the persistent INT8 reference #813 (`b6379f42`), including the typed
binding/lifecycle and shared scorer dependencies carried by #813. The merge
resolves only build/test header lists. This is a local composition, not a
proposal to merge either dependency base into `main` as a unit.

## Operation contract

- The host approves the exact compact DBI, selector generation ID and seal,
  descriptor, FP32 query bytes, requested K and typed source targets. The descriptor binds
  scope, model and recipe labels, and the routing digest within the specific
  direct-INT8 384D profile; it does not independently attest which embedding
  transform produced the vectors. A second generation with a byte-identical profile
  does not inherit approval. A different environment with the same DBI, ID
  and profile but a different sealed payload also does not inherit approval.
  The seal digest comes from the same T0 open that verifies the selector and
  seal, without an extra store read or digest pass. The grant remains current
  through T1; this does not implement live revocation. The host explicitly accepts the effect of
  the ranking population and whole MDBX environment on outcomes and timing.
- Product independently establishes the current Original/Chunk population
  in T0 and verifies the compact bindings against it, including units denied
  for disclosure. Eligibility is checked before a distinct ordinal can count
  toward the routed target. Denied and repeated ordinals still cost posting
  work; hard work or byte caps fail closed, without returning accumulated hits.
- `Complete` means every independently eligible unit was reached and scored
  using this compact representation. It is not an exact FP32 ranking claim.
  `Approximate` means at least one eligible unit remains unranked, including
  an empty result from exhausted selected streams. A target being reached
  does not establish coverage. No scores, masks, generation IDs, route work
  or protected source diagnostics are returned by this reference.
- Every admitted hit (including hits beyond K) uses the common Product
  source plan and verified CAS, followed by the same T1 check and then K.
  Read blocks and the local active-generation reader stay inside T0. The
  numeric transaction ID is a conservative frontier comparison, not a
  cross-operation lease. A local lifetime probe confirmed an inactive reader
  throws after commit, but a reset guard renewed without an intervening
  writer can reuse the same native handle and snapshot ID and accept the old
  low-level reader. Product never retains it across that boundary; the
  lower-level lifetime contract needs a separate corrective before promotion.
  The fixed scope and work caps are not a throughput or recall claim.

## Executable evidence

`agent_memory_mdbx_product_compact_reopen_test` starts separate build and read
processes. The build process imports three Markdown bodies through the real
importer, publishes canonical and Original rows with catalog/CAS, and
activates the built compact generation. The read process independently
reopens and enumerates current canonical units, builds a new query and passes
the checked window through Product. The control checks same-profile
generation replacement, same profile and ID with a different seal in a
second real environment, changed query/model/DBI, denied leader, completely
denied first postings, continuation, selected-stream exhaustion, hard
posting/storage/scoring caps, a concurrent MDBX commit before T1, and corrupt
CAS both denied and authorized beyond K. A newly published but unindexed
canonical Chunk is a snapshot inconsistency, not an approximate miss.

PR-IVF, THQ, installed-consumer/API promotion, large-corpus quality, and
generation retention/capacity decisions remain separate work.

## 2026-12-14: shared THQ4 to TQ1+PQ8 on the Product path

Research-only composition of #820 2b0e80aa, #817 d1a7c79d and
#819 eb4baad7. Base 2efa0b72 is dependency glue, **not a merge target**.
Question: can an admitted document share one base across two different
numerical methods, and still pass the real Product source gate?

- Yes for this new build. Build route and residual from the same
  ordinal/ID/vector population. Use the actual THQ encoder (strict greater
  than, packed low bits first) exactly once per persisted row; derive
  the side from those bytes. The rotation applies to the residual, not
  the input to THQ. The experimental encoder ports the [historical
  materializer](../../tools/agent-memory-bench/materialize-native-tq1-pq-full.py)
  with binary64 transforms, squared-error PQ selection and low-ID tie
  breaks. No byte identity claim for the historical residual encoder.
- Same routing and typed Original geometry, different descriptor tag, two
  disjoint DocumentCode ranges. Commit separately to the host's embedding
  space, transform and producer, SHA-256 of actual thresholds with those
  inputs, numerical profile and the actual THQ/PQ centroid identity.
  A generation ID alone is insufficient. Product requires the exact seal,
  DBI, host-approved query and prefilter window. A missing or mismatched
  layer, model, bytes or authority fails closed. Host-supplied producer
  lineage is not a cryptographic proof that a particular encoder ran.
- No second persistent document vector or full INT8 table. The reference
  K1 and K16 router still materializes INT8 routing copies and uses build
  scratch. Packed search still runs independent primary census, full
  binding admission, eligibility before route accumulation and common
  CAS verification and T1 before final K. Pruning any eligible member
  prevents Complete. No scores leave the internal boundary.

### Executed checks and costs

MinGW 15.2 Release, MDBX and research tests on, JSON off, containers
b28ce3a. 11 focused tests including the new separate-process packed
fixture, historical direct INT8, new encoder versus explicit Walsh matrix,
THQ and TQ1+PQ8. A separate library replay on the old 152-query shortlist
matched all 19456 scores and all top tens, max absolute error zero.
That is regression, not live routing. Reproduce the artifact smoke from
the branch worktree with a fresh output directory. Set `$repoRoot` to
the primary project root (not the branch checkout):

```powershell
$artifacts = Join-Path $repoRoot '.artifacts'
$probe = Join-Path $repoRoot '.build/s-product-packed/bin/agent_memory_mdbx_raw_markdown_product_ingestion_test.exe'
$out = Join-Path $artifacts 'agent-memory-workspaces/2026-12-14-packed-cross-block-replay-v1'
python -B tools/agent-memory-bench/check-product-packed-artifacts.py --artifacts $artifacts --output $out --executable $probe
```

Pinned DE ordinals 54/137/138 with matching source IDs, import as Markdown
and self-vector probe, no qrels. Packed THQ matched the independently
computed codes and canonical table byte for byte. Model SHA-256
`5e3bda63290b51347f544764d9f98bc47d97e05b4ee09465a05315b4ceffba56`,
THQ identity `7d1367bbb606bc8ef4fc958323321abe3209378c2112f98e3507c7259a032480`.
Per row 96 + 64 B (48 signs, 4 scale, 8 PQ, 4 norm); two blocks of
288/192 B. Model payload 399360 + 4608 threshold bytes. LUT work budgets
98304 prefilter + 311296 final bytes, not RSS. Score charges 96 per
prefilter row and 160 per finalist even on shared cached blocks.
The MDBX file length was 16777216 B including canonical stores, routing,
bindings, seals, two generations and geometry slack, not a row cost.
Model plus fixture load 4834 us; median of 31 repeated warm probes:
THQ LUT 177 us, final prepare 524 us, three direct scores 1.5 us,
Product cascade 2739 us. No tail or comparative performance claim.

### Boundary and cross-compiler controls

The same 11 checks pass in both MinGW and MSVC Release. The independent
DE probe above produced the same artifact
`6fcd0d2f4a0922ba4ffef817f69b3924471d4bb23246b18413935aca73790cdf`,
model, THQ and generation digests on both. Local outputs are under
`agent-memory-workspaces/2026-12-14-packed-cross-block-{gnu,msvc}-v1`.

Separately, the packed reopen test builds 65 synthetic bindings and
selects only ordinals 63 and 64 (blocks of 64 and 1). This exercises the
private reader below Product admission, **not** a 65-Chunk Product pass.
On both compilers direct scoring (320 B work) and a two-row shortlist
(512 B work) consume the same 78,037 B read budget. A one-row shortlist
(352 B work) consumes 73,941 B: it skips the first 64 × 64 B residual
block, keeps the tail winner and does not claim exhaustive coverage.
These are charged logical bytes, not disk traffic. One byte below each
work limit, or below the one-row read limit, returns BudgetExceeded with
no provisional hits. See `PACKED_TAIL` in the verbose CTest output.

Still blocked on scalable publication, activation lifetime, full writer
coverage, independent end-to-end qrels, API and format reviews. Do not
transfer these results to an installed profile or equate 384-byte direct
INT8 with the historical 392-byte reconstruction.
