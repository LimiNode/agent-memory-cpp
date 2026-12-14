# THQ4 ordinal and interval ADC: internal C++17 candidate

Status (2026-12-11): implemented and locally checked, not product or release
qualified. The candidate builds only with `AGENT_MEMORY_BUILD_RESEARCH_TESTS`;
its header is not installed. No index schema or default changes.

The frozen native benchmark first entered at
`9bd438f310f70316853bd638db55282b2a39fe35`; the canonical ordinal writer was
last changed on the base at `348efbd24e088e2e59728df622750f89fad7c8eb`.
The new candidate shares the packed level extraction and interval-distance
primitive with that benchmark. Existing benchmark scores remain FP32; the
library-side reference uses binary64 costs and accumulation, without claiming
bitwise FP32 rank agreement. No historical receipt was rerun or relabelled.

- Use strict `x > threshold` with three nondecreasing FP32 thresholds per
  coordinate. A tie stays in the lower ordinal. Packed symbols use little bit
  order, zero padding, and 96 bytes for 384 dimensions. The thermometer
  control has 144 bytes at that dimension.
- The L1 distance between the ordinal values equals Hamming on the
  corresponding three-bit thermometer symbols; XOR+POPCNT on two-bit ordinal
  symbols is not equivalent.
- Interval ADC sums the squared distance to the closure of each selected
  interval; it is not reconstructed cosine or a certificate for exact FP32
  rerank. Query preparation and row/scoring limits are separate.

GNU 15.2 and MSVC 19.44 Release, C++17: the focused CTest passed on both. It
checks threshold equality, all 16 thermometer pairs, the five-coordinate tail,
24 independent clamped-interval scores, literal byte caps and malformed
inputs. These are native reference checks; hardware-optimized throughput,
generation-qualified threshold identity, batching in routed search, and fresh
qrels still require evidence. The two production decision arms remain direct
shared INT8 versus THQ4 prefilter followed by the same INT8 scorer.
