# CODE-202: R1/R2 logical accounting

Status: **R1 extraction and fresh-only R2 implementation candidate**.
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

## Persisted compatibility decision

Do not append under corrected accounting to an `AMDR0001` journal. Its
`State.retained_bytes` is lower by eight bytes per committed batch. A
code-only change to new appends would leave a mixed accounting history.

The opt-in `AMDR0002` candidate keeps all three DBI suffixes, the key/value grammar outside the
descriptor marker, and the same logical limits. The descriptor digest
binds all row checksums, so this is not an in-place marker rewrite.
`ExistingOnly` refuses `AMDR0001` as incompatible;
`CreateOnly` refuses an existing profile without replacing it. The
old binary likewise refuses `AMDR0002`. Preserve historical journals,
fixtures, and the exact code needed to read the old profile. Do not copy
them into the new path, rewrite markers, or migrate automatically.

If existing experiments need durable access in the new backend, qualify
a separate checked conversion/recomputation procedure. No automatic
conversion is implemented by this candidate.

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
receipt. This recovery check covers the selected journal's logical state,
not filesystem or device durability, nor proof against coherent rewriting.

## Candidate checks

The R2 executable runs the same independent numeric fixture as R1, with a
fresh physical prefix per case and an actual reopen between fixture actions.
It checks single-batch limits 310, 311, 318 and 319 in both dimensions, then
the 950-byte case with multiple writes, a distinct new stream and an empty
guard-only stream. At the exact retained ceiling a subsequent write refuses
without publishing. A second fixture re-seals only the synthetic state row
with retained counters 311, 318 and 320 against a known 319-byte admission.
All three pass ordinary profile/cardinality checks but return `Corrupt`
without recovery evidence. The same fixture accepts the authored 319 value.

The companion `tests/infrastructure/mdbx/check_record_profile_versions.py`
takes two independently built `agent_memory_mdbx_durable_record_store_test`
executables: first the pinned AMDR0001 source `6bba3808`, then this candidate.
Each binary creates and appends to its own disposable profile. The other
refuses open, the new binary also refuses `CreateOnly`, and the author reopens
the original. Hashes of the exact ordered key/value rows in all three DBIs
must be identical across the refusals. The single-version suite tests
`CreateOnly` and `ExistingOnly` on a partial namespace, plus refusal of a
mismatched option against a complete profile.
