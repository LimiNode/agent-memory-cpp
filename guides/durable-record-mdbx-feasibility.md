# R2: MDBX Durable Record feasibility, not a persisted profile

Status: **EXPERIMENTAL TRANSACTION PROBE / PHYSICAL PROPOSAL**.
Baseline: Agent Memory main `07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`.
Semantic inputs: Early Runtime Core R0 (#729), R1 neutral journal, ADELIA D1
`30a27a22e4163e505ee7b6cae04667b7dd6d3186`. The probe does not implement these APIs,
read real ADELIA data or select a deployed layout. No production profile is adopted.

## Physical candidate for review

An adapter retains the existing shared `MdbxStorageContext`; a typed journal
operation owns its write transaction. Do not introduce a connection,
transaction or database interface in the public journal. Namespace and prefix
are separate: logical refs retain the store namespace, while host-chosen
physical prefixes select a verified, compatible profile. Neither is silently
rebound on reopen. Illustrative table kinds, not assigned DBI names:

| Named DBI candidate | Lookup / order | Required value information |
| --- | --- | --- |
| Profile and heads | Typed row discriminator, exact scope and stream | Marker/profile/digest versions, durable quotas, store incarnation, last storage frontier; stream next-sequence and full qualified tail digest |
| Immutable records | Scope/stream prefix followed by big-endian unsigned sequence | Owned canonical bytes, schema-qualified content digest, predecessor, commit frontier and original batch ID/index/count |
| Original commit receipts | Exact scope-qualified batch identity | Committed frontier, original expected heads including guard-only heads, and exact ordered membership |

Use unambiguous length-framed scope and stream bytes for exact prefix seeks;
preserve the numeric suffix order across octet boundaries. Logical
identities and original owner bytes are never truncated, case-folded or
replaced by a bare hash. Before implementation, measure MDBX's native key
limit for the selected geometry and test all supported identity limits. If
direct bounded keys cannot cover the required D1 profile, review a
collision-verifying dictionary/ordinal layout or a narrower explicit
compatibility policy. Do not silently drop valid D1 input. Separate immutable
layout/wrapper version, payload profile/version and qualified digest version.

One transaction probes or initializes the complete selected layout with an
explicit operation; reopen must use no-CREATE probes and leave absent,
partial or incompatible profiles unchanged. An append transaction verifies
all CAS operands and duplicate ID rules, reserves quotas, writes records,
heads and original receipt, and advances one local storage frontier. Reject
exhausted or invalid input without advancing the frontier. Commit failure
with unproved state is indeterminate; fresh read lookup distinguishes
verified receipt, absent and unavailable. It never dispatches external work.

Read from one MDBX snapshot per call, with bounded physical bytes/rows and
owning output. An owning, instance-bound frontier token never retains a
read transaction. Historical selection must exclude newer record/receipt
generations and reject foreign tokens. A range may stop on a budget only
with its specified continuation and without returning unchecked bytes.
Do not substitute a checksum of the selected record for D1 prefix validation;
R3 needs independent evidence for the entire required integrity semantics,
including reopen and linked membership. Uninterpreted schema bytes are
not a damaged record.

## Capacity proposal

The [owner manifest](dbi-manifest.yaml) has expanded reference peak 76,
default max_dbs 96 and minimum free slots 16. The illustrative addition is
three named DBIs per enabled Runtime instance. Expanded + Runtime would be
79/96 with 17 free; expanded + one 3-DBI Conversation profile + Runtime
would be 82/96 with 14 free and is therefore **not** admitted by default.
That exact composition would need at least 98 slots if there are no other
tables/reserves; the host must account for its actual simultaneous profiles
and snapshot/migration reserves. This branch neither changes the manifest
nor allocates part of its reserve. Evaluate a two-DBI variant only with measured
cursor locality, capacity and descriptor compatibility; no table sharing
with canonical Conversation entries or resource/knowledge stores is proposed.

## Reproducible process probe

[Standalone probe](../tools/durable-record-feasibility/CMakeLists.txt) uses
three disposable fixture tables, a host-owned marker and exact fixed inputs.
It checks subprocess death after a first uncommitted record and after commit
without acknowledgment, fresh-process head/record/receipt parity, a stale
guard-only authority head, duplicate conflict, and concurrent writers from
the same heads. Its ASCII keys and receipt notation are not a wire proposal.
It uses the checked-in dependency pins when configured below:

```sh
git submodule update --init external/libmdbx external/mdbx-containers
cmake -S tools/durable-record-feasibility -B .build/runtime-record-r2 \
  -DAGENT_MEMORY_MDBX_DEPS_MODE=BUNDLED -DCMAKE_BUILD_TYPE=Release
cmake --build .build/runtime-record-r2 --config Release
ctest --test-dir .build/runtime-record-r2 -C Release --output-on-failure
```

Local result: **PASS (1/1, 1.17 s)**, Windows x64 MinGW GCC 15.2 Release,
Python 3.14, `mdbx-containers@b28ce3a9`, `libmdbx@fc8b8e46`.
The evidence covers subprocess termination only, with the fixture's default
sync settings and a local filesystem. No claim is made for OS or power loss.

Not covered: a full R1-backed MDBX adapter, profile grammar/collision proof,
measured key and budget bounds, prefix corruption policy, historical cursors,
real D1 export/replay, installed deployment, filesystem/device power loss,
or migration. Formalize and review these before turning the probe into an
opt-in storage profile. No Conversation DBI or production setting changes.
