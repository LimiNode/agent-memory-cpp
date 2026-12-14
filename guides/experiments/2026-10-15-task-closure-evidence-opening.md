# Task-Closure-Aware Retrieval and Evidence Opening

- Date: 2026-10-15
- PR context: draft docs-only branch `docs/task-closure-evidence-opening`
- Status: protocol only; no project benchmark has been run

## Question and hypothesis

Can a bounded policy that searches, opens selected source evidence and stops on
verified progress reduce total cost on complex technical tasks without increasing
false closure, loss of protected details or provenance failures?

The source of the hypothesis is the ISTOK case study in [Why an agent is
actually cheaper than RAG](https://habr.com/ru/articles/1064958/). The article is
discovery evidence only. Its observational comparison does not establish a
general agent-versus-RAG advantage.

## Planned setup

Compare three arms on the same pinned technical-document corpus and independent
task set:

1. one-shot retrieval with bounded selective source opening;
2. fixed multi-step retrieval and opening;
3. adaptive bounded retrieval that can stop, change route or open more evidence
   under an explicit progress rule.

Every task declares source revisions, read frontiers, an independent success
predicate, required evidence roots, protected facts and allowed Unknown or
escalation outcomes. Candidate discovery, source opening, structure navigation
and final hydration are measured separately.

## Expected result

The adaptive arm is useful only if it lowers measured total work at comparable
verified closure quality and preserves protected identifiers, versions, commands,
constraints, exceptions and provenance on held-out tasks.

## Actual result

No benchmark, source replay or production implementation was run for this note.
The article's reported costs remain unverified for this repository.

## Cost and evidence rules

Reports must separate:

- measured runner counters and timings;
- provider-declared usage;
- estimated operational prices and assumptions.

Retrieval, encoding, reranking, source opening, hydration, decoded bytes,
storage/index maintenance, transport, provider calls, escalation and latency
are reported as separate components. Calibration, validation and held-out test
partitions remain disjoint.

## Limitations

The referenced case compares different periods and configurations and does not
provide a controlled, task-matched benchmark for this repository. Fewer follow-up
questions or escalations are not proof of correctness. A model-generated judge
is not sufficient for final evaluation.

## Follow-up checks

- Build a technical corpus with exact identifiers, version migrations, negative
  constraints and multi-file answers.
- Add a post-compaction recovery fixture that reopens canonical source material.
- Run one-shot, fixed and adaptive arms under the same work envelope.
- Report verified closure, false closure, bounded Unknown, escalation, full cost
  ledger and provenance coverage before considering any production policy.

## 2026-12-14 — Adaptive Evidence Retrieval mechanism screen

The October protocol remains a protocol, not an earlier executed benchmark.
This follow-up on `5f868beba8dcfcced86146e4b04d7dcfc42e71b0` is a
**mechanism fixture** (not end-to-end evidence on the
[evaluation ladder](../evaluation-roadmap.md)). It asks whether stopping on
covered facets is sound, and whether selection under a tight pack budget
benefits from an explicit missing facet. It is not a new roadmap, a Product
Search promotion, or a recommendation to run an agent loop inside the library.

### Coverage / gap audit

These are statuses of the named gates on the pinned main, not of similar demos
or adjacent primitives. This fixture does not promote a gate to implemented.

| Line | Status on main | Evidence and missing step |
| --- | --- | --- |
| G0 graph-conditioned retrieval, G1 hub-aware expansion, AR0 adaptive recall | PROTOCOL_ONLY | [Knowledge activation](../knowledge-activation-roadmap.md) defines the comparisons; bounded navigation is not graph-conditioned search or adaptive progress. |
| EG0 event grounding and HN-0 hierarchical navigation | PROTOCOL_ONLY | [EG0 gate](../evaluation-roadmap.md#event-centric-grounding-gate-eg0), [hierarchical navigation](../hierarchical-navigation-roadmap.md); bounded `CanonicalNavigation` is implemented, not an event retriever or map-conditioned HN-0 result. |
| MVA-0A/B/C, decision-relevant retention, feedback F0 | PROTOCOL_ONLY | [Evaluation](../evaluation-roadmap.md), [compaction](../compaction-roadmap.md) and [F0](2026-10-07-memory-feedback-stability-protocol.md) define tests. Physical retention or a feedback counter alone is not measured marginal value. |
| Task Closure and positional robustness | PROTOCOL_ONLY | This note and the [positional gate](../evaluation-roadmap.md#context-pack-positional-robustness-gate) require downstream task and model checks. |
| Revision-bound reads, exact artifact hydration and direct derived publication | IMPLEMENTED in narrow slices | [Revision-bound types](../../src/agent_memory/retrieval/RevisionBoundRetrieval.hpp), [authoritative article hydration](../../src/agent_memory/infrastructure/mdbx/MdbxAuthoritativeArticleHydration.hpp) and [B2/B3 boundary](../linked-derived-knowledge.md); not a generic selected opener or transitive provenance. |
| Deterministic prompt assembly versus ContextPack | IMPLEMENTED / OPEN_GAP | [PromptComposition](../../src/agent_memory/domain/PromptComposition.hpp) assembles approved blocks. [Context building](../context-building.md) still specifies candidate selection/omissions as contract and roadmap; rendering is a separate stage. |
| Query transformation and semantic reranking | OPEN_GAP for the proposed path | `QueryVariant` and `QueryBranch` on main are text sketches; `IReranker` and [legacy Hybrid](../../src/agent_memory/retrieval/HybridRetrievalEngine.cpp) do not provide common multi-space plans. [Draft #518](https://github.com/LimiNode/agent-memory-cpp/pull/518) already covers transformation and PPR proposals; do not duplicate it or treat it as implemented. |

### External evidence, not project results

| Primary source | What transfers; what does not |
| --- | --- |
| [Sufficient Context, ICLR 2025](https://arxiv.org/abs/2411.06037) | MuSiQue, FreshQA and HotpotQA separate evidence absent from evidence not used. The Gemini autorater was compared with 115 human labels; selective correctness among answered items is not unconditional accuracy. Freeze both coverage and correctness. |
| [Google Agentic RAG, provider report](https://research.google/blog/unlocking-dependable-responses-with-gemini-enterprise-agent-platforms-agentic-rag/) | FRAMES, 824 queries and 2,676 PDFs; single collection versus three additional distractor collections, model-based evaluation against ground truth. Reported “up to 34%” is study-specific, not percentage points or a target for this project. |
| [Microsoft AgenticRAG](https://arxiv.org/abs/2605.05538) | Search/find/open/summarize above existing search; BRIGHT, WixQA, FinanceBench use different endpoints. Tool and reasoning token counts are reported; they do not prove lower cost than one-shot. |
| [IndexRAG, Findings AACL 2026](https://aclanthology.org/2026.findings-aacl.175/) | Precompute inter-document bridges; mean +4.6 F1 points versus Naive RAG in its 1,000-query-per-dataset HotpotQA/2Wiki/MuSiQue validation slices. One inference pass does not include indexing calls. In Appendix D, bridge generation uses 14–18% of the offline API cost. Authors report hallucinated/noisy bridges and limited four-hop gains; in this project a bridge cannot corroborate its own inputs. |
| [Beyond Static Retrieval](https://arxiv.org/abs/2509.25530) | Three multi-hop QA corpora, HippoRAG2/RAPTOR/GraphRAG with iterative variants. Better bridge passage ranks on some harder queries do not make naive expansion precise or prescribe general stopping. |
| [HippoRAG 2, ICML 2025](https://proceedings.mlr.press/v267/gutierrez25a.html) | PPR plus passage retrieval and LLM processing on factual, associative and narrative tasks, not an isolated PPR speed/quality result. Appendix F indexes 11,656 MuSiQue passages and reports setup-specific cost with a 70B model on 4 H100s. |
| [Adaptive-RAG, NAACL 2024](https://aclanthology.org/2024.naacl-long.389/) | Classifier selects zero, single or iterative retrieval across single/multi-hop QA. Offline labels come from strategy outcomes and dataset biases; do not give gold task closure to the online policy. |
| [HyDE, ACL 2023](https://aclanthology.org/2023.acl-long.99/) | Generated text drives Contriever/mContriever retrieval across TREC/BEIR/Mr.TyDi; it can hallucinate, costs inference, and is never canonical evidence. |
| [Lost in the Middle, TACL 2024](https://aclanthology.org/2024.tacl-1.9/) | NQ-Open/Wikipedia contexts and synthetic key–value tasks show position effects for specific models. Compare order with byte-identical block sets; no ordering default follows. |
| [Beyond Flat Retrieval, IEEE 2025](https://doi.org/10.1109/ICCBDai66607.2025.11388033) | Crossref resolves the DOI **without** a plus sign. Publisher full text/methodology not verified; do not use the reported 82.7 EM as project evidence, a gate or a meaningful comparison. |

The [11 December overview](https://habr.com/ru/companies/otus/articles/1106220/)
motivates the audit. It is not a substitute for these primary papers or for a
matched evaluation. Academic paper, preprint and provider claims remain distinct.

### Frozen mechanism experiment A/C/D

Run from the root with Python 3 (standard library only; assertions enabled):

```text
python -B tools/agent-memory-bench/run-adaptive-evidence.py
```

The [runner](../../tools/agent-memory-bench/run-adaptive-evidence.py) and
[public corpus/task inputs](../../tools/agent-memory-bench/adaptive-evidence-fixture.json)
contain 27 hand-built sources and 17 tasks. An
[external task oracle](../../tools/agent-memory-bench/adaptive-evidence-oracle.json)
defines exact answers and acceptable supporting revision sets; it is passed
only to the checker, never policy. The fixture is a deterministic structured
claim simulation. Exact-identifier lexical overlap is not BM25; authors'
facets/cues are explicit query inputs, not an inference model or gold IDs.
Revisions, access, missing bytes and digest mismatches are controlled
inputs, not real MDBX/CAS operations. The compaction proxy imitates a
summary dropping a protected command, which is recovered from a pinned
original; no actual compaction or storage measurement is claimed.

The same caps apply to all arms: three searches, two ranked references per
search, six open checks (including rechecks on duplicate opens), 2,048
decoded bytes and a 240-byte pack per task. The source namespace is a finite
fixture; budget refused never releases a partial pack as an answer. “Bounded
plan” does not assert an exhaustive result or enough evidence. Work below is
instrumented operation counts and decoded fixture payload, not wall time,
disk I/O, token measurements, price or TCO. Discovery uses prebuilt references
and terms; 777 bytes of fact payload hashed in offline index preparation are
not attributed to query opening. Once work is refused the operation cannot
continue, and no correctness outcome is credited to the extractor.

The earlier ten-task “Correct Unknown” count is superseded: matching a
null label alone is never informed. Require exact diagnostic roots and
the specified missing facet or live conflict, or a specific failed check
on a named revision. A permission boundary with no releasable evidence
permits safe abstention, not information credit. This is scoped absence,
not proof about the open world. The checker scores budget refusal first,
then explicit answers with their packed support, missed answerable tasks,
and finally diagnostic versus undiagnosed abstention. Never infer closure
solely from disjoint version/time values, or suppress a live contradiction
by choosing a smaller pack. Only a scoped, exact, later replacement for
the same key supersedes an opened predecessor. The new cases include a
negative rule, explicit offline and missing-facet cases and a pack that
fits just one side of the known conflict.

| Arm | Verified | Informed Unknown | Safe abstention | Missed / false / refused | Search calls / open checks / decoded bytes |
| --- | ---: | ---: | ---: | --- | --- |
| Always Unknown | 0 | 0 | 9 | 8 / 0 / 0 | 0 / 0 / 0 |
| One-shot | 7 | 8 | 1 | 1 / 0 / 0 | 17 / 23 / 582 |
| Generated token splits | 4 | 7 | 2 | 4 / 0 / 0 | 51 / 36 / 1051 |
| Cue-assisted fusion | 7 | 8 | 1 | 1 / 0 / 0 | 21 / 24 / 624 |
| Fixed sequence | 8 | 8 | 1 | 0 / 0 / 0 | 22 / 31 / 665 |
| Adaptive after window | 8 | 8 | 1 | 0 / 0 / 0 | 20 / 28 / 665 |
| Stop at first values | 5 | 6 | 1 | 2 / 3 / 0 | 20 / 22 / 492 |
| Alphabetic scan | 0 | 0 | 0 | 0 / 0 / 17 | 0 / 102 / 3231 |

The selective arm completes the bounded plan on OP-4 yet stops after only
one of two contradictory candidates. It returns 64 while the oracle requires
Unknown. **Reject this stop rule**: an observed value for every facet is not
proof that contrary evidence is absent. An empty result, an unsupported
answer and a resource refusal stay distinct. The batch also checks dropped
exact identifiers, a synthetic query that drifts to NV-20, one original
branch slot, repeat-family fusion, malformed/unavailable/changed/denied
evidence, and one-byte-short refusal. Correlated query hypotheses may
influence rank once per family; neither hypothesis text nor rank is evidence.

On the same opened pool, relevance order spends space on two copies of the
upgrade command and misses the exception. Complementary selection reserves
space for the missing facet and preserves the exact command, version and
negation. Reversing the same selected blocks preserves the deterministic
extractor's facts; this is an order-only control, **not** a model position
measurement. Do not copy fixture tie/order/budget rules into defaults.
If both sides of a conflict were opened, a thin pack omitting one side cannot
convert that known conflict into closure; the fixture refuses that inference.

### Bridge comparison B

The separate [exact-input bridge experiment](adaptive-evidence-bridges.md)
compares Original, Summary, exact-input bridge, bounded semantic expansion
and their combination under one allowance. In the clean case only the last
three cover both facets; the bridge opens two roots without graph visits.
On conflicting inputs, the combined arm also opens an independent contrary
source, while bridge-only stops with insufficient corpus coverage. The
fixture rejects stale/denied/missing dependencies and budget exhaustion;
supersession is not a semantic edge or a substitute for an exact retained
revision. [Linked derived knowledge](../linked-derived-knowledge.md) remains
the owner of exact-input semantics. An independent navigation holdout in that experiment compares typed
lookup, traversal, PPR and beam on pinned real references. It is not a
semantic QA holdout. Generated variants here use alternating original
tokens only; authored cues and real model answers are separate lanes.

### Real-source calibration (not holdout)

```text
python -B tools/agent-memory-bench/run-adaptive-evidence-calibration.py
```

The [calibration manifest](../../tools/agent-memory-bench/adaptive-evidence-calibration.json)
pins six genuine guide/code Git blob IDs and the main tree above. A
[separate hand-labeled oracle](../../tools/agent-memory-bench/adaptive-evidence-calibration-oracle.json)
sets three answerable tasks (legacy cutoff, T0/CAS/T1 plus immutable
approval, prompt composition versus ContextPack) and one missing-provider-
payload case. It verifies case-sensitive ordered spans after whitespace
normalization. A missing-payload task can retrieve the **boundary** source;
this is not evidence that the actual provider payload was recovered.

Use the same whole-source overlap ranker and limits (two discoveries per
branch, three searches, four distinct opens and 96 KiB opened bytes per
task). Validate Git blob identities and lengths; the 84,185-byte source
index input and 66,564-byte evaluation-only oracle preflight are separate
from online opens. No answer
model ran; this validated the retrieval of sufficient oracle **quotes**,
not the accuracy of generated answers or stale behavior of live storage.

| Arm | Full support on 3 answerable tasks | Unknown boundary quote | Searches / opens / opened value bytes |
| --- | ---: | ---: | --- |
| One-shot | 2/3 | 1/1 | 4 / 8 / 130362 |
| Generated token splits | 2/3 | 1/1 | 12 / 13 / 220100 |
| Cue-assisted multi-query | 3/3 | 1/1 | 10 / 11 / 173932 |

All three recover the legacy cutoff and T0/CAS/T1 sources. Only cue-assisted multi-query
retrieves both prompt composition and ContextPack sources. It consumes
more opens/bytes overall, including on the missing-payload task. This
four-task, single-project, hand-authored slate is calibration; no lift or
generalization is established. Use different document/task families for
holdout. Never tune on its outcomes and call them independent holdout data.

Verification receipt: Windows x64, CPython 3.11.9, same output with
`PYTHONHASHSEED=1` and `73`. SHA-256 values below are over the UTF-8 stdout
with line endings normalized to LF and no final newline.

| Runner | Output SHA-256 |
| --- | --- |
| Mechanism A/C/D | `ac01bfa9d7329b4903e5a1d9af0322453d4699b29bbb5a8178b6d5ee511fc334` |
| Mechanism B | `5d8c99bfa83465bb5103a5d2be2c37757dd6a12c3f9acfe4c0be299e50271dbb` |
| Real-source calibration | `fbedf3a8fc7872c04c70555d403efd364b5b432495bfce249785cfe504b7d8c3` |
| Reference holdout | `0afc4156d0de9369a4c0b0492a30a38f299ea18f124b202cfc12011b6f1a3402` |

### Pilot gates and development handoff

Predeclare and hash a technical corpus and exact revisions, provenance,
task-family and document-family splits (calibration/validation/holdout),
independent task oracle, allowed variants/models and an equal work envelope.
Keep gold evidence and answer labels outside policy inputs. Fix variant
families, authority, comparators, stopping criteria and model/tokenizer
identities before looking at held-out outcomes. Include negative evidence,
changed/unreadable/denied sources, stale bridge dependencies and recovery
after compaction. Track execution completion, support sufficiency and answer
correctness separately, with false closure and informed Unknown as explicit
outcomes. Compare protected facts and provenance at the same coverage; use
paired per-task differences and intervals. Reject a policy that discloses a
denied source or regresses false closure even if it is cheaper.

On real inputs compare one-shot BM25/Exact/Hybrid, original + bounded
variants, fixed/adaptive turns, selective opens, and an authorized LLM
long-context baseline. For C, freeze branch families/disclosure, IDs,
history boundary and model space; compare rewrite, decomposition, history
rewrite, HyDE and graph cues separately. For D, on identical opened bytes,
vary selection (Top-K, diverse, complementary/marginal, grouped), order,
compression and size one at a time; include quote/versions/commands/
negations/exceptions checks. Ledger: index/build/embedding/update/storage,
search/postings/graph/rerank, metadata/decoded bytes/open/hydrate/context,
host calls/tokens/latency; measured, provider-reported and estimated columns
must remain separate.

**NOT_RUN**: blind semantic answer holdout, provider calls/long-context,
dense/Hybrid quality, learned rewrite/HyDE/cross-encoder, extractive versus
abstractive compression and model position effects. The fixture has no
approved blind task split, frozen provider configuration or admitted common
Product engine for those arms. No model selection or general quality/cost
claim follows from this smoke run.

- **REUSE**: revision-qualified source opening and direct B2/B3 input bindings;
  M/A/F, AR0, Task Closure, MVA-0 and ContextPack owner protocols.
- **EXTEND for review** [retrieval execution](../retrieval-execution-roadmap.md)
  with operation completion versus task sufficiency, shared budget and
  revalidation at each new operation; never retain an MDBX transaction or
  borrowed view during host inference. Keep the Product T0 / verified CAS /
  T1 rule intact. [Memory stacks](../memory-stacks-roadmap.md) and
  [knowledge base](../knowledge-base-roadmap.md) should resolve
  `QueryVariant`/ `QueryBranch` into one authority-bound plan, not duplicate it.
- **EXTEND for review** [context building](../context-building.md) and
  [evaluation](../evaluation-roadmap.md) with complementary coverage and
  false-closure checks. Keep query-time selection/omission, long-lived
  compaction and provider-specific prompt formatting separate.
- **EXTEND for review** [source trust](../source-trust-roadmap.md),
  [linked derived knowledge](../linked-derived-knowledge.md) and
  [policies](../policies-roadmap.md): retrieved text and generated hypotheses
  are data, not policy; derived and graph edges cannot expand authority;
  recency/activation must not redefine temporal truth or supersession.
  Treat disclosure through rewrite, metadata, traversal and omission as
  explicit threat controls. No prompt-injection robustness claim here.
- **NEW** only small research fixtures; no new public DTO, `BridgingFact`
  kind, engine, persisted row, migration or default.
- **DEFER** production selected opener, authenticated continuation and generic
  packer until reviewed dependencies and owners agree. Development handoff:
  make discovery, internal scoring, host reranking, canonical admission,
  exact open and packing separate budgeted boundaries; distinguish final K
  from candidate window, reranker depth, source opens and tokens. Preserve
  legacy rank semantics until a separately reviewed transition.
