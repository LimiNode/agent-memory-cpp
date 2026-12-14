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
