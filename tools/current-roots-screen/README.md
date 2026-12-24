# Direct Current-root screen

Standalone measurement consumer for #870. It calls the real
`IConversationHistory::read_current_roots` path. Private diagnostic hooks
report logical reservations, bytes, cache hits and physical work. This is
not an installed API, a new product profile or a replacement for #699.

From a checkout with the pinned libmdbx and mdbx-containers initialized:

```sh
cmake -S tools/current-roots-screen -B .build/current-roots -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DAGENT_MEMORY_MDBX_DEPS_MODE=BUNDLED
cmake --build .build/current-roots --target current-roots-screen
.build/current-roots/bin/current-roots-screen .artifacts/screen-2048 fold 2048 30
.build/current-roots/bin/current-roots-screen .artifacts/screen-cached cached 2048 30
```

Choose a **new directory** for each call. The tool retains the fixture and
`samples.tsv`. An interrupted run is not evidence; require exit 0 and the
final PASS line. Use 64, 65, 341, 342, 512, 1024, 2048 and 4096 small messages.
The second conversation shares the same environment. No OS cache flush.
An existing directory is never a database to be opened or replaced.

* `first-pair` begins after context and profile open. Neither constructor
  is timed as part of the read. The process is not restarted.
* `repeat-pair` is measured before a complete fold. `after-fold` is after
  one wide ordinary Current request. The optional 16 MiB cache is one
  completed fold, not a per-root index. A conversation switch can evict it.
* `sequence` records each page once. `sequence-total` also includes loop
  checks and sample logging, so compare it only with the same protocol.
  `page-first` and `page-next` repeat page 1 and page 2 on one instance.
* A correction to root 33 tests a previously pinned cursor. A complete
  old cache can serve that pin under a tight input budget. After eviction,
  a fresh strict fold must refuse, then answer a retry at the original pin.
  The final selected read must observe the corrected root.

Root selection always uses the unchanged 64 / 512 KiB / 2048 / 8 MiB
episode allowance (except for the post-correction historical control and
a final wide fresh check). A cold pair over 4096 entries is expected to
return BudgetExhausted, no prefix and no continuation. Ordinary page and
history controls have separate budgets; do not aggregate them with pairs.

Group by mode, population, case, status and cache hit. Use nearest-rank
percentiles and report counts. Counters on non-read timings are zero by
construction. `peak_reserved` is logical work accounting, **not** RSS.
Never add unrelated p95 values or pool refused reads with successful ones.
`append` includes construction and verification of a small source fixture.
`elapsed_ns` is wall time in nanoseconds using a steady clock.
