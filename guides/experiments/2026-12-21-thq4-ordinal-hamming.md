# THQ4 ordinal thermometer distance — 2026-12-21

Scope: internal C++17 research kernel, not a Search profile, persistent
format, metric default or claim about the latency of a full search.
See the [interval ADC profile](2026-12-11-thq4-interval-adc-library.md).

## Contract and falsification

For the three ordered thresholds in each coordinate let level
`a = count(x > threshold)`. Its thermometer has bit `j` set exactly
when `j < a`. Levels `a, b` disagree on exactly `abs(a-b)` thresholds.
Sum this count over coordinates. Packed-bit XOR is wrong (levels 1 and
2 differ in two packed bits but one threshold). Interval ADC uses a
continuous query and different costs. Neither replaces the other.

Use the existing ordinal bytes unchanged (low pair first, zero high
padding). At 384 dimensions each side needs 96 bytes, versus 144 for
a separate thermometer. Compare only after validating identity of the
model, preprocessing/coordinate transform, dimensions and representation
on **both** sides. Byte views do not provide this evidence. Do not feed
arbitrary binary projections or serialized BinarySignature words here.

One caller-sized output per row bounds memory independently of the byte
budget; use bounded batches. No allocation, sorting or deduplication.
Preflight covers exact extents, byte budget, empty batch, nulls,
overlap with output and every partial tail. Failure leaves output
unchanged. Valid dimensions 1–4096 imply a maximum distance of 12,288.
A forced AVX2 request requires CPU/OS support and at least 32 bytes per
row (125 dimensions). The automatic path otherwise falls back to scalar.
No target-wide ISA switch is needed. The SIMD loop uses byte SAD on
four masked planes and a scalar remainder; it never loads a partial
vector. GNU/Clang reuse BinarySignature's AVX2 feature check. MSVC x64
checks CPUID and XCR0 because the binary popcount backend itself does
not offer MSVC AVX2. Neither implementation changes BinarySignature.

The same identity holds for any nested thermometer. Three levels
would require a distinct model/validation rule (reject 3); five need at
least three bits per level and a different unpacker. Neither can be
silently treated as THQ4. No such input is required for this transfer.

## Reproduction

Configure with tests and `AGENT_MEMORY_BUILD_RESEARCH_TESTS=ON`, JSON
off, Release. Build and run the test targets with
`ctest -C Release -V -R "^agent_memory_(binary_signature|thq4_(interval_adc|ordinal_hamming))_test$"`.
Check automatic, forced scalar and forced SIMD against both the existing
`ordinal_l1` and independently expanded BinarySignature distances. Cover
all 65,536 byte pairs, misalignment, padding, threshold equality and
odd/even vector boundaries through the maximum dimension. Only wide
rows on supported hosts should report AVX2.

Local x64 GNU 15.2 and MSVC 19.44 Release: 3/3 tests each, wide AVX2;
a GNU linked control wrapping the CPU support predicate to always return
false reported scalar and passed the same ordinal test. This is a gate
control, not a physical pre-AVX2 CPU. Both installs excluded the internal
header. With research off, GNU built and ran the existing signature
test and the static archive had no ordinal scan symbol. No end-to-end
speedup follows from these equality tests.
