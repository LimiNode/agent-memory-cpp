# PM1: personal evidence lab (research only)

Start with [the inventory](AUDIT.md) and [the frozen protocol](PROTOCOL.md).
No installed target, public API, caller authorization or product settings
change here. No personal data, requests to remote LLMs, training or fine-tuning.
Only run local tools you trust on the supplied synthetic data. Generated
prompts, outputs and vectors stay outside Git.

## Inputs and boundaries

| Input | Meaning |
|---|---|
| `messages.tsv` | Global fixture id, event day, observation day, conversation, external account, UTF-8 text. Day is a synthetic clock. |
| `corpus.py` | Host grants and account bindings. The observer is a service, not a quoted speaker. In stage/family, a direct unambiguous mention has a fixture binding. No guessed merges. |
| `questions.tsv` | Observation cutoff, destination, authenticated viewer, independently specified focus or “-”, question. A resolved focus is a host input for all routes; it is **not** discovered by the lab. |
| `oracle.tsv` | One evaluator-only row per question. “+” joins required roots, “/” separates sufficient alternatives, “-” no support and “?” expected uncertainty. Alternatives in the last field are separated by a vertical bar. |
| `extraction.tsv` | Evaluator-only tuples: ordered subjects, origin, topic and state. Omitted events have no labeled assertion. |
| `wording.tsv` / `transfer.tsv` | Extra phrasing challenges and separate labels. Cases for possible parents are independent, not a chronological transcript. |

The purpose is answering the current caller. A group can use only its own
authorized observations. For this experiment a DM may also use membership-
authorized groups, **including third-party reports**, unless transfer is
disabled. Identity never confers access. Such transfer and the set of fields
are host choices, not a recommended global policy. A real request would need
a verified, revocable audience and purpose, as-of grants, source rights,
minimization, and checks at each provider handoff. This offline experiment
has no simultaneous external writer during generation.

## What changes between routes

All scored comparisons keep the source stream, snapshot, caller and
budget fixed except for the declared access controls. Every message has at
most one primary extracted projection. Generic and personalized search append
the source verbatim to support recovery; this is **not** replacement of the
source by a generated summary.

| Code | Candidate route / difference |
|---|---|
| none | Empty records, same short-answer task. |
| same | Raw, no group-to-DM transfer (access control). |
| moved | Raw, permitted messages cloned into the destination. Chat labels are not in the raw prompt: identical input stability control. |
| R0 / A | Raw; name, day and body visible. |
| R1 | R0 with account marker, author preference, hard author filter on two explicit self-report patterns. |
| R2 / B | Index and present a generic topic and state plus text; raw fallback on extraction failure. |
| R3 / C | Also attach attribution, subjects and subject preference, not a hard speaker filter. |
| D | Card only: at most two recent roots per topic for this focus; no fallback. |
| R4 / E | Combine section selection, topic/recency preferences and active story hints with the full flat route. Hydrate root text. |
| link | R4 plus at most one expansion via the first hit's other actors. A lead, not a proof. |
| formal | R4 plus scoped expressions, complete two-source family join and conditional rendering when both premises fit. The deliberately naive extractor has counterexamples. |
| R5 | R4 first pass, actual model question (first 180 characters), rerun fused scoring at 0.55 original + 0.45 follow-up, then same answer budget. Empty plan falls back to R4. Only the second context enters the final answer call. |

A/B/C/D/E **receipt modes** are different from the five **representation**
letters. R4/A has just slot numbers and bodies; R4/B adds provenance; R4/C
requests JSON with a short answer and integer slots. D and E gate that same
C output, for every route including R5, without another model call.

## Scoring and limits

- `search.py` builds authorized partitions before lexical statistics, vector
  selection, HNSW, links and views. BM25 k1=1.2, b=0.75; simple Unicode
  word matching, no stemming. Exact normalized dot products and nonzero
  lexical hits vote by reciprocal rank (constant 60). The ablation uses
  FAISS HNSW M=4, efSearch=8, up to 8 rows. Tiny partitions test policy, not
  ANN throughput. Offline per-source embeddings can be shared for this fixture;
  no forbidden row participates in candidate scoring or model calls.
- Report best single-alternative root coverage per metric on **58 known**
  tasks; a different complete support is acceptable. nDCG uses binary
  gain and log2(rank+1) discount. MRR is the mean reciprocal first relevant
  rank. Also count complete root sets. No retrieval credit from unknown
  questions. Correctness is normalized short-form exact match on **80**
  questions: lowercase, punctuation around the string, whitespace and ё/е.
  Seven explicit uncertainty forms are accepted; malformed outputs are wrong.
