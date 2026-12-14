# Experimental persistent Modern R4 INT8 reopen

This composes the compact MDBX lifecycle, typed INT8 bindings, non-learned
384D builder and staged K1/K16-max route. A CTest invokes a builder process
to publish an immutable generation, then invokes a fresh reader process
with the expected routing digest. Only that digest crosses process startup
as a parameter; the reader neither rebuilds the generation nor loads source
FP32 vectors, frozen query vectors or precomputed candidates.

This first profile accepts at most 32 occupied addresses per seed. Each
bounded parameter block commits to the ordered directory, posting counts
and posting digests. The three parameter blocks are checked against the
expected routing digest; only selected postings are fetched, after the
native route checks raw membership work. The original memory route
validates complete seed partitions before publication. Shared document
codes are read in 64-row blocks only for eligible candidates, with one
operation-local cache (no repeat fetch of a used code block). The final
scorer reads one signed byte per dimension and no per-document norm/scale.

The verified selector and seal are opened once in T0. The independent
canonical binding map must match every declared row, including excluded
members; bounded input bytes, posting visits, candidates, overshoot, and
scored code bytes have separate limits. The finite nonzero query is normalized
in binary64 before FP32 routing. Exact ownership and ordering are checked
after T0. Positive and negative controls cover a denied leader, a canonical
ID tie, query rescaling at both ends of bounded FP32, scorer and storage
one-short refusal, and reading only the chosen posting.

This fixture uses four synthetic 384D rows. The caller must independently
prove current canonical population, permission for ranking-population
influence and candidate eligibility; `model` and `recipe` declare trusted
embedding provenance, not proof of derivation. Candidates remain private
until source verification and T1. Both `TargetReached` and `StreamsExhausted`
describe the approximate routed window, never exhaustive eligible coverage.
No live quality, THQ, learned R0, persisted format acceptance, expanded DBI
admission, migration, installed API or default changes are implied.
