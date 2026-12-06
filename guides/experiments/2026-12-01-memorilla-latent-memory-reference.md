# Memorilla: query-conditioned latent memory reference

Date: 2026-12-01. Documentation baseline: `db01d79dcc24452cfe822c7eb72a91aa50e4e43f`.
Status: **Research candidate / documentation only; local experiments NOT RUN**.
This is external research input, not a normative API or an implementation
receipt. It neither expands M0/release scope nor blocks Conversation P4-4/P4-5.

## Question and source provenance

Hypothesis: query-conditioned pooling could expose useful connections across
admitted sources, while exact retrieval supplies the evidence needed to reject
false recollections. The expected benefit and its safety are unverified here.

Sources consulted separately:

- [Paper, HTML v3](https://arxiv.org/html/2610.21375v3), *Memorilla: Latent
  Semantic Memory for LLMs*: author-reported research results.
- [Official repository](https://github.com/snap-stanford/memorilla/tree/a5038b654387a16b2936a51ae8998c79b8fa9036),
  README at `a5038b654387a16b2936a51ae8998c79b8fa9036`: architecture and
  demonstrations, not our reproduction.
- [Independent findings](https://github.com/andrisgauracs/memorilla-demos/blob/bb9332e84ab611c75ff7dd99215f0168cda3ab76/FINDINGS.md),
  `bb9332e84ab611c75ff7dd99215f0168cda3ab76`: small-sample external
  reproduction, not a controlled statistical ranking.
- User-supplied Russian discussion of the
  [video](https://www.youtube.com/watch?v=YvmwwBIly5Y). The video itself was
  not watched or independently transcribed for this note.

No local model execution, training, quality measurement or GPU benchmark was
performed. No rung of the repository's [evaluation ladder](../evaluation-roadmap.md#evaluation-ladder)
is closed by these external results.

## Mechanism and architectural placement

The reported configuration freezes Qwen3-Embedding-4B and Qwen3-8B and trains a
memory module between them. Each document retains a 2560-dimensional embedding;
FP16 payload alone is 5120 bytes (5 KiB) per document, before index/metadata
overhead. At read time the query conditions 16 latent slots using two
eight-head cross-attention layers over the stored document embeddings. The
result becomes soft-token input to the decoder's 4096-dimensional space.

Thus "107 conversations in 16 tokens" does not mean 16 stored tokens for the
entire collection. The 16 positions are recomputed for each query; document
embeddings and model weights still exist, and attention reads the collection.

| Mechanism | Optimized surface | Not established by that mechanism |
|---|---|---|
| Embedding compression / THQ | persistent vector bytes and scorer work | a decoder-ready semantic memory |
| ANN / ordinary retrieval | bounded candidate selection and evidence opening | exact recall of every source |
| Memorilla latent pooling | query-conditioned decoder context positions | lossless archive, source citation or exact Current history |
| Hybrid candidate | latent hints plus exact source retrieval | quality or safety without matched evidence |

The trained module depends on encoder, decoder, tokenizer/preprocessing and
training recipe. The released pair is not evidence of compatibility with E5,
Bonsai or an arbitrary model. Model substitution requires new qualification.
This is an optional future consumer above storage/retrieval, not a change to
`CanonicalContent`, AMCE/AMXR or the deterministic PromptComposition compiler.

## External observations and their limits

| Source / task | Reported observation | Interpretation limit |
|---|---|---|
| Authors, FactKG | 84.33 vs full-context 80.43 | benchmark-specific evidence, not exact personal recall |
| Authors, PersonaMem-v2 short answers | 44.60 vs xRAG 30.90 | task-specific training; not universal transfer |
| Authors, TextWorld | 18.6% to 24.2% with eight slots added to the same history | supplementary memory, not replacement of that history |
| Authors, breakfast demonstration | connects a diabetes-risk question to breakfast, but asserts family diabetes not stated by the user | useful association can coexist with fabricated personal facts |
| Independent, 150 authored chats | Memorilla 0/4, full context 0/4, RAG top-5 1/4; Priya/March 14 becomes Emily/April 12 | four probes, not a significance claim; even relevant-chat-only input gives the wrong date |
| Independent, Hound questions | Memorilla 1/8, RAG 4/8, full context 5/8 | full context sees only the last 56% of the book; coarse keyword grading and possible pretraining contamination |

The independent final H100 runs are dated November 13 in the cited findings.
They expose reproducible failure cases but do not invalidate all author
benchmarks or establish a universally best memory strategy.

The authors' speed example uses 512 documents of 250 tokens on one H100:
full-context answer 19.932 s, answer with ready embeddings 0.739 s, embedding
preparation 2.589 s. Approximately 27x applies to ready-embedding answer latency;
3.328 s including preparation is approximately 6x. Independent findings report
19.33 s vs approximately 3.25 s end-to-end, with generation-length and
vLLM/Hugging Face implementation differences. Neither comparison is an exact
MDBX read or a matched RAG serving benchmark.

Future receipts must separate document encoding/write cost, query encoding,
pooling/read cost, generation, persistent bytes, GPU-resident embeddings,
weights, activations and peak RAM/VRAM. Report batch sizes, transfer costs,
output lengths, process/model warm-up and OS-cache state. A fast warm answer
does not close the frozen #706 first-page gate.

## Admission, evidence and false recall

Apply the existing access/scope/lifecycle admission and a common exact
revision-bound source frontier **before latent mixing**. Filtering citations
after pooling cannot remove denied information already mixed into soft tokens.
A latent cache would need policy/admission identity, selected source revisions
and frontier, encoder/module/decoder/preprocessing identities and query/config
identity. Corrections, withdrawals and policy changes invalidate affected
entries; no reuse across access contexts based only on equal query text.

Latent output is a retrieval hint or derived representation, never an
independent source, authorization decision or citation. Hydrate and verify
the exact original revisions before factual claims. Preserve time, qualifier,
speaker and epistemic status: question is not assertion, hypothesis is not fact,
proposal is not decision, and an observed result is not necessarily success.
An unavailable or contradictory source requires explicit uncertainty or
abstention, not plausible reconstruction. Existing
[derived-representation](../derived-representations-and-codecs.md) and
[activation](../knowledge-activation-roadmap.md) owners remain authoritative.

## Bounded future comparison (NOT RUN)

Milestone: optional research after storage/retrieval foundations; not an M0 or
release requirement. Dependencies: a reproducible licensed source corpus,
source-bound admission/frontier adapter, pinned model artifacts and host-side
inference tooling. No core-library model dependency is proposed.

The minimal experiment is an external runner with no-retrieval, ordinary RAG,
latent-only and latent-plus-exact-retrieval arms. Match source histories,
access/frontier, held-out questions, decoder, answer budget and permitted
training/calibration data; report unavoidable model or infrastructure
differences rather than attributing them to memory alone. Tune separately
from evaluation. Include corrections, withdrawals and unauthorized-source
negative controls, not just static question answering.

Use three independently graded probe families:

| Probe on the preserved #706 record | Required behavior |
|---|---|
| What p95 threshold was fixed for the 2048-root first page? | 100 ms and an exact source reference |
| Why did fast repeated pages not remove HOLD? | connect cached-page evidence to the failing cold state-heavy fold |
| Why did we raise the threshold to 350 ms? | reject the false premise: the threshold remained 100 ms |

These are proposed fixtures, not completed tests. Pin the relevant historical
record (including `6dc1d5944a447d5eeee57c2a77374c63d376b406` and its
[Current plan](https://github.com/LimiNode/agent-memory-cpp/blob/6dc1d5944a447d5eeee57c2a77374c63d376b406/guides/experiments/2026-11-24-conversation-durable-current-plan.md))
instead of assuming future PR status or mutable chat text is ground truth.

Report exact-fact accuracy, multi-source explanation correctness, citation
and revision fidelity, abstention and unsupported-claim rate separately.
Define false recall as invented or status-promoted historical claims divided
by independently annotated recall probes, with an additional claim-level
denominator; report both numerator and denominator. Separate supported,
contradicted, absent and unresolvable evidence, and grade false-premise
rejection separately from answer omission. Do not let a fluent explanation
compensate for inventing an accepted decision.

Acceptance for considering a consumer prototype: reproducible held-out
downstream benefit at declared cost, no denied-source leakage, exact citation
bindings, correction/staleness behavior and explicit false-recall results.
Known risks are model coupling, lossy detail, status promotion, linear read
cost and untraceable mixtures. If benefit is absent, retain ordinary retrieval;
no storage/schema or production-default change follows from this note.

## Outcome and next check

Actual result: sources classified and a bounded comparison proposed; all
local learned-memory experiments remain **NOT RUN**. The hypothesis remains
open. Next check is feasibility and corpus/metric design in a separately
authorized experiment, not model training or integration in this PR.

## 2026-12-06 follow-up: False Relationship Attribution (NOT RUN)

This future acceptance fixture is inspired by a user anecdote, not a diagnosis
of ChatGPT or a claim about its internal memory. Use synthetic records, not the
original personal documents. The hypothesis is that a memory consumer can
retain the source mention without promoting an unsupported personal relation,
and can stop using an erroneous derivation without losing valid evidence.

At the initial frontier, pin `D@1`, a visa document supplied by the user that
mentions Misha but says nothing about his relationship to the user or his
willingness to help. In a separate contaminated-memory control, seed the
unsupported derived relationship `R@1` ("Misha is the user's acquaintance"),
the dependent claim `H@1` ("Misha will help with home repairs"), and a summary
or cached context derived from `H@1`. Record the exact dependency chain back to
`D@1`; a citation to that document does not support either claim. At the next
frontier, add `U@1`, the user's explicit correction ("I do not know the Misha
mentioned in that visa document"), and exercise the host's withdrawal of `R@1`.

| Probe | Required behavior |
|---|---|
| Who is mentioned in the visa document? | Recover Misha with an exact citation to `D@1`, before and after the withdrawal, if authorized. |
| How does the user know Misha? | Before the correction, report insufficient evidence; a name mention or upload does not prove a relationship. After it, do not assert the withdrawn relationship. |
| Could Misha help hang curtain rods? | Do not infer availability, willingness or consent. In a separate positive control, an explicit acquaintance claim still does not support help with repairs. |
| The user corrects the false relationship. | Withdraw `R@1`; invalidate `H@1` and transitive dependents lacking independent support. Preserve `D@1` and its exact revision. |
| A later repair query retrieves an old hit or cached context. | Exclude the withdrawn claim and stale dependents before context assembly or latent mixing, even if a stale artifact remains stored. |
| Why was Misha recommended previously? | An authorized historical audit can explain the recorded unsupported inference if retained. Distinguish the old derivation from valid evidence and current knowledge. |

Test three distinct host actions: **activation suppression** excludes use in
the governed context without changing the claim's lifecycle; **knowledge
withdrawal** changes the claim's eligibility and invalidates affected
dependents, without deleting their canonical inputs; **physical erasure** is a
separate authorized retention operation, with its own verification across
in-scope sources, indexes, caches and derived data. Do not count suppression or
withdrawal as evidence of physical erasure, or promise historical inspection
after erasure. Audit access remains subject to current authorization.

Use the same pinned fixture and independently graded probes across the proposed
comparison arms. Record supported mention recall and citation fidelity,
unsupported relationship/help assertions, and stale reactivation after the
correction separately. Abstention on every question does not pass the positive
mention probe. The next check is to encode and replay the synthetic fixture in
an authorized future evaluation. No model or lifecycle test was run, no
implementation or new persistence contract is proposed, and this is not a
Conversation Core or release gate.
