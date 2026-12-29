# Open change disposition — storage qualification cut

Inventory of open Agent Memory pull requests on 2026-12-15 at
[main 3a24d614](https://github.com/LimiNode/agent-memory-cpp/commit/3a24d614cf53eeaacb8bce79210e02bdc2cbf91c).
Snapshot, not a live merge list. Head IDs, not movable branch tips, identify
these candidates. Refresh before acting. See [qualification](storage-release-qualification.md).

- **READY** means technically ready for owner review in the narrow scope
  stated, not approved for merge, release or default use.
- **HOLD** means a dependency, review, qualification or explicit decision
  is outstanding. Unreconciled changes stay on hold even with green CI.
- **SUPERSEDED** means the scoped change is already represented on main.
  Consider closing only after retaining the discussion, receipts and
  dependent refs. Do not delete the branches as part of this inventory.
- **EVIDENCE_ONLY** means use as a record, comparison or test, not a merge
  vehicle. This does not cancel the underlying work, regrade external
  research, or substitute a test stack for a reviewed production patch.

## Evidence for possible retirement

`git merge-base --is-ancestor <head> 3a24d614` succeeds for #747, #762 and
#780. For the other three, compare the ordered paths and changed lines
(`git diff --no-renames -U0 <base> <head>`, keep lines starting with
`+` or `-`, including path headers) against the landed commit relative
to its first parent. All three landed commits and #766's earlier base
are ancestors of main. This is scoped patch identity, not tree equality.

| PR | Delta from | Landed commit | Equal lines |
| --- | --- | --- | --- |
| #746 | `000c1a8b` | `cb24d55a00f2f48bb2074e365a877f17b96ed888` | 315 |
| #761 | `41bf75d0` | `c36a7244a61673cf16a22548dea551103224e685` | 425 |
| #766 | `e8a39138` | `25ebca424b81d77d1511d81d6af0be612cd04c60` | 4 |

## Inventory: 136 open PRs

### READY (3)

| PR | Scope | Head | Base branch | Disposition basis |
| --- | --- | --- | --- | --- |
| [#832](https://github.com/LimiNode/agent-memory-cpp/pull/832) | Publish bounded historical RuntimeEpisodes | `0b434484d2079fb8f5acd2d6a6d6e85d434f76bf` | `main` | Bounded corrective slice, not workflow authority |
| [#831](https://github.com/LimiNode/agent-memory-cpp/pull/831) | Enforce a single MDBX substrate and qualify local ownership boundaries | `8de3c9e203ca4f19d391bfaa8320ff6b30a664e3` | `main` | Ratchet only; strict release still blocked |
| [#775](https://github.com/LimiNode/agent-memory-cpp/pull/775) | docs(audit): add Implementation B corrective register | `6b55dbc3858f4a6aebd843745c5e7d03f9ebbbc2` | `main` | Documentation; retain the immutable Audit B record |

### HOLD (69)

| PR | Scope | Head | Base branch | Disposition basis |
| --- | --- | --- | --- | --- |
| [#841](https://github.com/LimiNode/agent-memory-cpp/pull/841) | perf(conversation): compact bounded Current occurrence state | `a2ff594b60db078c5fe48afa7e6c912a0734daa2` | `refactor/managed-storage` | Fewer allocations, no reliable latency win; first page over budget |
| [#840](https://github.com/LimiNode/agent-memory-cpp/pull/840) | refactor(storage): bind artifact metadata and holds to managed transactions | `25561c221bc635f515dcd845d0a8a196a1f561c4` | `preflight/managed-holds-paired` | Paired base only; split metadata before Holds when integrating |
| [#839](https://github.com/LimiNode/agent-memory-cpp/pull/839) | refactor(storage): move mainline MDBX access to managed transaction tables | `2fa6187e4c89b2931dec89f60757069e0fe07e10` | `build/managed-mdbx-candidate` | Zero native references; parity and supported provider still open |
| [#838](https://github.com/LimiNode/agent-memory-cpp/pull/838) | build(mdbx): pin the combined managed-table qualification candidate | `852202af53239287915b2fc663677dee78896df3` | `ci/single-mdbx-substrate` | Upstream qualification ref only; re-pin after review |
| [#828](https://github.com/LimiNode/agent-memory-cpp/pull/828) | fix(artifacts): require exact physical CAS length before hold activation | `090c35aa336de5c97c51f1a3aed306a3c257d115` | `preflight/holds-r2-770-758-760` | Exact CAS length after #770 and scoped #758/#760, independent of #784 |
| [#827](https://github.com/LimiNode/agent-memory-cpp/pull/827) | Search: Product Compact shared THQ4 to TQ1+PQ8 across reopen | `e715b7279a5713ed21c9c4fbe59e588ce3c8cb21` | `preflight/product-packed-deps-dec14` | Separate owner and exact-base review |
| [#823](https://github.com/LimiNode/agent-memory-cpp/pull/823) | Index: port bounded native LSQ32 cosine scorer | `07320ab5db5ccddc3c0ca1c420eda7cbe990eaf3` | `main` | Separate owner and exact-base review |
| [#821](https://github.com/LimiNode/agent-memory-cpp/pull/821) | Search: bounded DAAT scorer over the strict B1 lexical view | `f311eb2d187def6b64be119ad253bbcb8a539314` | `search/product-bm25-narrow` | Separate owner and exact-base review |
| [#820](https://github.com/LimiNode/agent-memory-cpp/pull/820) | Search: experimental Product Compact INT8 across process reopen | `2b0e80aac762a2fe2dae7bd6d4c0e597ad37ba56` | `preflight/product-compact-int8-dependencies` | Separate owner and exact-base review |
| [#819](https://github.com/LimiNode/agent-memory-cpp/pull/819) | Index: port native packed TQ1+PQ8 scoring kernel | `7120b5ffa3adb9ead4b8fb3ae8c0ab74016f3af8` | `main` | Separate owner and exact-base review |
| [#817](https://github.com/LimiNode/agent-memory-cpp/pull/817) | Search: port the historical routed THQ byte LUT | `e5933644e198b441fc030025d31578f5efce39a0` | `feat/thq-model-bound-scan` | Separate owner and exact-base review |
| [#816](https://github.com/LimiNode/agent-memory-cpp/pull/816) | Search: bounded Product Hybrid BM25 and Exact Dot | `3f79113d1f610e1dfff54685cd77d778522b065c` | `search/product-exact-dot-reference` | Separate owner and exact-base review |
| [#815](https://github.com/LimiNode/agent-memory-cpp/pull/815) | Search: experimental persistent R4 THQ4 to shared INT8 comparison | `3f4821613c7a5ec6e50591c29e3616e70fccb681` | `preflight/persistent-r4-thq-dependencies` | Separate owner and exact-base review |
| [#813](https://github.com/LimiNode/agent-memory-cpp/pull/813) | Search: experimental persistent Modern R4 INT8 across process reopen | `b6379f4243a36b6f2d2b0fce267cb7907522abfe` | `preflight/persistent-r4-reference-dependencies` | Separate owner and exact-base review |
| [#812](https://github.com/LimiNode/agent-memory-cpp/pull/812) | Product Exact Dot: bounded source-verified reference | `e07bc3e0cda5f0c3c238cffb85d80ca9d5621794` | `preflight/product-exact-dot-narrow-dependencies` | Separate owner and exact-base review |
| [#810](https://github.com/LimiNode/agent-memory-cpp/pull/810) | Search: experimental typed MDBX compact INT8 bindings | `3325e44cef4b099c0689065d24c2ac85167648f1` | `search/compact-generation-block-lifecycle` | Separate owner and exact-base review |
| [#808](https://github.com/LimiNode/agent-memory-cpp/pull/808) | Search: scoped Product BM25 on the bounded read and CAS dependencies | `68ad788555afcd14401b4c624eb6c55f090d611b` | `preflight/product-bm25-narrow-dependencies` | Separate owner and exact-base review |
| [#805](https://github.com/LimiNode/agent-memory-cpp/pull/805) | Search: experimental MDBX compact-generation lifecycle | `aa6dcf7879e4ec77fc41f7651ba5182e190a05b6` | `main` | Separate owner and exact-base review |
| [#802](https://github.com/LimiNode/agent-memory-cpp/pull/802) | fix(index): place nodiscard before the POPCNT target attribute | `39261fe2bd97a15a5ba71f0354bb7b3702d8cfbb` | `main` | Separate owner and exact-base review |
| [#797](https://github.com/LimiNode/agent-memory-cpp/pull/797) | Exact Dot: validate the independent population before scoring | `fe29d9d992fcb637330af746a6f77f747c1d1987` | `fix/search-exact-completion-reuse` | Separate owner and exact-base review |
| [#795](https://github.com/LimiNode/agent-memory-cpp/pull/795) | THQ4: bind prepared ADC queries to threshold and transform identity | `1d6992ea967aebbf9d1f00e0aeba3a50a9b27946` | `feat/thq4-interval-adc` | Separate owner and exact-base review |
| [#793](https://github.com/LimiNode/agent-memory-cpp/pull/793) | CODE-302: explicit compensated dot cancellation control | `8c8747fa7b109a4e53c57a9e63a14c6aa5d4bf74` | `fix/pr756-cosine-reuse-audit` | Separate owner and exact-base review |
| [#792](https://github.com/LimiNode/agent-memory-cpp/pull/792) | fix: bound flat-v2 writer dictionary admission | `914e71a692ef8130e0d6aeb1fe722f6c241ae82c` | `main` | Separate owner and exact-base review |
| [#791](https://github.com/LimiNode/agent-memory-cpp/pull/791) | Modern R4: bounded native three-stream K1/K16-max reference | `8b91dc7df54bb28a76ccc8422a6761364a644ad7` | `main` | Separate owner and exact-base review |
| [#790](https://github.com/LimiNode/agent-memory-cpp/pull/790) | fix: preserve small positive BM25 IDF | `698aa13cd1ee3d9737751f9354fef941bbb4434d` | `main` | Separate owner and exact-base review |
| [#789](https://github.com/LimiNode/agent-memory-cpp/pull/789) | Compact retrieval: add a bounded shared INT8 scoring reference | `3ea3f5c91f43e57dc4600d569103a7e93fd990a6` | `main` | Separate owner and exact-base review |
| [#788](https://github.com/LimiNode/agent-memory-cpp/pull/788) | Avoid copying postings into segmented row encoder | `f3ee798e57915389cd20f10c312462940e6725cb` | `main` | Separate owner and exact-base review |
| [#787](https://github.com/LimiNode/agent-memory-cpp/pull/787) | Reuse exact generation checksum at completion | `cd77bc0feabaa81b2ab826e1419b2b8911653450` | `feat/exact-dot-caller-read` | Separate owner and exact-base review |
| [#784](https://github.com/LimiNode/agent-memory-cpp/pull/784) | fix(storage): verify catalog body reads in one CAS pass | `688e7f3031578db96523a4020b37561110eed647` | `feat/search-binary-cas-verification` | Restacked on #770; require protected checks and actual merge tree |
| [#779](https://github.com/LimiNode/agent-memory-cpp/pull/779) | D1: preflight complete evidence and share reconciliation budgets | `01d705e9ea9f91cd484e57972f94fc503f31db48` | `main` | Public checks passed; private hosted D1 NOT RUN |
| [#773](https://github.com/LimiNode/agent-memory-cpp/pull/773) | Modern R4: exercise native single-seed routing on live queries | `f426a8971b9f972cde165eeb144a664e7951c362` | `main` | Separate owner and exact-base review |
| [#772](https://github.com/LimiNode/agent-memory-cpp/pull/772) | Plan parallel Product Search and compact retrieval qualification | `93802f4a5bfaa8dd8e4226b7ec4ed18445be87c9` | `main` | Search-owner design and standalone discovery; not installed |
| [#771](https://github.com/LimiNode/agent-memory-cpp/pull/771) | THQ4: extract a bounded native ordinal and interval ADC scorer | `d5b12f41d95cd429b97b08e4a2405f2b254ea8b5` | `main` | Separate owner and exact-base review |
| [#770](https://github.com/LimiNode/agent-memory-cpp/pull/770) | Search: bound Raw Markdown source verification over binary CAS | `71cf55f0346848fdef5140f452587dc9ac2a8624` | `feat/mdbx-bounded-artifact-metadata` | After #755; preserve search owner and verification budget |
| [#769](https://github.com/LimiNode/agent-memory-cpp/pull/769) | Share cosine arithmetic without changing ranking policies | `e701862c1755c76cd4c4e983b79694e5a3ae6649` | `main` | Separate owner and exact-base review |
| [#768](https://github.com/LimiNode/agent-memory-cpp/pull/768) | Native PR-IVF: bound and reopen a reference generation | `af20c59968f7d1f01783c1106eb83389d8be021d` | `fix/pr756-cosine-reuse-audit` | Separate owner and exact-base review |
| [#760](https://github.com/LimiNode/agent-memory-cpp/pull/760) | test(storage): qualify a shared Conversation, Runtime, Artifact and Knowledge MDBX host | `fbb783d2a7a5dfe4fc90d0e0dc5b626dfed5b08b` | `feat/recovery-artifact-holds` | Extract host controls on scoped #758 |
| [#758](https://github.com/LimiNode/agent-memory-cpp/pull/758) | feat(artifacts): persist experimental recovery artifact holds | `8efd1d28ccdf80daa0e3fdd3a585045df7cfc9a4` | `feat/raw-binary-cas-r4` | Extract scoped Holds prerequisite; no stack merge |
| [#755](https://github.com/LimiNode/agent-memory-cpp/pull/755) | MDBX: bound artifact metadata reads within the retrieval snapshot | `b8a0fa915cf8cf46bc9bf0a2bd6ebc3ae6e3285f` | `main` | Search owner; replace native metadata reads |
| [#754](https://github.com/LimiNode/agent-memory-cpp/pull/754) | Search: bound canonical admission under T0 | `0ccc170723f2429c872e3ddca2f781fea73366bb` | `preflight/search-product-t0` | Separate owner and exact-base review |
| [#753](https://github.com/LimiNode/agent-memory-cpp/pull/753) | MDBX: bound the primary canonical population census | `e885daf54e7f8314ae2d57f28e300dc38b2ab719` | `feat/mdbx-bounded-canonical-census` | Separate owner and exact-base review |
| [#752](https://github.com/LimiNode/agent-memory-cpp/pull/752) | PR-IVF: preserve deterministic ties before local truncation | `e4c3dd967ed61a62b4f05b1bb1d9fcacc9edf09f` | `main` | Separate owner and exact-base review |
| [#749](https://github.com/LimiNode/agent-memory-cpp/pull/749) | docs(artifacts): review the recovery hold metadata layout | `1da307de3606ff3a0405a397756aa7406997b850` | `docs/recovery-artifact-profile` | Hold layout design, not implementation acceptance |
| [#743](https://github.com/LimiNode/agent-memory-cpp/pull/743) | MDBX: bound resource-manifest metadata reads before decoding | `b08531fbecaa3cfbc93447a7e7e9f4bded552d08` | `feat/mdbx-bounded-projection-point-read` | Separate owner and exact-base review |
| [#741](https://github.com/LimiNode/agent-memory-cpp/pull/741) | Exact dot: capture current bindings in the operation read snapshot | `faa3864885d1cde6549cbd90517cd5d56fb22361` | `main` | Separate owner and exact-base review |
| [#740](https://github.com/LimiNode/agent-memory-cpp/pull/740) | Lexical: admit full persistent candidates in the operation snapshot | `e739bf69c56d5b8da210d8e0c49df48fb4a2f0bc` | `feat/flat-v2-selective-materialization` | Separate owner and exact-base review |
| [#739](https://github.com/LimiNode/agent-memory-cpp/pull/739) | Lexical: add opt-in selective flat-v2 materialization | `b911509bcad84d4d64f5873712fd2144d4b907d2` | `feat/mdbx-lexical-operation-read` | Separate owner and exact-base review |
| [#738](https://github.com/LimiNode/agent-memory-cpp/pull/738) | MDBX: bound point reads of exact Original projections | `dc4dd5899a30c19ae854c7d860e5f3836e57d8fc` | `feat/mdbx-primary-coverage-census` | Separate owner and exact-base review |
| [#737](https://github.com/LimiNode/agent-memory-cpp/pull/737) | MDBX: census canonical units within the operation read budget | `42c513a89975d67278d206678db3b023eb99ab9b` | `feat/mdbx-lexical-operation-read` | Separate owner and exact-base review |
| [#734](https://github.com/LimiNode/agent-memory-cpp/pull/734) | Lexical: capture flat-v2 in a caller-owned MDBX read snapshot | `907bc4fbdb55cee548ffde9cfb9e40c6d2cf471f` | `main` | Independent operation snapshot; search owner |
| [#728](https://github.com/LimiNode/agent-memory-cpp/pull/728) | docs(artifacts): propose recovery publication and retention profile | `c7a4bbab02ed686d0391c7ce67f68ae352bdb3f5` | `main` | Retention design, separate review |
| [#681](https://github.com/LimiNode/agent-memory-cpp/pull/681) | docs: storage product integration audit and migration prerequisites | `006ddaf6c20b66191cc33176d6eed9d8c9b50095` | `main` | Unreconciled historical scope |
| [#680](https://github.com/LimiNode/agent-memory-cpp/pull/680) | ci(mdbx): gate quick canonical benchmark controls | `cf1e0dfcc4175cc3063608165d9eda4d44a6c3d7` | `main` | Unreconciled historical scope |
| [#674](https://github.com/LimiNode/agent-memory-cpp/pull/674) | docs: storage closure evidence and integration decision | `89aecf87a010d971b0a4bb40e6645d531729ec8f` | `main` | Review historical decision against current cut |
| [#651](https://github.com/LimiNode/agent-memory-cpp/pull/651) | feat: add typed canonical storage codec boundary | `514b483c7c04614b99d98a3be9b225b80fee32cb` | `main` | Unreconciled historical scope |
| [#649](https://github.com/LimiNode/agent-memory-cpp/pull/649) | docs: audit CanonicalContent storage completion boundary | `78bd797e929386299ecbeb290636f28b8976e125` | `main` | Unreconciled historical scope |
| [#648](https://github.com/LimiNode/agent-memory-cpp/pull/648) | docs: define PRR and PR-IVF lineage | `b47ff55942ee3210807fca591d9b074fa93ba985` | `main` | Unreconciled historical scope |
| [#644](https://github.com/LimiNode/agent-memory-cpp/pull/644) | docs: refresh KB-0 audit snapshot | `bc256c577e4601b58b2b2fedeade5cf381e23533` | `main` | Unreconciled historical scope |
| [#629](https://github.com/LimiNode/agent-memory-cpp/pull/629) | docs(audit): qualify retrieval and AN R4 release boundary | `10bbebeb4917ee3b1e11914e9b2af0ffa543bf59` | `main` | Unreconciled historical scope |
| [#618](https://github.com/LimiNode/agent-memory-cpp/pull/618) | docs: add reproducible Sovetwave bootstrap | `0dfa4d1d17071c0dce588c45f561b48708ac738e` | `main` | Unreconciled historical scope |
| [#557](https://github.com/LimiNode/agent-memory-cpp/pull/557) | docs: design bounded incremental lexical point updates | `ab06623cf8c2dbdf444b66a6abad5fdc64daabb7` | `main` | Unreconciled historical scope |
| [#554](https://github.com/LimiNode/agent-memory-cpp/pull/554) | fix(mdbx): close publication coordinator evidence gaps | `e3766ab1896b9642c92ed33553b6dff8749864bf` | `docs/publication-pinned-read-conformance` | Unreconciled historical scope |
| [#553](https://github.com/LimiNode/agent-memory-cpp/pull/553) | feat(mdbx): add pinned publication read scope | `18548d1fa65b25c7906e50214712199b9cac0aeb` | `docs/publication-projection-lexical` | Unreconciled historical scope |
| [#552](https://github.com/LimiNode/agent-memory-cpp/pull/552) | feat(mdbx): add projection and lexical participants | `e64630ab7ca0523bf1bf26e3fd5d6bbd41f3cdcf` | `docs/publication-authoritative-participants` | Unreconciled historical scope |
| [#551](https://github.com/LimiNode/agent-memory-cpp/pull/551) | feat(mdbx): add authoritative publication participants | `38c7473e1f2b2c5e4a76172e2b052b4cc33f27e9` | `docs/publication-coordinator-metadata` | Unreconciled historical scope |
| [#550](https://github.com/LimiNode/agent-memory-cpp/pull/550) | feat(mdbx): durable publication coordinator metadata | `45c870c45e5ce20526e62e3ffd277c576cabe76c` | `docs/publication-transaction-owner` | Unreconciled historical scope |
| [#549](https://github.com/LimiNode/agent-memory-cpp/pull/549) | feat(mdbx): add publication write ownership scope | `be4c11f5459640d25bf382797b2b852d83faba72` | `docs/publication-plan-conformance` | Unreconciled historical scope |
| [#544](https://github.com/LimiNode/agent-memory-cpp/pull/544) | feat(lexical): add publication plan conformance model | `b7fff7002efd412d3e2a2630f160a86ac6303fbc` | `main` | Unreconciled historical scope |
| [#518](https://github.com/LimiNode/agent-memory-cpp/pull/518) | docs: clarify adaptive and graph retrieval contracts | `4aefa950a46de22c08d0fc946af0ced3462c8617` | `main` | Unreconciled historical scope |

### SUPERSEDED (6)

| PR | Scope | Head | Base branch | Disposition basis |
| --- | --- | --- | --- | --- |
| [#780](https://github.com/LimiNode/agent-memory-cpp/pull/780) | CODE-205: materialize only admitted R2 payloads | `240dc2009bcd7d0652471b3b8b07720947d37e7a` | `feat/experimental-verified-record-recovery` | ancestor of main |
| [#766](https://github.com/LimiNode/agent-memory-cpp/pull/766) | test(runtime): qualify native broken-transaction commit refusal | `7b7b832291925f1f05527d4177f36a25a2d4526f` | `feat/experimental-mdbx-durable-record-store` | e8a39138 + delta → 25ebca42 |
| [#762](https://github.com/LimiNode/agent-memory-cpp/pull/762) | Add bounded verified R1/R2 journal recovery | `be38713be037dff756af33b76471e5fb804e0f6e` | `feat/experimental-mdbx-durable-record-store` | ancestor of main |
| [#761](https://github.com/LimiNode/agent-memory-cpp/pull/761) | feat(memory): persist exact-source episode evidence | `37e74a847e719a92b3ac1b92e07681624589d974` | `research/entry-record-source-fixtures` | delta → c36a7244 |
| [#747](https://github.com/LimiNode/agent-memory-cpp/pull/747) | feat(runtime): add experimental MDBX durable record store | `6bba38089239d78ff302e75813492fdb2b095870` | `feat/runtime-record-memory-r1` | ancestor of main |
| [#746](https://github.com/LimiNode/agent-memory-cpp/pull/746) | Verify exact Entry and Record source evidence | `41bf75d0c1ee8b27ad9efe50acc15e4ffeba4645` | `feat/runtime-record-memory-r1` | delta → cb24d55a |

### EVIDENCE_ONLY (58)

| PR | Scope | Head | Base branch | Disposition basis |
| --- | --- | --- | --- | --- |
| [#837](https://github.com/LimiNode/agent-memory-cpp/pull/837) | test(storage): qualify a frozen multi-DBI replica reopen and rebuild | `60e082c306da74e2fb7db6a9057aad40f2b01d2b` | `test/storage-foundation-qualification` | Isolated replica test, not live sync |
| [#836](https://github.com/LimiNode/agent-memory-cpp/pull/836) | test(retrieval): exercise a new representation through the public query contract | `c64afc8d1132940d3f9e56460f00998af14a6151` | `main` | Public API test, not a new product route |
| [#835](https://github.com/LimiNode/agent-memory-cpp/pull/835) | test(derived): qualify three bounded extension recipes | `e72fafdb60120ef45c8b5b1a37cdf6b3a3ddbcac` | `feat/runtime-episode-summary` | Experimental recipes, not production admission |
| [#834](https://github.com/LimiNode/agent-memory-cpp/pull/834) | test(storage): qualify shared MDBX and retained CAS recovery | `c642b71745efd145045b8081250ef9d1f0c683a0` | `fix/holds-exact-cas-length` | Offline shared-host and recovery experiment |
| [#833](https://github.com/LimiNode/agent-memory-cpp/pull/833) | Research: compare four BM25 policies on shared selected postings | `14d24a805b2c808a55f4dc93d67b37a49b8788cf` | `search/product-bm25-daat` | Research cut; preserve data |
| [#830](https://github.com/LimiNode/agent-memory-cpp/pull/830) | Research: measure frozen routing, visibility and incremental maintenance under edits | `fc21a8b1cb437b2fa2e789434462f78565534584` | `research/r4-compact-recomposition` | Research cut; preserve data |
| [#829](https://github.com/LimiNode/agent-memory-cpp/pull/829) | Research: recompose Modern R4 and compare native compact routes on independent qrels | `8fc7ee6797716d221d1edc7a2acb7d9e19349016` | `research/modern-r4-historical-recovery` | Research cut; preserve data |
| [#826](https://github.com/LimiNode/agent-memory-cpp/pull/826) | Research: audit Product Compact population and evidence costs | `be3c8400ba0ad359e3cf4dccf29369a8b5392812` | `search/product-compact-int8-reference` | Research cut; preserve data |
| [#825](https://github.com/LimiNode/agent-memory-cpp/pull/825) | Research: measure authenticated compact pages and incremental publication | `9dda03e841a7f45d83d04668b900c36ce55fe543` | `main` | Research cut; preserve data |
| [#824](https://github.com/LimiNode/agent-memory-cpp/pull/824) | Research: adaptive evidence sufficiency and exact-input bridges | `25c39d1df7a1109c4d9cb7a1d8c6560aa27972df` | `main` | Research cut; preserve data |
| [#822](https://github.com/LimiNode/agent-memory-cpp/pull/822) | Research: verify sparse compact Row-KV against 64-row blocks | `ea7f7db6498714f37d9e22346ceb9410e197a6e7` | `search/product-compact-int8-reference` | Research cut; preserve data |
| [#818](https://github.com/LimiNode/agent-memory-cpp/pull/818) | Research: recover historical Modern R4 representation and route evidence | `774e11300380260336c853293deeae3c05a77aef` | `main` | Research cut; preserve data |
| [#814](https://github.com/LimiNode/agent-memory-cpp/pull/814) | Research: verify exhaustive flat DAAT BM25 top-K | `63fe38d37d7847844ffbf5ccd10e5508aa867719` | `main` | Research cut; preserve data |
| [#811](https://github.com/LimiNode/agent-memory-cpp/pull/811) | Research: defer Modern R4 postings until ranked fusion | `f5a1497e2c0d0d007bcb7f7013a4eb1f2ee5f939` | `feat/r4-nonlearned-builder-384` | Research cut; preserve data |
| [#809](https://github.com/LimiNode/agent-memory-cpp/pull/809) | Research: extract the non-learned 384D R4 builder | `9bcc4cfd024e291167aaad58713e62ed2d8f2948` | `research/r4-built-int8-control` | Research cut; preserve data |
| [#807](https://github.com/LimiNode/agent-memory-cpp/pull/807) | Evidence only: native R4 build and live INT8 query at the 5,000-candidate target | `92b2f2844e51dd6d20ab11a21d6fc69f971dfc2d` | `preflight/r4-builder-dependencies` | Research cut; preserve data |
| [#806](https://github.com/LimiNode/agent-memory-cpp/pull/806) | THQ4: replay Audit B coordinate and LUT rejecting controls | `243b9e487edaca5eef9532376c3437006a689610` | `feat/thq-model-bound-scan` | ADC negative controls |
| [#803](https://github.com/LimiNode/agent-memory-cpp/pull/803) | Search: preserve Audit B qualification receipts | `ca9540467d89a86c296e51f279ec470ec9c7ba26` | `main` | Audit B receipts |
| [#800](https://github.com/LimiNode/agent-memory-cpp/pull/800) | Evidence only: AMDR0002, Catalog and Recovery Holds cohabitation | `44baf2b0dd6f688f6072e754c455d8c5d23a64b2` | `feat/experimental-amdr0002-accounting` | Historical cohabitation stack |
| [#798](https://github.com/LimiNode/agent-memory-cpp/pull/798) | test(storage): qualify audited Catalog and CAS composition | `204abed28050d5f4bef4990d7105a5d63e76c9fa` | `fix/catalog-single-pass-verification` | Historical catalog composition |
| [#796](https://github.com/LimiNode/agent-memory-cpp/pull/796) | Integration only: bounded KB0 Product BM25 reference (do not merge) | `5fc99b0c61e0a1f1403b03dfc34226b3f5771d7e` | `preflight/search-integration-spine` | Non-merge integration |
| [#794](https://github.com/LimiNode/agent-memory-cpp/pull/794) | Non-merge: matched Modern R4 compact composition control | `a8ae4ca83e2d96731887dfbe5c49c0c8598e6970` | `preflight/r4-compact-composition` | Matched control only |
| [#786](https://github.com/LimiNode/agent-memory-cpp/pull/786) | Research: track PR-IVF tile reproducibility separately from tie order | `d1adf91b8fc865125bf79d5bf66a56dcfba2fa9d` | `main` | Research cut; preserve data |
| [#765](https://github.com/LimiNode/agent-memory-cpp/pull/765) | Research: characterize competing Raw catalog ingest intents | `bd24cfb64065809a7b4b42379492b7827d9ea1a6` | `main` | Research cut; preserve data |
| [#764](https://github.com/LimiNode/agent-memory-cpp/pull/764) | Test an opt-in ADELIA bounded session over verified R2 | `df1f1e843b9f01c0b3b58ba09e9637f27699f635` | `feat/experimental-verified-record-recovery` | Local D1 session experiment |
| [#759](https://github.com/LimiNode/agent-memory-cpp/pull/759) | Characterize R2 retained history and recovery coverage | `fc7b58de90a641b55558b2d926d31faf2deec750` | `feat/experimental-mdbx-durable-record-store` | R2 scale only |
| [#756](https://github.com/LimiNode/agent-memory-cpp/pull/756) | Research: qualify an opt-in explicit cosine scorer | `0969c292436600b834d138e9593c71c232fa1379` | `main` | Research cut; preserve data |
| [#751](https://github.com/LimiNode/agent-memory-cpp/pull/751) | Non-merge receipt: same-T0 search integration preflight | `2c1bddf780ce20309bf74fde2896a23e2e19bf10` | `main` | Non-merge preflight |
| [#750](https://github.com/LimiNode/agent-memory-cpp/pull/750) | feat(runtime): qualify a bounded ADELIA D1 adapter over R2 | `eaee4870c5cb656b7dea4aae809b491349883989` | `feat/experimental-mdbx-durable-record-store` | R3 historical adapter experiment |
| [#742](https://github.com/LimiNode/agent-memory-cpp/pull/742) | Research: audit PR-IVF promotion readiness after Exact Dot | `387c72694aa1da05d7005d5094814239cea1f2c1` | `main` | Research cut; preserve data |
| [#736](https://github.com/LimiNode/agent-memory-cpp/pull/736) | Research: qualify matched dot and cosine numerical controls | `b35a9a5a7b8270b86c0d3bc01e2b457c61401e5a` | `research/exact-semantic-dot-verified` | Research cut; preserve data |
| [#733](https://github.com/LimiNode/agent-memory-cpp/pull/733) | test(runtime): qualify ADELIA D1 local-file projection fixture | `75c4930cfc9da58f11938d42b8c77e897db0ae9c` | `feat/runtime-record-memory-r1` | Historical projection fixture |
| [#731](https://github.com/LimiNode/agent-memory-cpp/pull/731) | test(runtime): probe atomic MDBX record batches in isolation | `df8f1985af88b31fd2f84c54e3483b8d7fb8f1a8` | `main` | R2 isolated probe |
| [#727](https://github.com/LimiNode/agent-memory-cpp/pull/727) | Research: measure flat-v2 writer phases under matched inputs | `c966f2e2922e41b8e64b382ab1a8e6978c94062a` | `research/flat-v2-cost-audit` | Research cut; preserve data |
| [#726](https://github.com/LimiNode/agent-memory-cpp/pull/726) | Research: exercise BM25 and exact dot on one canonical corpus | `d0ddcf3b7db0416181aad3140759da97cd3adf13` | `research/real-product-search-frontier` | Research cut; preserve data |
| [#725](https://github.com/LimiNode/agent-memory-cpp/pull/725) | Research: distinguish lexical cache identity from the MDBX frontier | `3430b11d16b839f436ec8a13643595dc9b0590a4` | `main` | Research cut; preserve data |
| [#724](https://github.com/LimiNode/agent-memory-cpp/pull/724) | Research: verify the real Raw Markdown and persistent BM25 frontier | `9fc18c6cf0bd3fca37df127a03509bc39bc211da` | `main` | Research cut; preserve data |
| [#723](https://github.com/LimiNode/agent-memory-cpp/pull/723) | Research: audit flat-v2 write cost and selective-read integrity | `9b83bee6254b246ef5ea3275e16d87fd65155153` | `main` | Research cut; preserve data |
| [#722](https://github.com/LimiNode/agent-memory-cpp/pull/722) | Research: verify Raw Markdown bytes on the durable exact-dot path | `b5996cdc74ee8becffa01eab93de301fdef8733f` | `main` | Research cut; preserve data |
| [#720](https://github.com/LimiNode/agent-memory-cpp/pull/720) | Research: single-flight persistent BM25 fills | `076a14be0bb0726455b7eccd7ce2205a04bc8785` | `research/persistent-bm25-reconstruction` | Research cut; preserve data |
| [#716](https://github.com/LimiNode/agent-memory-cpp/pull/716) | research(conversation): tighten root-local generation and preparation guards (HOLD) | `2a849c3b2f998af990caa789fad15e59b5382fba` | `research/current-root-local` | Serving HOLD |
| [#714](https://github.com/LimiNode/agent-memory-cpp/pull/714) | Research: verify the Exact Semantic cosine boundary | `1f5d598ca9fd639628aad1618925e7dfafc168f9` | `main` | Research cut; preserve data |
| [#713](https://github.com/LimiNode/agent-memory-cpp/pull/713) | Research: measure persistent BM25 reconstruction alternatives | `09aacb2ec33ed75a55f4d4e43f973f7085950dbb` | `main` | Research cut; preserve data |
| [#712](https://github.com/LimiNode/agent-memory-cpp/pull/712) | Research: measure conservative MDBX query-frontier witnesses | `87f1811d2afc80252d819d848b5001ccc57a89f8` | `main` | Research cut; preserve data |
| [#711](https://github.com/LimiNode/agent-memory-cpp/pull/711) | research(conversation): qualify root-local Current and bounded page reuse (HOLD) | `7b447a1436c7a3335a3c9f6f941c74b6d69d4bb4` | `research/current-projection-decision` | Serving HOLD |
| [#708](https://github.com/LimiNode/agent-memory-cpp/pull/708) | research(conversation): screen Current checkpoints and materialization (HOLD) | `02d169a31a0bfdd86abfdefbd4615b37bb8465b4` | `feat/conversation-durable-p4-4-implementation` | Serving HOLD |
| [#679](https://github.com/LimiNode/agent-memory-cpp/pull/679) | Research: qualify query-local MultiProbe deduplication | `4cb3fd76adc4964b99dd28926d4ed5edcac2415d` | `main` | Research cut; preserve data |
| [#678](https://github.com/LimiNode/agent-memory-cpp/pull/678) | Research: audit certified ADC SIMD and algorithmic efficiency | `d24d8b7f93117b2d8de1183af4283946f55559fe` | `research/r6-certified-adc` | Research cut; preserve data |
| [#677](https://github.com/LimiNode/agent-memory-cpp/pull/677) | Research: qualify certified ADC refinement against pair AVX2 | `34a24d2c29d9c701d5b289ecf42e1aac60e75434` | `main` | Research cut; preserve data |
| [#676](https://github.com/LimiNode/agent-memory-cpp/pull/676) | Research: inventory R6 algorithms and frozen inputs | `eab50143a424b897e8dac257f12e461902a2eb76` | `main` | Research cut; preserve data |
| [#650](https://github.com/LimiNode/agent-memory-cpp/pull/650) | research: reconcile canonical prompt profile experiment | `0e98ce6653332c8d217df2565f5b0edc997747c6` | `main` | Research cut; preserve data |
| [#637](https://github.com/LimiNode/agent-memory-cpp/pull/637) | Research: qualify CanonicalContent for revision-pinned prompt profiles | `a4d55947a112647a3d6c9300791bb907581bce00` | `main` | Research cut; preserve data |
| [#626](https://github.com/LimiNode/agent-memory-cpp/pull/626) | research: qualify ExactVector cosine cost after #622 | `699d225be6036e7a9dbe34d1bff69f09245025db` | `main` | Research cut; preserve data |
| [#561](https://github.com/LimiNode/agent-memory-cpp/pull/561) | research: define BGE-M3 pilot evidence gates | `319f2fb98599334555749336e3af8bfb3f00efba` | `main` | Research cut; preserve data |
| [#558](https://github.com/LimiNode/agent-memory-cpp/pull/558) | research: audit learned sparse retrieval feasibility | `4d08ae4a574aee9dca0375c80039b34fdfee91cf` | `main` | Research cut; preserve data |
| [#556](https://github.com/LimiNode/agent-memory-cpp/pull/556) | research: prove incremental segmented lexical layout | `bfe904849fb374b4b2ec1731dde920c10bb6b224` | `main` | Research cut; preserve data |
| [#555](https://github.com/LimiNode/agent-memory-cpp/pull/555) | research: define coordinated writer activation gate | `00adeb640557a143ac2279d0e4f9ccd4eeead060` | `main` | Research cut; preserve data |
| [#534](https://github.com/LimiNode/agent-memory-cpp/pull/534) | research: classical lexical scoring bake-off | `9f39588ee9e76b953a93671efeac00090c5bb4d7` | `main` | Research cut; preserve data |
