#!/usr/bin/env python3
"""Build a deterministic packed-serving Prototype-IVF candidate stream.

This is routing evidence only.  It deliberately does not claim codec scoring
or quality parity; downstream packed scorers consume the frozen candidate IDs.
"""
from __future__ import annotations

import argparse
from collections.abc import Callable
import hashlib
import json
from pathlib import Path

import numpy as np


DEFAULT_WORK_LIMIT = 262_144
MAX_RETAINED_CANDIDATES = 8192
HISTORICAL_DOCUMENT_REDUCTION = "historical-fp32-blas"
FIXED_DOCUMENT_REDUCTION = "binary64-row-pairwise-v1"


class RouteRefusal(ValueError):
    """A query could not produce a complete fixed-width candidate row."""


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def pairwise_row_sum(values: np.ndarray) -> np.ndarray:
    while values.shape[1] > 1:
        even = 2 * (values.shape[1] // 2)
        merged = values[:, :even:2] + values[:, 1:even:2]
        values = (np.concatenate((merged, values[:, -1:]), axis=1)
                  if even != values.shape[1] else merged)
    return values[:, 0]


def fixed_document_scores(values: np.ndarray, normalized_query: np.ndarray) -> np.ndarray:
    """Use a dimension-fixed tree, independently of the size of the document tile."""
    wide = values.astype("float64")
    dot = pairwise_row_sum(wide * normalized_query.astype("float64"))
    norm = np.sqrt(pairwise_row_sum(wide * wide))
    return (dot / np.maximum(norm, 1e-30)).astype("float32")


def bounded_document_scores(documents: np.memmap, candidates: np.ndarray,
                            query: np.ndarray, limit: int = MAX_RETAINED_CANDIDATES,
                            chunk_rows: int = 16384, *,
                            score_block: Callable[[np.ndarray, np.ndarray], np.ndarray] | None = None
                            ) -> tuple[np.ndarray, np.ndarray]:
    """Score a posting union without materializing its full FP32 matrix."""
    if candidates.size == 0 or limit <= 0 or chunk_rows <= 0:
        raise ValueError("candidate and chunk limits must be positive")
    best_ids = np.array([], dtype="int32")
    best_scores = np.array([], dtype="float32")
    for begin in range(0, candidates.size, chunk_rows):
        chunk_ids = candidates[begin:min(begin + chunk_rows, candidates.size)]
        values = np.asarray(documents[chunk_ids], dtype="float32").copy()
        if score_block is None:
            values /= np.maximum(np.linalg.norm(values, axis=1, keepdims=True), 1e-30)
            scores = values @ query
        else:
            scores = score_block(values, query)
        if not np.all(np.isfinite(scores)):
            raise RouteRefusal("nonfinite document score")
        take = min(limit, scores.size)
        # Use the same total order before both truncations. Sorting survivors
        # of a score-only partition cannot recover a discarded cutoff tie.
        local = np.lexsort((chunk_ids, -scores))[:take]
        merged_ids = np.concatenate((best_ids, chunk_ids[local]))
        merged_scores = np.concatenate((best_scores, scores[local]))
        order = np.lexsort((merged_ids, -merged_scores))[:limit]
        best_ids = merged_ids[order]
        best_scores = merged_scores[order]
    return best_ids, best_scores


def posting_union(postings: list[list[int]], cells: np.ndarray, *,
                  max_postings_visited: int, max_candidates_scored: int) -> tuple[np.ndarray, int]:
    # Charge all membership visits, including duplicates, before traversing a list.
    selected = [postings[int(cell)] for cell in cells]
    required = sum(map(len, selected))
    if required > max_postings_visited:
        raise RouteRefusal(f"posting visit budget exceeded: need {required}, limit {max_postings_visited}")
    seen: set[int] = set()
    for cell_postings in selected:
        for doc in cell_postings:
            if len(seen) == max_candidates_scored and doc not in seen:
                raise RouteRefusal(f"unique candidate scoring budget exceeded: limit {max_candidates_scored}")
            seen.add(doc)
    return np.asarray(sorted(seen), dtype="int32"), required


def build_candidate_stream(documents: np.memmap, queries: np.ndarray, centroid_scores: np.ndarray,
                           postings: list[list[int]], nprobe: int, candidate_k: int, *,
                           max_postings_visited: int,
                           max_candidates_scored: int,
                           score_block: Callable[[np.ndarray, np.ndarray], np.ndarray] | None = None
                           ) -> tuple[np.ndarray, list[dict[str, int]]]:
    """Return only an entirely populated v1 rectangle; refuse rather than pad any short row."""
    ids = np.full((len(queries), candidate_k), -1, dtype="<i4")
    work = []
    for query_index, query in enumerate(queries):
        try:
            cells = np.argsort(-centroid_scores[query_index], kind="stable")[:nprobe]
            candidates, visited = posting_union(
                postings, cells, max_postings_visited=max_postings_visited,
                max_candidates_scored=max_candidates_scored)
            if candidates.size < candidate_k:
                raise RouteRefusal(
                    f"short posting union: need {candidate_k} unique candidates, found {candidates.size}")
            ranked_ids, _ = bounded_document_scores(
                documents, candidates, query, limit=candidate_k, score_block=score_block)
            if ranked_ids.size != candidate_k:
                raise RouteRefusal("scorer did not fill the candidate row")
            ids[query_index] = ranked_ids
            work.append({"postings_visited": visited, "unique_candidates": int(candidates.size),
                         "scored_candidates": int(candidates.size), "retained_candidates": int(ranked_ids.size)})
        except RouteRefusal as error:
            raise RouteRefusal(f"query {query_index}: {error}") from error
    return ids, work


def self_test() -> None:
    vectors = np.asarray([[1.0, 0.0], [0.0, 1.0], [1.0, 1.0]], dtype="float32")
    queries = np.asarray([[1.0, 0.0]], dtype="float32")
    scores = (vectors / np.linalg.norm(vectors, axis=1, keepdims=True)) @ queries[0]
    ids = np.argsort(-scores, kind="stable")[:2]
    if ids.tolist() != [0, 2] or not np.all(np.isfinite(scores)):
        raise AssertionError("prototype route self-test differs")
    # Axis vectors have exact, independent scores under the chosen query.
    documents = np.asarray([[0, 1], [0, -1], [1, 0], [1, 0], [-1, 0],
                            [1, 0], [0, 1], [1, 0]], dtype="float32")
    direct_ids = np.arange(4, dtype="int32")
    cutoff_ids, _ = bounded_document_scores(documents, direct_ids, queries[0], 1, 4)
    if cutoff_ids.tolist() != [2]:
        raise AssertionError(f"tied local cutoff kept {cutoff_ids.tolist()}, expected [2]")
    expected_scores = [0, 0, 1, 1, -1, 1, 0, 1]
    postings = [[3, 5, 0, 2], [6, 2, 4, 7], [5, 1, 3]]
    cells = np.asarray([1, 2, 0])
    candidates, visited = posting_union(postings, cells, max_postings_visited=11, max_candidates_scored=8)
    if candidates.tolist() != list(range(8)) or visited != 11:
        raise AssertionError("probe union must deduplicate before local top-K")
    for ordering in (candidates, candidates[::-1]):
        oracle = sorted(ordering.tolist(), key=lambda i: (-expected_scores[i], i))
        for tile in (1, 2, 3, 4, 8):
            for limit in (1, 2, 3, 4, 5, 8):
                top, values = bounded_document_scores(documents, ordering, queries[0], limit, tile)
                expected = oracle[:limit]
                if top.tolist() != expected or values.tolist() != [expected_scores[i] for i in expected]:
                    raise AssertionError(f"wrong cutoff for tile={tile}, limit={limit}: {top.tolist()}")

    centroid_scores = np.asarray([[1, 0, 0], [0, 1, 0]], dtype="float32")
    repeated = np.repeat(queries, 2, axis=0)
    result, work = build_candidate_stream(
        documents, repeated, centroid_scores, postings, 1, 2,
        max_postings_visited=4, max_candidates_scored=4)
    expected_work = {"postings_visited": 4, "unique_candidates": 4,
                     "scored_candidates": 4, "retained_candidates": 2}
    if result.tolist() != [[2, 3], [2, 7]] or work != [expected_work, expected_work]:
        raise AssertionError("complete rectangular stream or work counts differ")
    result, work = build_candidate_stream(
        documents, repeated, centroid_scores, postings, 3, 2,
        max_postings_visited=11, max_candidates_scored=8)
    if result.tolist() != [[2, 3], [2, 3]] or work != [
        {"postings_visited": 11, "unique_candidates": 8, "scored_candidates": 8, "retained_candidates": 2}
    ] * 2:
        raise AssertionError("posting accounting lost overlap or confusing retention with scoring")

    class UnreadablePostings(list):
        def __iter__(self):
            raise AssertionError("posting budget checked after traversal began")

    class UnreadableDocuments:
        def __getitem__(self, _):
            raise AssertionError("refused row fetched vector coordinates")

    for source, visit_cap, score_cap, diagnostic in (
        ([[2, 2], [], []], 2, 2, "short posting union"),
        ([[], [], []], 2, 2, "short posting union"),
        ([UnreadablePostings([2, 2, 2]), [], []], 2, 2, "posting visit budget exceeded"),
        ([[2, 3, 5], [], []], 3, 2, "unique candidate scoring budget exceeded"),
    ):
        try:
            build_candidate_stream(
                UnreadableDocuments(), queries, centroid_scores[:1], source, 1, 2,
                max_postings_visited=visit_cap, max_candidates_scored=score_cap)
        except RouteRefusal as error:
            if not str(error).startswith(f"query 0: {diagnostic}:"):
                raise
        else:
            raise AssertionError(f"expected refusal: {diagnostic}")

    # A short second query must not return a matrix with the first row alone.
    try:
        build_candidate_stream(
            documents, repeated, centroid_scores, [postings[0], [2], postings[2]], 1, 2,
            max_postings_visited=4, max_candidates_scored=4)
    except RouteRefusal as error:
        if not str(error).startswith("query 1: short posting union"):
            raise
    else:
        raise AssertionError("short final row did not refuse the whole stream")
    print("prototype-ivf route self-test PASS")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--documents", type=Path)
    parser.add_argument("--train-vectors", type=Path)
    parser.add_argument("--queries", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--nlist", type=int, default=4096)
    parser.add_argument("--nprobe", type=int, default=16)
    parser.add_argument("--candidate-k", type=int, default=5000)
    parser.add_argument("--max-postings-visited", type=int, default=DEFAULT_WORK_LIMIT,
                        help="maximum selected posting memberships per query before deduplication")
    parser.add_argument("--max-candidates-scored", type=int, default=DEFAULT_WORK_LIMIT,
                        help="maximum unique document vectors scored per query")
    parser.add_argument("--document-reduction", choices=(HISTORICAL_DOCUMENT_REDUCTION, FIXED_DOCUMENT_REDUCTION),
                        default=HISTORICAL_DOCUMENT_REDUCTION,
                        help="document rerank arithmetic only; does not change centroid or assignment numerics")
    parser.add_argument("--train-rows", type=int, default=25000)
    parser.add_argument("--query-count", type=int, default=152)
    args = parser.parse_args()
    if args.self_test:
        self_test()
        return
    try:
        import faiss
    except ImportError as error:
        raise RuntimeError("faiss is required for Prototype-IVF materialization") from error
    for name in ("documents", "train_vectors", "queries", "output", "manifest"):
        if getattr(args, name) is None:
            parser.error(f"--{name.replace('_', '-')} is required")
    if min(args.nlist, args.nprobe, args.candidate_k, args.max_postings_visited,
           args.max_candidates_scored, args.train_rows, args.query_count) <= 0:
        parser.error("route sizes and work limits must be positive")
    dimension = 384
    document_count = args.documents.stat().st_size // (dimension * 4)
    query_count = min(args.query_count, args.queries.stat().st_size // (dimension * 4))
    candidate_k = min(args.candidate_k, document_count)
    if query_count == 0 or not 1 <= document_count <= np.iinfo(np.int32).max + 1:
        parser.error("route requires queries and a non-empty int32-addressable document set")
    if candidate_k > MAX_RETAINED_CANDIDATES:
        parser.error(f"effective candidate-k exceeds the {MAX_RETAINED_CANDIDATES}-row retention cap")
    documents = np.memmap(args.documents, mode="r", dtype="<f4", shape=(document_count, dimension))
    queries = np.memmap(args.queries, mode="r", dtype="<f4", shape=(query_count, dimension))
    train = np.memmap(args.train_vectors, mode="r", dtype="<f4")
    train = np.asarray(train[: min(args.train_rows * dimension, train.size)], dtype="float32").reshape(-1, dimension)
    train = train / np.maximum(np.linalg.norm(train, axis=1, keepdims=True), 1e-30)
    kmeans = faiss.Kmeans(dimension, args.nlist, niter=20, seed=20261002,
                          verbose=False, spherical=True)
    kmeans.train(train)
    centroids = np.asarray(kmeans.centroids, dtype="float32").reshape(args.nlist, dimension)
    postings: list[list[int]] = [[] for _ in range(args.nlist)]
    for begin in range(0, document_count, 1_024):
        end = min(document_count, begin + 1_024)
        block = np.asarray(documents[begin:end], dtype="float32").copy()
        block /= np.maximum(np.linalg.norm(block, axis=1, keepdims=True), 1e-30)
        _, cells = kmeans.index.search(block, 1)
        for offset, cell in enumerate(cells[:, 0].tolist()):
            postings[int(cell)].append(begin + offset)
    query_values = np.asarray(queries[:query_count], dtype="float32").copy()
    query_values /= np.maximum(np.linalg.norm(query_values, axis=1, keepdims=True), 1e-30)
    centroid_scores = query_values @ centroids.T
    nprobe = min(args.nprobe, args.nlist)
    fixed_rerank = args.document_reduction == FIXED_DOCUMENT_REDUCTION
    try:
        ids, work = build_candidate_stream(
            documents, query_values, centroid_scores, postings, nprobe, candidate_k,
            max_postings_visited=args.max_postings_visited, max_candidates_scored=args.max_candidates_scored,
            score_block=fixed_document_scores if fixed_rerank else None)
    except RouteRefusal as error:
        parser.exit(1, f"Prototype-IVF route refused: {error}\n")
    raw_counts = [row["unique_candidates"] for row in work]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    ids.tofile(args.output)
    manifest = {
        "schema_version": 1,
        "family": "prototype_ivf_balanced_route_v1",
        "status": "PASS",
        "metric": "cosine",
        "document_count": int(document_count),
        "query_count": int(query_count),
        "dimension": dimension,
        "nlist": int(args.nlist),
        "nprobe": int(nprobe),
        "candidate_k": int(ids.shape[1]),
        "candidate_id_dtype": "int32",
        "candidate_tie_policy": "score_desc_id_asc",
        "training_rows": int(train.shape[0]),
        "source_hashes": {"documents": sha256(args.documents), "train_vectors": sha256(args.train_vectors), "queries": sha256(args.queries)},
        "route_model_sha256": hashlib.sha256(centroids.tobytes()).hexdigest(),
        "output_sha256": sha256(args.output),
        "mean_candidates": int(ids.shape[1]),
        "min_candidates": int(ids.shape[1]),
        "max_candidates": int(ids.shape[1]),
        "raw_candidate_count_mean": float(np.mean(raw_counts)),
        "raw_candidate_count_max": int(max(raw_counts)),
        "candidate_budget": MAX_RETAINED_CANDIDATES,
        "max_postings_visited_per_query": args.max_postings_visited,
        "max_candidates_scored_per_query": args.max_candidates_scored,
        "query_work": work,
        "limitations": ["routing-only receipt; packed codec scoring and quality parity are separate gates"],
    }
    if fixed_rerank:
        manifest["document_reduction_policy"] = FIXED_DOCUMENT_REDUCTION
        manifest["limitations"].append("fixed reduction applies only to document rerank with a supplied normalized query")
    args.manifest.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(json.dumps(manifest, sort_keys=True))


if __name__ == "__main__":
    main()
