# Stable dot cancellation control (CODE-302)

This opt-in internal control uses the compensated binary64 dot primitive
shared with explicit cosine. It compares raw dot scores without normalization
and breaks computed ties by numeric ID. No installed API, default, persisted
descriptor, or historical query result changes.

The independent Audit B fixture uses `(1,1,1)` against
`(2^25,1,-2^25)` and `(0.5,0,0)`, with mathematical scores 1 and 0.5.
GNU x64 on Windows selected each tested legacy backend (Scalar, SSE2 and
AVX2) and produced 0 for the first row in dimensions 3, 8 and 9. Sequential
binary64 retains the middle term for `2^25` but loses it for `2^100`. The
compensated reference returns 1 for both exponents in all six permutations;
the test also checks an exact `FLT_MAX * FLT_MAX` binary64 result and numeric
ID tie order. The existing independent cosine oracle is rerun unchanged.

This is numerical conformance, not a throughput or retrieval-quality result.
Compensation is not a claim of exact summation for arbitrary input. Legacy
ranking remains unchanged; performance and any future product selection must
be qualified separately.
