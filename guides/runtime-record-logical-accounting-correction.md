# CODE-202: R1/R2 logical accounting

Status: **R1 extraction and regression controls; R2 profile decision pending**.
Independent Audit B reproduced the discrepancy on R2 #747 and Verified
Recovery #762. The audited journal uses the experimental `AMDR0001`
descriptor. The R1 extraction preserves the existing R1 charging and API;
it does not change a persisted profile.

The one-byte scope, stream, batch, profile and payload fixture costs 150
bytes for the member envelope, 134 for the receipt (including its 8-byte
publication ordinal), 1 for the batch key and 34 for a newly written
stream identity. Admission needs 319 bytes; R2 #747 charged 311. The
receipt includes all original guards, even for streams the batch does not
write. Guard-only streams do not add a retained stream identity. This is
logical accounting separate from returned bytes, physical verification
work, MDBX capacity and process memory.

## Persisted compatibility proposal

Do not append under corrected accounting to an `AMDR0001` journal. Its
`State.retained_bytes` is lower by eight bytes per committed batch. A
code-only change to new appends would leave a mixed accounting history.

Recommend a fresh-only opt-in `AMDR0002` profile, conditional on the owner
confirming that no legacy experimental journals must be supported. It
would keep all three DBI suffixes, the key/value grammar outside the
descriptor marker, and the same logical limits. The descriptor digest
binds all row checksums, so this is not an in-place marker rewrite.
`ExistingOnly` would refuse `AMDR0001` as incompatible;
`CreateOnly` would refuse an existing profile without replacing it. The
old binary would likewise refuse `AMDR0002`. Preserve historical journals,
fixtures, and the exact code needed to read the old profile. Do not copy
them into the new path, rewrite markers, or migrate automatically.

If existing experiments need durable access in the new backend, qualify
a separate checked conversion/recomputation procedure before any profile
change. Neither option is authorized by this document. The disposition
must be approved before changing the persisted marker.

## Qualification after the decision

Run the shared independent R1/R2 matrix with batch and retained ceilings
isolated; verify no receipt, record, head or ordinal change on refusal.
Reopen before the next admission and after the result. Add negative
controls for an unchanged, nonempty old profile and for an exactly
exhausted reopened new profile.

For Verified Recovery, sum the verified original receipts, envelopes
(using the verified wire payload length, not an owning copy), batch keys
and distinct written stream identities under the same logical charge.
Prove complete coverage first, then compare the independently reduced
total with persisted `State.retained_bytes`. A validly checksummed state
with a plausible but incorrect retained counter must not return a recovery
receipt. This recovery check is a separate open gate, not evidence that
the current backend audits all logical state.
