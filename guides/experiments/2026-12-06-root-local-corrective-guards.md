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
Current regression pass under MinGW Release. The end-to-end same-root
rewrapped-row mutation control is explicitly **NOT RUN** because the private
qualification seam does not expose a safe row mutator. Therefore this slice
remains HOLD and does not claim that the historical semantic gap is closed.
