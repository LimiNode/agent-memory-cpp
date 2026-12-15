"""Run opt-in TAAT vs DAAT controls; no product reader or default changes."""
import argparse
import hashlib
import io
import json
import math
from pathlib import Path
import runpy
import subprocess

from validate_persistent_lexical_oracle import score_documents, validate

BASE = Path(__file__).resolve().parent
FIXTURES = BASE / "fixtures"
NAMES = ("bm25", "bm25_plus", "bm25l", "bm25f")
INPUT_SHA = "6efb0473967e7873fead20b0d74b2e603bc90767b2e4d20abc81d3734fd79b8b"
FIXTURE_SHA = {
    "lexical_retrieval_qualification_r2_corpus.tsv": "e4eab2d352d76126bf5abae3d7e5588127116550fcf52aba5f6883c4bf983da8",
    "lexical_retrieval_qualification_r2_queries.tsv": "aa616958a0eaa47ae4e0295bf68d82f5d05e2b0b94080636ce5d9a6e453109d8",
    "independent_retrieval_quality_v1.json": "e012ca1c4964714ab5c29794d8a5bfdbbc32bb0997dce2dc0a4f204d89f6f4ce",
    "persistent_lexical_oracle_v1.json": "bd0402600376a4b873b4144eccc2d3461f57c26aa2e34fa95822ca40419021f1"
}


def require(condition, why):
    if not condition:
        raise ValueError(why)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def technical():
    def read(name):
        path = FIXTURES / f"lexical_retrieval_qualification_r2_{name}.tsv"
        return [s.split("\t") for s in path.read_text(encoding="utf-8").splitlines() if not s.startswith("#")]

    docs = [(key, "", text.removeprefix("raw:")) for key, _, _, _, text in read("corpus")]
    queries, positives = [], []
    for key, state, text, qrels in read("queries"):
        queries.append((key, text.removeprefix("raw:")))
        positives.append({int(x.split(":")[0]) - 1 for x in qrels.split(",")} if state == "judged" else set())
    require([d[0] for d in docs] == list(map(str, range(1, 9))) and len(queries) == 8, "wrong fixture")
    return docs, queries, positives, [set() for _ in queries]


def send(work, name, data, binary, k1, delta, verify=False):
    docs, queries, positive, suppressed = data
    source, output, terms, log = [work / f"{name}.{s}" for s in ("input", "rows", "words", "log")]
    with io.StringIO(newline="\n") as file:
        print(len(docs), len(queries), sep="\n", file=file)
        for _, title, body in docs:
            print(" ".join(title.split()), " ".join(body.split()), sep="\n", file=file)
        for (_, text), skip in zip(queries, suppressed, strict=True):
            print(" ".join(text.split()), len(skip), *(i + 1 for i in sorted(skip)), sep="\n", file=file)
        payload = file.getvalue().encode()
    if verify:
        require(payload == source.read_bytes(), "input drift")
    else:
        require(not any(p.exists() for p in (source, output, terms, log)), "new workspace required")
        with source.open("xb") as file:
            file.write(payload)
        with log.open("xb") as file:
            subprocess.run([binary, source, output, terms, str(k1), str(delta)], check=True, stderr=file)
    return {f.name: sha(f) for f in (source, output, terms, log)}


def ranks(output, n, q):
    groups = [{} for _ in range(q)]
    for line in output.read_text(encoding="utf-8").splitlines():
        idx, policy, taat, daat, count, work, *hits = line.split()
        i, k = int(idx), int(policy)
        require(0 <= i < q and 0 <= k < len(NAMES) and k not in groups[i], "repeated row")
        require(all(len(x.split(":")) == 2 for x in hits), "bad score representation")
        require(all(0 <= float(value) < math.inf for value in (taat, daat)) and int(work) >= 0,
                "invalid accounting")
        ids = [int(x.split(":")[0]) - 1 for x in hits]
        scores = [float(x.split(":")[1]) for x in hits]
        require(len(ids) == min(100, int(count)) == len(set(ids)) and int(count) <= n, "missing hits")
        require(all(0 <= j < n for j in ids) and all(0 < s < math.inf for s in scores), "invalid hit")
        keys = [(-s, j) for j, s in zip(ids, scores, strict=True)]
        require(keys == sorted(keys), "bad numeric order")
        groups[i][k] = ids, scores, int(count), int(work), float(taat), float(daat)
    require(all(len(s) == len(NAMES) for s in groups), "missing query")
    return groups


