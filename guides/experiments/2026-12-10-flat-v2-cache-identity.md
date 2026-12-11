# Flat-v2 lexical content identity vs environment continuity

Date: 2026-12-10. Executed source:
`6b8ec005a2a790f300ef35d0ddc66e86cbefddd5`, based on `07b2039e`.
**GO** for the diagnostic; **HOLD** for a cheaper validated marker or a
production cache-key change. Cache reuse and release at T1 have different
proof obligations.

[The probe](../../tools/flat-v2-cache-identity/identity.cpp) uses an actual
flat-v2 value and explicitly bounded owned copies. All seven deterministic
controls passed in a quiescent, continuously opened context:

| Mutation | Observed |
| --- | --- |
| Real Raw Markdown import in another scope; flat-v2 publication in that scope | Native read ID changes for each; the primary lexical payload SHA-256 and sequence stay equal. |
| Substitute a valid value produced in a separate fixture with the same descriptor, epoch, layout and sequence | Digest changes; a different term is actually live. The sequence alone cannot detect this out-of-protocol replacement. |
| Commit malformed bytes | ID and digest change; the actual decoder rejects the value. No cached view may certify its validity. |
| Remove the value; restore the exact initial bytes | Absence is observable; restore repeats the initial digest and sequence under a newer native ID. Content equality is not continuity or a publication proof. |
| Ordinary clear and rebuild | The existing producer advances the sequence and digest. |

The native ID and payload digest share a read transaction; the sequence
is obtained by a separate public call. These are comparison observations,
not a combined concurrent gate. The production context/prefix, descriptor,
layout, code version and decoded entry must remain bound to the exact content
validated for that entry. A digest only compares content, cannot make an
unvalidated or malformed value valid, and does not replace canonical,
authority or hydration witnesses. Physical media corruption without a
commit, concurrent cross-process cache hits and ABA across reopen are
not qualified here. No new DBI or persisted generation marker is warranted
by this result alone.

## Directional lookup cost

One warm 64-row value, 5,647 bytes, no writer. There were 101 rotated
samples per operation, each including a fresh read: native ID **0.7 us**,
existing owned read plus sequence decode/validation **31.4 us**, owned
copy plus SHA-256 **37.6 us** (medians). These are not independent requests,
tail estimates, zero-copy reads, ranking costs, or a cache benchmark.
Hashing a whole value is not a cheap version lookup. Next: read payload
identity and decode from the same short transaction into owned validated
data, then measure whether the work avoided on real hits pays the gate
cost at small and larger bounded sizes. Test external writes separately
and apply an aggregate memory budget before proposing reuse.

## Reproduction and receipt

Configure the [standalone CMake project](../../tools/flat-v2-cache-identity/CMakeLists.txt)
with bundled pinned MDBX and a new build path; run the Release executable
on a new child fixture directory under a test-owned path. This run used
GNU/MinGW 15.2.0 C++17 Release on Windows, directly compiling the clean
runner and linking the existing #724 standalone library archives.
Source, dependency gitlinks, and library build inputs match the recorded
baseline. No hosted experimental replay or fresh CMake build is claimed.

Local directory: `E:/_repoz/agent-memory-cpp/.build/flat-v2-cache-identity`.
Fixture output: 3 files, 131,111 logical bytes. Exit 0.

| Item | SHA-256 |
| --- | --- |
| `identity.cpp` worktree bytes | `bb4ef6286ed2920115c038662638575e5c120a7659557d0a8f0b97c63edfcdb1` |
| `identity-v1.exe` | `1fa53126b31596fd1a7b9c3353c7e445dd1d6ad49755a5782a655b60aa2dc904` |
| `v1-observations.tsv` (7 controls, 303 raw timing rows) | `1a874cf90df29544498ed91867185886bc2d85d2b4d534e7392861cb996cd370` |
| Reused `libagent_memory.a` | `b2f944aeae821170fbcadcc3d4f28083b2bf53824de4b78fcb68875c60ba0ce5` |
| Reused `libmdbx.a` | `7205eca48e13537919e2e9ffde24eea507330ce1e94baadd28c0ddfc93ef15a8` |
