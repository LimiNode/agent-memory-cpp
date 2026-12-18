# Search handoff after the substrate gate

This is a review queue, not permission to merge. Independent kernels
can proceed without Product; the public search release remains on hold.
See [the plan](../compact-search-release-plan.md) for scope and budgets.

## What was checked

At 2026-12-16 12:45 UTC, main `906923e8870083828b3739e4f6640633530f7d3e`
(tree `78debe120717c6d8cbcd803847eb628dc9420b9a`) includes #831.
[All 140 open PRs](search-queue-2026-12-16-post831.tsv), including the other
owners for dependency context. Classification is by **supply unit**, not
by readiness to merge. Do not copy owners' full branches or infer that
a superseded PR was closed.

| Independently reviewable | Dependency | Product | Release | Evidence only | Superseded |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 12 | 26 | 10 | 6 | 82 | 4 |

* Resolve the live base ref for every PR; 72 recorded base OIDs differ.
  Recompute ancestry from 3,109 Git commits, retaining both merge bases
  of #800 and using its base tip only for the native comparison.
  The review cutoff is not an atomic GitHub snapshot. The table
  records #772 before this report; it does not attest its own commit.
* 16 failed rollups outside the independent set. No unresolved threads
  in this cut. Distinguish SKIPPED from success, and reruns from new
  revisions. Neither a green run nor zero unresolved threads is approval.
* [Exact-head sample](search-runs-2026-12-16-post831.tsv): 60 pull-request
  workflow IDs on 29 priority PRs were also read directly through the
  Actions API. Each pair is one CI and one Packaging; #770 has two pairs.
  Recheck after any head/base change, including this evidence update.
  The checker matches frozen records, not live API signatures.
* 28 heads add production statement markers relative to their merge
  base (special case above); none in the independent set. Zero growth
  on a stale base does not qualify its merge result. The inventory
  counts tokens, not runtime calls.

With the archived commits present locally, from the checkout:

```text
python -B tools/compact-search-api-sketch/verify_queue.py --history --substrate --evidence-tree
```

This checks all three cuts. The [evidence-only recipe](../compact-search-release-plan.md#evidence-without-the-product-stack)
uses a temporary index, reproducible without the author's workspace.
Omit that flag to avoid writing even tree objects. Scoped source
compositions below are local rebuilds, not extra CI, signed artifacts
or remotely reachable commits. Re-test on the actual owner cut.

## What can travel independently

Use C++17 Release, fresh Ninja builds (MinGW 15.2 and MSVC 19.44),
tests and research tests on, JSON, Zstd and examples off. For ordinary
components use SYSTEM with the pinned sources (libmdbx 0.14.4
`a032e40c`, containers `b28ce3a9`). Neither experimental writer is
enabled here. Keep hosted jobs and local configurations separate.

* Portability: on main plus #802 alone (tree
  `be66ebae99e99ff9aaeece9b922d134f57a0c31e`), Clang 22.1.4 targeting
  x86_64-w64-windows-gnu. The original nodiscard diagnostic at
  BinarySignature.cpp:190 failed syntax checking, the fix passed.
  With the MinGW 15.2 libstdc++ toolchain use `-femulated-tls -pthread`;
  linking without the TLS option failed. 7/7 binary controls and
  159 matching installed headers. #802 is the portability owner's
  stale head, not a branch we updated.
* #846 changes only the isolated ownership test target: MSVC SYSTEM
  selected a pair rather than an optional with the default
  `__cplusplus` (C2039). Keep `/Zc:__cplusplus` private to that target.
  The bundled control passed before; both providers pass after.
* Arithmetic: #819 and #823 separately; #771 → #795 → #817 in order;
  #769, #789 and #790 separately. Review #788 and #792 as independent
  storage-work changes. No approval of a Product route follows.

