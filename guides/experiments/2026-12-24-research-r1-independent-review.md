# Research R1 independent review — 2026-12-24

## Scope and guardrails

This is an independent research review. No production API, default, schema, or
release status was changed. Product Search, release, and PM1 production
promotion remain HOLD. Original archives and receipts were not rewritten.

## Exact references

- #844: PR HEAD `bf22fb04573414901238c68f3b182639e5ff2fe0`; local experiment
  commit `fe95453a900ead056ba4dac86738699fdc48a9c0`; historical tree
  `eb65d659ba32c12713d324e0169a59cc7cbb56c0`.
- PM1 fix #870: HEAD `a61b0e06b7a2cc10178f72e7ff7f5b7b1b8f7902`.
- PM1 successor/current-root screen #894: HEAD
  `d20510390417820da81ae160bb3a73029764a98d`.
- Activation receipt root: `D:/_repoz/agent-memory-cpp/audit/2026-12-24/agent-memory-pm1-r1-review-20261224/activation`.

## #844 — named dependency guard

The supplied local checker was replayed without changing inputs:

```text
python search/guard/paired.py search/guard/original
python search/guard/paired.py search/guard/accepted
```

Both receipts pass: 8 paired directories, 176 complete checks, 15 named
refusals, one competing winner, and reopen. Both historical and accepted
compositions report `0/88` for the old full walk and `88/88` for the local
variant. This confirms the finite test fixture's guard behavior under the
recorded protocol, not production correctness.

The result is explicitly limited by the report itself: after a recipe change,
one catalog ID remained unchanged. Therefore catalog ID alone is not a
completeness witness. The fixture also does not cover unlisted dependencies,
changing table lifetimes, catalog scaling, source authorization, model changes,
or durability across restore. A separate control rejects old bytes after a
committed owner change, and restore/reopen, ordinal mapping, wrong profile,
foreign opening, missing/incompatible evidence, and competing publication are
present in the supplied traces. The test operation is test-only; the library
algorithm and schema were not changed. Verdict: accept as a local experiment;
HOLD any product transfer pending a complete dependency manifest and a
product-candidate replay.

## PM1 #870 and successor #894

The exact #870 consumer test was rebuilt from the corrected tree and run in
both `roots-off` and `roots-on`; both exit 0. The output covers roots
64/65/341/342/512/1024 and a shared 4096-event fixture, with cache enabled and
disabled. The test reports complete selected-root results for all listed roots,
correction, pinned retry, tombstone/restore controls, reopen and cache behavior;
the 4096 fixture reports `retry=2048` for cache-off and `retry=0` for cache-on.
The ordinary full-page boundary remains deliberately separate: the 65-message
fold is still incomplete under the 64-item episode allowance. This is the
pagination/allowance limit, not the old selected-root publication defect.

The #894 standalone current-root screen was also built and run for
64/65/341/342/512/1024/2048/4096, in `fold` and `cached` modes, three repeats
per mode. Every run ended with `PASS mode=...`; fresh selected reads were
`complete` and the deliberately constrained same-stream/evicted pin returned
`budget` or `partial` where the README predicts it. The resulting samples are
under `research/handoff-2026-12-24/current-roots-screen-894/`. This is a timing
and accounting screen, not proof that ordinary pagination can materialize more
than its configured limit.

Not covered by these local runs: a full independent 1024/2048/4096 consumer
matrix for every correction/tombstone permutation, sustained concurrent
external readers/writer, and a product candidate after #870. Do not close #699
from this evidence; its exact first-open/first-query/steady-state/write/RSS
contract remains to be restored and measured.

## Activation spacing

`python -B activation/spacing_report.py activation/spacing01` passed with
6144 traces and 43008 score checks. The independent recomputation matches the
receipt at <1e-10. Mix16 has state payload 136 bytes, p95 absolute log error
0.0299 (day), 0.0299 (year), 0.0319 (century), and exact Top-10 set counts
31/32, 32/32, 31/32. Mix32 improves this to 32/32, 32/32, 32/32 at 264 bytes;
mix8 is 72 bytes and materially worse. These are numerical controls only.
The contrast code checks feedback, cooldown, echo suppression, rare external
importance, profile/version rejection, and no delivery-only usage credit. It
is not retrieval-quality evidence; no default is proposed. Mix16 remains a
candidate compromise for further independent retrieval experiments.

## Lexical and quality evidence

The language fixture is explicitly hand-authored and adversarial, not an
independent held-out corpus. Snowball obtains first-hit 5/7 EN and 5/7 RU;
trigrams increase emissions and false positives (4/5 strict negatives). Phrase
checking all admitted results fixes the five phrase cases, while top-1-only
post-check loses all five. Recommend optional profiles only: conservative
Unicode/NFC + case-fold baseline; opt-in RU/EN Snowball; separate code-aware
whole-token/identifier profile. Do not make stemming, trigrams, typo distance,
or phrase heuristics global defaults.

The quality fixture is also synthetic/manual. Its strongest result is
Recall@3 0.94444 on one known fixture and exact signature-list parity at
shortlist 10; this does not establish semantic quality or a universal floor.

## Search Serving / Current comparability

Current evidence separates open cost, profile attach, first page, warm pages,
and write cost. For the F-vs-strict long run, 2048 roots with edits had write
p95 20.6412 ms vs 16.2342 ms (+27.15%) in the primary series; a control series
reduced the observed median ratio but does not erase the primary threshold
failure. F is not production-qualified. The 32768 control stayed within the
recorded row/decode limits, but RSS is process peak including mapped files, not
memory above mmap. The #699 contract is therefore still open.

## CI and replay reproducibility

#854/#855 remain Draft and must not bypass their required macOS Framed Zstd
check. #856 is green but Draft and lacks independent GitHub approval. The
Search Serving archives are evidence distributions, not complete roots: raw
corpora, models, MDBX files, binaries and codec books are intentionally absent.
A full replay needs the retained external data on D:; do not generate
replacement SHA256SUMS.

## Handoff

Confirmed intermediate findings should be sent to the development agent:
#844 is a bounded test-only experiment with a real recipe-change completeness
counterexample; #870 fixes selected-root validation while ordinary page limits
remain; #894 provides a reproducible current-root screen; activation mix16 is
numerically promising but not a default; lexical profiles remain opt-in; and
#699/release remain HOLD.
