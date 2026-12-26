# Recovery Artifact Storage: local Raw profile proposal

- Status: **SPECIFIED FOR REVIEW; NOT IMPLEMENTED OR QUALIFIED**.
- Decision proposal: 2026-12-10; evidence base `07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`.
- Owner: [Artifact and provenance](artifact-provenance-roadmap.md).

An acknowledged recovery intent containing a required artifact needs more than
a digest or verified read: the exact bytes must already be published and
protected from collection. ADELIA keeps authority over operations and recovery.
Retained rollback evidence is not permission to retry, act or compensate.

| Mechanism | Reuse / extension |
| --- | --- |
| [Artifact, BlobDigest, ArtifactBinding](../src/agent_memory/domain/Artifact.hpp) | **REUSE.** Artifact identifies decoded bytes. Binding identifies an immutable source-revision relationship; its retention class is not a runtime hold. Neither ID proves current publication. |
| [FileRawBlobStore](../src/agent_memory/storage/FileRawBlobStore.hpp) | **REUSE** content addressing, exclusive staging, non-clobbering visibility and whole-object verification. **EXTEND** with bounded binary results and separate platform durability evidence. The existing string-view writer and range methods stay unchanged. |
| [MdbxArtifactCatalog](../src/agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.hpp) | **REUSE** exact binding/receipt and pending-ingest recovery semantics. Existing GC candidates are report-only and do not account for runtime holds. |
| [Verified hydration](verified-artifact-hydration.md) | **REUSE** exact binding/digest checks and fail-closed read behavior. **EXTEND** with a bounded, finalized publication identity. Hydration is not authorization. |
| Publication hold, release and fenced eligibility | **NEW** capability of an explicitly selected recovery profile. Do not equate retention class, a successful CAS probe or a remembered pathname with a hold. |

## Exact identity and bounded access

A publication reference is scoped and identifies the immutable binding and
exact, finalized publication receipt in its catalog namespace, plus expected
ArtifactId, digest and size. Reuse an existing receipt identity if it can be
qualified and exposed without changing the catalog contract; otherwise review
the new receipt identity with the profile. A hold is keyed by the publication,
scope and an owner-issued stable obligation, not filename, wall clock or
library instance. Multiple holds and bindings may retain the same bytes.

Illustrative C++17 boundary; names, result DTOs and representation are proposed:

```cpp
ArtifactPublicationResult publish_and_hold(
    const RecoveryArtifactAccess&, const RecoveryArtifactIntent&, ByteView bytes,
    const RecoveryArtifactWorkLimits&);
RecoveryArtifactReadResult read_verified_range(
    const RecoveryArtifactAccess&, const ArtifactPublicationRef&,
    std::uint64_t offset, std::uint64_t length,
    const RecoveryArtifactWorkLimits&) const; // owning ByteBuffer on success
RecoveryArtifactHoldResult find_hold(
    const RecoveryArtifactAccess&, const RecoveryArtifactHoldRef&) const;
RecoveryArtifactReleaseResult release_hold(
    const RecoveryArtifactAccess&, const RecoveryArtifactHoldRef&,
    const RecoveryArtifactReleaseEvidence&);
```

The host authorizes each operation and supplies trusted scope/policy inputs.
Bound input, returned range, physical verified bytes, temporary buffers,
metadata rows and recovery scans independently. Check offset/length arithmetic
before work; zero is never unlimited. The binary path should reuse the Raw
verification loop, write from a borrowed view and fill the owning buffer from
the same verified open stream. Do not force a full-body string copy or a
second scan. No change to decoded-byte hashing, Raw bytes, ArtifactId, AMCE,
AMXR or existing public signatures.

Distinguish invalid or denied, unpublished or missing binding, finalized
receipt with missing body, corrupt, unavailable, and exhausted budget. Bytes
only accompany successfully verified results; absence of a body for a live
hold is a recovery incident, never permission to substitute a newer revision.

## Publication and collection must share a fence

The first experiment uses a private fixture namespace with a single catalog
owner and no unmanaged writer or collector. For shared content, liveness
includes every binding and hold in that physical root, not just the requesting
scope. Incomplete closure is unknown, never permission to delete.

1. Register a pending publication and hold reservation against the content
   identity in one metadata transaction. If a collector already owns its
   deletion claim, return busy/unavailable; an earlier probe is not proof of
   safety. Pending reservations protect staged and already deduplicated bytes.
2. Publish without clobbering, verify the expected bytes under a bounded I/O
   budget, then finalize the publication and hold together in metadata. If
   a file exists without finalization, reconcile the original pending
   publication instead of inferring ownership from its filename. Missing or
   mismatched bytes never produce a ready hold.
3. Only a finalized hold allows the external runtime to publish a referencing
   intent. If acknowledgment is lost, look up the original hold or runtime
   commit. A hold survives ambiguity. An absent intent lookup alone does not
   exclude an in-flight writer: before abandonment the owner must establish
   that no writer (including a retry) can commit the intent.
4. Release only the named hold with explicit owner authorization and
   reconciliation evidence. Preserve the release receipt. An interrupted or
   unverifiable release is resolved by lookup; no TTL releases a hold and
   no release affects another hold or live binding.
5. Initial GC stays report-only. A later destructive experiment would need
   the complete liveness recheck and an epoch-qualified deletion claim in the
   same metadata transaction that excludes new reservations and publications.
   No reuse of that content slot until unlink and claim outcome are reconciled.
   A candidate list, grace period or filesystem snapshot cannot close this
   race. No destructive operation is approved here.

File publication and MDBX commit are distinct durability domains. The
ordering permits extra bytes or retained holds after a crash. It does not
authorize acknowledgment of an intent without a retained exact publication.
The first **process-restart-only** experiment uses an isolated same-volume
Raw directory and committed local MDBX state, with no device, mount or OS
loss. Record platform, filesystem and MDBX flags. Future power-loss/device
claims require separately qualified file-data, directory/publication and
database sync order on each selected platform. Existing Raw CAS does not
promise these guarantees. No cross-backend ACID or automatic repair.

## Qualification before adoption

| Controlled scenario | Required observation |
| --- | --- |
| Binary NUL/high bytes, empty and oversized ranges; wrong expected digest | Byte-for-byte success including valid empty output; exact refusal with no bytes for invalid or exhausted reads |
| Child terminated after reservation, before visible file | Reopen preserves pending ownership; retry may stage bytes; no finalized hold or eligible runtime intent |
| Child terminated after file visibility, before metadata commit or during finalization | Reconcile the original pending work; no duplicate binding/hold or unresolved intent admitted; unclaimed orphan remains report-only |
| Missing, corrupt, unavailable or unpublished exact body | Distinct refusal; no substitution; an unresolved live hold remains protected |
| Release vs two independent holds and a retained binding | Explicit release changes one hold; all remaining liveness is honored |
| Collector enumeration vs reservation/finalization and then runtime intent | Test both orderings with deterministic barriers; either the hold wins, or reservation cannot return success until the claim is reconciled |
| Intent committed with lost acknowledgment, then reopen | Same exact receipt found, hold remains; no replay of external effects. Unavailable lookup keeps the hold |
| Recovery/index scans stop at limits | Explicit incomplete/retry frontiers and no collection decision from incomplete evidence |
| Device/power-loss and backup | Separate qualification, not evidence from child termination or injected exceptions |

All new controls are **NOT RUN**. Next slice: an isolated process fixture with
report-only GC and an additive bounded binary path, independent of Current
serving, ANN and the public Conversation API. Metadata layout and DBI budget
require separate review before a persisted implementation. No existing
catalog or Conversation DBI is repurposed.
