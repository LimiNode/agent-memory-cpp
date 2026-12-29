# Retrieval representation seam — test profile D

2026-12-15. **Evidence only.** Base `3a24d614cf53eeaacb8bce79210e02bdc2cbf91c`.
This tests today's public interface, **not** acceptance of the proposed
[compact generation and query contracts](https://github.com/LimiNode/agent-memory-cpp/pull/772),
a scoring benchmark or approval of a physical layout.

- Hypothesis: the same text, filter and K can select a different test model
  and packed representation without editing a user query or canonical rows.
- [Fixture](../../tests/retrieval/retrieval_representation_test.cpp): four immutable
  chunks, three vocabulary features, two threshold bits per feature. Supply a
  fixture `IBinarySignatureEncoder`, select by registry fingerprint and plug a
  test adapter into `IRetriever`. Reuse `RetrievalQuery`, existing metadata
  filtering and the existing flat Hamming index for all scoring and top-K.
  No executor or public contract was added.
- Oracle: `red red` gives words 3 (term order), 9 (threshold order), 12
  (reordered vocabulary). The excluded exact hit wins without the filter;
  with the public filter both distance-one hits appear in ID order, even
  though inserted backwards. Check K=0/1/2, reject both cross-layout directions,
  foreign model and unqualified vector input. A name alone is not model identity.
- Re-encode queries and rebuild derived corpus codes on model or packing
  change. No persisted data, wire format, canonical source or application API
  change. This does not show portable SIMD codes, general score compatibility,
  incremental publication, disk generation stability or production quality.

## Reproduction and limits

Configure Release with tests ON and MDBX, JSON, Zstd and examples OFF; build
`agent_memory_retrieval_representation_test` and the three unchanged tests
`agent_memory_retrieval_contracts_test`, `agent_memory_flat_binary_signature_index_test`
and `agent_memory_binary_signature_encoder_registry_test`. Run
`ctest -R "retrieval_representation|retrieval_contracts|flat_binary_signature_index|binary_signature_encoder_registry" --output-on-failure --no-tests=error`.

- Linux (WSL), GCC 15.2, C++17: 4/4. No MDBX dependency required.
- Separate Windows MinGW GCC 15.2 C++17 Release consumer: 4/4 from the
  same four sources linked against a physically relocated installed
  `agent_memory::agent_memory`, without repository-private headers. That
  cross-composition used the managed storage preflight `b04ded5b` with
  mdbx-containers `18b4dd0d` (sync OFF), not a claim about a published package.
  The search owner retains model/layout and generation approval.
