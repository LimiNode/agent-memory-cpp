# Additional scale transfer — freeze after DE dev, before test-b retrieval

This supplements the [original protocol](PROTOCOL.md). The 1M scale,
DEV results including the full 152, and NFCorpus have already been seen.
Do not count those as new observations here. This follow-up tests
whether the conclusions about teacher overlap on a large index transfer
to different **German questions**, not relevance or answer quality.

- Use the public [MIRACL topics](https://huggingface.co/datasets/miracl/miracl/resolve/5be20db9509754dadad47689368639fcec739c00/miracl-v1.0-de/topics/topics.miracl-v1.0-de-test-b.tsv)
  (SHA-256 `450757a2af9b9e0d810f7ce1871d7570efb1d2d9ef14a8384a58ea4109b876c6`).
  712 lines; the text-only preflight found one repeated normalized
  question and two overlaps with dev despite disjoint IDs. In file
  order, keep the first occurrence of each nonempty NFKC, casefolded,
  whitespace-collapsed text not in dev. Check vectors against one
  another and **all** six previous sets before retrieval. Stop on
  exact vector collisions; do not rank then filter. Use the same
  multilingual E5-small encoder and fixed query prefix. Do not fetch
  hidden labels, infer negatives or submit to a leaderboard.
- Use the unchanged DE 1M corpus and index inputs, with the original
  FP32 metric. The population deliberately includes dev positives,
  not a guaranteed positive for a new question. No re-fitting, no new
  threshold or model. Managed mapped read, 4096 B, one FP32 per value.
- One quality pass in file order; no warm-up, no timing claims or
  selection by latency. Check exhaustive ordered Top-10 against an
  independent blocked FP32 calculation, separately report ordering
  and membership disagreements including numeric near ties.
- Fixed alternatives: direct INT8 and LSQ32; each then FP32 at 128;
  full THQ128 and THQ256 then FP32. Bank8 5k. FF16 and FF32 A8192 at
  528 and 5k; FF32 A16384 at 5k. Direct FP32 finals, also test FF32
  A8192 at 5k through THQ128. IVF2048 at 262144, 393216, 458752
  through THQ128 and FP32. Keep short pools.
- Report all arms: FP32 set overlap / (10 × eligible questions),
  exact ordered matches, topics with any loss, with ≥2 losses and
  worst loss, paired FF16/32 differences at both caps. Use the same
  99% screen, not an activation rule. Include paired query bootstrap
  intervals as descriptive only. No replacement configuration if a
  screened candidate misses this target.

## Similarity diagnostic, before ranking

After embedding and before executing the transfer screen, the maximum
cosine to the previous 305 German dev queries was .995778. Exact ID /
normalized text and bitwise embedding disjointness do not exclude
paraphrases. Preserve the full primary set and all fixed configurations.
Additionally report overlap and worst losses on the subsets whose
maximum cosine to dev is below .95 (699) and below .90 (678). No
change to fitting, timing or the primary 99% screen. These cutoffs
were chosen **after** looking at query similarity but not rankings;
they do not guarantee semantic independence.
