# Model-bound THQ interval score control

Internal continuation of the THQ4 interval-squared oracle. A prepared query
is identified by SHA-256 of the fixed `agent-memory.thq4.strict-ordinal.interval-squared.v1`
tag, transform digest, little-endian u32 dimension and little-endian binary32
thresholds in coordinate order. The transform producer or verified generation
must supply the digest for its model. A borrowed buffer is not provenance.

The bound scanner reuses the packed-ordinal lookup approach explored in
`thq_fastscan_kernel_benchmark.cpp` at `decb81a5`. This slice unrolls each whole
byte but does not group or quantize the four additions: that would change the
scalar rounding order. The scalar scanner remains the oracle. The packed
ordinal bytes, strict `x > threshold` rule and tail validation are unchanged.

The focused test covers exact scalar/packed parity for 17 rows in each of
dimensions 1, 4, 5, 7 and 384, a digest generated independently from the
specified input bytes, rejection of equal-shape foreign transforms and
thresholds, and malformed padding and byte-budget refusal. No model selection,
trained-corpus quality, throughput, API stability, or durable layout is claimed.

Audit B CODE-306 was replayed on this final tree with an independent mixed-
coordinate fixture. The fixed-coordinate and fixed-LUT source mutants both
fail the regular test and the independent fixture on GNU and MSVC; the
unmutated source passes both. The exact commands and exits are retained in
[`adc_check.txt`](../audits/2026-12-11-implementation-b/search/adc_check.txt),
with source hashes and the model-bound identity controls above left unchanged.
