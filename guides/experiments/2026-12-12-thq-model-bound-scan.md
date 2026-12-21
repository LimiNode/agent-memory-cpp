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
thresholds, and malformed padding and byte-budget refusal. Preparation owns
the costs and profile, not the rows. Controls destroy the temporary model,
mutate the query and transform, reorder the borrowed rows, and change the last
threshold by one binary32 step. An empty batch cannot bypass identity. Both
scanners reject an impossible result count before reserve: at stride one even
`SIZE_MAX` rows would otherwise fit the declared byte budget. No model selection,
trained-corpus quality, throughput, API stability, or durable layout is claimed.

Copy assignment also has to preserve this binding if allocation fails.
The isolated failure test uses one and two coordinates, both accepting a
zero byte. The original memberwise assignment on `beddc199` could report
the old cost (4) under the replacement profile (expected 5) after a
caught `std::bad_alloc`. Copy the replacement table before publishing
either member. Inject each allocation failure, verify both operands,
reject the foreign profile and retry. This is exception safety, not a
concurrent mutation guarantee.