def golden(work, binary, verify=False):
    fixture = json.loads((FIXTURES / "persistent_lexical_oracle_v1.json").read_bytes())
    validate(fixture)
    tested = 0
    for arm in fixture["scorer_arms"]:
        docs = [(d["unit_id"], "", " ".join(t for t, f in d["terms"].items() for _ in range(f)))
                for d in sorted(arm["documents"], key=lambda d: d["unit_id"])]
        cases = arm["ranking_cases"]
        queries = [(c["name"], " ".join(c["query_terms"])) for c in cases] + [("repeated", "alpha alpha beta")]
        send(work, arm["name"], (docs, queries, None, [set() for _ in queries]), binary, 1.5, 1., verify)
        lines = ranks(work / (arm["name"] + ".rows"), len(docs), len(queries))
        for (_, text), result in zip(queries, lines, strict=True):
            for i, method in enumerate(NAMES):
                expected = score_documents(arm, text.split(), method if i < 3 else "bm25",
                                           fixture["scorer_parameters"], fixture["score_tolerance"])
                ids, scores = result[i][:2]
                require([docs[j][0] for j in ids] == [x[0] for x in expected], "oracle order")
                require(all(abs(s - x[1]) < 2e-6 for s, x in zip(scores, expected, strict=True)), "oracle score")
                tested += 1
    return tested


def model(words, n, k1=1.2, arms=NAMES):
    # Independent exhaustive matrix over the native normalized token stream.
    # No adapter, eligibility state or posting iterator is reused here.
    import numpy as np
    from scipy.sparse import csr_matrix

    require(len(words) > 2*n, "missing query tokens")
    require(all(i > 0 for row in words[:2*n] for i in row), "invalid document token")
    cols = max(map(max, (part for part in words[:2*n] if part))) + 1

    require(cols <= 1 + sum(map(len, words[:2*n])) and
            all(0 <= i < cols for row in words[2*n:] for i in row), "invalid token ordinal")

    def matrix(rows):
        offsets = np.cumsum([0] + list(map(len, rows)))
        ids = np.asarray([k for line in rows for k in line], dtype=np.int32)
        values = csr_matrix((np.ones(len(ids)), ids, offsets), shape=(len(rows), cols))
        values.sum_duplicates()
        return values

    title, body = matrix(words[:2*n:2]), matrix(words[1:2*n:2])
    combined = title + body
    df = np.asarray(combined.getnnz(axis=0))
    idf = np.log1p((n - df + 0.5) / (df + 0.5))

    def norm(tf):
        lengths = np.asarray(tf.sum(axis=1)).ravel()
        return tf if not lengths.sum() else tf.multiply((.25 + .75 * lengths / lengths.mean())[:, None] ** -1)

    base = norm(combined)
    weights = []
    for arm in arms:
        f = (norm(title) * 2 + norm(body)).tocsr() if arm == "bm25f" else base.tocsr(copy=True)
        if arm == "bm25l":
            f.data += .5
        factor = (np.log((n + 1) / df[f.indices]) if arm == "bm25_plus_log_n"
                  else idf[f.indices])
        f.data = ((k1 + 1) * f.data / (k1 + f.data) +
                  (arm in ("bm25_plus", "bm25_plus_log_n"))) * factor
        weights.append(f.T.tocsr())
    return matrix(words[2*n:]), weights, df


