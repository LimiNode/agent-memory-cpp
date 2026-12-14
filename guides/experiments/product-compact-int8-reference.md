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

## 2026-12-14: strict population and opening cost

Follow-up to 2b0e80aa. Is the seal the only full-population cost? No.
Research tests only, MinGW GCC 15.2 Release (-O2), MDBX on, containers
b28ce3a, JSON off. Rebuild the ingestion test with research tests and run:

```powershell
ctest --test-dir .build/s-strict-frontier -j 1 -V -R "compact_strict_|product_compact_reopen|raw_markdown_product_ingestion"
```

See the STRICT lines in Testing/Temporary/LastTest.log. Separate build
and reopen processes, actual importer, original projection, unchanged
Product INT8 path, K=1. Each byte/opens threshold is the smallest
successful capacity with a minus-one refusal. Primary is a subset of
metadata; descriptor plus typed bindings are a subset of persisted.
CAS is reserved and verified before K, not bytes ultimately exposed.

| Units | Admitted | Primary | Metadata | Bindings | Persisted | Opens / CAS B | Census / binding / tail / Product us |
|---:|---:|---:|---:|---:|---:|---:|---:|
|3|1|1381|4413|509|47326|1 / 32|62.5 / 11.3 / 19.0 / 1267|
|3|3|1381|6505|509|47326|3 / 133|64.2 / 11.3 / 18.2 / 2309|
|16|1|6607|18121|2023|69016|1 / 32|256.4 / 26.2 / 21.7 / 1852|
|16|16|6607|33823|2023|69016|16 / 540|270.5 / 26.1 / 33.7 / 9160|
|48|1|19471|51955|5767|122776|1 / 32|779.3 / 61.5 / 56.8 / 3321|
|48|16|19471|67657|5767|122776|16 / 540|758.2 / 66.5 / 82.1 / 10754|

Medians of 31 warmed repetitions of a single query, not independent
queries. Census and binding decode/copy measured separately on another
snapshot; do not sum them with total. Tail includes T1, grant expiry
checks, final selection, object destruction and test checks after CAS.
No model construction in this direct 384-byte INT8 profile. No cache,
scaling or p99 claim. The 128-primary-row / 16-candidate envelope is
unchanged. An unrelated commit forced a conservative refusal in 24/24
controlled interleavings. A real import at the same seam also refused,
then failed independent census on the next query.

### What would justify a bounded check?

Reuse the [coordinator protocol](2026-10-24-mdbx-publication-coordinator-protocol.md)
and existing resource-frontier reader. The reader authenticates requested
unit/manifest revisions, **not omitted units**. The test compares sorted,
typed, SHA-256 commitments from independent primary evidence and decoded
sealed bindings. Its single-block publication model rejects omission,
duplicate, same-count substitution, unselected leader, relevant projection
or root change, interruption and ABA. This is a differential contract
model, not a durable writer or a composite Product snapshot.

To qualify: initialize from audited primaries, bind scope, incarnation,
schema, active lifecycle, exact source revision/digest, projection version,
and independent population root. A coordinator commit must advance a
non-reusable scoped sequence and journal old/new leaves or tombstones.
Derive a separate coverage root over canonical order from actual membership,
bind the physical generation/seal and covered sequence. Reject delta gaps,
forks or failed proofs; run a strict census when writer coverage cannot be
demonstrated. T0/T1 must compare that tuple plus manifest, binding, catalog
and authority frontiers. An unrelated writer is ignorable only when every
relevant change is fenced. Retention and out-of-band CAS integrity stay
separate. No selective shortcut is enabled.

| Writer surface audited on this base | Required participation before bypass |
|---|---|
| Raw Markdown import, retry, catalog interruption | Account for every phase; incomplete resource must not become searchable |
| KnowledgeUnit upsert, erase, guarded and unguarded batches | Cover insert, lifecycle transitions, supersession, deletion and replay |
| Original projection put / delete_revision | Bind revision, derivation and removal even if unit count is unchanged |
| Manifest upsert, conditional/guarded upsert and erase | Cover replacement, ABA, digest and scope changes |
| Catalog, artifact binding and CAS retention | Fence join and lifecycle; verify bytes independently |
| Sync apply, restore, raw transaction, rebuild or migration | Prove participation or invalidate lineage and require bootstrap |

