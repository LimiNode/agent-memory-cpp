# Selected BM25 cost and correctness controls (2026-12-15)

Private Draft of #833. No default, persisted schema or release change.
Profile **before** choosing a traversal. Use the fixed #833 input digests:
the eight R2 technical requests and 32 ArguAna stratum midpoints as
long controls. Also run 32 short title/topic-style probes (first three
words, no quality claim). Report DAAT and TAAT above *the same* selected
posting window. Classify dictionary/unit stats, eligibility, revision
comparison, IDF, scoring, field validation, candidate construction and
sort. Record the clock floor and retain an uninstrumented matched wall
control. Do not interpret timings under instrumentation as latency.

Preserve repeated-term float accumulation order, charged visits (including
denied rows), immutable revision binding, zero/unsupported/budget outcomes
and full pre-admission retention. For any alternate traversal compare
entire responses against the independent TAAT/DAAT and the existing
reference before measuring savings. A final top-K comparison may only
truncate **after** admission. Prohibit threshold pruning until it has
scorer-, corpus-epoch- and field-specific conservative numeric bounds.

## Findings: do not switch defaults

Private component, not a new public policy selector. `retrieve_product_bm25`
keeps the existing scorer. `ProductBm25Execution` takes the same route
in the real static library, with a call-local policy selected by the
trusted host. Neither the request nor a process-global setting selects
the scorer. Both paths use the same T0 census, grant, posting
construction and admission budgets, source verification and T1 checks.
No separate persisted lists. In particular a query K of 1 **does not**
turn 18 eligible candidates into a complete result when the budget is 16.

### Single-source eligibility (follow-up, 2026-12-16)

The strict Raw Markdown profile can represent one original source per
active Chunk. A valid quote with an additional `derived_from` dependency
is outside that profile. Neither a grant for the child nor permission for
population influence proves access to its dependency. Reject the entire
snapshot at T0 (`InconsistentSnapshot`, no hits), even for an unselected
member: silently skipping it would change the ranking population.

Change **only** that field on either of two real imports, leaving text,
revision, projection, statistics, CAS and grants intact. Require no scoring
visits or final observation hook. Restore the exact row and recover the
allowed second hit at K=1. This is a profile boundary, not a general
prohibition on derived knowledge or a new multi-source grant contract.
Historical timings below predate this control.