def measure(directory, name, data):
    import numpy as np

    docs, queries, positives, suppressed = data
    n, q = len(docs), len(queries)
    words = [list(map(int, row.split())) for row in (directory / f"{name}.words").read_text().splitlines()]
    require(len(words) == 2*n + q, "token stream count")
    empty = [i+1 for i in range(n) if not words[2*i] and not words[2*i+1]]
    require(empty == {"tech": [], "cran": [471, 995], "arg": [7736]}[name], "unsupported empty rows")
    query_tf, matrices, df = model(words, n)
    lines = ranks(directory / f"{name}.rows", n, q)
    stats = {}
    discount = 1 / np.log2(np.arange(2, 12))
    visits = np.asarray(query_tf @ df).ravel()
    for k, scorer in enumerate(NAMES):
        by_query, work = [], []
        max_error = 0.0
        swaps = top_swaps = top_sets = 0
        fp64_ndcg = []
        for start in range(0, q, 32):
            # Score every document (no top-K chaining through either C++ traversal).
            full = (query_tf[start:start+32] @ matrices[k]).toarray()
            for i, scores in enumerate(full, start):
                ids, actual, count, examined, taat, daat = lines[i][k]
                require(examined == visits[i] and not suppressed[i].intersection(ids), "work or self leak")
                work.append((taat, daat, count, examined))
                scores[list(suppressed[i])] = 0
                present = np.flatnonzero(scores > 0)
                require(len(present) == count, "exhaustive support mismatch")
                expected = present[np.lexsort((present, -scores[present]))][:100]
                top_swaps += int(np.count_nonzero(expected[:10] != np.asarray(ids[:10])))
                top_sets += int(set(ids[:10]) != set(expected[:10]))
                tolerance = max(2e-6, 2 * len(words[2*n+i]) * 2.0**-24)
                for j, a, e in zip(ids, actual, expected, strict=True):
                    err = max(abs(a - scores[j]), abs(a - scores[e])) / max(1., a)
                    max_error = max(max_error, err)
                    require(err < tolerance, f"FP32 drift: {i} {scorer} {err} >= {tolerance}")
                    swaps += int(j != e)
                gold = positives[i]
                if gold:
                    ref = np.array([j in gold for j in expected[:10]])
                    fp64_ndcg.append((discount[:len(ref)] @ ref) / discount[:min(len(gold), 10)].sum())
                    rel = np.array([j in gold for j in ids[:10]])
                    dcg = (discount[:len(rel)] @ rel) / discount[:min(len(gold), 10)].sum()
                    by_query.append((dcg, rel.sum() / len(gold), float(rel.any())))
                else:
                    require(not ids, "false positive on no-answer control")
        timings = np.array(work)
        require(top_swaps == 0 and top_sets == 0, "observed FP64 top-10 parity regressed")
        means = np.mean(by_query, axis=0)
        if k == 0:
            control = np.array(by_query)
        stats[scorer] = {
            "ndcg10": means[0], "recall10": means[1], "hit10": means[2],
            "worst_ndcg_drop_vs_bm25": float(np.max(control[:, 0] - np.array(by_query)[:, 0])),
            "max_score_error_over_max_1_score": max_error, "fp64_top100_position_changes": swaps,
            "fp64_top10_position_changes": top_swaps, "fp64_top10_set_changes": top_sets,
            "fp64_mean_ndcg10": np.mean(fp64_ndcg),
            "taat_us": np.percentile(timings[:, 0], [50, 95, 99]).tolist(),
            "daat_us": np.percentile(timings[:, 1], [50, 95, 99]).tolist(),
            "matched_posting_visits": int(timings[:, 3].sum())}
    return {"queries": q, "documents": n, "judged_with_positive": len(by_query), "empty_ordinals_1": empty,
            "arms": stats}


def manually_judged(work, binary, verify=False):
    """Reuse the existing judged/scope/zero controls on a two-field projection."""
    from validate_independent_retrieval_quality import validate as validate_quality
    from evaluate_lexical_quality import K, validate_receipt

    path = FIXTURES / "independent_retrieval_quality_v1.json"
    fixture = json.loads(path.read_bytes())
    validate_quality(fixture)
    # Test the ranking primitive, not the public retriever. The foreground
    # corpus includes private rows in N and DF; eligibility is per query.
    # Do not silently flatten headings, tags, code or derived fields into body.
    docs = [(d["id"], d["title"], d["body"]) for d in fixture["documents"]
            if not d["source_kind"].startswith("derived_")]
    excluded = {d["id"] for d in fixture["documents"]} - {row[0] for row in docs}
    require(not any(j["item_id"] in excluded and j["relevance_grade"] > 0
                    for j in fixture["judgments"]), "positive lost by role restriction")
    queries = [(q["id"], q["text"]) for q in fixture["queries"]]
    skips = [{i for i, d in enumerate(docs) if d[0] not in q["eligible_document_ids"]}
             for q in fixture["queries"]]
    data = docs, queries, None, skips
    files = send(work, "manual", data, binary, 1.2, .5, verify)
    results = ranks(work / "manual.rows", len(docs), len(queries))
    arms = {}
    for k, scorer in enumerate(NAMES):
        runs = []
        for query, skip, group in zip(fixture["queries"], skips, results, strict=True):
            ids, scores = group[k][:2]
            require(not skip.intersection(ids), "out-of-scope field result")
            runs.append({"query_id": query["id"], "scope_id": query["scope_id"], "returned": [
                {"document_id": docs[i][0], "score": score}
                for i, score in zip(ids[:K], scores[:K], strict=True)]})
        # Feed the existing evaluator its ephemeral DTO. The outer report
        # records the executable hash rather than guessing a Git revision.
        result = validate_receipt(fixture, {
            "receipt_id": "lexical_quality_baseline_v1", "fixture_id": fixture["fixture_id"],
            "fixture_sha256": sha(path), "execution_status": "EXECUTED", "source_commit": "UNPINNED",
            "runs": runs}, expected_fixture_sha256=sha(path))
        agg = result["aggregate"]
        require(agg["measured_query_count"] == 7 and not agg["scope_leak_violations"] and
                not agg["no_answer_violations"], "manual controls")
        arms[scorer] = agg
    return {"binary": sha(binary), "scope": "synthetic Original title/body only; manual qrels; not Product",
            "fixture_sha256": sha(path), "documents": len(docs), "queries": len(queries), "files": files, "arms": arms}


