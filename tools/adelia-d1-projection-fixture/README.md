# R3/A: ADELIA LocalFile → historical R1 projection control

This is a standalone, opt-in C++17 consumer. Agent Memory core does not build
or include ADELIA; ADELIA core does not depend on Agent Memory. Only this
fixture links the installed `agent_memory::agent_memory` package and the
upstream `adelia::durable` target. It is not a production adapter or an
alternative execution journal.

The fixture uses the real [ADELIA LocalFileDurableStore](https://github.com/LimiNode/adelia-cpp/blob/30a27a22e4163e505ee7b6cae04667b7dd6d3186/src/adelia/durable/file_store.hpp)
from a clean `30a27a22e4163e505ee7b6cae04667b7dd6d3186` checkout. It writes
fixtures only in a dedicated temporary directory, never in the supplied
source checkout. A producer commits an authority seed and one interleaved
workflow/attempt/workflow batch with a guard-only authority head. Independent
consumer processes recover the closed log, read the exact selected positions
and check complete original membership before publishing any projection.

The host provides a **trusted retained original proposal** separately from
the caller's selection. Here it is reconstructed from fixed fixture inputs,
not retrieved from a durable sidecar. Before first admission, the fixture
compares the complete ordered guard list with that original and compares
D1-confirmed members with its exact positions, digests and bytes. A negative
control omits only the guard-only authority head before the destination has
the batch; the original membership remains valid, but publication is refused.
D1 public exact reads **do not return the original guard list**. The fixture
does not claim that member evidence authenticates guards or parse private
D1 file bytes to fill the gap.

Proposed upstream seam for discussion: a bounded committed-batch lookup by
exact `DurableBatchId`, with an indivisible bounded ordered list of original
expected heads (including guard-only heads) and a bounded ordered member
page/continuation bound to that same receipt. Refuse when either evidence
budget or verified recovery state is insufficient; report a missing commit
only when the source has verified absence. Do not return an empty guard list
for an unknown or unreadable receipt. D1 retains ownership of recovery and
proposal encoding. This seam is not available in the pinned upstream and
does not block a future R3/B adapter.

## Run from the repository root

Use the same compiler/ABI for the Agent Memory install and this consumer.
Use separate out-of-tree build paths and an independent ADELIA checkout.
Use a CMake generator matching the chosen toolchain throughout.

```sh
git clone https://github.com/LimiNode/adelia-cpp.git /path/to/adelia
git -C /path/to/adelia checkout --detach 30a27a22e4163e505ee7b6cae04667b7dd6d3186
cmake -S . -B .build/runtime-r3-producer -DCMAKE_BUILD_TYPE=Release \
  -DAGENT_MEMORY_ENABLE_MDBX=OFF -DAGENT_MEMORY_ENABLE_JSON=OFF \
  -DAGENT_MEMORY_BUILD_TESTS=OFF -DAGENT_MEMORY_BUILD_EXAMPLES=OFF
cmake --build .build/runtime-r3-producer --config Release
cmake --install .build/runtime-r3-producer --config Release \
  --prefix /path/to/runtime-r1-install
cmake -S tools/adelia-d1-projection-fixture -B .build/runtime-r3-adelia-fixture \
  -DCMAKE_BUILD_TYPE=Release -DADELIA_SOURCE_DIR=/path/to/adelia \
  -DCMAKE_PREFIX_PATH=/path/to/runtime-r1-install
cmake --build .build/runtime-r3-adelia-fixture --config Release
ctest --test-dir .build/runtime-r3-adelia-fixture -C Release --output-on-failure
```

## Observed / not claimed

- **TESTED** locally with Windows x64 MinGW GCC 15.2.0 and MSVC 19.44 Release,
  C++17, matching builds of the R1 package at
  `92b1d4a6b76b6da84c134fa3bfd80d9202061eec`, Python 3.14:
  standalone CTest `adelia_d1_projection` passed on both (1/1 each). ADELIA
  source is unmodified and its dedicated durable target is the one linked.
- **Corrective R1 retest:** the same standalone CTest passed (1/1) in C++17
  Release on Windows x64 MinGW GCC 15.2.0 and Python 3.14.3, using the
  relocated install from `7b4ac8317fff6c81974e80f786229411ccb73365` and the
  same clean ADELIA pin. It checks that work-budget exhaustion returns no
  frontier pin and that a successful capture supplies the pin used for both
  pages. The original guard-omission control still runs before admission.
  The earlier MSVC result is for the earlier R1 package only.
- The fixture verifies exact original membership and qualified predecessor,
  opaque binary bytes including NUL and high bytes, semantic-profile
  nonrecognition distinct from verified storage, and a bounded pinned range.
  An unavailable source, missing member, incomplete membership or stale
  guard produces no partial publication. D1 rejects both same-content and
  changed-content duplicate batch IDs.
- On the same destination instance, projection retries only count as
  already published after comparing the stored commit's original guards,
  ordered refs, exact record bytes, digest and membership. A different guard
  or content with the same receipt ID is refused. This is a fixture/report
  status, not a change to D1 or neutral-store Conflict.
- ADELIA file hashes are checked before/after both consumer processes.
  This is **clean-log recovery**, not a general read-only filesystem API:
  D1 recovery can reconcile incomplete tails. Do not point the fixture at
  existing execution files. Each fresh consumer constructs a fresh R1
  instance; destination idempotence is verified within that instance only.
  No runtime dispatcher, provider, or workflow execution target is linked.
- **NOT RUN / NOT IMPLEMENTED:** durable destination/outbox, its restart or
  acknowledgment-loss qualification, streaming export/bounds for arbitrary
  owner histories, all D1-compatible identities/profiles, R3/B over MDBX,
  deployment or OS/power-loss testing. This neither adds ADELIA headers to
  the library nor changes any D1 wire bytes.
