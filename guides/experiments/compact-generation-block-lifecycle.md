# Experimental compact generation block lifecycle

This testable storage slice is not a search backend or a persisted format
admission. It allocates one bytewise-ordered DBI only on explicit build in a
caller-owned write transaction. Reads require a caller-owned active read-only
transaction and cannot export staged bytes. They do not create the DBI. The
fixture uses an isolated environment with explicit
`max_dbs=4`; the library default and all existing tables are unchanged. The
expanded numeric profile would need a separate capacity decision before use.

The descriptor commits to the caller's profile digest and expected block
counts for route parameters, memberships, canonical bindings and shared
document codes. Blocks use a big-endian generation ID and separate family
and ordinal fields. No IDs are encoded in decimal. The seal contains ordered
SHA-256 digests bound to the exact block keys. Publication verifies a
complete ordered key run, then writes the seal and replaces the selector in
one transaction. The writer must name its expected active generation (or
explicitly expect none); a late completion cannot replace a different
selection. Aborting the transaction leaves the previous selector unchanged.
A retired reader transaction still resolves its original selector.

`open_active()` reads and validates the selector, expected profile and seal
once in the caller's T0. The reader owns the verified seal, not a mapped
view. Staged route, membership and code reads must supply the same active
snapshot; they verify and charge each requested block independently. No
global cache, writer acquisition or borrowed block is involved. It charges
before hashing or copying, including repeated reads. The
4,096-block and 256-KiB-per-block experimental caps are not profile sizing
recommendations. The seal is currently read whole (up to 131,124 bytes);
it is never reloaded between stages of the same operation. The test charges
the exact selector/seal bytes once, reads two different families around a
concurrent activation, and rejects reuse after the original transaction ends.

The MDBX CTest exercises interrupted build and resume, rejection of extra
keys and post-seal writes, activation abort, replacement with an open
reader, close/reopen, mismatched profile, exact budget and one-byte
refusal, and persisted payload corruption. The internal header is not
installed. No Zstd, public API, migration or default activation is included.

The families still contain opaque blocks. Typed canonical revision and
source bindings, membership validation and the shared code row geometry
must be checked by the next builder/reader slice before serving any hits.
The profile digest does not prove that the typed source rows are current.
Crash/process testing and actual composed DBI capacity remain separate gates.

## Capacity and reclamation boundary

This experiment does not add a DBI to the default or to the admitted
shared-context profiles in [the DBI manifest](../dbi-manifest.yaml). Keys are
bytewise ordered and 14 bytes (`family` and big-endian ordinals); the active
selector uses a distinct key. The prototype coexists with existing DBIs only
when the host provisions the additional slot. For example, adding one compact
namespace to the expanded numeric profile changes the use from 89 to 90;
its configured 105 slots would then leave 15, below the required reserve of
16. The resulting 106-slot minimum applies to that hypothetical composition
only, not to the library default and not as evidence of actual cohabitation.

No reclamation is implemented. A production policy must distinguish abandoned
staging from previously selected generations, fence writes and check the
retention/reader requirements before deleting either. A newer active selector
is not, on its own, permission to delete caller-retained snapshots or unique
rebuild evidence. Profile admission needs a separate real DBI census and
cross-process replacement/recovery test with the owning storage components.