def execute(work, binary, input_reader, source, verify, names):
    # The reader is pinned to the document/query/qrels protocol in the
    # matched R4 study, not fetched at runtime.
    require(hashlib.sha256(input_reader.read_bytes().replace(b"\r\n", b"\n")).hexdigest() == INPUT_SHA,
            "unexpected corpus parser")
    for file, digest in FIXTURE_SHA.items():
        raw = (FIXTURES / file).read_bytes().replace(b"\r\n", b"\n")
        require(hashlib.sha256(raw).hexdigest() == digest, f"fixture drift: {file}")
    reader = runpy.run_path(str(input_reader))["read_collection"]
    if not verify:
        work.mkdir()
    result = {"scope": "internal scored views; no end-to-end admission or product timing",
              "binary": sha(binary), "runner": sha(Path(__file__)), "reader": INPUT_SHA,
              "controls": golden(work, binary, verify), "collections": {}}
    require(result["controls"] == 44, "oracle control count")
    for name in names:
        data = technical() if name == "tech" else reader(source, name)
        files = send(work, name, data, binary, 1.2, .5, verify)
        result["collections"][name] = {"files": files, **measure(work, name, data)}
    return result


def compare_run(result, path, producer_sha256=None):
    def unique(pairs):
        require(len(dict(pairs)) == len(pairs), "duplicate key in receipt")
        return dict(pairs)

    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    if producer_sha256 is not None:
        require(digest == producer_sha256, "producing receipt digest mismatch")
    original = json.loads(raw, object_pairs_hook=unique)
    require(isinstance(original, dict) and original.keys() == result.keys(), "unexpected receipt fields")
    for key, actual in result.items():
        # A newer verifier may check an older producer only under a
        # separately pinned digest of the *entire* original receipt.
        if key == "runner" and producer_sha256 is not None:
            require(isinstance(original[key], str) and len(original[key]) == 64 and
                    all(x in "0123456789abcdef" for x in original[key]), "invalid producer identity")
            continue
        # Numeric equality in Python would also accept true in place of 1.
        require(json.dumps(actual, sort_keys=True, allow_nan=False) ==
                json.dumps(original[key], sort_keys=True, allow_nan=False), f"recorded run mismatch: {key}")
    result["verified_against"] = digest
    result["producer_runner"] = original["runner"]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("work", "binary", "input-reader", "source", "receipt"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--manual", action="store_true", help="also measure the Original two-role control")
    parser.add_argument("--verify-against", type=Path, help="check the original files and metrics without re-running")
    parser.add_argument("--producer-sha256", help="pin the producer receipt when replaying with a different runner")
    parser.add_argument("--collection", choices=("tech", "cran", "arg"), action="append")
    args = parser.parse_args()
    require(args.producer_sha256 is None or args.verify_against, "producer SHA requires --verify-against")
    names = args.collection or ("tech", "cran", "arg")
    require(len(names) == len(set(names)), "duplicate collection")
    result = execute(args.work, args.binary, args.input_reader, args.source, args.verify_against is not None, names)
    if args.manual:
        result["manual"] = manually_judged(args.work, args.binary, args.verify_against is not None)
    if args.verify_against:
        compare_run(result, args.verify_against, args.producer_sha256)
    with args.receipt.open("x", encoding="utf-8") as file:
        json.dump(result, file, allow_nan=False, sort_keys=True, indent=2)
        file.write("\n")
    print(result["controls"], list(result["collections"]), sha(args.receipt))