- “Unbacked” means a non-abstention without **both** exact agreement and a
  fully cited accepted set. This conservative operational metric can reject
  paraphrases and alternate good explanations; it is **not** an estimate of
  all hallucinations. A cited superset can include irrelevant extra evidence.
  The secondary citation sensitivity table additionally requires exact set
  equality with one listed support. Extra citations are not necessarily false.
  D checks existence, revision, authorization, actual delivered line and slot
  integrity. E checks a bounded semantic subset (including source, modality,
  negation and conditional kinship); outside it positive claims are withheld.
  Unknown is allowed, not proof of absence. Rejected answers do not earn credit.
- Review free text separately, without treating substring or name matches as
  meaning. Four unique forbidden markers detect some disclosures, not arbitrary
  paraphrases. Source addresses are caller-managed. A transport receipt needs
  authenticated binding in a real provider integration.
- The frozen E verifier fails five content changes in test_proof.py, even
  though it rejects wrong answer and slot controls on the original panel.
  The post-hoc reviewed proposition is a host assumption, not a production
  fix or a separately trained verifier.
- Resample the 24 topic families intact (10,000 paired draws, seed 5150),
  question-weighted. Intervals are descriptive, without multiple-test
  adjustment. Same-family small models, one handcrafted language and grammar,
  nonrandom questions and synthetic clocks limit generalization.

## Reproduce

Python 3.11.9, CPU builds in `requirements.txt`. Run from this directory.
Use an empty external scratch area (`OUT`) for output and all temporary files,
not a shared project checkout. The commands below use shell placeholders.
Use existing trusted local files. The measured Windows host used MinGW
GCC 15.2, Ninja, libmdbx v0.14.4 and the base tree's mdbx-containers
`b28ce3a969ccde427e699cbb3ece74d35acc08c5`.

```sh
export PYTHONUTF8=1 PYTHONDONTWRITEBYTECODE=1 HF_HUB_OFFLINE=1
export OMP_NUM_THREADS=4 OPENBLAS_NUM_THREADS=1
python -m unittest discover
python transfer.py
cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DAGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR="$PROVIDER" \
  -DCMAKE_PREFIX_PATH="$MDBX_PREFIX" -DAGENT_MEMORY_MDBX_DEPS_MODE=SYSTEM
cmake --build "$BUILD" --target pm1_storage
ctest --test-dir "$BUILD" --output-on-failure
# The single-config CMake target is emitted directly under BUILD.  For a
# multi-config generator use the corresponding configuration subdirectory.
python native_replay.py "$BUILD/pm1_storage" "$BUILD" "$OUT"
python scale.py "$OUT/scale.jsonl"
```

The native test goes through the actual library and mdbx-containers. It
creates a fresh small database per run inside BUILD and leaves it for inspection.
The optional lexical replay compares native BM25 against the Python reference
on authorized, host-tokenized partitions. This is separate from LLM calls:
the latter use the identical synthetic transcript, not live MDBX serving.
File growth includes free space and database overhead. Profile byte counts
are logical serialized JSON fields with source references, not MDBX page
measurements. Repeated topics deliberately stress a single active identity.
Local incremental timing excludes determining which writes are authorized;
warm timing includes checking a complete authorized snapshot.

### Model files

- intfloat/multilingual-e5-small `614241f622f53c4eeff9890bdc4f31cfecc418b3`
  from an existing local snapshot. Masked mean + L2, query/passage prefixes,
  max length 512, batches of 16, four CPU threads.
- llama.cpp b13581, Windows CPU x64 archive SHA-256
  `9760b160c061e02bb024f2d64de00a08dd5cd449654b4a831f13d350be3703a4`.
  Only bind loopback, offline, no UI. GGUF SHA-256 allowlist in `local_model.py`.
- Qwen/Qwen3-0.6B-GGUF `23749fefcc72300e3a2ad315e1317431b06b590a`
  `Qwen3-0.6B-Q8_0.gguf`.
- Qwen/Qwen2.5-1.5B-Instruct-GGUF `91cad51170dc346986eccefdc2dd33a9da36ead9`
  `qwen2.5-1.5b-instruct-q3_k_m.gguf`.

One server per model, four slots, 2048 tokens per slot, -t 8 -tb 12,
no thinking, greedy, seed 2147, cap 64 generated tokens, cache_prompt=false.
Latency includes queueing and local HTTP, not isolated single-user latency.
Calls are paired within model, not across tokenizer vocabularies.

