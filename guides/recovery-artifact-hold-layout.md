# R4.2 recovery artifact hold metadata

Status: **physical proposal for review; not implemented**. This narrows the
[Raw recovery profile](recovery-artifact-storage-proposal.md). It does not
activate a schema, extend GC authority, or change existing storage bytes.

## Ownership and identity

Select one catalog and one file CAS root exclusively managed by a trusted
host. Bind the overlay descriptor to an existing AMXR logical catalog
identity, a host-issued nonzero 16-byte incarnation, and the catalog prefix.
Location is configuration, not identity. The host must give the same physical
root the same catalog/overlay owner; the marker does not authenticate a path
or discover an unregistered writer. No mixed deployments with uncontrolled
binders or collectors are supported by this first profile.

- `RecoveryPublicationRef` qualifies an immutable catalog binding with the
  catalog identity/incarnation and the exact source revision, artifact digest
  and decoded size. The current public catalog exposes `receipt_finalized`,
  not a separately addressable receipt ID. Give the R4 overlay its own immutable
  finalized receipt keyed by the exact binding ID; a successful CAS read is
  not that receipt. The first slice admits one publication per binding.
- `RecoveryHoldRef` adds scope and an owner-issued stable obligation key to
  that publication. Require independent authorization per action. IDs do not
  confer access. Replay of a reservation compares the complete original input;
  a different tuple conflicts. Reuse of a released obligation is a refusal.
- Recovery release requires the owner's exact qualified runtime receipt or
  explicit abandonment evidence under its admission fence. A missing runtime
  receipt or elapsed time alone is insufficient. Persist an exact bounded,
  versioned opaque owner-evidence field, not a reconstruction from current head.

## Proposed physical layout

One fresh bytewise DBI, `<catalog_prefix>_recovery_hold_exp1`. `N` is
`be16(length) || bytes`, each ID component 1–256 bytes with no normalization
or truncation. These are **profile caps**, independent of per-call work
limits. `B` is a `be32(length)` frame, capped at 4 KiB for external descriptor
and release-receipt fields. Fixed raw SHA-256 digests are 32 bytes;
unsigned counts, sizes and revisions use `be64`. Reserved/unknown status,
layout or closing evidence version refuses. No stored path or CAS bytes in
publication/hold rows.

| Key | Value before row digest |
| --- | --- |
| `D` | `AMRH0001`, `B(AMXR catalog)`, incarnation[16], `N(prefix)`, five quota words |
| `S` | revision, publication count, hold count, retained metadata charge, pending hold count |
| `P || N(binding)` | `N(source revision)`, decoded SHA-256, size, state (`0` pending, `1` finalized), finalization revision (zero while pending) |
| `H || N(binding) || N(scope) || N(obligation)` | state (`0` pending, `1` active, `2` released), reservation revision, release revision (zero unless released), `B(release receipt)` (empty unless released) |

Quota words limit publications, total hold rows including releases, pending
holds, logical metadata bytes and decoded object bytes. Validate transitions
against the pending hold count. Writes increment revision only on actual
changes. Count/check logical encoded
metadata bytes before mutation; no implicit zero-as-unlimited behavior.
Row seal: `SHA256("agent_memory.recovery.hold.exp1" || binding || be16(key size)
|| key || body)`; `binding` is empty on `D`, otherwise SHA-256 of the entire
sealed descriptor. The seal detects accidental mismatch, not authorized or
malicious recomputation. Require all known fields, exact lengths and no tail.

Largest key: `1 + 3 * (2 + 256) = 775` bytes. Check native key size before
creating or opening; the R2 experiment measured 2,022 bytes with explicit
4 KiB pages but only 102 with the convenience geometry. R4 local measurement
is **NOT RUN**. A dedicated Raw catalog plus overlay uses seven DBIs (23
slots minimum with 16 reserve); expanded + Conversation + R2 goes from 82
to 83 (99 minimum). The expanded total already includes the six catalog
DBIs. Existing `max_dbs` is untouched; refuse insufficient host capacity.
These are proposed capacity calculations, not a manifest reservation or
real cohabitation fixture.

## Atomic boundaries and restart

1. Strict create/open the overlay; do not repair a partial or wrong profile.
   Reserve the original publication and first hold together in a metadata
   writer transaction. The exact tuple determines same/conflict. A bounded
   binary path into the existing catalog admission must reuse its ingest
   receipts and Raw publication; do not stage an independent copy of the object.
2. Verify the exact catalog metadata and body through bounded operations.
   Finalize the existing publication and activate the initiating hold in one
   overlay transaction, rechecking that the catalog receipt is finalized and
   still exact in the shared MDBX snapshot. A restart may see pending with
   no bytes, pending with bytes, or finalized. Reconcile only the selected
   original reservation; the current unbounded `recover()` is not a suitable
   per-request API. No fabricated binding if the exact one is unavailable.
3. An additional hold on finalized evidence has its own reservation and
   verified activation. A failed/missing/corrupt read never silently releases
   any hold. Release writes only the named row and its closing receipt;
   same-evidence replay is read-only. Distinguish definite pre-commit refusal
   from unknown commit and re-read the exact receipt for reconciliation.
4. Report-only GC joins the catalog's binding/pending evidence and immutable
   overlay publications with active and pending holds. Per-root scope of
   liveness includes other callers. Incomplete work, broken cross-reference,
   catalog mismatch or unavailable metadata yields unknown, not collectible.
   A verified release is not a deletion decision. A future delete fence
   would need independent review; this proposal has no delete operation.

Bound per-call scanned rows, encoded metadata bytes, verified CAS bytes and
returned bytes independently. Compare exact identities before issuing work;
on exhausted verification expose no bytes and make no liveness claim. Add
separate process controls for reservation, CAS visibility, finalization before
intent, committed intent before ack and interrupted release. Include two
holds for one publication, a second binding of the same bytes, and replay
with changed evidence. All controls are **NOT RUN**. This is not a cross-
backend transaction, automated repair, or a power-loss qualification.
