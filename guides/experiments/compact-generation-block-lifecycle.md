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