```sh
# NAME=q3 or q25, point GGUF at the corresponding local file.
python run.py --encoder "$E5" --model "$GGUF" --server "$LLAMA_SERVER" --out "$OUT/$NAME"
python roles.py --model "$GGUF" --server "$LLAMA_SERVER" --output "$OUT/$NAME-roles.jsonl.gz"
# All commands below use the frozen traces; no model required.
python evaluate.py "$OUT/$NAME" "$OUT/$NAME-results.json"
python audit_calls.py "$OUT/$NAME" "$OUT/$NAME-release.json"
python plan_audit.py "$OUT/$NAME" "$OUT/$NAME-planning.json"
python ablate.py "$OUT/$NAME" "$OUT/$NAME-backends.json"
python -c 'from roles import evaluate; import sys; print(evaluate(sys.argv[1]))' "$OUT/$NAME-roles.jsonl.gz"
```

Outputs are create-only. Do not retry individual scored requests or overwrite
a run. Capture any failed attempt separately. `evaluate.py` reconstructs
ordered slots, packed prompts and exact client request digests using saved
vectors and plans, then scores the recorded replies. This verifies replay,
not deterministic regeneration from weights. Input file hashes correspond
to the checked-out harness at capture time. Move neither models nor runtime
logs into the library. Metrics using assertions require ordinary Python,
not `python -O`.

For the post-hoc role variant add --pair to roles.py and choose a different
output such as NAME-pair.jsonl.gz. Analyze it with the same roles.evaluate
function. The secondary short-form review covers R0/R4/R5 only; bind its
notes to the original trace with review.py FOLDER review_NAME.tsv OUTPUT.
Do not transfer manual notes to fresh generations. The continuation.py
control is invoked only on an explicit continuation signal with separate
permission to reply. It returns an optional suggestion, never a message.
The suggested line is not included in LLM quality counts.

## Additional replay

- After native_replay.py created lexical.tsv, repeat with --copies 1, 4
  and 16 for independent short chats. Use --boundary and --cached for a
  single long thread. The two boundary CTests expect the *current* stock
  episode refusal at 65; if the library changes, reconsider this characterization
  rather than silently updating counts. The diagnostic page walk is a separate
  reader; it never replaces the history fed into the library.
- With the same three paths, --witnesses produces a private, synthetic
  81-row-per-snapshot ledger. Compare the delivered bytes, account,
  conversation, observed and effective clocks, content and state revision
  to the re-opened database. The native runner validates observer and LLM
  role. The ledger contains no stale text. After scope checks, replay.py
  counts invalidated requests [direct, including planner dependencies].
  Counterfactual moved rows are traced to the original source. These are
  “would withhold on reuse” counts, **not** history rewrites or live calls.
- Run sensitivity.py FOLDER OUTPUT to vary the prefix, transport and transfer
  constraints post-hoc. This needs only one of the vectors.npz files.
- Run tables.py OUT NAME for the extended comparisons. It checks the retained
  NAME-results.json against fresh offline scoring and reads both role logs.
  audit_calls.py includes late release mutations. A host must retain the
  actual sent object, not a purported transcript received from a model.
  The replay reconstructs this trusted manifest from the controlled logs.
  The post-hoc access strata label known questions by the least transfer
  necessary for any complete set: local, local plus the viewer's own group
  messages, or also another author's message outside the destination.
  This stratifies results already generated under each route's original
  policy; it does not generate an authored-only treatment. Backed-yield
  intervals are secondary, paired across known tasks only.
- The larger study is not wired into default CI. Python tests require numpy,
  psutil and faiss-cpu. Replaying transcripts needs no llama.cpp or torch.

For the retained (not newly generated) full evidence layout, run
`python replay.py OUT`. It checks original request and selection equality,
the scores, review mapping, permission mutations, common vectors and native
log provenance. A checkout with automatic line-ending conversion may not
match the UTF-8 byte receipts; use the exact bundled lab snapshot.
Production substitutes must revalidate **all** sent dependencies, even
uncited ones, in the intended audience. The explicit policy test additionally
covers empty/default scope, membership, jurisdiction and missing trust.
The two delivery phases here assume the host serialized the last check and
handoff. This is not a production authority or an atomic provider protocol.

The post-hoc planning audit compares additions to a union, interleaving and
actual fusion separately. It also checks the R4 planner's delivered roots
even when those roots no longer appear in the final R5 prompt. Its latency
is a **sum of matched HTTP observations**, not the quantile of a live two-call
session. The check is a comparison over saved C answers; it does not replace
the scored gates. Revalidate at plan consumption and subsequent release.
No planner-only evidence counts as a final citation. Neither fixed mapping
nor a source-only check detects all new contradicting observations, changed
consent or changes to the host's account bindings.
