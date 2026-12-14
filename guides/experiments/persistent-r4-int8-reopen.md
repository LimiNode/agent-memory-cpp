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

## Matched persisted THQ4 to INT8 control

The optional side layer binds the threshold table with the transform digest
under a separate typed descriptor. THQ rows use 96 bytes and independent
64-row blocks; the same signed INT8 code blocks and final scorer are used by
both arms. The trusted producer supplies transformed coordinates and records
their identity; this does not prove an external embedding was derived by a
given model. The same operation first authorizes candidates, then scores
ADC over those rows only and uses the canonical numeric ID to break ADC
ties. THQ byte exhaustion or profile mismatch returns no partial hits.

The synthetic separate-process test proves exact keep-all parity, shortlist
cutoff control, a one-byte ADC refusal and threshold mismatch before MDBX
reads. `run-persistent-r4-nested256.py` separately verifies every file in the
frozen external cohort manifest, starts a builder, and launches a query
process that opens the database without reading the offline document vectors.
The 256 documents are real 384D E5 embeddings; the three assignments use a
new deterministic RP-sign5 fixture, not historical addresses, IVF or learned
R0. The INT8 and THQ build output is compared byte-for-byte to separately
computed source-row oracles. No real canonical publication is simulated as
admitted product evidence by the vector-only fixture.

On two queries from the lineage complement (not an independent holdout), the
direct route scored 101 and 69 candidates. Relative to its top ten, the THQ
shortlists 16, 32 and 64 retained 16/20, 19/20 and 20/20 respectively; keep-all
matched the direct ordering and scores exactly. Direct ranking overlapped
only 13/20 exhaustive INT8 leaders. The cohort has no known positive qrels;
do not compute judged quality or select a release profile from this result.

Every THQ arm fetched 24,576 additional verified logical record bytes per
query: shortlisted rows still touched all four shared INT8 blocks. This is
why a lower scorer-coordinate budget does not imply less MDBX work with
this access pattern. The CSV records separate scored bytes, persisted
record bytes and single-run timing; the latter does not qualify latency.
Footprint, source admission after reopen, fresh qrels, and layout selection
remain open. The raw local receipt and CSV are retained separately from the
historical supplied-candidate comparison.
