# PM1: frozen directional design

Base and boundaries: [inventory](AUDIT.md). Synthetic Russian dialogues only.
No chat imports, network model service, personal information or production
defaults. This is a contract/control + component study with a lab end-to-end
answer path and separate real storage replay, not an operational qualification.

## Before looking at answer scores

- Separate plain sources, host account bindings/grants, requests, evaluation
  labels and predicted projections. Scorers alone read labels. No question,
  answer key, outcome or relevance annotation in indexing or extraction.
  Freeze these files before scoring. A separate smoke request can exercise
  model format. Retain all attempts including failures. Do not select prompts
  on the evaluation panel.
- Compare no memory, R0 raw, R1 raw + author/metadata, R2 generic projections,
  R3 subject/author projections, R4 thematic + temporal view composed with raw
  evidence, R5 R4 plus one real language-model follow-up retrieval question.
  A/B/C/D/E views correspond to R0/R2/R3/view-only/R4. Also test a bounded
  link expansion and formal projection, and a hybrid verification step. No
  oracle follow-up. For single-chat controls restrict the frontier; separately
  move permitted history into one chat while keeping the same evidence.
- All main arms share permitted source snapshots, multilingual-e5-small
  masked-mean L2, lexical BM25 + dense exact reciprocal rank fusion, K=4
  distinct root messages, 1100 Unicode characters of evidence, same generation
  settings within model. Slot references are local to the actual packed
  request. No partial messages. A plan has its own charged input and tokens.
  Additional lexical, dense, ANN and authorization checks are ablations.
- Ask small local models for short Russian answers, separately testing
  provenance formatting and structured references. Compare A instruction,
  B source metadata, C structured answer with evidence slots, D reference
  checks on C, E additional bounded meaning and attribution checks on C.
  D/E do not get new generations. An accepted ID is not a truth test. Include
  unconstrained natural replies and adversarial injected claims. The typed
  verifier is **not** an entailment model for arbitrary prose.
- Count root Recall@4, reciprocal first relevant rank and binary nDCG@4 on
  answerable evidence sets only; report complete supports separately. Score
  negative/unknown tasks and temporal, author, linkage and status slices.
  Separate exact short-answer agreement, failure to cite, unsupported positives,
  abstention and rejected correct answers. Compare paired outcomes by
  resampling topic families (10,000 draws, fixed seed, percentile 95% interval);
  these are clustered diagnostic cases, not a population survey. Report each
  model separately; never multiply sample size by arms, timings or models.
- Measure extraction against separate labels including unsupported language;
  identity against host-confirmed pairs, not display-name similarity. Check
  private/group directions, denied high scorer, alias ambiguity, all supports,
  late writes, revoke at delivery, stale cache, quote scope, absence, conflicting
  testimony, edits, deletion and restart. Zero observed disclosures or false
  proof admissions is required for these fixtures, not a general guarantee.
- Keep initialization, embeddings, retrieval, generation, storage and update
  costs distinct. Report p50/p95/p99, CPU, RSS, bytes, model calls and tokens.
  Compare full recompute, lazy build, repeated reads and changed-source work.
  Hold back authorization for product adoption even on a win.

Expected: access explains some apparent gains; a subject view helps implicit
continuations but can over-resolve them, planning costs extra, and checking
identifiers alone admits unsupported statements. A profile is a projection,
not authority. Publish counterexamples and uncertainties as well as successes.

## Exploratory additions after the core panel was frozen

- 48 new wording challenges (transfer.tsv), not a random sample. Treat parent
  pairs as independent counterfactuals, not one consistent family history.
  Compare open extraction with a post-failure controlled-language/typed-input
  license. Do not mix the corrected assertion gate into original rankings.
- Probe origin/subject extraction by each local model, independently of
  retrieval, on both panels. Supply an explicit finite role vocabulary, no
  demonstrations or message labels, and include abstention. Compare only
  those fields with the rule extractor; the LLM is not a trusted attestor.
  Charge this diagnostic separately from end-to-end answering.
- Absolute counts, errors and paired comparisons on the core panel precede
  recommendations. A rejected correct answer is a cost. No rejected or
  malformed answer is silently treated as a correct abstention.

### Second role representation (exploratory, after Qwen3 observation)

On the first role probe the model emitted exactly [1,2,3,4] on 124/129
inputs. Keep those data and compare a separate constrained origin enum with
two numeric subject fields, zero for absent. The prompt **and** grammar
change; neither factor is isolated. The same 129 inputs, ordering seed and
generation settings apply to both models. No extra inference on the original
answer panel. This deliberately limited pair cannot represent unbounded roles.
No inference license follows from either model output.

### Post-hoc planning audit

Separate the follow-up as a standalone R4 query, the union of the two
four-root lists (an optimistic diagnostic, **not** an eight-slot answer),
alternating the lists at K=4, and the actual R5 score fusion. No additional
generation. The standalone query recalculates topical and continuation
bonuses; actual R5 uses the original question for those bonuses. Also test
withdrawal of evidence seen by the planner but absent from the final four.
Those are processing dependencies, not valid final citations. Compare a
last-prompt-only check with a staged check, preserving the original scores.
No claim of concurrent revocation during generation.

### Post-hoc meaning controls

Give D and E the first listed exact answer and each complete support. Try
a single insufficient but authorized source instead; separately swap answers
within a fixed name and fact vocabulary. These probes are not LLM trials.
Also challenge the *content* instead of the slot: same speaker, similar terms
but changed assertion. Preserve failures of E. Contrast with a host-reviewed,
revision-bound proposition rather than silently tuning E on the negatives.
Such a check measures correct use of an attestation, not its creation.
