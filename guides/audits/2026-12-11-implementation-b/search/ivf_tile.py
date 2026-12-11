"""Compare candidate cuts for identical rows on one fixed NumPy stack."""
import platform
import runpy
from pathlib import Path
import sys

import numpy as np


route = runpy.run_path(str(Path(sys.argv[1]) / 'tools/agent-memory-bench/run-prototype-ivf-route.py'))
score = route['bounded_document_scores']
print('Python', platform.python_version(), 'NumPy', np.__version__,
      'BLAS', np.__config__.CONFIG['Build Dependencies']['blas']['version'])
rng = np.random.default_rng(3)
dim = 384
n = 16_385
matrix = np.tile(rng.normal(size=dim).astype('<f4'), (n, 1))
queries = rng.normal(size=(1, dim)).astype('<f4')
queries /= np.linalg.norm(queries, axis=1, keepdims=True)
ids = np.arange(n, dtype='<i4')
if not np.array_equal(matrix[0], matrix[-1]):
    raise RuntimeError('the copies diverged')
for tile in [1, 8, 16_384]:
    top, scores = score(matrix, ids, queries[0], limit=2, chunk_rows=tile)
    print('tile', tile, 'top', top.tolist(), 'score_bits', scores.view('<u4').tolist())
rows, work = route['build_candidate_stream'](
    matrix, queries, np.array([[1.0]], dtype='<f4'), [ids.tolist()], 1, 1,
    max_postings_visited=n, max_candidates_scored=n)
print('default stream K=1', rows.tolist(), work)
sys.exit(0 if rows[0, 0] == 0 else 1)
