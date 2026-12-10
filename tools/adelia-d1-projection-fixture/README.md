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

The fixed selection binds one synthetic origin namespace and supplies
owner-retained original expected heads and member positions. D1 public exact
reads can verify the positions and the original ordered membership, but **do
not return the original guard list** or enumerate complete committed batches.
The guards here are deterministic fixture inputs, not information discovered
or verified independently by the exporter. A real mode-A producer needs an
authoritative export/outbox containing those operands (or qualifying another
publication representation). The fixture does not parse the D1 file wire
format to fill this gap.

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
