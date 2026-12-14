# Experimental typed compact INT8 blocks

This slice qualifies binding and code geometry on the private compact MDBX
store. It does not allocate another DBI or admit a persisted profile. The
isolated test uses one experimental DBI and an explicit four-slot environment.

The descriptor names the Original/Chunk scope, embedding model and recipe,
and freezes the non-learned three-stream K1/K16-max routing identity and
the symmetric reconstructed-cosine INT8 profile. Rows use 384 bytes, 64 rows
per block except at the tail. No scale or norm side field is needed by this
scorer. An eventual THQ profile needs separate threshold and transform
identity; these INT8 blocks are not a THQ wire format.

Ordinal-to-unit bindings contain the complete projection version and exact
resource revision (including SHA-256). They must match the independently
supplied canonical population in the same T0, including ineligible rows.
Matching counts alone are insufficient. The validator does not acquire the
canonical population, authorize the request, or verify CAS bytes. Numeric
membership ordinals must be strictly increasing inside a posting, though
the same document may be encountered in different seed postings.

Tests deliberately seal payloads containing a duplicated binding ordinal,
a stale revision, a different typed descriptor, and a short code block.
Physical verification succeeds, but semantic admission rejects each fault.
A missing member in the independently supplied population is also rejected.
The test reopens the store and independently checks the packed signed INT8
stride, ordered membership bytes and nontruncated numeric unit IDs.

The next slice must bind real routing blocks, construct the canonical
population from authoritative read access, establish release authority and
exact source bytes, and reopen in a separate process. Capacity, reclamation,
global defaults and final on-disk/published API approval remain separate.