On `2c372283`, the permitted child was returned with its original
bytes and the final hook ran. This does not demonstrate disclosure of
the parent's bytes. The ingestion CTest failed with `single-source
profile admitted a derived Chunk`. After the guard, 17/17 CTests on
each of MinGW 15.2 and MSVC 19.44 Release: header, lexical value,
flat and exact index, persistent index and candidate adapter, selected
controls, ingestion and all nine Product walk modes. The separate
two-import probe refused before the hook on both compilers.

### Where time went

MinGW 15.2 Release, shared Windows machine. Fixed pre-change
`14d24a805b2c808a55f4dc93d67b37a49b8788cf`. Values below in **ms**,
medians over 32 queries each. ArguAna long and first-three-word controls
have median 196 / 3 terms, 518,661 / 8,612 logical postings. The metadata
and postings were already selected in memory, no storage or CAS time.

| Classic | Matched wall | IDF | Lookup | Walk | Eligibility | Revisions | Math | Candidates | Sort |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Long TAAT | 422.88 | 26.32 | 55.45 | 109.44 | 46.06 | 57.40 | 13.72 | 160.60 | 3.39 |
| Long DAAT | 87.08 | 27.50 | 1.63 | 29.02 | 1.35 | 15.82 | 12.84 | 3.36 | 2.52 |
| Short TAAT | 12.01 | .43 | .99 | 2.21 | .79 | 1.15 | .23 | 4.07 | 2.98 |
| Short DAAT | 6.55 | .44 | .77 | .35 | .60 | 1.28 | .23 | 1.42 | 2.26 |

Separate instrumented process. Successive source markers delimit work,
including control flow up to the next marker; e.g. TAAT construction
includes accumulator lookup/insertion. Subtract the empty marker floor
(62.66–63.51 ns/call), clamp negative estimates at zero. Do not sum
medians or infer pure function costs: markers change optimization, and
control returns/continues can shift category boundaries. The eight tiny
technical requests have just five median visits (2.35 µs DAAT total),
not suitable for ranking individual categories. BM25F title/body DAAT
has a 1.08 / 1.11 ms field validation pass for long / short. Its math
also includes per-match field lookup and separate length normalization:
45.61 / 1.92 ms, not just a once-per-query check. Full validation
remains necessary for unauthenticated experimental fields.

### Implementation and allocation costs

Prepare IDF once per distinct active token. Evaluate Classic length
normalization once per eligible unit using the same FP32 grouping as
the public term function. Collapse repeated physical cursor visits,
not charged logical work or the ordered sequence of FP32 additions.
Reject overspend before multiplying DF by occurrences. An inactive
dictionary ID and an unknown word do not add visits. Preserve numeric
ties and the entire positive window, including revision and resource
identity. Dense compresses sparse uint64 IDs, has a four-million-physical-
posting ceiling and is an explicit study, not an automatic fallback.

Allocation probe: thread-local counters over ordinary new/new[] on the
32 frozen long samples, outside the wall-clock executable. Median calls /
cumulative requested bytes, not peak resident memory:

| Walk | Calls | Bytes | Median result capacity |
| --- | ---: | ---: | ---: |
| DAAT reference | 16 | 4,985,288 | 16,384 |
| Linear with node map, prior control | 142.5 | 1,340,600 | 8,673 |
| Linear sorted slots | 4 | 1,332,408 | 8,673 |
| Heap sorted slots | 5 | 1,333,448 | 8,673 |
| Dense sorted slots | 9,909.5 | 10,487,984 | 8,673 |

Sorted slots avoid a map node per token. On three-word probes they use
4 calls / 1,303,008 B vs 15 / 2,490,288 B but **increase** median retained
capacity (8,571 vs 8,192). For eight tiny probes 4 / 940 B vs 3 / 540 B.
No retained cross-request scratch. Vector scratch estimates reported by
the screen are not allocator accounting; exclude e.g. hash-table nodes.
The node-map control is at `52b770c0` (same ranker and initial traversal
as the first timing screen); output receipts are separate experiments.

Late K sensitivity only: remove the leader and every seventh in score
order, restore numeric input order, compare full sort vs partial sort
on **indices** with original tie breaks, three alternating repetitions
each. At median 7,433 admitted long hits, full / partial µs:
K1 976/46, K10 970/51, K100 987/107. Short K10 787/28. This is not
measured Product latency, authorization, a WAND bound, or permission to
truncate the original window earlier.

### Product control

Independent full flat replay, 18 real Markdown imports. Granting all
18 must refuse, rejecting the leading two must return the correct
verified bytes at K=1 and 10. Run 3 distinct terms or 10 repetitions of
those terms; debit 54 or 540 visits. Rotate six Classic implementations,
discard one warmup, 24 observations per cell. µs, median; the two runs
contain 576 timed calls each.

| Release | Terms / K | Stock | TAAT | DAAT | Linear | Heap | Dense |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| GNU | 3 / 1 | 10067 | 9511 | 10272 | 10472 | 9822 | 9849 |
| GNU | 3 / 10 | 10168 | 11079 | 10869 | 9697 | 10988 | 11757 |
| GNU | 30 / 1 | 11006 | 10478 | 12152 | 10799 | 10665 | 10975 |
| GNU | 30 / 10 | 9387 | 9475 | 9069 | 9143 | 9162 | 9155 |
| MSVC | 3 / 1 | 12658 | 11543 | 11631 | 12016 | 12076 | 12734 |
| MSVC | 3 / 10 | 9217 | 9187 | 9390 | 9465 | 9338 | 9761 |
| MSVC | 30 / 1 | 9019 | 8569 | 8658 | 8409 | 8646 | 8325 |
| MSVC | 30 / 10 | 8967 | 9064 | 8609 | 8837 | 8744 | 9175 |

The full path has no consistent timing winner. These calls include
opening and checking source bytes, not ingestion or index building.
Separate two-document tests cover every flat policy, a denied leader,
missing publication, refusal at each budget, a genuine miss, a foreign
namespace, an active writer and host-grant errors. The visits counter
stays private, including on failure. Both Release builds passed 12/12
focused CTests. Do not extrapolate to unbounded collections.

### Formula scope

Classic keeps the existing operation sequence. Plus adds delta after
saturation **on matches only**, with positive Lucene IDF; PlusLogN
uses ln((N+1)/df) instead. L adds delta to normalized TF before
saturation. BM25F sums weighted, separately normalized roles before
saturation (union DF); title/heading/code/symbol/tag/structured/body
gains 2/1.5/1.25/1.75/1.125/1.375/1. Body is the residual. Each explicit
role needs its own length and per-token TF. Match Original descriptor,
publication sequence, resource generation, projection revision and the
named structured extraction recipe. Role tests use actual SearchProjection
fields and compare a manual calculation, not just two equivalent walkers.
The full-corpus screen has title/body only. Structural checks cannot
certify who assigned the roles or recover them from flat TF. Reject F
on the private Product path until an independently certified, versioned
field partition is available. These weights are not a persisted schema.

### Full paired screen

See [measurements and digests](selected-walker-profile.receipt.json).
At `4f1f5f62`, MinGW Release, the four private walkers agreed on the
entire positive support and scores, not just the first K. The four
pre-existing formulas also agree with the prior recorded count, visits,
top 100 IDs and scores. The reference sparse matrix uses the native
tokens but its own FP64 formula. No top-ten difference in 5 × (8 + 225 +
1,401) = **8,170** query/policy rows. Peak score discrepancy over the
retained hits, normalized by max(1, native score), below 2.49e-6.
That does not establish exact order at deeper ranks. Seven of the
eight technical queries have judgments; the eighth checks empty output.

Medians, ms. For each ArguAna request the reference, sorted linear,
heap and dense columns use identical inputs. Timings overlap other
qualification workloads and do not provide a stable latency estimate.
Compare methods **within** this screen, not to the pre-change profile.

| ArguAna | Reference | Linear | Heap | Dense | nDCG@10 A / Cranfield |
| --- | ---: | ---: | ---: | ---: | ---: |
| Classic | 95.98 | 48.60 | 66.02 | 48.29 | .45847 / .40474 |
| Plus | 91.87 | 53.24 | 71.34 | 59.41 | .41123 / .37864 |
| PlusLogN | 94.54 | 53.67 | 71.84 | 59.41 | .41136 / .37810 |
| L | 92.79 | 53.87 | 71.84 | 59.35 | .41995 / .38389 |
| F | 131.12 | 70.97 | 91.04 | 133.10 | .45195 / .41735 |

Median 178 terms / 114 distinct active; 484,118 charged / 169,964
physical visits. Classic p95 206.59 vs 90.82 ms for linear, but dense
takes ~4.35 MB median vector scratch vs ~13 KB linear. On the 19 natural
Cranfield queries with at most eight terms, Classic 2.54 / 2.21 / 1.88 /
2.80 ms with identical median 1,775 physical and logical visits. The
three-word ArguAna Classic probe gives 13.48 / 11.45 / 11.96 / 16.28 ms;
the eight technical requests take 4.30 / 4.35 / 4.05 / 6.35 **µs**.
Do not infer a production dispatch rule from these cohorts.

### Reproduce

Use the [original inputs](https://github.com/LimiNode/agent-memory-cpp/blob/506a2c2b4b2dbc98f02d78bcf89162e4361c75e0/guides/experiments/2026-11-06-lexical-quality-baseline.md)
and the matching collection reader. First reproduce DIR in a clean checkout
of `14d24a80` (OLD = that MinGW Release build). T is the **absolute**
path to [the checkers at the measured cut](https://github.com/LimiNode/agent-memory-cpp/tree/506a2c2b4b2dbc98f02d78bcf89162e4361c75e0/tools/lexical-research).
In the old checkout,
with the same SYSTEM dependencies, run:

```text
python -B T/profile_selected_baseline.py --build OLD --input DIR --output PROBE --containers CONTAINERS --mdbx MDBX_PREFIX
```

With MDBX, tests and research tests enabled at `506a2c2b`, build
`agent_memory_selected_lexical_screen` (EXE), `agent_memory_selected_cost`
(COST) and `agent_memory_product_walker_check` (GNU/MSVC). Use fresh
WORK, PROBE and suffix. The collector adds allocation files to PROBE.

```text
python -B T/check_prepared_walks.py --baseline DIR --work WORK --reader READER --source SOURCE --allocations PROBE --suffix alloc5 --samples --run EXE --cost COST --facade GNU --facade MSVC tech cran arg
```

For offline replay replace the executables and their flags by
`--product WORK/facade-0.csv --product WORK/facade-1.csv`. The output is
the receipt's `walks` member. File digests including timings identify
this run, not invariants across repeats. Pre-change rows are medians,
keyed by formula ordinal and 0 TAAT / 1 DAAT; time columns are µs.

The GNU JSON-on variant also passed 12 focused checks and six separate
baseline, scope and freshness controls. Release installs (GNU/MSVC)
each exported 157 headers, excluding the private prepared and MDBX read
headers. A standalone C++17 package consumer per install passed reopen,
exact Markdown source and denied access. Those consumers use the
unchanged public path; they cannot select an experimental policy.

## Classic IDF integration check (2026-12-16)

The independent frequent-term fix in #790 (`e8b30c60`) predates the
extraction here. Do **not** apply it to only one walker. In a separate
build of `561c49fa`, replace only the Classic computation in
[Bm25PreparedInternal.hpp](https://github.com/LimiNode/agent-memory-cpp/blob/561c49fa458250629dafe0a078ce690f9d68d672/src/agent_memory/lexical/Bm25PreparedInternal.hpp):
compute `N - df` as an integer, use double precision for
`log1p((double(N - df) + 0.5) / (double(df) + 0.5))`, then round to
float. Recompile both Lexical and MdbxPersistentLexicalCandidateAdapter
and relink. No scorer change is included here.

The original arithmetic failed the common-term test from #790; the
substitution passed on MinGW and MSVC. It also exposed a weakness in
the DAAT test: sorting the contributions could give the same leading
score. Swap the fourth and eighth terms without changing frequencies
(51 logical / 18 physical visits). Now both builds pass on both IDFs.
On MinGW, forcing Classic occurrences into sorted slot order failed
the exact-score comparison with **each** IDF. Both substituted Product
binaries passed `agent_memory_product_walker_check compare` (576 calls
each across six walkers). Treat these as correctness runs only.

Repeat the prepared MinGW screen above for each NAME in tech, cran, arg,
with the substituted executable (NEW) and a fresh output directory:

```text
NEW DIR/NAME.input CHANGED/NAME.rows CHANGED/NAME.words 1.2 0.5 --prepared
python -B T/check_classic_idf_delta.py --self-test DIR WORK CHANGED
```

[Audit](../../tools/lexical-research/check_classic_idf_delta.py) fixes the
original prepared records, including the work ledgers but excluding four
clocks. It independently reconstructs Classic from tokenizer output and
DF, adding FP32 contributions in **query order**, and requires the same
nine significant digits, order, count and visits. All other policies must
match the reference exactly. Across 8,170 rows, the ordered top ten
agree with both the prior run and the FP64 calculation. Six in-memory
controls corrupt scores, capacity, physical charge, input or tokens.

| Corpus | Classic hits compared | Changed scores | Max absolute change | Reordered lists |
| --- | ---: | ---: | ---: | ---: |
| Technical | 15 | 0 | 0 | 0 |
| Cranfield | 22,500 | 4,971 | 0.0000076 | 0 |
| ArguAna | 140,100 | 29,137 | 0.000305 | 1 |

The top-100 **sets** did not change. At ArguAna query 899, ranks 21–22
(one-based query and document ordinals), 3187 and 7607 tied at
72.4124832. Only 7607 rose to 72.4124908, moving ahead of 3187. FP64
also favors 7607 (72.4124854 vs 72.4124593). This is not deep-rank or
score parity. The audit checks this specific reversal. Maxima above
compare serialized scores for the same document. SHA-256 of changed
records without clocks (in table order):

```text
8dc6e70d64fb037daa7e7070a5dc83074e71d302cab9c635e7e75a4a12deee6c
62ccf19d5c59ddb5f1c6983b733be6b01175143033ef961d26b643b30fd06969
b698685a826fc4603339592a7bd0070722b4aca8569af884be823efc3a0148cf
```

## Statistics are not an eligibility mask

Use three bodies (`alpha alpha alpha`, `alpha`, `beta`), no titles,
query `alpha alpha beta`, k1=1.2 and b=.75. With the full population
Classic ranks 1,3,2. Suppressing 1 leaves 3,2 with the same scores
(1.17273045 and 1.12392163). The walk still charges 5 visits. Instead
rebuild with only documents 2 and 3 and the order is **2,3**: now N=2,
both DFs are 1, and the scores are 2 ln 2 and ln 2. Only 3 postings
are visited. K=1 distinguishes the contracts even when the candidate
IDs are identical.

[Native control](../../tools/lexical-research/test_selected_lexical_screen.py):
TAAT and DAAT, Classic, Plus, L and body-only F, MinGW and MSVC Release.
In the prepared repeat, PlusLogN differs: the full-population eligible
pair ties at 3.04382014 and is ordered by ID. Do not generalize the
reversal to all choices of IDF.

The Product path here **requires** permission for the ranking
population and environment influence separately from grants for hits.
The small #772 exact control instead rebuilds statistics over just the
admitted window. This comparison does not authorize either path to
substitute for the other. Keep statistics population, epoch, formula
and permission together in any future selector. No change to grants
or authority semantics.

### Shared arithmetic boundary (2026-12-16)

Separate the private IDF, normalized term frequency and saturation
operations for the variants from the MDBX walker. The same small
non-installed source must be usable by #772 without a storage adapter.
Do not move grant evaluation, field ownership, statistics selection
or cursor traversal into this helper. Classic remains on its original
FP32 path; do not absorb the #790 numerical change here. Require prior
ordered results and charges, field checks, both compatibility modes
of Plus, and preservation of the unchanged public interface. Do not
relabel previously measured clocks as runs of the extracted code.

Use the same inputs DIR, an empty output directory per compiler and
the current `agent_memory_selected_lexical_screen`. For NAME in tech,
cran and arg, run the first command for each binary with OUT set to
G or M respectively, then the [paired check](../../tools/lexical-research/check_shared_variants.py):

```text
EXE DIR/NAME.input OUT/NAME.rows OUT/NAME.words 1.2 0.5 --prepared
python -B T/check_shared_variants.py --self-test DIR G M
```

MinGW 15.2 and MSVC 19.44 Release, original Classic arithmetic. The
extracted header is the same Git blob as in #772 at `ca111722`
(`7f65cc13bba54b16d9f4d7254624b974a267bc70`). Screen SHA-256:

```text
MinGW 4207044f880c6387104ebac3eeff54c523fd31dd59e787c001e3c8a1823c20a2
MSVC  5064deaa252c23b46f0f5cc59ff24c4204d1fef9a4aca5d12c12fdb6e6086ab1
```

Pin MinGW to the existing sorted-slot fingerprints above (original,
not the #790 substitution). Rebuilt the preceding MSVC `f28b81ce` in
a fresh tree: `7207a9e285f7888a204307aad411ab3795c7269731f2818f24858123dd6e7fdc`.
Within each compiler all five policies matched the prior token streams
and complete records except four elapsed times. Compare columns 0–6
and 19 onward across compilers, including all retained scores at the
writer's precision. Require finite nonnegative clocks, but compare
capacity and scratch to the corresponding compiler, not each other.
Twelve corruptions of counts, charges, capacity, scratch, hits and
clocks were refused in memory.

| Input | Query-policy rows | Ordered ID:score pairs | Rows with different capacity or scratch across compilers |
| --- | ---: | ---: | ---: |
| Technical | 40 | 75 | 10 |
| Cranfield | 1,125 | 112,500 | 1,125 |
| ArguAna | 7,005 | 700,500 | 7,005 |

8,170/8,170 rows matched on work and ranked results; no ordering or
score changes in 813,075 retained pairs. This is not a new held-out
evaluation or proof of bit identity for unreported results.

15/15 focused CTests per compiler: lexical values, flat and exact
indexes, selected controls, persistent candidate adapter, Raw Markdown
Product ingestion and all nine Product walk tests. Compare mode recorded
96 calls for each of stock, TAAT, DAAT, linear, heap and dense per
compiler. Each install matched all 157 headers of the fresh `f28b81ce`
install; no private header is installed. Exclude an older install
predating the private facade hook. The two statistics populations
described above remain deliberately distinct.

### Corrected Classic and the four alternatives (2026-12-18)

Question: does correcting the Classic arithmetic change the choice of
scorer or justify a new profile? Expect a numerical improvement, not
unchanged deep ranks. Rerun the frozen prepared inputs on #833
`8d132a5c`, Release, MinGW 15.2 and MSVC 19.44. The branch already
uses the positive log1p helper and rounds Classic IDF to float; the
other variants keep their own arithmetic. This is formula and output
compatibility with #790, **not** a merged Product tree. Against
`fea72432`, Git reports conflicts in seven paths including Lexical.cpp,
its test, CMake, packaging and the projection store. Resolve these with
the respective owners and requalify before integration. The independent
single-source correction is isolated on #808 in #848; do not apply it
twice or require new scoring profiles to admit that fix.

Run the same two EXEs as above with fresh G and M. DIR is the original
selected input and reference quartet per collection (input, words, rows,
log); OLD contains the original prepared MinGW rows and words from
`4f1f5f62` (tech-new, cran-all, arg-all). READER is the pinned
`r4_screen_inputs.py` from #830 at `e6e195cc`; SOURCE holds its
digest-checked external collections. T is `tools/lexical-research`.

```text
python -B T/check_shared_variants.py --idf-790 --self-test DIR G M
python -B T/check_classic_idf_delta.py --self-test DIR OLD G
python -B T/profile_corrected_variants.py DIR OLD G M READER SOURCE
```

Both compilers matched on 8,170 rows, 813,075 ordered ID/score pairs
and visits. The checks reject the wrong arithmetic family. Against OLD,
34,108 of 162,615 serialized Classic scores changed (0 technical, 4,971
Cranfield, 29,137 ArguAna). No change to Top-10, Top-100 membership or
the four other policies. At K=21 the ArguAna query at one-based ordinal
899 **does** change membership (7607 replaces 3187, neither judged
positive). At K=22 only order differs. The independent FP64 calculation
supports the new order. The comparison stops at 100. Separately, on
the first 128 collection sizes #790 changes 3,938/8,256 discrepancies
against FP64 log1p rounded to float on main `60cbb17a` to 0/8,256 on
both compilers. This finite check is not a general error bound.

Binary positive judgments, macro nDCG and recall at 10. Cranfield (C)
has 225 queries; ArguAna (A) uses 1,401 after the five fixed exclusions.
PlusN uses the alternate log IDF. W/L is per-query nDCG vs corrected
Classic; ties omitted. The seven judged technical queries agree across
policies; the separate no-answer control stays empty. Time columns are
**dense walk only**, ms p50/p95 over the same requests, linear quantiles.

| Set | Policy | nDCG | Recall | W/L | MinGW | MSVC |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| C | Classic | .40474 | .37570 | — | 1.89/3.60 | 2.02/3.02 |
| C | Plus | .37864 | .35595 | 43/101 | 2.07/3.87 | 2.18/3.40 |
| C | PlusN | .37810 | .35540 | 43/102 | 2.11/4.02 | 2.27/3.31 |
| C | L | .38389 | .35861 | 40/96 | 2.10/3.78 | 2.17/3.29 |
| C | F | .41735 | .39184 | 72/44 | 4.62/7.54 | 4.71/7.25 |
| A | Classic | .45847 | .73804 | — | 38.19/57.60 | 52.66/80.88 |
| A | Plus | .41123 | .67523 | 90/387 | 46.17/71.95 | 59.73/90.94 |
| A | PlusN | .41136 | .67452 | 91/386 | 46.44/70.67 | 59.20/91.37 |
| A | L | .41995 | .68594 | 75/346 | 46.48/70.51 | 59.72/90.94 |
| A | F | .45195 | .72805 | 59/123 | 89.08/155.44 | 124.63/201.40 |

Same charged work, different scoring cost. F helps on C but hurts on A
and costs over twice the Classic median on both. The paired profiles
also report reference/linear/heap, capacities, scratch and worst query
losses. Shared host, one sweep per compiler, repeated study data, no
storage or admission timing. These measurements do not identify a
production latency winner. Keep Classic; any new F test needs certified
field ownership and a held-out collection. Both builds passed 12/12
focused CTests including lexical values, selected controls, Product
ingestion and nine walk tests. Product and public policy selection remain
on hold.
