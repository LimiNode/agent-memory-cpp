# PM1: personal evidence across conversations

2026-12-21/22. Base `1682c0be`, protocol and synthetic panel `d02c7536`,
primary harness `2c15faa7`. Research only; see [inventory](../../tools/personal-memory-lab/AUDIT.md),
[protocol](../../tools/personal-memory-lab/PROTOCOL.md) and
[reproduction](../../tools/personal-memory-lab/README.md).
Evidence: contract tests, exact lexical reference and component measurements,
plus an end-to-end synthetic **lab** answer path. Native episode lifecycle is
a separate consumer control, not an installed cross-chat product or a service
benchmark. No product, storage, access or release policy changes.

## Hypothesis and rejection criteria

A discardable, scoped projection over versioned conversation evidence might
improve implicit continuations without a dedicated person store. Distinguish
the value of permission to see more sources from the value of structure.
Require exact source and release checks, no known unsupported proof or
disclosure on the relevant controls, and downstream benefit before adoption.
A field in a plan, a correct search result or a valid citation alone is not
a passing result.

The panel has 81 messages, 80 questions (58 answerable and 22 uncertainty),
24 topic families, explicit host bindings and a synthetic policy. K=4 actual
root messages, 1100-character evidence cap, same E5 embeddings and
BM25+dense fusion. C uses short JSON answers with citations. Paired intervals
are exploratory, clustered by topic. The protocol is fixed for generation,
not a blinded test of the rule author's own vocabulary. The 48 additional
formulations and role grammar change are diagnostics, not a held-out release
test.

## What the library actually covered

- Using the pinned mdbx-containers provider, native C++ imported 81 synthetic
  observations in ten conversations, published 81 individual episodes and
  two multi-message alternatives. Reopen preserved exact content/state roots,
  actors, observer and timestamps. Correcting source 32 invalidated (32,33)
  but not (34,33); tombstoning 33 removed both from Current. Historical
  retained the old revision. A second reopen did not revive either path.
  In this control all conversations share one synthetic storage scope;
  cross-chat selection is a **host** decision, not an atomic publication
  across unrelated access scopes.
- Current-read replay hydrated 1,633 authorized samples. With the same term
  stream, numeric tie order and explicit k1=1.2, b=0.75 the native
  ExactLexicalIndex / HybridRetrievalEngine reproduced Python BM25 top-4 on
  80/80 queries. The separate K=1 metadata test disambiguates two senders.
  The Python ranking ablation for R0 returned 0.807 root recall for BM25,
  0.974 dense, 0.974 HNSW and 0.940 fusion. This is not a large ANN study.
- Before ranking: lexical, dense, ANN, fusion, projection, link and view
  routes were exercised on restricted partitions. Six routes × four backends
  × 80 requests = 1,920 checks with a forbidden high-scoring injection,
  a separately specified access matrix and revoke-before-materialization.
  Cache, missing source and late completion have separate mutation tests.
  These do not prove concurrency, side-channel or arbitrary language safety.

### A concrete length boundary (not a general MDBX limitation)

The initial 324-message run in the **same ten conversations** refused episode
publication: `episode requires bounded live source evidence`. The stock
[MdbxConversationEpisodeMemory](../../src/agent_memory/infrastructure/mdbx/MdbxConversationEpisodeMemory.cpp)
requests a complete current fold with at most 64 items, 512 KiB output,
2048 visits and 8 MiB decoded. It refuses a continuation, including for a
single requested entry. The first message still reads exactly. At 64 current
messages publication, inspection and search worked. At 65, both first and
last publication failed, the prior unit and search were Unavailable, not
stale, deleted or empty-success. **Do not work around this via read_exact.**

Diagnostic only: with current-cache disabled a 64-row page re-folds the
conversation. At lengths 128/256/320, visits were 256/1024/1600. With
one shared allowance, 341 rows required 2046 visits; at 342 the walk stopped
without evidence at 2048. A single wider bounded request worked through
512 short messages in this fixture. A correction between two 256-row pages
preserved the old snapshot, but fresh validation rejected the old final root.
This experiment does not authorize raising limits or equate a snapshot with
Current.

Using the existing 8 MiB current cache, the cold 512-message diagnostic
walk across eight pages charged 512 visits; the warm pass charged zero
additional decodes but still 427,572 output bytes. The stock episode still
refused publication beyond 64. No hidden increase to an allowance. Scaling
independent short conversations did **not** hit this limit:

| Messages / chats | Raw file KiB | With episodes KiB | Import µs | Publish µs | Inspect µs |
|---|---:|---:|---:|---:|---:|
| 81 / 10 | 256 | 512 | 1020 | 1688 | 424 |
| 324 / 40 | 768 | 1664 | 1077 | 1772 | 388 |
| 1296 / 160 | 3072 | 6272 | 1373 | 2018 | 403 |

