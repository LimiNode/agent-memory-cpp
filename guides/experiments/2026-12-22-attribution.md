# Revisable attribution without rewriting observations

2026-12-22. Original lab, before the first-release scope correction.
Base: Agent Memory 1682c0be6d183244401bb4eb4c32e19796cb8b0d. PM1 control:
#856 at 296e4d8ad27fe6f0fe845dfe808bab0d2bb73bc6. No change to PM1,
ADELIA, production formats, public API, pins or release status.

## Correction and decision (2026-12-23)

The earlier result below is a **historical** control at patch tree
`0a8f8103873c95bcb2af610be9646ec407c79732`, not a claim that today's
code produced those timings. Independent probes found three gaps: record
`telegram/123` could alias account 123, withdrawing a proposal could cancel
an unrelated accepted default, and history missed both link changes in an
empty → present → empty result. The strict external replay did **not** by
itself check the last flag. Check `link_changes_in_history` explicitly.

The repaired legacy lab rejects ambiguous input **in both orders** before
any mutation. That refusal is not acceptance of both legal domain objects;
the typed C++17 profile must represent both. Dismissal leaves A in force,
the indirect history includes both link decisions, and the original source
must be accessible. The derived city reporter now retains coauthors and
equivalence paths rather than the first match. See
[review cases](../../tools/attribution-lab/review_cases.py). Rerun: 200
dependency prefixes and 16,632 comparisons across 112 processes passed;
these numbers are for the fixture engine, not the new public API.

[Decision controls](2026-12-23-decision-controls.md) supersede the causal
interpretation of the advisory pilot. Keep its original counts below.
The first-release scope has since expanded: the selected parts of AM-13
and AM-19 are required. No result in this note qualifies them for release.
See the [installed C++17 profile](2026-12-23-revision-native.md) for a
separate implementation, index comparison and authorization controls.

## Question and prediction

Can an accepted correction change both lookup directions without changing
the observed account, text, ID or previous knowledge cuts? We expected
an account dictionary to fail for a single exception. We expected an exact
role projection to agree with full resolution including its grounds; we
did not assume an index, a dedicated graph service or an application cache
was required. Separate a wrong import from new evidence about a correct one.

## Baselines

- C++17 Linux GCC 15.2, reference conversation store: changing actor 7 to 12
  on the first revision chain leaves the other record and old actor at 7.
  Three history entries, reason actor-fix, stale retry Conflict. Use this
  for a misread source, not a later interpretation of a correct source.
- In PM1 the two synthetic pe3 events initially have subjects (p,p).
  Changing BOUND in memory changes event authors but leaves the old view
  (p,p). Rebuilding makes it (p2,p2). Each version has **one wrong transfer
  and one missing association** relative to the requested (p,p2) when counting
  (person, event) differences. The perturbation is not a supported PM1 API.
  The new fixture resolves (p,p) → (p,unknown) → (p,p2).
- ADELIA #365, 1442ba89: a same-speaker correction guard in the longitudinal
  experiment is appropriate for its premise, not proof of attribution support.
  No ADELIA experiment or code change. Reconsider relationship and preference
  evidence on a split; do not move an entire persona or transfer grants.

## Experimental semantics

Immutable observations carry source, scoped account, byline, text, revision,
source date and observation date. Works, editions and chapters are distinct.
The synthetic decision ledger keeps exact targets (event or scoped account),
role, candidate, proof IDs with evidence revisions, issuer, policy, status,
half-open validity, knowledge date and commit position, predecessors and
reason. Evidence IDs are immutable per revision. A revocation names the exact
previous decision(s), hence their grounds. Never backdate the knowledge clock.
A catalog correction learned in 2026 about the 2010 work leaves A as known
in 2025 and the byline unchanged. The March 5–10 interval means [5,11).

Withdrawn individual decisions do not silently fall back to an account default.
Control alone gives no writer; a range requires an explicit authorship rule.
Same-person links are reversible, shared aliases are not transitive, a
contradictory different-person link quarantines the connected component.
Independent grounds can survive a split. Multiple accepted writers require
an explicit joint group in this fixture. Equal names, hypotheses, quotation
and subject never confer authorship. Roles and policies here are examples,
not a public ontology.

One index per fixed audience in the lab. Apply current rights to source,
decision, evidence and output even at old cuts. Under lag or policy mismatch,
use a full scan, never the older posting as current. Release compares the
entire prepared bundle, including the planning input, with a recomputation
under current rights. Host-side private cursors pin the cut, not permission.
Assumes a serialized recheck/handoff and trusted scope labels, not a complete
authorization protocol. A visible statement may need a separate public
withdrawal if contrary evidence itself cannot be shared.