Local combination only, tree `3cd520f2e0f61c6e6ae0ba6b6d9ae94f4e0e22b0`.
Start at main and apply #802, #846, #819, #823, #817 (includes #771
and #795), #769, #789, #790, #788 and #792. Five pairwise conflicts
(#823/#817, #823/#789, #817/#769, #817/#789, #769/#789) affect only
CMake source, private install exclusions and test declarations. Keep
both additions in that order, once, in their original conditions.
Do not take either whole side. Of 47 changed files, all 31 non-CMake
source/test/tool blobs match their final supplying branch.

27/27 focused CTests per compiler (binary signatures, vector/cosine,
hybrid, INT8, lexical, segmented and persistent indexes, SHA, two
packed scorers, THQ, header and ownership checks). Of 159 installed
headers only the #790 documentation in Lexical.hpp differs from main.
No assertion about a future public ABI.

Per compiler on #819 and #823 separately (2/2 focused checks each)
and on the joint tree: 152 historical DE windows × 128 supplied IDs,
19,456 exact scores per scorer, 152/152 ordered top tens, including
the LSQ32 FP32 narrowing check. Score and NaN mutations refused.
Use the replay scripts in `tools/agent-memory-bench` and input identities
in the two 2026-12-14 library port receipts at the respective heads.
These are fixed-window numerical checks, not recall or end-to-end search.

| Scores | SHA-256 on both toolchains |
| --- | --- |
| #819 TQ1+PQ8 | `188dd9b7afd9943696a977ba744e6d25b1bc1a58ae32ca52f02790577978897c` |
| #823 LSQ32 | `4bddcb98d2eea9ad22717101a470ffafecd226a6ac022f21e19c66f38bd2e867` |

## Managed readers are a different decision

Do not publish the managed conversion or update the dependency pin
before owner admission. #734 and #755 still add 14 and 24 native tokens;
#770 has five changes each way. They are 11 commits behind main.
Their hosted results apply to the unconverted heads only.

Following the storage owner's split, test on SYSTEM libmdbx 0.14.4 with
unmodified containers #348 `0ce67643` plus #350 `a54bce1a` (local tree
`cd364c7fccda3141be321d75757bc4ed76df672b`). No #838 pin or upgrade
script change. Independent reference points on main, MinGW Release:

| Step | Local tree | Tokens | Focused pass |
| --- | --- | ---: | ---: |
| Managed lexical #734 alone | `0b9b304024779ec000285ef3820fbdd00be2bff3` | 322 | 3/3 |
| Catalog key limit only from #839, without lexical | `b80f9d8bd028edd0b7e20b3633de7d969af043df` | 319 | 2/2 |
| Then #755 with #770's namespace checks and #840 metadata only | `006c2ebe8591a4827ed721d981a8b80f652f1c60` | 319 | 5/5 |
| Then Raw Markdown only of #770 | `2187551e345472469359c73353f9fb9e61debc1e` | 319 | 5/5 |
| Then #784 | `e9557dc59e0ac903c2df5d9508fe24c0dcd2f7e0` | 319 | 5/5 |

Adding #734 first instead reaches the same tree after these steps,
`8965c677475f0f7182a56d2c1ac5e692acd9ea1c`. Both compilers passed
11/11 focused tests (287.54 / 270.67 seconds). The only inventory
reduction here is the three catalog tokens. A stale ledger failed.
All 153 upstream files under include, cmake and the root CMake file
matched the tested joint upstream tree.

## Composed checks, not promotion branches

Local only. Start from the independent set plus the five reader
steps. Include these changes once, keeping the research and disabled
writer options separate:

* #843 `d0de67a7`: scoped canonical and covering witnesses.
* #844 `af5d5d03`: compact directory and controlled proof traversal.
* #772 `5d9e77a4`: validate dense metrics before work or grants.
* `AGENT_MEMORY_EXPERIMENTAL_MDBX_POPULATION=ON` and
  `AGENT_MEMORY_EXPERIMENTAL_MDBX_DIRECTORY=ON`, no pin changes.

The result (`64ae552f168830c62a2fcd87531422cee2f7105a`) has 319
production tokens, so **fails** the strict release check as intended.
Main, the evidence-only tree and the independent set have 322. The
DBI manifest, negative controls and extension budget passed. This does
not reserve a durable production format.