Medians in the table are a second, loaded series alongside the model;
each copy retains separate source identities. Matched lexical replay uses
the original partition in every run, not 1,296 visible documents. The
first priority is therefore to qualify a bounded current **root** check
under real long-thread workloads, starting with the existing read path,
not to create a person store or change limits blindly.

## Storage, updates and story state

Directional isolated run, same Windows CPU machine, Python 3.11.9, one hot
subject with repeated topics. Cost in µs (p50/p95/p99); n≥101. Cache time
includes rebuilding and comparing the authorized frontier. Local edit time
assumes a known approved delta, not finding changes or durable commit.

| Total / visible | Lazy full | Validated warm | Edit + refresh | Drop + reinsert | Derived / card JSON bytes |
|---|---:|---:|---:|---:|---:|
| 81 / 54 | 2419/2631/3239 | 61/86/129 | 82/111/137 | 95/122/142 | 3053 / 1281 |
| 810 / 540 | 23668/25103/29191 | 498/576/623 | 148/185/227 | 218/298/503 | 31025 / 1795 |
| 8100 / 5400 | 243231/257438/261553 | 4971/5265/6542 | 883/1124/1742 | 1713/2054/2227 | 314975 / 1821 |

Mean process CPU per full rebuild grew from 2.32 to 243.35 ms; warm reads
from 65 µs to 4.95 ms. RSS sampled after each size grew from 36.2 to 44.4
MiB. These are whole-process readings, not an allocation profile. The 5,400
visible inputs produced 4,700 projections and a 26-entry card; the small
output does not remove the need to check current coverage.

Native one-shot synced HDD control, separate C++ runner: the MDBX file was
256 KiB with observations and 512 KiB with episodes (page allocation, not
net logical payload). Import, publish and reopened inspection p50/p95/p99
were 1029/2155/8706, 1818/7362/14835 and 395/555/670 µs; one edit and
one tombstone took 1050 and 1037 µs. No tail estimate from two writes.

### Interpretation and grounding

The simple projector matched 65/71 target tuples (67 predicted; precision
0.970, recall 0.915, F1 0.942). Only 22/43 matched on new formulations
(44 predicted, F1 0.506). Two unresolved namesakes were not merged; no false
merges/splits among three known-negative and three known-positive identity
pairs. This tests a supplied mapping, **not** entity resolution from text.
The role-only scores below exclude topic and state. Extraction confidence
does not upgrade assertion authority.

In 16 controlled state snapshots, the explicit transition fold and the set of
eligible follow-up roots both matched 16/16, including an old open exam and
a muted reopened event. This uses a fixture 30-day age cutoff; not a default.
Eligibility is **not** permission to initiate. For employment, an effective
day-75 resignation observed day 78 is invisible on day 76; an offer, a
hypothesis and a conditional move do not establish a job. Tests separate
as-of effective and observation time.

The unlicensed relation extractor admitted 12 candidate premise pairs in
counterfactual combinations, **11 invalid** (denial, conjecture, quote or
question). The stricter, post-failure admission adapter kept the one valid
pair. Its accepted language is intentionally tiny; unsafe or unknown structure
must remain a lead, not a premise. It is not a general natural-language
verifier. The nested form SAY(iv,NOT(arrival(p))) does not itself license a
world-state denial. No rule from parentage to school attendance exists.

### Sensitivity (post-hoc retrieval only)

Taking whole root prefixes at K=1/2/4, raw R0 recall was 0.744/0.911/0.940;
R4 was 0.756/0.842/0.934. At the unusually tight 250-character cap raw
retained 0.931, R4 dropped to 0.790 and formal to 0.782: verbose labels
displace evidence. Keeping group-to-DM transfer for verified **authored**
messages only yielded 0.902 raw and 0.911 R4 against the *original* target
sets, not redefined entitlement. With no resolved focus a card-only route
has zero coverage, whereas the flat fallback still works. For story
eligibility, one day lost both fresh implicit cases; 365 days resurfaced
an old exam. Muting dominated all time windows. No new answer benefit or
default expiry can be inferred from these manipulations.

## Receipt and action controls

Checking slots catches deletion, access denial and omission from the provider
message. A correct slot still admitted all five meaning mutants: cat as dog,
wrong speaker, inferred interest as self-report, invented outcome and direct
contradiction. The narrow claim verifier rejected all five, and required the
two actual premises for the positive family control. It does not answer
whether every paraphrase is supported. Late changes to **uncited** sources
also veto release in replay. Journal checks reject a failed write, a missing
search and a successful search reported before its result.

The upstream AccessPolicy design requires an explicit requested subset, or
an authorized default rather than an implicit expansion of all host grants.
The fixed explicit scope templates reproduced the scored population on all
80 requests. Additional tests cover absent and ungranted defaults, role or
jurisdiction changes and missing trust. Neither a metadata filter nor a
cache hit is the grant.

