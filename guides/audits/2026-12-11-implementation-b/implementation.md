# Implementation review and reusable boundaries

**M** is [f2045ba62a22bf5edb85a2e023d72f954190eae1](https://github.com/LimiNode/agent-memory-cpp/tree/f2045ba62a22bf5edb85a2e023d72f954190eae1). All CODE-003 through CODE-006 locations refer to M. Paths with a domain name start under `src/agent_memory/`. Severity is scoped to the described feature. Claims below concern supported input, operational behavior and reproducible qualification.

## CODE-003 · Installed package with Zstd enabled loses the static dependency

**P2 · REPRODUCED · high confidence · CMake export.** An installed target must make its referenced imported targets available to the consuming project. The optional codec owner explicitly leaves installed closure open in `guides/framed-zstd-codec.md:3–8`. This is a known scope gap. It blocks a self-contained Zstd-enabled package. It is independent of the cancellation in M Packaging.

`CMakeLists.txt:219–230,2626–2661` links libzstd_static privately and exports agent_memory. Because this is a static library, its generated target contains a link-only reference to `zstd::libzstd_static`. `cmake/agent_memoryConfig.cmake.in:5–28` locates MDBX and JSON as applicable. There is no corresponding Zstd setup. `.github/workflows/ci.yml:412–448` exercises a build-tree codec. Packaging does not enable this combination.

On Linux, build M as in [execution](execution.md), install it, and provide the two pinned installed MDBX packages as in `.github/workflows/packaging.yml:158–176`. Configuring `packaging/consumers/mdbx-installed` fails at line 4, even for a consumer making no codec call. CMake reports the missing imported target above. As a control, with the same installed files and paths, pre-finding the host's Zstd CONFIG package via `CMAKE_PROJECT_INCLUDE` permitted generation, build, the ordinary MDBX consumer, and independent create/verify processes for the public Conversation consumer. This control is evidence of dependency resolution. It does not establish bitwise compatibility for every Zstd provider.

Reuse the dependency wrapper pattern, check the static target and selected provider/version policy, and add an installed and relocated consumer that actually encodes and decodes. Alternatively exclude this configuration from the advertised install set until supported. Preserve the OFF package. No persisted, codec or ABI change follows from resolving the CMake target.

## CODE-004 · Orphaned private canonical helpers

**P3 · STATICALLY_PROVEN · high confidence · maintenance.** `storage/CanonicalContentStore.cpp:219–233` declares the anonymous-namespace `same_logical_state`. The live path at 531–534 uses `derive_net_diff` and metadata comparison. `storage/CanonicalFlatStorage.cpp:83–86` declares the private little-endian `append_u32`. The record path uses its own byte, u16 and u64 helpers. In both translation units the only occurrence of the respective symbol is its definition. GCC 14.2 with the repository warning settings reports both as unused. A repeated name in other translation units does not call a file-local function.

The smallest check is a Release build of `agent_memory` with warnings and exact symbol searches in those files. These are two inactive maintenance paths with no demonstrated runtime cost. Remove just these two bodies after confirming no supported conditional branch uses them. Keep the live metadata comparison, net change detection and field widths. Rerun canonical edit, history and golden storage controls. No public or persisted compatibility impact. Cleanup only.

The same build warns about misleading indentation in `domain/TypedRepresentation.cpp:115,117,131`. Separate the length parsing and unconditional statements on touched lines. No change to the TL1 grammar, and no misparse was inferred from that warning. A missing aggregate initializer warning at `retrieval/ExactLexicalRetriever.cpp:32` and the upstream deprecation of `mdbx_dbi_open_ex` in the Conversation adapter are not evidence of wrong behavior by themselves.

## CODE-005 · AMCE preflight serializes each nested AMXR twice overall

**P3 · REPRODUCED · high confidence · bounded binary work.** `domain/conversation_codec.cpp:80–84,188–191,221–222,517–540` uses one counting pass and one output pass, each producing a complete temporary AMXR vector for every reference. This choice is documented in the writer. `domain/ExternalObjectRef.cpp:79–93,267–287` already computes the exact length before reserving the output. Preserve the preflight and the exact AMXR bytes.

[GNU link probe](checks/encode.cpp) counts calls into the real separately compiled encoder, then checks byte-identical AMCE round trips. A plain message took 0 calls. One object revision took 2 calls and 106 encoded temporary bytes for an AMCE frame of 180 bytes. One external event with object and event took 4 calls and 212 encoded temporary bytes for a 232-byte frame. These are cumulative output sizes. Only one temporary is needed at any instant. No throughput or allocator claim is made.

Consider a private checked AMXR size entry point delegating to the existing recipe for the counting writer, with exactly the same bounds and rejection mapping. Do not replace the two-pass AMCE strategy or copy this recipe into Conversation. Measure validation cost first. Preserve all literal goldens, extension bytes, maximum frame and acceptance tests. No DBI, wire or public API change. Follow-up only.

## CODE-006 · Segmented lexical row construction duplicates owning postings

**P2 · STATICALLY_PROVEN · high confidence · writer allocations.** `infrastructure/mdbx/MdbxSegmentedLexicalIndex.cpp:1272–1301,1688–1727` and `lexical/FlatLexicalIndex.cpp:926–940,968–1015`. Incremental encoding assigns a posting range into a local vector and then copy-assigns that vector into an empty row before encoding. Rebuild obtains one complete posting list for the witness and another partitioned representation, then copies each segment again into the row. Even one nonempty segment has the extra copy. `FlatLexicalIndex.hpp:61–84` shows the owned resource and projection strings.

[Isolated control](checks/postings.cpp) uses the actual row types with 1,024 postings, 128-byte resource IDs and 64-byte fingerprints. GCC 14.2/libstdc++ x86-64 measured a 120-byte posting. The row assignment alone issued 2,049 ordinary allocation requests totaling 321,536 bytes. Moving the same constructed segment into an empty row issued zero during assignment. This isolates the operation, not the total cost of publication. It is neither an MDBX throughput measurement nor proof of the effect of a production patch.

Populate `row.segment` in place for the incremental loop. In the rebuild loop either consume movable segments after saving their IDs, or let an internal encoder borrow a segment during the call. Keep membership witness computation, original token order, key/row agreement, byte limits and validation. Compare serialized bytes and witness digests for a partial last segment. No layout, ABI or migration change. Prioritize before raising segmented writer limits.

## Numeric identity and binary data

| Path | Physical cost and comparison | Decision |
| --- | --- | --- |
| Legacy canonical units | `MdbxKnowledgeUnitStore.cpp:1072,1103–1134` uses decimal local IDs, 1–20 bytes. For IDs 1…1,000,000 the total is 5,888,896 bytes versus 8,000,000 for u64. Byte order puts 10 before 2. Keys of eight digits break even in raw length. | Keep the live legacy DBI unchanged. Typed/numeric pilots use native u64 with MDBX_INTEGERKEY. Monotonic allocation, reserved metadata, sequence and retirement ledger must move together. Require a separate DBI and explicit rebuild, migration or reject-old. No claim of a completed migration. |
| Ordered keys | Conversation uses BE fields under family tags. R2 separates a length-framed stream name from a BE64 sequence. Unit typed secondaries use BE64 suffixes. | Exact domain + ordinal, no digest as sole identity. A native integer comparator and a BE bytewise composite have different semantics. Retain ordering and explicit qualification by history. |
| Segmented v1/v2 | `MdbxSegmentedLexicalIndex.cpp:23–86,114–128,452–470,996–1018,1298–1300`. A segment key costs 18 + 2S + P + T + G bytes for S scope bytes and P, T, G decimal digits in projection, token and segment. This includes the colon. Example S=8, P=1, T=7, G=3 gives 45. Dictionary tokens also expand to hex. | The parser already checks nonempty canonical decimals, range, full consumption, one separator and nonzero token. Its final composite reformat repeats work. If simplifying, retain exact grammar tests. A future bytewise version could use a framed exact scope, fixed kind, BE64 token and BE32 segment. Its 12-byte suffix can exceed a short decimal pair. Rebuild the derived index under a new namespace. Do not reinterpret existing keys. |
| Posting identity | `LexicalSegmentEncoding.cpp:314–319` persists exact resource ID and derivation fingerprint per posting. At 1,024 postings in the control shape the two fields alone occupy 196,608 payload bytes before lengths. `FlatLexicalIndex.hpp:292–296` uses maps in both token directions plus nested numeric posting maps. | Point lookup is logarithmic per map and needs node traversals. Dense append-only ordinals may suit a vector for the reverse dictionary only after checking sparsity and measured locality. A versioned exact resource dictionary must preserve external bytes, scope, resource generation and fingerprint, with collision verification and an atomic rebuild. No hash-only replacement. |
| Raw Markdown | `MdbxRawMarkdownProductIngestion.cpp:50–72,343–393` derives rm and rmb labels of 35 and 36 bytes. Including both LE64 lengths the catalog key is 87 bytes. The full revision, body digest, catalog identity and typed join have separate checks. | CODE-103's 144-byte composite and CODE-101's 255-byte binding are real catalog cases. The generated pair in this narrow path does not reach either length. Do not automatically block every Markdown use on those two cases. Keep these labels stable, including generation formatting in the preimage. |
| Derived and receipt data | `MdbxDerivedPublicationStore.cpp:150–168,205–225` frames strings with decimal lengths and stores unit, revision and generation separately. `MdbxCurrentDerivedPublicationReader.cpp:21–31,138–143` renders 32 digest bytes as a 71-byte qualified string. | Preserve the existing manifest recipe. A new binary-digest profile would need algorithm binding and an explicit old-reader policy. D1 textual hashes are adapter conventions. Exact bytes and comparison semantics remain authoritative. |

For illustration, 4,096 bytes divided only by 8 or 45 gives 512 or 91 keys at most. Real pages include headers, slots, values, split slack and page geometry. The examples do not compare equivalent records or estimate actual MDBX fanout. Decimal conversion can use small-string storage. Neither allocation count nor cache-miss rate follows from key length. CODE-105 and CODE-006 isolate allocation effects directly.

AMXR `Reader::take`, AMCE `Reader::take` and the numeric readers borrow byte spans during decoding. AMXR has type-strict signed and unsigned scalars, big-endian width-specific fields and exact text validation. AMCE charges field counts and data before constructing owned fields, distinguishes typed refusal codes and verifies output size. The legacy AMXR string and byte entry points share the encoder. Keep the borrowed forms call-local. The direct profile control uses NUL and high bytes in names and payloads. File CAS hashes raw bytes. Full Zstd decode and range-only output have different integrity states. Keep the latter unverified. No universal text normalization, implicit host endian conversion or rewriting stored SHA-256 text is warranted.

## Cross-subsystem reuse inventory

A means shared invariant, B means similar technique with different contracts, C means justified specialization.

| Action | Class | Mechanisms and constraints |
| --- | --- | --- |
| EXTRACT | A | One checked logical receipt charge in R1 and R2. No shared physical work model. Include publication ordinal and guard-only members. |
| REUSE | A | Actual DBI geometry check before publishing an intent. Conversation, Holds and R2 already query capacity. Preserve their own refusal types. |
| EXTRACT | A | Bytewise prefix successor for compatible cursors only. Test inclusive and exclusive semantics before reuse. |
| REUSE | A | AMXR size recipe and explicit ByteView/ByteBuffer conversions. Shared fixed-width primitives must have byte goldens and identical endian. |
| KEEP | B | AMCE cumulative budgets, AMXR label/key validation, Raw metadata and TL1 have distinct limits and error taxonomies. Do not collapse into a global parser framework. |
| KEEP | B | Publication, hydration and journal recovery all read receipts. Current eligibility, stored match and historical integrity prove different propositions. Keep their tests distinct. |
| REUSE | A | Bounded unit, projection and manifest reads on an operation-owned transaction. Cache repeated root reads only within the same snapshot, budget and policy. |
| REMOVE | A | Two unused file-local functions, redundant successful digest pass, unused prefix payload copies, redundant segment assignment. No reduction of verification coverage. |
| KEEP | C | Conversation full-fold oracle versus optional cache, R1 staged map publication versus native MDBX commit, scalar double durable ranking versus SIMD-selected float, ordinal routing versus ADC. |
| REUSE | A | Shared backend-neutral conformance fixture for identical R1/R2 semantics. Preserve an independent expected-value layer for arithmetic, commit order, historical guards, refusal attribution and concurrency. |