## Results and limitations

34 current and 22 historical explicit expectations: zero incorrect transfers
or misses. Index and resolver agreed on IDs and grounds for 794 comparisons
(205 nonempty). 61 bounded visibility probes showed no differences from
authorized controls. These are counts of checks, not independent samples
or a claim about all paths. Full scan and index share role resolution;
the generated timing fixture additionally checks independent closed-form
truth for every result. The ordered full enumeration is separate from
role-first top K. With 7 works, selecting the first two before filtering
loses both correct hits. With a write between pages the pinned B result is
w3,w4,w5,w6, the new result w1,w3,w4,w5.

One reassignment invalidated 12 warm view entries (answer, card, summary,
plan, context, citations for *both* endpoints). Changing only proof also
invalidated release. For the cat fixture, the first-person claim, sibling
relation and tentative interest change grounds. Olga remains the subject,
Omsk a *reported* city with a different speaker; independent cat evidence
about the former speaker survives. Extraction is manually fixed. Only the
author-enriched encoder input changed; no new model vectors were measured.

Persistence: Linux C++17, pinned containers b28ce3a9 + libmdbx v0.14.4
a032e40c, Sync off. 8 fixtures × 2 audiences × 7 processes = 112 processes,
16,632 comparisons. Two ordinary pre-opened tables store a synthetic decision
log and posting deltas in one writer. Verify after commit, abort and a
stale retry. Reopen reads persisted deltas without relying on a regenerated
index. This does not test atomic schema bootstrap, interrupted power,
concurrent production writers, Product Search, or a proposed MDBX wire format.
Each DB is a synthetic experiment with an independent audience; access to
the journal itself is host-trusted.

## Timings

Python 3.14.4 WSL2 x86-64, seed 20261222. Warm Python memory only, nearest
rank p50/p95 in **ms**, 64 authors, 100 transfers, 100 current and 100
historical queries per size, alternating execution order. Total write time
includes append of evidence and decision plus incremental posting changes.
No disk, tokenization, provider, encoding, full product ranking or transport.

| N | full current | index current | full history | index history | write incl. index |
|---:|---:|---:|---:|---:|---:|
|128|1.928/2.425|0.007/0.015|1.799/2.020|0.008/0.020|0.039/0.095|
|2048|27.853/34.866|0.062/0.096|27.768/34.731|0.062/0.117|0.041/0.074|
|8192|115.146/123.914|0.266/0.392|115.382/125.115|0.257/0.367|0.045/0.074|

At 8192 the append-only p95 was 16.107 µs, added maintenance p95
60.389 µs (do not sum percentiles). Each transfer changed two postings.
Single-run numbers are directional; a download and model pilot overlapped
parts of the early measurements. See separate paired fanout control.

An identity change is not a one-message write. The initial 2048-record
fanout probe with concurrent model load had split p95 327.316 ms. In the
separate matched experiment (30 joins and 30 splits), full reconsideration
vs conservative person→target screening visited 2048 vs 64 records, changing
128 postings including proof-only changes. Join p50/p95 169.561/261.657
vs 6.081/8.655 ms; split 169.568/249.057 vs 5.923/8.242 ms. Version histories
agreed at all 60 edits and 200 fixture prefixes. The screen retains 2048
distinct candidate-target pairs plus history. Dense or heavily corrected
components may reach the full corpus. This is not a constant-time guarantee.

## Advisory model control

Windows Python 3.11, Qwen3-0.6B Q8_0 and llama.cpp b13581 from the PM1 line,
one local slot. 12 answerable and 12 underdetermined synthetic cases, two
candidate orders each. Token N is a post-hoc sensitivity check, not another
independent sample.

| abstention token | correct /24 | with exact grounds /24 | abstain on unknown /24 | changed person on swap /24 pairs |
|---|---:|---:|---:|---:|
| ? |16|12|0|11|
| N |12|8|0|24|

No positive decision can be authorized by these suggestions. Do not extrapolate
to other models or ordinary language use. This is a tiny constrained pilot,
not a matched evaluation of PM1 quality. Store the negative result.

## Historical decision (superseded by the correction above)

Preserve observation identity; add role, reversible evidence and dual-cut
semantics to AM-13/19 planning. Keep a scan oracle. Consider a rebuildable
role index for frequent inverse lookup, not a mandatory cache. Do not select
an engine or freeze an API yet. Next measure skew, independent support
thresholds and rights changes at a serialized publication boundary.
[Sources and reproduction](../../tools/attribution-lab/README.md).