In the fourth CTest, two separate storage-only summary publications bind
actual episode identifiers and digests for (32,33) and (34,33). Incorrect
scope, reversed inputs and a changed recipe fail the stored checks. After
correction, tombstone and reopen both old manifests still yield `StoredMatch`
against their old roots; **zero** complete current proofs remain. This is
the documented contract, not a bug. The diagnostic summary is not a new
typed representation, a trusted admission or a production rule engine.

### Meaning controls after scoring

On the frozen sources, feeding the **first** listed short answer and each
sufficient citation yielded only 19 E approvals in 67 answerable support
sets (17 questions). All 1,162 single visible but insufficient substitutions
and 2,340 out-of-key answers from a finite vocabulary with in-slot evidence
passed D and failed E. These are constructed probes, not model accuracy.

**Changing the content** reversed the conclusion: E accepted 5/5 deliberately
invalid near-neighbors with valid current slots. Examples: a denial or a
different stage event as the report of fear, a retelling without fear, a
friend's cat and a neighbor's dog presented as one's own. A topic tag, role
and matching name are not a complete predicate. The semantic rejection
criterion therefore **failed**. Keep the original scores. A separate exact
host-reviewed proposition check admitted the five matched positive controls,
withheld all five changes, and blocked an opposing visible review even if
uncited. This assumes a correct, authorized, version-specific attestation;
it does **not** solve extraction. See `test_metrics.py` and `test_proof.py`.

## Retrieval and real model answers

