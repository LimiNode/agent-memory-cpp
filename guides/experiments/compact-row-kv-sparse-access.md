# Compact final-code access: one numerical row versus 64-row blocks

This is a research-only matched access test on the #820 reference
(`2b0e80aa`). It does not change a wire format, a Product default, or a code
representation. Both variants use the existing `MdbxCompactGeneration`
selector, flat seal and `ActiveRead`. In the row variant the existing numeric
ordinal field identifies one code row; it does not switch the DBI to an MDBX
`INTEGERKEY` comparator. Each variant keeps a distinct layout digest and the
other three block families unchanged. This is a physical access fixture, not
an alternative to #820's typed canonical population and authority checks.

## Matched control

The writer puts 2,048 fixed-width source lines in the real Raw CAS and
encodes one synthetic 384-byte signed INT8 code per line. Both layouts seal
the same codes and the same source digest. After reopening the handles, the
reader independently verifies the Raw CAS payload and regenerates the expected
codes from its verified bytes. Both arms use the same deterministic trace:
24 visits, 20 distinct rows spanning 16 distinct 64-row blocks. The reader
deduplicates requests, verifies selector, seal and requested records, then
checks every returned code and the whole shared INT8 ranking against the
in-memory reference. One-byte-short budgets refuse in both arms. After a
same-profile generation replacement the old generation witness refuses and
the newly approved witness succeeds.

| Actual read accounting per trace | 64-row blocks | One row per numeric ordinal |
|---|---:|---:|
| Final-code `mdbx_get` calls | 16 | 20 |
| All record `mdbx_get` calls (includes 2 selector/seal and 3 auxiliary) | 21 | 25 |
| Selector + seal value bytes | 1,212 | 65,724 |
| Auxiliary value bytes | 142 | 142 |
| Final-code value bytes | 393,216 | 7,680 |
| Total authenticated value bytes | 394,570 | 73,546 |

These are value bytes charged by the real reader before hashing/copying,
not filesystem read bytes, memory allocations or a measured page-cache cost.
For this trace, Row-KV uses 5.36× fewer authenticated value bytes at the
cost of four more point lookups. The extra seal cost in this fixture is
64,512 bytes even if no codes are requested: at one distinct row per visited
block, at least three visited blocks are needed to repay it in value bytes.
The test also prints 31-sample warm medians for the T0 reader calls only (no
CAS, score, or transaction open). They are directional and are not an
acceptance gate or a cold/large-corpus performance claim.

## Promotion gate

The format admits at most 4,096 records across all four required families.
The test admits the descriptor for 4,093 code rows plus one record in each
other family, and rejects 4,094 and 1,000,000 code rows before writing any
payload. The typed R4 composition's additional route, posting and binding
records consume more of that same limit. Even lifting it would require
loading and hashing a flat seal with over 32 MB of digest material per
acquisition at one million code rows, before any sparse code reads.
Keep this as a bounded experiment. A scalable Row-KV candidate needs bounded
authenticated directory or per-row inclusion evidence tied to the exact
immutable publication, plus reopen, failed activation and retention tests.
Do not promote this layout or the underlying `ActiveRead` lifetime contract
on this result alone.
