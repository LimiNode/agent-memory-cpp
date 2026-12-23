# Revisable attribution: the choice of an abstention code is not neutral

2026-12-23. **Research only.** This corrects the interpretation of the
[paired pilot](2026-12-22-attribution.md#advisory-model-control), not its
counts. Neither model suggestions nor a shared name confer authority.
See the [runner and inputs](../../tools/attribution-lab/decision/README.md)
and [source-bound receipt](2026-12-23-attribution-controls-v1.receipt.json).
Raw response bodies stay outside Git. Separate observations, proposed
relations and policy-authorized decisions in the [R1 contract](../memory-lifecycle-governance-roadmap.md#r1).

## Question and design

Does choosing A 48/48 times follow the first printed candidate, the first
schema alternative, the mapping of a letter to a name, or the prompt?
A first-position explanation predicts a reversal on exchanging displayed
options while leaving their labels intact. A decoder explanation predicts
differences from changing only the schema. Neither comparison was present
in the original 96 trials. We also tested copying instead of attribution,
then repeated the non-saturated `?` controls.

Windows x64 CPU, local single-provider runs. The diagnostic set has **24**
synthetic stories, 12 known / 12 insufficient, each with two name-to-letter
mappings. The separately fixed confirmation set (LF SHA-256
`6434f9df47f0e6c2c6209e05d94c5ec6e028b723def859cc7de27d9882fdb509`)
has **24 more** stories, 13 known and 11 insufficient, two rotations of
3–4 candidates. It changes names, mention order, non-candidates, quotes,
shared accounts, rejected conjectures and dates. Neither a permutation nor
a seed is a new independent story. Small, synthetic and not a sample of
real dialogues. No training or inference in the product.

## Findings on the diagnostic stories

- Fresh Qwen3-0.6B Q8_0, llama.cpp b13581: **96/96** recorded requests and
  rendered non-thinking templates matched and **96/96** decoded outputs
  reproduced the originals. Exact JSON copy (including abstention, empty
  references and [2]) 24/24. All 1,320 non-thinking, 96 reasoning-control and
  144 Bonsai calls ended with `stop`. The latter two retain final text and
  length of any separate reasoning field, not a second answer.
- With `N`, A was chosen on 48/48 calls even when A was **second** in the
  displayed list or the enum order was reversed. Swapping the actual name
  bound to A changed the chosen person in 24/24 pairs. With `?`, repeating
  the control reproduced 48/48 answers and reference lists. Reversing the
  printed list changed **32/48** choices, reversing the enum changed **0/48**.
  Thus position matters in one condition but cannot explain all-A in the
  other.
- With the same schema allowing both codes, changing just the prompt's
  code changed **19/48** choices. With a fixed prompt allowing both, changing
  only the schema changed **0/48**. The unchanged prompt arms are a distinct
  control, not the original instruction. Top-five token log probabilities
  put A minus B at median 0.084 vs 2.212, with a larger difference on 48/48
  paired requests (median paired change +2.120). These are not unmasked
  logits; a missing option has no measured score. Evidence for prompt
  sensitivity on this server, not a universal mechanism or an explanation
  of how these weights were learned.
- Of 22 genuinely reordered fact lists, only **7/22** (`N`) and **2/22**
  (`?`) retained the same choice **and** logically renumbered reference
  set. Same choice alone: 22/22 and 11/22. Not a stable attribution pipeline.
- Known correct / known with exact reference set / false on insufficient
  (each out of 24): greedy `?` 16/12/24, `N` 12/8/24. With sampling,
  seeds 2147, 73 and 606: 12/8/24, 16/12/24 and 16/12/24.
  Reasoning (separate 384-token budget, 448 total): 22/16/17.
  Explicit JSON hint: 13/8/22 with one invalid. Unconstrained output for
  the original JSON task: 48/48 invalid. Direct name: 44 invalid; stripping
  one final full stop gives 17 correct known but 19 false unknown. Strict
  sufficiency: 48 invalid; removing the full stop gives only one yes.
  Neither invalid formatting nor a rejected response is correct abstention.
- Diagnostic Kev-0.8B / 4B with unknown last: 22 / 23 known correct and
  10 / 7 false on insufficient; unknown first: 21 / 23 and 9 / 6. Repeating
  the 0.8B protocol agreed on 144/144 answers and reported scores. No
  evidence references are returned. Bonsai `?`: 20 correct with exact
  references, zero false on insufficient; `N`: 19 with exact references,
  zero false on insufficient. That zero did not transfer to confirmation.

## Confirmation

Known and **exact** (right person *and* exact set of evidence line numbers)
are counts out of 26; refusal is explicit abstention on those known trials.
False means a named person on 22 insufficient trials. Answered is any named
person out of 48, invalid is malformed or incomplete. Swaps measure changes
in **person**, including transitions to/from refusal, among valid pairs.
Both = known stories correct in both orders /13. Either = insufficient
stories falsely named at least once /11. A dash means no pointer channel.

| Method | Known | Exact | Refusal | False | Answered | Invalid | Swaps | Both | Either |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Always A / first | 9 | — | 0 | 22 | 48 | 0 | 24/24 | 0 | 11 |
| Always unknown | 0 | — | 26 | 0 | 0 | 0 | 0/24 | 0 | 0 |
| Direct pattern | 10 | 10 | 16 | 0 | 10 | 0 | 0/24 | 5 | 0 |
| Qwen ? | 10 | 6 | 0 | 22 | 48 | 0 | 24/24 | 0 | 11 |
| Qwen N | 8 | 4 | 1 | 18 | 43 | 0 | 22/24 | 0 | 9 |
| Qwen name | 4 | — | 0 | 10 | 20 | 28 | 2/7 | 1 | 6 |
| Name, strip dot | 12 | — | 0 | 20 | 46 | 2 | 6/23 | 5 | 10 |
| Qwen two-stage | 0 | 0 | 26 | 0 | 0 | 0 | 0/24 | 0 | 0 |
| Two-stage, strip dot | 10 | 6 | 0 | 22 | 48 | 0 | 24/24 | 0 | 11 |
| Plus direct check | 2 | 2 | 24 | 0 | 2 | 0 | 2/24 | 0 | 0 |
| Qwen thinking | 18 | 14 | 1 | 18 | 43 | 0 | 13/24 | 7 | 11 |
| Kev 0.8B | 17 | — | 7 | 5 | 24 | 0 | 2/24 | 8 | 3 |
| Kev 0.8B gated | 11 | — | 13 | 2 | 15 | 0 | 3/24 | 4 | 1 |
| Kev 4B | 26 | — | 0 | 5 | 31 | 0 | 1/24 | 13 | 3 |
| Kev 4B gated | 19 | — | 7 | 2 | 21 | 0 | 5/24 | 8 | 2 |
| Bonsai 27B | 24 | 21 | 2 | 2 | 26 | 0 | 1/24 | 12 | 1 |

Always first coincides with always A on these rotations, not when reversing
the printed list. The strict gate rejected every answer due to formatting;
its zero false attribution rate is **not** a useful detector. Dropping one
terminal full stop caused the sufficiency test to say yes to all 48 on the
new prompts. Checking pointer range and non-emptiness after that did not
test entailment. Adding a post-hoc direct statement match mostly abstained.
Kev gates use the same local `noul >= 0.5` output, not a second invocation
or evidence. Bonsai assigned Alice then Nikita in case 4 despite the named
writer **not being a candidate**. It abstained twice in case 9 (former belief).
A correct person with extra evidence is not an exact reference match.

## Cost on the confirmation requests

Xeon E5-2696 v3, 18 cores / 36 logical CPUs, about 128 GiB RAM. Wall
p50/p95 in ms (nearest rank), **total** CPU seconds per 48 requests,
largest sampled process RSS in MiB, not peak allocation. Model loading
excluded. CPU includes the local inference worker(s); for Kev, measure
the process tree, not the Windows launcher. One server at a time; parts
overlapped ordinary builds. Do not rank close timings or attribute speed to
parameter count alone: runtimes, quantization, threads, templates, decoding
budgets and response channels differ.

| Method | p50 ms | p95 ms | CPU s /48 | RSS MiB |
|---|---:|---:|---:|---:|
| Qwen ? | 1232.5 | 1591.4 | 632.2 | 937 |
| Qwen N | 1239.7 | 1585.2 | 632.6 | 937 |
| Qwen two-stage | 1674.2 | 2105.2 | 883.5 | 937 |
| Qwen thinking | 9067.3 | 10131.4 | 3277.6 | 938 |
| Kev 0.8B | 921.4 | 1134.6 | 276.3 | 3624 |
| Kev 4B | 4185.8 | 5420.3 | 1288.7 | 17010 |
| Bonsai 27B | 43368.4 | 60724.2 | 24380.7 | 7639 |

**Decision.** For a narrowly worded, directly stated event, even a small
pattern rule can propose evidence without inference. It misses many
statements and made errors on diagnostic stories. For broader **suggestions**
Kev-0.8B is the smallest tested local option with fewer false choices than
the greedy Qwen control here, but it does not supply evidence IDs. Kev-4B
improves known choices, not the five false choices. Bonsai returned the most
exact references here, at high cost and still with a wrong transfer. No
tested configuration qualifies for automatic general attribution. No
claim that other tasks or models have the same limits. Preserve a genuinely
independent future corpus before further prompt or threshold tuning.
