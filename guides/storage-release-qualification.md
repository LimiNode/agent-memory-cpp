# Storage and release qualification — 2026-12-15

**Decision: HOLD for release.** This is an evidence index, not a feature
flag, owner approval, deployment plan or change to a persisted format.
[Open changes at the cut](storage-pr-disposition.md) are classified separately.
Tests on a dependency stack do not qualify another tree.

## Integrated versus proposed

| Landed change | Exact main commit | Tree | Post-main CI / packaging |
| --- | --- | --- | --- |
| [#799](https://github.com/LimiNode/agent-memory-cpp/pull/799), experimental R2, including Verified Recovery | `e184b736bd86d9edfbfb006a7686995e8350bfee` | `211d92fb6b5d89a63b2b26efe996ee9a8603cef9` | [CI](https://github.com/LimiNode/agent-memory-cpp/actions/runs/49526397459), [packaging](https://github.com/LimiNode/agent-memory-cpp/actions/runs/49526397374) passed |
| [#785](https://github.com/LimiNode/agent-memory-cpp/pull/785), bounded ConversationEpisode bridge | `3a24d614cf53eeaacb8bce79210e02bdc2cbf91c` | `b661fd0e1e7ac1f35bea61bcc579284b8c40c17b` | [CI](https://github.com/LimiNode/agent-memory-cpp/actions/runs/49531802816), [packaging](https://github.com/LimiNode/agent-memory-cpp/actions/runs/49531802653) passed |

The second row is the baseline below. Both trees matched the prospective
composition and both merges retained the expected parents. Public Conversation
importer factories landed earlier in #732. The [R0 proposal](early-runtime-core.md)
is design history, not the physical specification.

- **Required per advertised profile:** bounded resource accounting before
  materialization, strict identity and authorization, deterministic ordering,
  atomic publication where promised, observable conflict / incomplete /
  unavailable outcomes, historical reads under retention, reopen and installed
  C++17 consumers. A filtered result cannot silently stand in for a failed
  mandatory check. A restart is not proof of device durability.
- **Opt-in:** [Conversation witness2](conversation-durable-physical-contract.md),
  [AMDR0002](durable-record-mdbx-profile.md) and bounded ConversationEpisode
  are implemented subsets. R2 records do not grant workflow execution rights.
  A summary, search hit or local transaction activation is not source authority.
- **In the release program:** the [normalized-first gates](first-release-profile.md)
  and separately selected search profiles. Full text (BM25, +, L, optional F),
  exact vector, bounded hybrid, Modern R4, PR-IVF, THQ/ADC, physical compact
  codes and incremental maintenance still need profile-level evidence.
  See the [reviewed #772 plan](https://github.com/LimiNode/agent-memory-cpp/blob/93802f4a5bfaa8dd8e4226b7ec4ed18445be87c9/guides/compact-search-release-plan.md)
  and [implementation inventory](retrieval-roadmap-coverage.md). The #772
  standalone fixture executes bounded in-memory lexical/FP32 discovery,
  RRF and candidate-only reranking. No persistent corpus, verified hit,
  installed API or Product quality follows from that control.
  Keep the original Markdown preview distinct. No implicit postponement or
  default activation.
- **Deferred or unsupported:** transparent migration, destructive collection
  without proven reachability, automatic failover, general multi-writer
  convergence and device-level guarantees. The current replica, projection,
  vertical-slice and serving experiments are evidence, not release switches.

## Reliability matrix

Names omit the CTest prefix `agent_memory_`. A PR number marks evidence
outside the baseline. The [shared host receipt](https://github.com/LimiNode/agent-memory-cpp/blob/c642b71745efd145045b8081250ef9d1f0c683a0/guides/experiments/2026-12-11-recovery-storage-cohabitation.md)
and [episode receipt](https://github.com/LimiNode/agent-memory-cpp/blob/0b434484d2079fb8f5acd2d6a6d6e85d434f76bf/guides/experiments/2026-12-14-runtime-and-mixed-episode-preflight.md)
are independent. Neither represents the simultaneous peak of all profiles.

| Contract | Implementation | Persisted identity | Executable evidence | Failure not established | Release disposition |
| --- | --- | --- | --- | --- | --- |
| Coexistence and isolation | #834: one host connection, four concurrent owners, 24 named tables, 40 slots | Table names, ordered length-framed row hashes, store incarnations | `mdbx_recovery_storage_cohabitation_test`: interleaving, competing publish, replay, quota and incarnation refusal, reopen | Atomicity across independent owners or environments; unknown external writers | Evidence only |
| Conversation | Import sink, history, corrections, pinned Current | Exact entries and revisions, source mapping, original witness, allocator and generation | `conversation_durable_state_qualification_test`, process, correction, boundaries, five allocation refusal cases | Unknown provider conformance, deployment scale and serving latency | Experimental; optimized serving HOLD |
| Runtime | R1 conformance and R2 guarded atomic append, bounded range and verified membership | Store incarnation, stream, exact payload/digest, batch ordinal, original expected heads including guard-only | `mdbx_durable_record_store_test`: competing/foreign calls, map and reader exhaustion, broken commit, lost acknowledgement, recovery | Native commit I/O fault; receipt not proof of remote action | Fresh profile only |
| Canonical | Flat C1 insert/replace/delete and immutable history | Document, revision, ordered blocks and bytes | `mdbx_canonical_flat_storage_*`, #834 independent vector oracle, seed `0xD15C0DE`, 96 operations including no-op/stale/invalid; all 47 revisions rechecked | Arbitrary nested structures and long-running concurrent edits | Bounded subset |
| Knowledge and artifacts | Typed units, exact source join, catalog and #828 Holds | Unit ID/revision, historical source → binding → SHA-256 and length | Catalog process, Holds restart and exact-size tests; #834 retained historical bytes, exact / one short | Full retention graph, hold transfer and GC | Hold activation depends on exact bytes |
| Derived and projection | Immutable publication plus rebuildable view in a shared table | Winner, revision, generation and dependency digest | #834 competing proposals, one winner, exact replay, evict/rebuild Summary, compare full hashes | Full-text, vector or compact generation rebuild | Never discard a shared DBI as a cache |
| Episode destination | #785 plus #832 corrective draft, single destination transaction | Typed unit and allocator, projection, body, manifest, marker | #832 `episode_destination_process_test`: exceptions and process exit after five stages, loss of acknowledgement, six-table comparison, unrelated publication and replay | No cross-store commit with source owners or external effects | #832 must distinguish missing mandatory state from stale state |
| Resource exhaustion | Separate constrained profiles, reader and DBI slots, map limit, bounded decoders | Prior committed prefix and no tentative rows | `conversation_durable_native_failure_test`, R2 fixture, derived-store oversize controls, #832 no partial window | Not simultaneous device exhaustion on the 24-table host | Preserve error vs absence |
| Backup | #834 closed MDBX and retained CAS, trusted manifest, fresh private staging | Exact source revisions, closed-file lengths and digests, authoritative frontier and 24 row inventories | `storage_foundation_restore_test`: separate processes, interrupted copy, 11 refusal controls | Online, adversarial, portable backup or external manifest codec | Fixture only |
| Process vs device | Transactional rollback and post-commit reopen | Visible original or committed state; resolve indeterminate by original receipt | Process-exit fixtures above, independent replica control below | Torn writes, controller caches, power removal, filesystem flush failure: **NOT RUN** | No power-loss claim |

Capacity is a per-environment deployment check, not a count of handles
currently in the process. The [DBI manifest](dbi-manifest.yaml) requires 16
free slots. The expanded reference 76 + Conversation 3 + R2 3 needs 98,
not the default 96; with the additional numeric 13 it needs 111. Include
all prefixes, simultaneous migrations and any optional deltas before open.
A clean small fixture does not authorize an expanded deployment.

## Restore, compatibility and replication

1. Preserve the authoritative, closed cut **and** the exact retained CAS
   set. #834 uses a trusted out-of-band manifest including both historical
   document@1 and document@2, all three object bindings and the publication
   frontier. Stage into a new directory. Refuse interruption, missing,
   short, long or corrupt bytes, changed profile/frontier, incomplete
   database or a well-formed substituted binding. Check the unopened file
   before open and logical identities after reopen. Never silently repair
   the source or substitute the latest revision.
2. Keep the ID ledger, exact source rows and publication evidence. Remove
   only the disposable Summary row on a working copy. A fresh reader must
   reject the incomplete view before a separate rebuild; compare all
   fingerprints afterwards. The [retention contract](canonical-content-storage-roadmap.md)
   still governs every retained dependency. Do not equate this local
   experiment with a supported portable backup format or rollback across
   independent durability domains.
3. Treat capability, key order, encoded bytes, store incarnation and
   publication generation as separate checks. Restore to a new handle;
   local transaction activation, live pins, locks and caches are not
   reusable. No witness1 conversion, AMDR downgrade, cross-machine native
   integer migration or new wire version is implied.
4. [#837](https://github.com/LimiNode/agent-memory-cpp/blob/60e082c306da74e2fb7db6a9057aad40f2b01d2b/guides/experiments/2026-12-15-replica-reopen.md)
   uses an **isolated** upstream executable, one synthetic bootstrap batch
   (135 mutations; 29,250 bytes), a separate apply cursor and replay.
   Both pre/post-commit process exits, replica-only extraction, missing CAS,
   missing view, rebuild and exact reopen were checked. This is not live
   capture of the original journal. A future single-writer / read-replica
   profile still needs admission, continuity and snapshot completeness,
   CAS delivery, supported table families, rebootstrap and an independent
   fencing protocol. A copied lease does not authorize another writer.
   Agent Memory sync remains unsupported, even after removing native calls.

### Compatibility by role

| Role | Required when opening, restoring or replicating |
| --- | --- |
| Canonical data | Keep every retained revision resolvable. An incompatible reader must refuse, never rewrite or silently lose evidence. Require an audited migration before changing the supported format. |
| Runtime journal | Preserve exact occurrences, order, original receipts and guard identities. Replay does not grant permission to execute a side effect. |
| Derived publications | Match versioned recipe, winner, dependency manifest and exact sources. Rebuilding a view is not a replacement for retained publication history. |
| Search indexes | Rebuild only from a complete retained source cut and matching artifacts. Publish and pin the new generation before exposing it; never silently mix layouts. |
| Models, codebooks and CAS | Preserve immutable content identity, length, model/space and layout dependencies. A replicated descriptor alone does not deliver the bytes. |
| Local caches | Discard and rebuild. Never replicate process-local addresses, cursor state or live pins. |
| Ownership and fencing | Re-establish authority independently after restore. A historical lease, epoch or activation cannot automatically promote a replica. |

## Controlled extension and dependency gates

| Slice | Reuse and extension | Persisted impact / existing controls |
| --- | --- | --- |
| [#832](https://github.com/LimiNode/agent-memory-cpp/pull/832) RuntimeEpisode | One bounded, printable-ASCII, single-batch recipe and the Conversation destination. When a published unit or projection disappears, fail unavailable; use stale for demonstrated revision/lifecycle change and not-found only for a genuinely absent publication. | No workflow state or new DBI. Keep old Conversation row fingerprints, mixed v1/v2/v3 and original receipts through later appends. |
| [#835](https://github.com/LimiNode/agent-memory-cpp/pull/835) A / B / C | Historical UTF-8 batches via structural segmentation; exact mixed Conversation, R2 and document/CAS adapters; nested typed roles through the same Summary and v3 manifest. Roles select, never authorize. Check every admitted input before final K. | Test-only recipes and decoding. Recompute only the requested derived view. Keep the existing ASCII recipe, source encodings and historical episode tests. |
| [#836](https://github.com/LimiNode/agent-memory-cpp/pull/836) D | Existing public query and retriever, binary signature registry and flat index. Representation identity includes threshold/model and bit layout, not just dimension. | Re-encode candidate signatures and rebuild the index, not canonical content. Retain the three unchanged baseline tests. Does not implement or qualify the proposed #772 interface. |

The [#831 gate](https://github.com/LimiNode/agent-memory-cpp/pull/831)
starts with **322 production references in eight files** at this main cut,
including types and flags. No growth is an intermediate control, not
release acceptance. Require zero on the combined tree, no native fallback,
no substitution of owning copies for borrowed reads, real relocated
packages, old/new byte and comparator parity, and a matched performance
comparison. The baseline intentionally fails the strict gate. Managed
ports need a separately pinned, reachable upstream commit; the combined
[mdbx-containers #348](https://github.com/LimiNode/mdbx-containers/pull/348)
candidate is a qualification point, not an accepted upstream version.
The [historical compatibility test](https://github.com/LimiNode/mdbx-containers/pull/346)
precludes assuming transparent compatibility with every upstream tag.
A separate [dependency Draft #838](https://github.com/LimiNode/agent-memory-cpp/pull/838)
changes the container gitlink and its historical consumer gate, not the
flat libmdbx provider or defaults. Mixed container headers in the OLD
program stalled creation before any snapshot; pair each static library
with its own header-only dependency. The directional audit must cover
only the exact historical dependency trees. Even seven process results
prove a historical replay only, never a post-numeric migration.
Do not integrate the evidence ref as a stable dependency. Re-pin after the
narrow upstream merges and repeat the actual composed checks. In particular,
the v1.0.1 tagged-value and positional configuration controls failed
against both previous upstream main and the candidate. A major prerelease
or an explicit compatibility plan still requires owner review.
The separate search owner retains Compact Generation and layout changes.

### Managed implementation and cohabitation

[Port #839](https://github.com/LimiNode/agent-memory-cpp/pull/839) removes
the baseline production references in stages (322 → 161 → 49 → 0). See
[paired screens and byte checks](https://github.com/LimiNode/agent-memory-cpp/blob/09ee5932479618be327e250785a3a548f5dce9e2/guides/experiments/2026-12-15-managed-storage-qualification.md).
On that implementation Linux GCC Release and separate C++ ASan/UBSan
passed 131/131 each, Windows MinGW and MSVC 35/35 scoped tests each,
seven relocated C++17 programs and four public retrieval checks passed.
**Performance parity is not established**: the warm 256-root traversal
improved, but on 2,048 roots × 8 edits the fresh-process first page p95
was 200.23 → 222.11 ms and the first traversal 220.82 → 236.83 ms.
Neither passed the 100 ms first-page gate.

[Managed artifact readers #840](https://github.com/LimiNode/agent-memory-cpp/pull/840)
qualify the narrow metadata and Holds adaptation separately. The first
full build exposed a private reader in the public header probe. Compile
the two non-installed headers independently with their private dependency;
do not expose the backend to public headers. The corrected narrow Linux
cut passed 135/135. This concerns #755 → #770 and the required #758/#760
parts with #828; #784 remains a separate successor of #770.

### Combined checks (not merge vehicles)

- The metadata-only subset of #840 on #839 + #770 passed 131/131
  GCC CTests and the strict gate, tree
  `9e07f000e40aeb537468a6c406ef4bcaee9ae0cc`. It does not depend on
  Holds. Keep #784 after #770. Bring the needed #758/#760 parts and
  #828 separately; do not merge the historical chains or paired bases.
- [Current #841](https://github.com/LimiNode/agent-memory-cpp/blob/a2ff594b60db078c5fe48afa7e6c912a0734daa2/guides/experiments/2026-12-15-current-occurrence-screen.md)
  experiments with dense temporary state only. Fresh first-page
  allocation count fell from 20,489 (#839) to 2,073; requested bytes
  fell from 4,739,136 to 4,624,416. **No reliable latency improvement**
  over #839 in a three-way test. Ordinary native / #841 first-page
  p95 216.27 / 227.39 ms in a separate matched run. Keep both gates.
- Local composition tree `c24bf50af81574320a3450d0612cb30a9b1e77a4`:
  #755 + #770, scoped Holds prerequisites + #828, #784, #831,
  #838–#841, #832 and the #834–#837 fixtures at the inventory heads.
  Keep both sides' implementation sources and private install exclusions.
  GCC Release **139/139**, strict zero, negative controls and DBI manifest
  passed. The installed include tree contained no internal header.
  Against #348 the separate sync executable repeated the 135-operation
  replica/replay check, including the three retained objects and Summary
  rebuild. These are local results, not GitHub or production sync evidence.
- The same combined tree, #838 and #839 independently passed the
  seven-process OLD/NEW check from `52004324bc0d2b07c3657245195db349dd391774`.
  Canonical snapshot SHA-256 `bc29c115cbd644c83837853df9f382105154b178d10f35b3a9f0fab6cc5d97cc`.
  Expected exits `0, 0, 24, 0, 23, 0, 0` include interruption and
  controlled refusal. **HISTORICAL_ONLY**. Post-numeric migration:
  **NOT EXECUTED**.

## Remaining decision points

- Review bounded bug fixes on their actual bases. Do not merge historical
  or evidence stacks to pick up a single change. Recheck protected jobs
  and exact merge trees after any refresh.
- [#779](https://github.com/LimiNode/agent-memory-cpp/pull/779) passed the
  joint local installed-package checks on Windows and Linux (2/2 each).
  Private hosted D1: **NOT RUN**. Do not use public CI or local evidence
  to discharge that gate.
- [#691](https://github.com/LimiNode/agent-memory-cpp/issues/691) remains
  **OPEN / ROOT_CAUSE_UNKNOWN**. A silent run is not a diagnosis. Capture
  the incident per the [#748 runbook](mdbx-importer-msvc-crash-capture.md) or agree an explicit risk disposition with the owner.
- Require the applicable retention, recovery, supported provider, performance,
  source-profile and installed package gates above before a release proposal.
  No merge, version, tag, migration, sync or feature activation is authorized
  by this document.