Both compilers passed the five writer-failure and two second-member
checks. An intentionally premature commit changed the store and failed
the rollback control (exit 1). In the [#843 window](https://github.com/LimiNode/agent-memory-cpp/pull/843)
separate consumers checked three documents / nine physical rows and
256 / 515. A switched fixture was rejected before workspace creation.
At 256, one membership pass charged 804 probes. Both packed and RRF60
moved from ordinal 54 to 8,006 when 54 was denied. The 256 dense and
243 positive lexical results cost 10,032 ranking bytes, then 123 at
opening. A budget of 10,154 failed and 10,155 passed. This is separate
discovery plus selective opening, **not** a higher Product census cap.
The 128-row strict profile, source checks and release defaults stay put.

The subsequent #843 test-only change `f7c5037a` plus #844 above
(tree `2a1a49da`) held the directory generation, root and code bytes
constant. A new selector alone must block the next coverage read;
even a participating write in an unrelated scope must not heal it.
Population, directory and their two reopen tests passed on both
compilers. See #843 for the isolated negative control.

The [linear-order run](https://github.com/LimiNode/agent-memory-cpp/blob/fa2b2da8f3f40e08277e62b7c0bf2d1f1452cdc2/guides/experiments/scoped-population-0.14.4-linear.receipt.csv)
is measured at `4f11550e`, not the later batch API. Two scopes at
1k, 10k, 100k and 1M; exit 0 and 66 negative controls. At 1M:
2,000,003 primary rows, 266,722 nodes, 1,086 staged batches, file
784 → 1,808 MiB. All 1,028 fresh scope checks over the four sizes
used three probes / 234 bytes. At 1M p50/p99: scope 18.7/48.7 µs,
member 145.6/274.1 µs. Full audit 1,254.85 s, **not** faster than
the previous 749.039 s with different HDD contention. Keep the 100k
catch-up p99 370.085 ms. Do not equate this local covering index
with a verified posting, compact, or mixed-source population.

**Separate directory benchmark.** The [#844 functional replay](https://github.com/LimiNode/agent-memory-cpp/blob/af5d5d03563f6ff3a3c5e92b5e2fdd6f4ef72cc2/guides/experiments/2026-12-15-managed-compact-directory.md#read-only-verification-with-the-0144-provider)
on earlier cuts used six closed 1M images, 2M layer rows per image.
1,650/1,650 checks per compiler. With authenticated internal pages
cached, 5,000 THQ → 128 final: medians 21.82–31.54 ms, maximum
131.81 ms and up to 1,283,428 mapped bytes. Uncached batches missed
the target (medians 52.22–69.06 ms). Point edits read 15–16 blocks;
revalidating after an unrelated commit cost 714,292–1,142,864
blocks. The measured layers, source verification and population
proof are **not** one measured end-to-end search.

**Zero-token counterfactual.** On top, take only #839's source, test,
tool and ledger delta (`852202af..2fa6187e`), skipping
MdbxArtifactCatalog.cpp because the key change is already present.
The 17 remaining non-ledger paths still had their exact starting blobs.
This 18-path change gives `a7f6fa90b255bdb453fb4f028f02218fb32508db`.
The actual #831 strict check passes (zero tokens, zero files). Swapping
only the ledger in either direction fails. No dependency or gate change.
Both 159-header installations matched the 319-token cut byte for byte.
The same eight combinations of two trees, two packed scorers and two
compilers reproduced both score digests above. The strict *substrate*
condition in this local control does not release the library.

**Regression outcomes, distinct tests per compiler.** The 319-token
tree passed 47/47 (24 kernel/control + 23 I/O), the zero-token tree
68/68 (same sets plus 21 ownership and recovery). Those totals include
unchanged retries on the shared HDD. In the first tree MSVC
`conversation_durable_correction_failure_test` exceeded 120 s twice,
then passed in 29.89 s. On the second tree MinGW's durable record
parity child exceeded 20 s; Current regression and the process test
exceeded 180 s. Same tests, same limits, passed on retry in 15.54,
18.16 and 65.79 s. No attribution of the timeouts to a code change
or claim that the timings are reproducible.

The cross-version test in same-profile mode (AMDR0002) passed between
the 319-token and zero-token builds, pairing MinGW with MSVC in both
directions, then swapping the compilers. Empty and committed fingerprints
matched; aborted and partial attempts and lost-ack retries were included.
This checks one record profile, not compact or witness storage upgrades.

### Local Product transfer

After the zero check, isolated 38 files from the #833 line, keeping
the current CAS checks and #790 arithmetic. The next 12 files adapt
the #816 Exact Dot and Hybrid path and include fixture diagnostics.
Not proposals to merge those stacks. The two local trees are
`461f177a09294150412eb9eee633ef7a0c20b8e3` and
`c49d7e4e92e27a6cb4a95a78a6050b87a442ac4b`. Both retain zero
production tokens. Public header deltas (5 and 6 of 159 respectively)
need a separate owner decision. No independent persisted Cosine
generation or new release route here.

The raw combination failed the strict scanner. A foreign-thread access
reached the native DBI open and failed there with MDBX_THREAD_MISMATCH
instead of the expected typed refusal. Require an owning connection,
current activation, read-only snapshot and managed mapped reads before
copying. The Exact cap counts aggregate selector and generation payload;
the canonical metadata cap also funds lookup keys on misses. Release
the snapshot around source verification and require a new activation
on the same snapshot number before returning any result. Keep the
strict census and verify all admitted sources before final K.

The Exact CTest now covers both captures, including borrowing the
owner's transaction on a second thread, then continuing on the owner
thread. 106 controls per compiler, same canonical snapshot SHA-256
`5449af89df4f5a32066bbf531c3c5b3c70e62c66b7c34a64eb0b588e2e9dc3f2`.
On Windows run CTest from the physical build path: the CAS owner
correctly rejects the directory junction on the alternate path.
Four independent C++17 installed consumers (unchanged callers from
#833 and #816 on both compilers) used only the installed headers and
passed reopen, exact source bytes and grant refusals.

**Single-source boundary.** On #833 `2c372283` change only the
second Chunk's primary `derived_from` to the denied leader. The two
ordinary Markdown imports, one remaining quote, revision, projection,
CAS bytes and K=1 grant still looked valid. The old facade returned
Complete, the child's bytes and reached the pre-T1 hook. That is not
evidence of exposure of the parent's bytes. It *is* an unsupported
dependency in a single-source profile. The permanent CTest first
failed with `single-source profile admitted a derived Chunk`.

Check `derived_from` during T0 census of **every** active member;
refuse the entire incompatible ranking population before scoring.
Mutate the denied leader separately. Require InconsistentSnapshot,
no hits, no pre-T1 hook, zero experimental walker visits, and the
allowed second hit again on restoring the untouched bytes.
This path does not infer a grant to an episode or a mixed source.

In the private transfer the same control failed for BM25, Exact Dot
and Hybrid in separate fresh environments before the fix. The same
three cases now pass on MinGW and MSVC. Rebuilt transfer steps 8 and
9 keep zero production tokens (BM25 tree
`191adb00d27178c1ba7e07f1db77103f8437aa7b`, then Dot/Hybrid
`87e3088add8e52d8b2feea82266e1a1f7e1b4c7e`). Only the facade
implementation and ingestion fixture differ from their predecessors.
The refreshed configurations passed **27/27** BM25 and **28/28**
Dot/Hybrid focused CTests per compiler. These are overlapping sets:
the latter adds Exact generation to the header, lexical, bounded
discovery, storage, verifier and all nine Product walk checks. The
prepared screen is a separate executable; its numerical inputs did
not acquire new source grants.

**Effect of #790, separate from the grant change.** Ran the prepared
screen on both private stacks and both compilers. Inputs as in
[the #833 control](https://github.com/LimiNode/agent-memory-cpp/blob/2f05062dfc629cbb35809b13d3825f40a4ab3993/guides/experiments/2026-12-15-selected-walker-profile.md#classic-idf-integration-check-2026-12-16).
For each build, require unchanged words, all 8,170 rows and all
813,075 ordered ID:score pairs against the **adjusted** control,
including ties. Keep work and capacity checks relative to the same
compiler, excluding clocks. Same six per-corpus fingerprints
(three corpora × two compilers) with or without the Hybrid extension.

Against **old** Classic, the separate FP64 audit and six negative
controls reproduced the expected difference: 34,108/162,615 scores
changed, no changed top ten or top-100 set. ArguAna request 899
(one-based) split a tie at ranks 21/22; 7607 now precedes 3187,
also preferred by FP64. No claim of identical Classic scores.
The inputs predate the new source guard. These in-memory results
do not qualify source access or ranking on a new population.

The prototype's installed diff is concentrated in two existing headers:
`MdbxKb0RetrievalFacade.hpp` (sources, scoped grants, limits, statuses,
results and one then three retrieval entry points) and
`MdbxKnowledgeUnitStore.hpp` (two transaction-bound census calls).
Projection, manifest and snapshot headers add private access seams;
the Hybrid cut adds one in the Exact generation store too. Across all
six vs the zero-token control: +279/-5 lines, **not** six new public
headers. Keep owner decisions on these interfaces separate from the
independent scoring arithmetic.

To check that the handoff does not need unreferenced commits, fetch
only main at the above SHA (depth 1) into an empty repository. Import
the nine private full-index diffs in order through a disposable Git
index, then reverse them. All 18 tree checks matched, returning to
`78debe12`. These local changes are **not** downloads in this PR.
The public 97-file experiment recipe below needs no private diff.

### Episode interoperability, not authorization

Combine the corrected private Hybrid tree with #835 `e72fafdb`
(including #832) and #836 `c64afc8d`. Preserve both sets of private
header install exclusions, projection forward declarations and friend
declarations, including the transactional put. Result
`f9275bf5346440e10eb91411221e5b42702fdf73`, zero native tokens.
161 installed headers match across the two compilers, no internal
headers; two added and four edited vs private Hybrid.

MinGW passed **18/18**: four representation and retrieval contracts
plus bounded discovery, five episode controls, the exact source
publication fixture, typed unit, projection, derived store and admission,
Raw Markdown ingestion, population and compact directory. MSVC passed
the other **17/18**. The unchanged exact-source fixture still fails
C2512 on Candidate at lines 753/761. A smaller isolated workaround than
moving the local structs: at 741/742 use `ex::EpisodeReadStatus::Unavailable`
and `ex::EpisodeSearchStatus::Unavailable` in the *initializers* instead
of the local aliases. That copy ran on both compilers. This is a note
for the episode owner, not a change to #835 or an MSVC pass for its
original fixture. A successful role lookup is never a grant.

The corrected stacks also passed all six out-of-tree C++17
`find_package` runs (three installs × two compilers). Verify the
KB0 consumer source blob against #833 for BM25 and #816 for Hybrid
and Hybrid + episodes. Each compile database listed just that install's
include path; each link command named its installed library. The case
with episodes reuses an ordinary search client, not an episode grant.

In a separate local probe inject the same private #772 BM25 call
into copies of three CTests. Read each actual published typed owner
and its one Summary projection, require equal body, ID and revision.
Exercise 15 observations per compiler: five Conversation (including
reversed order and restore), two historical Runtime on reopen, and
four note/mixed/role publications twice across reopen. These are not
15 independent databases. With a one-row posting fixture, test:

* same ID as a synthetic Original Chunk: a real ranked hit and posting work;
* actual row, with either grant bit: UnsupportedProfile;
* actual row with no grant: AuthorityUnavailable.

**60/60 calls on each compiler**, no charge or result on refusal.
Grant and posting records are injected here; this does not prove a
trusted grant issuer, atomic membership capture or CAS authorization.
The extra two private diffs (combined tree, then probe tree
`b3cbcb4263eda57b0fa34f3f932db2d6092f0525`) also replayed from
the same depth-one base with the previous nine, 22/22 forward and
reverse tree checks.

## Evidence stripped of Product ancestry

The 97-file tree `395d4f5f2b254a9081988ea85993a42dce81a23d`
reproduced the exact four source slices. Relative to the tested
`d8bcc3d3` the updated #833 `2f05062d` changes only the walker
report; all test and tool blobs are identical. Removing a path, adding an
extra, substituting a Product header or repeating a path failed.
No production source is imported. Checked 103 relative file targets
in 12 reports. The full #833 merge conflicts in five paths and is
not an evidence import.

* R4 controls: 13/13. Built the two native tools with the pinned
  SYSTEM provider and PACK from #827 `e715b727` (includes the encoder),
  LSQ from #823 `eb0a8b07`. Recomputed the three summaries from the
  archived records. All three full digests and parsed sample receipts
  matched. A reproducibility check is not independent confirmation.
* #824: 7/7 adaptive controls; the source-bound test also requires
  `5f868beb` in Git. Rechecked the 64-question local QA trace against
  SHA-256 `4d4ee354ca469e37ccd93b6581f6380966e7ee12adb70415c20b80fa2abed23d`.
  This verifies the recorded 512 calls, not new inference.
* #825: ten corruptions of the small historical probe rejected;
  2/2 CTests (controls and recovery) per compiler. Keep this stand-alone control distinct from the #844 library.
* #833: original Classic, 8,170 rows, 813,075 reported ID:score pairs
  and twelve corruptions. Ordered scores and work match across the two
  compilers; 8,140 rows differ in capacity or scratch. Compare those
  ledgers only within the same compiler.

Use the frozen inputs specified by #830 and its
`tools/agent-memory-bench/r4_match_summary.py W PART OUTPUT --raw A --excerpt SAMPLE`
with new output names. Compare the full file as bytes and the sample
as JSON against the corresponding `r4-matched-PART.receipt.json`.

| PART | Bytes | Full SHA-256 |
| --- | ---: | --- |
| quality | 302205 | `59fdb7147102417c260dc155ff6451d732802a49a75183fb609d80e15ad0fc0b` |
| routing | 107199 | `3606ef43aab15f6aa8f421be0dfb8cf0d79f7c6038e098d4f5c506b5bd2e2886` |
| wide | 62230 | `70cd02d80c8827f5e9b477642caaa9b90ceef0557547961a7c605dd9323bcba6` |

With each new binary, replayed all 6 normal and 24 wider K1 matrices
and both unions. Compared **bytes** to the #830 routing and wide
receipts: 32/32 per compiler. Matrix files include the encoded row
bytes, not just the winners. Across the 152 previously used DE
requests: 264,879,912 query/address pairs (interval and TQ1+PQ8)
and 5,453,938 query/document pairs (interval, TQ1+PQ8 and LSQ32)
per compiler. Sum over the recorded matrices and unions; duplicates
across runs are not new independent observations. This is the new
identity, not the missing #410 topology.

**Fresh live recomposition.** Rebuilt and ran both compilers on the
existing Cranfield (225) and ArguAna (1,401) queries. Compared each
to the SHA-pinned `native-*-3` rows, keeping order and all but clock
columns (zero-based M 1–3, P 2–10, F 5, S 4, R 3–5; keep B intact).
The clocks must still be finite and nonnegative. Hash the remaining
tokens separated by one space, with LF after each row. All rows and
the side64 binary bytes matched. `r4_screen_verify.py` checked FP32;
`r4_screen_verify_codecs.py` independently decoded and checked 71,550
and 445,518 rankings and 1,125 and 7,005 routes per compiler.

| Screen | F / R / S rows | Non-clock rows SHA-256 |
| --- | ---: | --- |
| Cranfield | 85,950 / 8,325 / 4,050 | `ffe243c68ef6b103313534b026263b591b3337f607b3d22c1270522a4f9cec80` |
| ArguAna | 535,182 / 51,837 / 25,218 | `1eb64876bafd14259294dcdf49d32c9b354315dee74e7a47c6ffb380a2bc14f7` |

Inspect the positive ID in the route pool, THQ128 prefix and final
ordered list (ordinal IDs, **one-based** ranks):

* Cranfield 119: 925 survives THQ at rank 4. FP32 returns it at 2,
  PQ at 7, with or without R4.
* ArguAna `test-culture-mmciahbans-pro03a`: 2170 absent from R4's
  545 and IVF's 703. No final codec can restore it. The distinct
  three-stream IVF surrogate retains it among 556, rank 1 with FP or PQ.
* `test-digital-freedoms-efsappgdfp-con03a`: 2406 present in R4's
  515 and THQ rank 2; FP rank 1 vs PQ 7. A final-stage loss.

Of 382 ArguAna combinations only flat FP, flat THQ256→FP and the
surrogate direct FP pass the original **quality-only** test. Direct FP
pre-final teacher coverage .93668808 for R4 vs .98515346 for the
surrogate. These are development results. No compact winner or gate
change.

Replayed the #830 long-stream extension in a new process per compiler
using `r4_drift_replay.py` and the **canonical R4 source**, not lexical
screen inputs. The pinned 32,768 mutations gave the same 128 flushes,
24,576 hashed non-delete codes and final live-code SHA-256
`a9ac92dd1884d5656bbca3ada3bb41ddebe0cb780b00d1fe7ec476a126304ebb`.
This checks visibility and frozen membership, not new judgments or
a database recovery test. The original R4+delta / repaired final
survival .88594 / .86719 used **different** candidate work. Keep
the original assignments and leave automatic rebalance off.

## Decisions from the retained controls

* [Field policies](https://github.com/LimiNode/agent-memory-cpp/blob/2f05062dfc629cbb35809b13d3825f40a4ab3993/guides/experiments/2026-12-15-selected-walker-profile.md#formula-scope):
  shared postings for Classic, Plus and L. The seven-role BM25F control
  (title, heading, body, code, symbol, tag, structured) is not a
  published field schema. No consistent timing winner including source
  checks. Do not share upper bounds or change defaults.
* [Codec roles](https://github.com/LimiNode/agent-memory-cpp/blob/36b82d7ab8e548d7762405acf2ecf03bcee0125a/guides/experiments/2026-12-15-r4-matched-precision.md#role-decision):
  THQ and magnitude-aware TQ1+PQ8 for coarse comparisons; shared INT8,
  FP16 and FP32 documents for fine, THQ as a filter, no compact final
  promoted. [Retention](https://github.com/LimiNode/agent-memory-cpp/blob/36b82d7ab8e548d7762405acf2ecf03bcee0125a/guides/experiments/2026-12-15-r4-retention-drift.md#re-embed-or-cache):
  compact-only needs no mandatory FP32 mirror. The sampled original
  E5 batches reproduced 256/256 vectors; one-document calls only
  33/256. Budget retained exact rows if exact replay is required.
* [Adaptive retrieval](https://github.com/LimiNode/agent-memory-cpp/blob/aa15519b248cf51d2cfaf567f81cf57c86f17e94/guides/experiments/2026-12-15-bounded-derived-cost.md):
  eager vs lazy reference bridges: 3,019,395 vs 51,875 logical bytes,
  567 vs 17 invalidations. In the separate 64-question QA trace, the
  title arm found all supporting sentences in 19 vs 12 for lexical
  and 11 for follow-up. Joint success was 5 for each. Keep typed
  references optional, no mandatory graph store.

## Remaining owner decisions

1. Admit the precise upstream primitives before publishing managed
   conversions. Require zero native production debt on the **actual**
   release tree and re-test the installation. Do not treat a private
   zero-token build as a waiver.
2. Keep the two writers separate. [#844](https://github.com/LimiNode/agent-memory-cpp/pull/844)
   can revalidate a stale selector only by a full authenticated walk.
   A nonparticipating commit invalidates #843's coverage. Neither
   writer may bless the other's commit. Joint publication, external
   restore protection, retention and proof costs remain unresolved.
3. Keep the current strict source rules. Require explicit admission
   and metadata for additional source types and all BM25F roles before
   exposing them. This is not a mixed-source authorization path.
4. Qualify BM25 and Exact before Hybrid, PR-IVF, compact and R4, each
   separately. The compact profiles did not clear the frozen quality
   gates. No default, ABI, format or approval changes. No sealed
   confirmation data used. Adaptive QA is not a prerequisite.