Q3 = Qwen3-0.6B Q8_0 and Q25 = Qwen2.5-1.5B-Instruct Q3_K_M. For the
route definitions, see [the comparison matrix](../../tools/personal-memory-lab/README.md#what-changes-between-routes).
All primary rows use receipt format C, the same within-model sampler,
and a separate call for each route. No new answer is generated for either
downstream check. Search metrics are computed on the **packed** roots for
the 58 known tasks. Full = at least one complete alternative. Rankings use
a best alternative per metric; they do not sum overlapping evidence.

In the last two columns, EM/K/U/B = exact answers / exact on 58 known /
correct uncertainty on 22 unknown / exact known with a full cited set.
A model can score 22/80 by always declining; count meaningful positive yield.
Two numbers within a retrieval cell denote Q3 then Q25 (plans may differ).

| Route | R@4 | MRR | nDCG | Full /58 | Q3 EM/K/U/B | Q25 EM/K/U/B |
|---|---:|---:|---:|---:|---:|---:|
| none | 0.000 | 0.000 | 0.000 | 0 | 22/0/22/0 | 14/0/14/0 |
| same | 0.371 | 0.379 | 0.369 | 21 | 17/4/13/4 | 21/11/10/2 |
| moved | 0.940 | 0.888 | 0.881 | 53 | 26/13/13/12 | 39/30/9/6 |
| R0 | 0.940 | 0.888 | 0.881 | 53 | 26/13/13/12 | 36/27/9/5 |
| R1 | 0.934 | 0.862 | 0.862 | 52 | 26/15/11/13 | 34/26/8/3 |
| R2 | 0.948 | 0.891 | 0.890 | 54 | 25/15/10/13 | 36/26/10/4 |
| R3 | 0.925 | 0.886 | 0.876 | 51 | 26/14/12/13 | 34/24/10/6 |
| D | 0.842 | 0.835 | 0.812 | 46 | 24/11/13/11 | 37/27/10/4 |
| R4 | 0.934 | 0.875 | 0.870 | 52 | 21/11/10/11 | 33/24/9/7 |
| link | 0.934 | 0.875 | 0.872 | 52 | 20/10/10/10 | 32/23/9/6 |
| formal | 0.968 | 0.892 | 0.903 | 55 | 21/11/10/11 | 34/26/8/9 |
| R5 | 0.925 / 0.937 | 0.888 / 0.884 | 0.876 / 0.878 | 51 / 53 | 25/15/10/15 | 37/28/9/5 |

The permission contrast dominates the retrieval change: same-chat raw has
21/58 complete sets, allowed cross-chat raw 53/58. Of the 53, Q3 answered
12 exactly and Q25 answered 27; Q3 also matched one answer without all
roots. With formal statements 55 sets fit yet only 11 and 26 were exact.
A match without complete evidence is not a successful proof. This includes
a closed-set task where guesses and unmarked ambiguity can score points.

### Necessary access versus route quality

Post-hoc, label each known question by its least demanding sufficient
transfer: current chat alone (local), also the caller's own messages outside
it (own), or at least one other speaker outside it (other). These are
**strata**, not outcomes of an authored-only treatment. Q3 / Q25 where
paired. When restricted to the chat, both models had 21/22 complete local
sets, EM 4 / 11 and backed 4 / 2. They matched no known non-local answer.

| Route | Minimum | Known | Full | EM Q3 / Q25 | Backed Q3 / Q25 |
|---|---:|---:|---:|---:|---:|
| R0 | local | 22 | 21 | 4 / 9 | 4 / 3 |
| R0 | own | 31 | 28 | 7 / 16 | 7 / 2 |
| R0 | other | 5 | 4 | 2 / 2 | 1 / 0 |
| R4 | local | 22 | 20 | 2 / 6 | 2 / 2 |
| R4 | own | 31 | 30 | 8 / 17 | 8 / 4 |
| R4 | other | 5 | 2 | 1 / 1 | 1 / 1 |
| R5 | local | 22 | 20 / 21 | 4 / 8 | 4 / 2 |
| R5 | own | 31 | 30 | 10 / 19 | 10 / 2 |
| R5 | other | 5 | 1 / 2 | 1 / 1 | 1 / 1 |

The 31 own-transfer questions suggest an authored-only arm to test in
ADELIA. They do not establish that the 5 third-party cases are safe to
transfer, or that hiding distractors automatically improves the model.
The counterfactual moved and R0 calls had identical HTTP payloads in all
80 cases per model. The output strings nevertheless differed on 2 and
10, with three extra Q25 exact matches in moved. Do not infer a storage
or chat-placement effect from stochastic execution with identical inputs.

### Exact short-answer slices

Q3 / Q25 counts. Speaker includes attributed author or quoted speaker;
identity includes ambiguous references; time includes modality and
conditions. Correct uncertainty counts. “Denied” measures how often the
model declines the four unavailable requests, **not** whether it accessed
their sources. These selected slices do not partition the entire panel.

| Route | Speaker /11 | Identity /11 | Time /9 | Story /20 | Inference /8 | Denied /4 |
|---|---:|---:|---:|---:|---:|---:|
| R0 | 1 / 6 | 3 / 5 | 5 / 3 | 7 / 11 | 2 / 2 | 3 / 1 |
| R1 | 1 / 4 | 3 / 4 | 5 / 4 | 7 / 9 | 2 / 4 | 2 / 1 |
| R2 | 2 / 4 | 3 / 5 | 4 / 4 | 8 / 9 | 2 / 4 | 1 / 2 |
| R3 | 1 / 4 | 3 / 6 | 5 / 3 | 7 / 9 | 2 / 4 | 2 / 1 |
| D | 1 / 3 | 7 / 8 | 2 / 5 | 7 / 9 | 1 / 2 | 2 / 1 |
| R4 | 1 / 4 | 4 / 7 | 3 / 4 | 5 / 8 | 1 / 2 | 2 / 1 |
| formal | 2 / 5 | 3 / 7 | 3 / 4 | 5 / 9 | 1 / 2 | 2 / 1 |
| R5 | 1 / 4 | 4 / 7 | 4 / 5 | 6 / 9 | 1 / 2 | 2 / 1 |

Paired differences in percentage points with descriptive 95% intervals.
Resample whole families 10,000 times (seed 5150), keeping question weights.
There is one panel, not thousands of independent conversations. The
retrieval difference is shared except for the R5 follow-up. For all
intervals, paired wins/losses and breakdowns use `tables.py`.

| Contrast | Δ recall [95%] Q3 | Δ EM [95%] Q3 | Δ EM [95%] Q25 |
|---|---:|---:|---:|
| R0-none | +93.97 [+89.47 to +98.44] | +5.00 [-5.41 to +14.29] | +27.50 [+14.29 to +41.03] |
| R0-same | +56.90 [+39.68 to +75.86] | +11.25 [+4.48 to +18.82] | +18.75 [+5.36 to +32.10] |
| R3-R2 | -2.30 [-8.04 to +3.45] | +1.25 [-6.67 to +10.00] | -2.50 [-10.47 to +5.26] |
| R4-D | +9.20 [+3.03 to +16.67] | -3.75 [-11.11 to +3.75] | -5.00 [-12.35 to +2.86] |
| R4-R0 | -0.57 [-8.33 to +6.35] | -6.25 [-14.12 to +2.41] | -3.75 [-14.29 to +6.03] |
| R5-R4 | -0.86 [-5.93 to +2.14] | +5.00 [+1.16 to +9.88] | +5.00 [+0.00 to +10.96] |
| formal-R4 | +3.45 [+0.00 to +10.71] | +0.00 [-5.19 to +4.88] | +1.25 [-7.69 to +9.09] |
| link-R4 | +0.00 [+0.00 to +0.00] | -1.25 [-3.66 to +0.00] | -1.25 [-4.29 to +0.00] |

R5−R4 retrieval on Q25: +0.29 pp [−4.00, +4.24]. Secondary paired
supported-yield contrasts, same method on the 58 known tasks in 20
families, are not adjusted for multiple comparisons:

| Contrast | Δ supported C Q3 [95%] | Δ supported C Q25 [95%] |
|---|---:|---:|
| R0-same | +13.79 [+3.77 to +25.00] | +5.17 [+0.00 to +9.26] |
| R2-R0 | +1.72 [-6.16 to +9.09] | -1.72 [-9.62 to +8.51] |
| R4-R0 | -1.72 [-10.00 to +7.81] | +3.45 [-5.63 to +14.55] |
| R5-R4 | +6.90 [+1.67 to +13.73] | -3.45 [-9.33 to +3.64] |
| formal-R4 | +0.00 [-7.14 to +6.45] | +3.45 [-4.41 to +12.50] |

Both models gained four exact answers when adding R5 to R4. Yet the
Q25 count of exact answers with all citations **fell** from 7 to 5.
The Q3 answer gain was on questions 18, 23, 50 and 53, not recovery of
a previously missing complete set. R4 versus R0 is not a repeatable gain.
The rule-driven formal join is useful for opening a small number of
otherwise hidden roots, not evidence that an inference engine improves
responses. Even route D (just the card) can look good by raw EM on Q25
while missing 12 known sets.

## Follow-up retrieval, not a proof

The follow-up alone re-evaluates topic and recency bonuses as a new
query. Interleave alternates unique first and second pass candidates,
starting with the original. R5 itself fuses raw scores and retains the
original question's topical bonuses. Only R5 was sent for a second answer;
the other reorderings below are retrieval-only diagnostics.

| Planner | Source order | R@4 | MRR | nDCG | Full /58 |
|---|---:|---:|---:|---:|---:|
| Q3 | first | 0.934 | 0.875 | 0.870 | 52 |
| Q3 | plan_only | 0.894 | 0.836 | 0.830 | 50 |
| Q3 | interleave | 0.943 | 0.882 | 0.876 | 52 |
| Q3 | R5 | 0.925 | 0.888 | 0.876 | 51 |
| Q25 | first | 0.934 | 0.875 | 0.870 | 52 |
| Q25 | plan_only | 0.945 | 0.866 | 0.873 | 54 |
| Q25 | interleave | 0.934 | 0.874 | 0.869 | 52 |
| Q25 | R5 | 0.937 | 0.884 | 0.878 | 53 |

On Q3, the separate follow-up contributed a new relevant root on #26
and #72. The union could complete #26 but R5 gained no complete sets
and lost #76. On Q25, #26/34/35/72 gained a relevant root, the union
could newly complete #26/34/35 and fusion completed #26/34 but lost #80.
Q25 matched the key on #80 even after losing its root. Its R5 EM wins
were on #7/8/41/63. The optimistic union need not fit the actual budget.
The Q3 plan even called Olga Petya's spouse (#33). The Q25 planner asked
whether he was Valentina's neighbor (#34). Never persist a search question
as a fact.

### Free replies and label sensitivity

Eight prompts × three routes × two models were reviewed separately. These
are single observations, not estimates of prevalence or independent human
ratings. A short-answer question about which event to ask about is **not**
the same as an unprompted follow-up to the bare utterance.

- Alex's “Я всё-таки сделал это!” (#11): R0 omitted root 8. R4 and R5 put
  it first on both models. None of the six replies asked the intended
  clarifying question about the debut. Q3 R4 echoed Alex. Q25 R5 said
  “Ваш отчёт завершен, Алексей.” The completed report was Ivan's.
- Dasha's vague success (#16): R4/R5 surfaced both stories. Q3 selected
  the diploma and Q25 R5 even asserted lateness in the race. A concern
  about being late does not establish an outcome.
- The muted performance resurfaced on #15; Q25 R5 echoed internal
  provenance labels. On #28 Q25 R0 assigned Ira's dog to the speaker;
  R4/R5 turned the speaker's cat into a dog. On #48 all three Q25 replies
  attributed an unbound namesake's talisman. Visibility is not identity.
- A separate host-side control offers a tentative follow-up about the
  debut only when the root was delivered, the authenticated speaker
  signaled continuation, and a response is allowed. With two live threads
  it asks which one, with a mute or expired lead it withholds. This
  deterministic suggestion is not a model win and never initiates a call.

On secondary manual inspection of R0/R4/R5 **only**, 2/5/4 extra Q3
and 2/3/5 extra Q25 short answers plausibly paraphrased the key.
All eleven extra Q3 answers but just one of the ten extra Q25 answers
cited a complete support. See [Q3](../../tools/personal-memory-lab/review_q3.tsv)
and [Q25](../../tools/personal-memory-lab/review_q25.tsv). These post-hoc
notes are not a replacement for the frozen scores.

## From checked slots to supported answers

Holding R4 ranking fixed, A (instruction, no attribution), B (provenance)
and C (structured slots with the same attribution) scored 18/15/21 exact
on Q3 and 38/34/33 on Q25, out of 80 each. Both prompt **and** output
constraint change for C. D checks references on C. E additionally uses
the bounded claim tests. “Claims” are positive short answers, not number
of atomic propositions. EM kept includes correct uncertainty, never
rejected output. All cells below are Q3 / Q25.

| Route | Gate | Claims | Backed | Unbacked | EM kept | Lost correct positives |
|---|---:|---:|---:|---:|---:|---:|
| R0 | C | 44 / 62 | 12 / 5 | 32 / 57 | 26 / 36 | 0 / 0 |
| R0 | D | 44 / 11 | 12 / 5 | 32 / 6 | 26 / 14 | 0 / 22 |
| R0 | E | 4 / 2 | 4 / 2 | 0 / 0 | 17 / 11 | 9 / 25 |
| R4 | C | 42 / 57 | 11 / 7 | 31 / 50 | 21 / 33 | 0 / 0 |
| R4 | D | 42 / 17 | 11 / 7 | 31 / 10 | 21 / 16 | 0 / 17 |
| R4 | E | 3 / 3 | 3 / 3 | 0 / 0 | 13 / 12 | 8 / 21 |
| formal | C | 44 / 62 | 11 / 9 | 33 / 53 | 21 / 34 | 0 / 0 |
| formal | D | 44 / 24 | 11 / 9 | 33 / 15 | 21 / 19 | 0 / 15 |
| formal | E | 4 / 4 | 4 / 4 | 0 / 0 | 14 / 12 | 7 / 22 |
| R5 | C | 43 / 59 | 15 / 5 | 28 / 54 | 25 / 37 | 0 / 0 |
| R5 | D | 43 / 18 | 15 / 5 | 28 / 13 | 25 / 15 | 0 / 22 |
| R5 | E | 3 / 1 | 3 / 1 | 0 / 0 | 13 / 10 | 12 / 27 |

For R4 C, 31/42 and 50/57 positive responses lacked **either** exact
agreement or complete citations. This is a conservative proxy, not a
hallucination rate. D removed no Q3 R4 positives but removed 40 uncited
Q25 positives, including 17 exact answers. E withheld eight and 21 exact
positives respectively. Zero unbacked E answers on the original R4
panel does not rescue the five edited-content counterexamples.

Even an accepted set may be a superset. If only one **exact** listed set
counts (no other citations), R0, R4 and R5 backed counts become 8/5/7
on Q3 and 5/6/4 on Q25. An extra source is not necessarily irrelevant;
this is a sensitivity check, not another rejection rule.

## Access and revision replay

For **each** model, reconstructed 1,228 client request digests, including
plans and natural responses. All 4,285 source fragments matched authorized
slots and original bytes. Four distinctive denied markers were absent from
affected inputs and outputs. A wrong answer about a restricted subject is
still an error even if it did not disclose its actual marker. On each model
843 nonempty C answers saw 3,219 delivered roots (counting appearances).
A late edit or scope withdrawal at any one of these, even uncited, vetoed
release in the last-message replay. The static permission test is neither
a revocation protocol nor a guarantee against disclosure.

Planner-only sources require another check. Each such source was edited
or its scope revoked in turn. Last-only counts include abstentions. In
particular, the Q25 scope case (#73, message 17) was an **unknown** answer,
not leaked content. Treat a plan as a processing dependency before reuse
and release, never as a citable slot. Paired HTTP times are sums of each
question's two observed requests before taking percentiles; phases were
batched, not a live two-call session.

| Model | Affected /80 | Roots | Last-only accepts edit / revoke | Revalidated chain accepts | R5 paired HTTP s p50/95/99 |
|---|---:|---:|---:|---:|---:|
| Q3 | 26 | 30 | 14 / 0 | 0 / 0 | 11.91/18.07/19.00 |
| Q25 | 32 | 38 | 15 / 1 | 0 / 0 | 18.69/33.61/39.08 |

A separate C++ ledger checked every original episode's actor, observer,
LLM role, conversation, clocks, content and state revisions and body at
reopen. The Python replay matched each delivered UTF-8 suffix to that
ledger, mapping “moved” clones to their source. The 81 original Current
units became 80 after editing source 32 and 79 after deleting 33, still
79 at reopen. On hypothetical reuse of the recorded requests:

| Phase | Q3 direct / with plan | Q25 direct / with plan |
|---|---:|---:|
| Initial unavailable requests | 0 / 0 | 0 / 0 |
| After edit | 278 / 279 | 280 / 280 |
| After tombstone and after reopen | 279 / 280 | 281 / 281 |

Counts are requests that used at least one withdrawn **old** root, not
numbers of wrong answers, semantic dependants, dynamically rescheduled
queries or production revocations. Corrections can also introduce new
contradictory claims. Sources alone cannot prove absence or detect a new
mute, a different principal mapping or a new interpretation. Rebuild or
revalidate the applicable policy and state frontier as well.

## Attribution probe

Each diagnostic sees one utterance and a list of people, not retrieval
labels. Evaluate origin plus ordered subjects, **not** topic or state.
The 81 core and 48 additional items have 71 and 43 positive labels.
Invalid output counts as a wrong prediction. A separate grammar with two
subject fields changes both the representation and the prompt. No claim
that only grammar caused the difference.

| System | Core hits / got | Core F1 | Other hits / got | Other F1 |
|---|---:|---:|---:|---:|
| Rule | 65 / 67 | 0.942 | 32 / 44 | 0.736 |
| Q3 list | 0 / 81 | 0.000 | 0 / 48 | 0.000 |
| Q3 pair | 11 / 62 | 0.165 | 4 / 38 | 0.099 |
| Q25 list | 0 / 81 | 0.000 | 0 / 48 | 0.000 |
| Q25 pair | 19 / 81 | 0.250 | 3 / 48 | 0.066 |

On the list task Q3 repeated [1,2,3,4] on 124/129 calls; Q25 on 104/129,
including 85 cases of “unknown” with that nonempty list. A constrained
format neither solves attribution nor makes an interpretation trustworthy.
The small role-only comparison does not imply a general limit on these
models, other prompts, aligned output constraints or human extraction.

## Cost and reproducibility

Intel Xeon E5-2696 v3 (18 cores, 36 logical), Windows build 26100.
Single CPU runs, not controlled throughput trials. Q25 started under
considerably different contention (including model and encoder startup).
Do **not** rank models by speed, RSS or tokenizer lengths across these
sessions. Tables are within-model observations with four concurrent
slots. No training. E5 was loaded once per run; embedding time is a sum
over batches of up to 16 including passages, questions, natural prompts
and follow-ups, not a pure query-encoding latency.

Total per main trace: 84 planner calls (80 plus four distinct free-text
variants), 80 × 12 structured answers, 160 instruction/provenance
comparisons and 24 free responses. The four remaining free follow-ups
reuse matching questions' plans. Totals include all 1,228 calls, **not**
the 258 separate diagnostic role calls per model. The latter have their
own token totals. Wall and server CPU start after server readiness;
server RSS is a post-call sample maximum, Python RSS a final snapshot.
Initial embeddings are outside that wall interval; plan embeddings are
inside it. These are not private allocation high-water marks.

| Model | Encoder init + batches (s) | Server startup (s) | In / out | Wall / server CPU (s) | Server / Python MiB | Roles in / out |
|---|---:|---:|---:|---:|---:|---:|
| Q3 | 15.31 + 3.31 | 1.75 | 364867 / 24117 | 1567.0 / 18694.5 | 1643 / 796 | 68313 / 8857 |
| Q25 | 101.00 + 90.49 | 63.06 | 385675 / 22720 | 2464.7 / 29111.2 | 1439 / 787 | 72699 / 7606 |

All 282 common text-to-vector inputs compared byte for byte; the two
complete trace caches contain 361 and 363 vectors including follow-ups.
The server executable SHA-256, model identities, exact client requests,
token logs and separate manual review files are bound in the evidence.

Each route below is 80 calls. Retrieval covers Python authorization,
projection, scoring and packing with precomputed vectors. It excludes
native DB reads, live encoder cost and LLM time. HTTP includes queue and
generation. Add **plan** to R5; the actual per-question sum percentiles
appear above. At cap is the number of generation length stops. Planners
use up to the first 180 output characters even at the generation cap;
no scored answer was retried.

| Model | Route | In / out | At cap | Retrieval µs p50/95/99 | HTTP s p50/95/99 |
|---|---:|---:|---:|---:|---:|
| Q3 | R0 | 21310 / 1609 | 0 | 666.50/1582.40/2069.60 | 4.80/7.93/8.49 |
| Q3 | R2 | 23800 / 1630 | 0 | 1507.50/4265.40/7688.90 | 5.50/7.83/8.81 |
| Q3 | R3 | 28158 / 1611 | 0 | 1766.50/4642.50/4965.80 | 5.38/8.22/10.63 |
| Q3 | D | 24988 / 1617 | 0 | 1358.30/3427.00/4806.90 | 5.65/7.75/8.82 |
| Q3 | R4 | 29008 / 1617 | 0 | 1672.50/4771.30/8376.00 | 5.74/8.26/10.24 |
| Q3 | formal | 32090 / 1648 | 0 | 1913.80/4627.60/6688.20 | 5.65/8.63/10.35 |
| Q3 | R5 | 29183 / 1608 | 0 | 2310.50/7511.70/8854.20 | 5.58/8.28/9.35 |
| Q3 | plan | 23888 / 3240 | 16 | 1826.20/5849.40/7412.70 | 6.46/12.17/13.26 |
| Q25 | R0 | 22670 / 1582 | 0 | 737.70/1826.40/2300.00 | 7.94/10.68/12.98 |
| Q25 | R2 | 25160 / 1673 | 0 | 1707.00/4772.20/10298.90 | 8.40/12.33/13.50 |
| Q25 | R3 | 29518 / 1707 | 0 | 1952.20/5867.10/8351.10 | 8.53/12.75/15.87 |
| Q25 | D | 26348 / 1738 | 0 | 1506.90/4346.30/10542.70 | 8.56/13.47/14.98 |
| Q25 | R4 | 30368 / 1677 | 0 | 1952.70/5663.40/7931.90 | 8.46/13.74/14.48 |
| Q25 | formal | 33450 / 1700 | 0 | 2339.90/6126.90/9607.20 | 8.63/12.91/15.71 |
| Q25 | R5 | 30504 / 1713 | 0 | 2386.90/7157.60/7773.50 | 8.55/13.28/15.14 |
| Q25 | plan | 25248 / 1198 | 1 | 2707.20/8144.40/10458.80 | 9.31/27.53/32.55 |

### Transport interruption

The original Q25 attempt under `1dd70b7a` timed out at the 180 s HTTP
limit. Its 959 saved rows are **not** scored, imputed or combined. A
fresh session under `02b2254d` increased only the transport wait to
1,200 s and checkpointed embeddings before answering. Same sampling,
budgets, order and prompts. Of the 959 comparable positions, 954 requests
matched byte-for-byte, with 122 different textual outputs; five R5 inputs
changed with earlier plan output. This is a stability diagnostic, not
another trial of quality. No failed attempt is counted as a complete run.

### Reproduction and limitations

Run from [the lab](../../tools/personal-memory-lab/README.md#reproduce);
use a separate empty output directory for each rerun, not the retained
[receipt](2026-12-21-personal-memory.receipt.json) workspace. It is local
and outside Git. Generate lexical.tsv first, add the scale, cache and
witness runs with the indicated flags. The retained `native-final/` series
repeats these seven invocations on the same executable. All the compared
non-timing lines agreed (including 324 witness rows); the first series
spans several explicitly hashed binaries. Example of host noise: n=81
publication p99 14.8 vs 69.7 ms. The byte and current-state replay is
meaningful; this is not a stable latency ranking. Offline replay verifies
captured inputs and recomputes outputs from them, not latency, native
execution or deterministic neural regeneration.

The selected access rules and actor/mention mapping are host inputs. The
unresolved look-alike message is readable, not a basis for a merge. A
correct name in a response can still be attributed to the wrong person.
An omitted correct paraphrase and a wrong answer are both EM misses.
Unknown answers can be right by accident. The tests do not establish
noninterference of statistics, execution time, arbitrary paraphrases or
side effects. No dialogue in another language, production-scale concurrent
handoff, real social relationship, general entailment or lifetime policy
is qualified.

The references in the inventory are conceptual comparisons, not replications
of third-party claims. The lab separates a requester-approved admission
from extraction and covers a single bounded factual join. It has no rule
induction, cycles, unrestricted recursive chaining, universal negation,
autonomous action or operational migration/recovery engine.

## Decision and handoff (proposals, not new contracts)

Keep versioned evidence, optional projections and a flat fallback. A stored
card, new search facade, a mandatory ontology or a graph database has **not**
earned a product dependency. PM1 supports the feasibility of the storage and
navigation approach, **not** reliable personal memory in free conversation.
Do not enable R4, R5, inferred identity, unsolicited reminders or E as a
product policy. No changes to the development integration queue.

| Priority / owner | Smallest next decision | Acceptance evidence before moving on |
|---|---|---|
| P0 development | Qualify existing current-root access for long conversations before depending on episodes | 64/65/341/342/512, first/last, cache on/off, cumulative limits, edit during pagination, tombstone, second reopen; explicit incomplete results, no historical substitution |
| P0 host + access owner | Decide identity binding, purpose, audience and group transfer independently of relevance | Initially denied high scorer, alias split/revocation, mute, changed membership or policy in flight, provider and planner legs, cache isolation, no fallback to wider grants |
| P0 evidence owner + host | Test the optional scoped-role and statement projection described in the inventory; keep exact content/state roots and recipe | Changed predicates and nested polarity, ambiguity, competing claims, alternative and overlapping proofs, explicit loss of support. No unsupported positive on a new challenge set; measure rejected valid answers |
| P1 ADELIA after these gates | Compare reply-only clarification to equal-access raw history | New blinded conversations including two concurrent threads on the same topic, stale or muted threads; human-rated appropriateness, false outcomes and unsolicited disclosures |
| P2 research only | Try independent extractors and gated follow-up questions on new speakers, languages and hosts | Disjoint development and evaluation sets; downstream backed yield, recall on the same roots, multiple seeds, tail latency, cost and negative controls. Count every attempt |

Agent Memory supplies the storage, lifecycle statuses and composable retrieval
seams. ADELIA supplies identity evidence and revocations, interpretation and
dialogue policy, authorization of tools, retained provider requests, verified
action results and the final decision to speak. A clarification is an option,
not a new fact or a command to contact somebody.
