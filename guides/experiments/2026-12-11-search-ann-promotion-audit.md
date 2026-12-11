# ANN promotion boundary after Exact Dot

Date: 2026-12-11. Source inspected: `07b2039ea8895cd79a9b39cf1ec16b50b1a4cbe5`.
**CONDITIONAL** candidate for a small future PR-IVF generation adapter;
production ANN, a new layout, and replacement of the exact route remain
**HOLD**. This audit starts no new ANN bakeoff.

## Choose one route, preserve the evidence scopes

The [fresh PR-IVF receipt](2026-10-03-fresh-prototype-ivf.result.json)
binds its archived candidate stream, export and oracle artifacts separately
from the current source checkout. Its 305 queries at 1M documents measure
a 256-cell, 32-probe, 5,000-candidate route with exact FP32 rerank. Recorded
mean route recall at 128 is 0.8628 and nDCG@10 is 0.6597 versus the exact oracle
0.6724. THQ and packed-final loss were not measured in that receipt. The
[packed finalist evidence](2026-10-03-native-flat-and-r4-finalist-wave.md)
depends on frozen candidate streams, including Modern R4, and is not a
qualification of open-ended serving on current canonical data. The
[three-mode ledger](2026-10-02-serving-mode-bakeoff.md) reports downstream
packed-stage timings and code widths separately from route generation and MDBX.

Start with **PR-IVF selection plus original-vector rerank**. Treat PRR as
the broader routing family; do not activate the full R4 representative
pipeline, packed ordinal THQ or a new ADC backend for the first adapter.
The [existing asymmetric binary scorer](../../src/agent_memory/index/AsymmetricBinarySignatureScorer.hpp)
is not an ordinal THQ scorer and does not promise bitwise rank equivalence
between its numeric backends.

The present [route runner](../../tools/agent-memory-bench/run-prototype-ivf-route.py)
uses offline FAISS spherical training and FP32 384-D corpus/query inputs.
It normalizes documents and queries before comparing dot products. Do not
relabel the durable v1 raw-dot descriptor as that recipe; choose and qualify
the metric/normalization profile explicitly. Raw lower bounds at historical
scale: 1.536 GB of FP32 coordinates for exact rerank, 393,216 bytes for 256
FP32 centroids and at least 4 MB for one 32-bit ordinal per document. Offsets,
revision bindings, generation metadata, training or normalization state, CAS
and engine/filesystem overhead are additional. These counts are not observed
RSS, a packed footprint, or a proposed MDBX schema.

## Reproduced cutoff tie

`bounded_document_scores()` uses unordered `argpartition` to trim each
tile before the global score/ID sort. Sorting afterwards cannot recover a
discarded equal-score, smaller ID. At this source on NumPy 2.4.6, a four-row
tile with scores `[0, 0, 1, 1]` and `K=1` returns ordinal **3**, whereas
the declared score-descending / ID-ascending oracle returns **2**:

```python
import runpy
import numpy as np

rank = runpy.run_path("tools/agent-memory-bench/run-prototype-ivf-route.py")[
    "bounded_document_scores"
]
docs = np.array([[0, 1], [0, 1], [1, 0], [1, 0]], dtype=np.float32)
ids, _ = rank(docs, np.arange(4, dtype=np.int32), docs[2], limit=1, chunk_rows=4)
assert ids.tolist() == [3]  # Observed behavior; the independent order is [2].
```

This is a current implementation counterexample; it does not establish how
many historical queries crossed such a tie. Preserve those receipts and
require an ordered boundary control before a native port, including cases
that split equal scores across tiles.

## First adapter gate, not implemented

After the functional exact path and admission seam, test a tiny frozen
generation on the same canonical corpus: bind scope, projection, model,
normalization/metric, centroid and posting sidecars, each ordinal's canonical
unit/projection/source revision and the rerank coordinates under one immutable
identity. Verify ties, duplicates and per-probe/candidate limits. Validate all
generation members on activate/reopen; damaged or incomplete sidecars must not
rebind ordinals to a different generation. First updates can replace a bounded
generation; an old generation never makes deleted/superseded bindings current
or an omitted eligible unit present.

Lower candidate observations into existing canonical admission, bounded
source verification and T1. Keep approximate population coverage separate
from exact scoring of the visited candidates. Compare with the exact current
universe on the same scope; a missed leader must remain visible in the
evidence. The existing bounded Exact Dot store's 1024-row cap is not a
million-vector serving mechanism. No release, migration, ANN persistence API
or backend default is proposed by this audit.
