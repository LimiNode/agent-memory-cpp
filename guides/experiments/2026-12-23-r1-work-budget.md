# R1 shared admission work budget

## Status

This note records the first bounded-work implementation on top of R1 revision 2c1e1cf1a8b910df8841c56f04c79d39cfd23cdb. It is an engineering candidate, not a product-release qualification.

## Observation

The depth limits in R1 bounded a single proof path but did not bound the number of record visits. A binary shared-suffix graph with 38 records caused 524,287 authorization-callback calls for one point lookup and 2,097,108 for a 36-result search. This was measured on the unmodified R1 tree with GCC 15.2.0 and the local static library.

## Change

Read::max_visits is a per-call work allowance. It is shared by point reads, role resolution, search, history, explanation and nested event views. Prepared and cursors retain the allowance for delivery. Exhaustion produces an empty Exhausted result and no continuation or partial explanation. max_candidates remains a separate candidate admission limit.

Within one fixed view, a successfully checked ordinary proof suffix may be reused only when no arbitration or cycle-dependent check was involved. Rival and alias paths are never reused through this memoization.

## Reproduction

The temporary diamond fixture used the same 18-level shared-suffix graph. The instrumented callback counts were:

| operation | R1 | bounded candidate |
| --- | ---: | ---: |
| point lookup | 524,287 | 71 |
| search, 36 hits | 2,097,108 | 720 |

The returned versions and hit counts were identical. The repository test agent_memory_revision_store_test also covers low-budget point reads, history, full and indexed search, prepared delivery, and the zero-budget case. The MDBX reopen fixture passes with the same source.

## Limits

The allowance is a computational guard, not a latency SLA. The default keeps the previous unbounded behavior within a large finite ceiling. The memoization is view-local and does not establish a persistent index. Wider fan-out, arbitration-heavy graphs, migration and product Search remain separate qualification work.
