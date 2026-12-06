# Root-local corrective guards (qualification only)

This branch is a narrow follow-up to #711; it is not a promotion of the
root-local DBI or a change to #706/#708/#711. The production tree, canonical
three-DBI profile, public API and serving thresholds remain untouched.

The exact generation predicate now used by the experimental hydration path is:

$$
0 < \text{canonical row generation}
\le \text{selected root publication generation}
\le \text{requested frontier}.
$$

It is a necessary binding check for origin/state/content rows. It is not a
semantic proof that a trusted projection selected the same state as a
canonical fold; strict comparison or a semantic scrub remains necessary.

The latest reachable scrub now validates the marker, checks canonical
membership in EntryId order, accumulates expected chain tails/counts once,
then compares each directory root on its first visit. It removes the
per-root repeated chain walk. Historical publications, orphan rows and
provenance semantics remain outside this scrub's coverage. Large-profile
resource bounds are not claimed; 32768-root qualification is NOT RUN.

Preparation now requires a regular closed source fixture and a new output
directory. It copies the source into that directory and opens only the copy,
so a failed preparation cannot mutate the source database. This is an
isolated research boundary, not a repair or migration mechanism.

The generation predicate unit control, comparator CTest 2/2 and canonical
Current regression pass under MinGW Release. At the original PR head, the
end-to-end same-root rewrapped-row mutation control was explicitly **NOT RUN**
because the available seam had not yet been identified. The follow-up below
reuses the existing experimental corruption harness; this slice remains HOLD
and does not claim that the historical semantic gap is closed.

Follow-up on the inherited corruption harness supersedes that last statement:
the existing experimental `alter_control_index()` seam was reused, without a
public mutator, to rewrite a validly wrapped historical root row. The fixture
now uses a Correction of the same EntryId, preserves membership and `tail`,
keeps the canonical row generation at or below the query frontier, and rewrites
the publication directory at that frontier to select the older root row. The
pinned historical read refused the fixture (`historical_future_refused=true`)
only after the row passed the old identity/frontier preconditions. Latest-only
scrub correctly did not claim historical-row coverage
(`projection_scrub_refused=false` for this case). The complete root-local
corruption control set passed in the MinGW Release projection executable. This
isolates the generation-binding condition, but remains a necessary temporal
check rather than proof of semantic equivalence with a canonical fold.

A single targeted plain-root scale run at 32,768 roots also completed. The
unchanged quota was respected (`32,768` admissions, generation `32,769`),
preparation published `196,610` derived rows, and verification completed with
`verified=true` across 5,120 pages. The optimized latest scrub visited
`100,491` derived rows (`13,841,659` bytes), below the `262,144` row budget;
the verify stage took 916,635 ms. Build/prepare peak-RSS counters were
218,652,672 and 177,881,088 bytes respectively; verify peak RSS was not
instrumented. The receipt is retained under
`.artifacts/2026-12-06-root-local-guards/scale-32768/`. This is a bounded
correctness/work result only: historical/orphan/provenance coverage and all
serving timing gates remain open, and no production adoption follows.