No global enforcement across this list was found. All remain fallback
cases. The existing strict verified profile opens every admitted source
and refuses corruption even below K. A separate operator test starts from
one fixed discovery ID, re-reads current evidence and opens only that CAS
object via the actual catalog with its own T0/T1. A distinct range probe
reads two 8-byte chunks to verify a four-byte span, rejecting swapped hashes,
wrong logical identity, overflow or a 15-byte cap. Its ordered hashes are
trusted test inputs. A range proof requires an authenticated mapping of
logical digest, length, chunk recipe and position to a directory root;
a digest of a partial read cannot be substituted for an ArtifactId.
Discovery IDs are not hydrated evidence. Neither probe changes Product.

### Counterexample with real writers

The follow-up DEPENDENCIES lines from the same five CTests compare the
global transaction, eleven DBI modification stamps and the authenticated
[resource frontier](../root-resource-frontier-conformance.md) for all
previous inputs, against a fresh independent census. The stamps cover
primary units, Original projections, manifests, resource-to-artifact
joins, six catalog DBIs and Compact. They cost 4.0 / 4.2 / 4.1 µs median
at N=3/16/48 (31 warmed samples including reader setup). The comparison
is test-only and does not authorize even one returned byte.

- 24 writes to a separate table: global ID changed each time, all eleven
  stamps and previous root identities stayed equal. Strict T1 refused.
- Three actual imports in **another scope** using these same DBIs: even
  primary and projection stamps advanced. T1 refused; a fresh query
  returned the same complete verified hit with the same grant.
- Three actual additions to the requested scope: primary, projection
  and manifest stamps advanced, Compact was unchanged and a fresh census
  found N+1. Yet *every previously requested root* still authenticated
  with an unchanged identity. Revalidating only selected hits fails to
  notice this new potential leader. The query and its retry both refused.

Table stamps are not scope-local and cannot attest authority, restoration,
out-of-band CAS changes or completeness of a generation. Never infer a
fast path from this diagnostic. The measurements supplement, not replace,
the full-cost observations above.

The same three scales now exercise these **actual writes**, in addition
to the single-block differential model. Reproduce via the CTest command
above; each DEPENDENCIES line must also report aba=1, gap=1 and
same_count_mismatch=1.

- After CAS but before T1, delete a nonwinning Original projection and
  restore its exact bytes. The old resource inputs still authenticate;
  the projection DBI changed. The in-flight query refuses with zero hits
  and a fresh operation succeeds. Leaving the gap open instead causes
  even a fresh query to refuse; restoring the row recovers it.
- After the in-scope import, erase a different primary via the unit store.
  Independently enumerate the old count, a new ID and a missing old ID,
  with unchanged Compact DBI. Even a grant restricted to the unchanged
  first hit must not return that hit. The operation refuses.

Serial and concurrent test schedules both passed. These experiments
use disposable test databases; direct projection and primary operations
are evidence that a writer registry cannot cover just the importer.
They do not authorize bypassing census or adding a storage writer.

### Physical census ceiling

The two PHYSICAL cases use the same process fixture, fresh environments
and K=1. The larger **test-only** census (256 rows) measures what the
unchanged Product limit (128 rows) cannot fit. Both serial and concurrent
runs pass all seven CTests selected by the command above.

- With one Chunk per import the table has two physical rows per Chunk
  (envelope and used-ID marker), plus three shared records. At 62 Chunks
  there are 127 rows. Both the normal limit and exactly 127 return the
  verified first hit. A limit of 126 refuses it.
- Adding **one Chunk in another scope** raises this to 129 while the
  requested population stays at 62. The next fresh operation refuses
  with `BudgetExceeded`, as does a fresh database with 63 in-scope
  Chunks. The capped census returns no prefix. This is not a T1 race:
  retrying on a quiet database cannot remove those extra records.

Thus the 128-row cap is neither 128 documents nor per-scope capacity.
The measured boundary is fixture-specific: retained reservations, other
kinds and scopes can lower it further. Scanning every physical primary
remains the fail-closed fallback; proof of all-writer participation is
still required before a scoped witness can change that cost.
