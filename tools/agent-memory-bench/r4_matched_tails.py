#!/usr/bin/env python3
"""Stage and query attribution from the preserved independent-corpus native screen."""

import argparse
import json
from pathlib import Path

import numpy as np

from r4_matched_de import digest, distribution, hits, quality, verified
from r4_screen_verify import METHODS, read_collection, read_rows, require, sha


ARCHIVED = {
    "arg": "4281f1b3272dad987060dff902d4823c4a81c1e32332a313fd1a58e4f746d59c",
    "cran": "791a6ab9306d7556110d253edffd117fce7cbae12b287789cbc380ba11ce7e85",
}


def summarize(source, path, name, out):
    docs, queries, positive, suppressed = read_collection(source, name)
    labels = [{doc: 1 for doc in group} for group in positive]
    verified(path, ARCHIVED[name])
    ranking, routes, pools = {}, {}, {}
    for i, _, cells, short, rows in read_rows(path, len(docs), suppressed):
        for tag in ("flat", "ivf", "r4"):
            group = cells[tag][0] if tag != "flat" else sorted(set(range(len(docs))) - suppressed[i])
            ids = short[tag, 128][0]
            require(len(ids) == 128 and set(ids).issubset(group), "invalid shortlist")
            routes.setdefault(tag, []).append(group)
            pools.setdefault(tag, []).append(ids)
            for arm in sorted(METHODS):
                # The THQ-only control is the order that made the shortlist.
                top = ids[:10] if arm == "thq" else rows[tag, 128, arm][0][:10]
                require(len(top) == 10 and set(top).issubset(ids), "wrong final window")
                ranking.setdefault((tag, arm), []).append(top)
        ranking.setdefault(("teacher", "fp"), []).append(rows["flat", 0, "fp"][0][:10])

    teachers = ranking["teacher", "fp"]
    require(len(teachers) == len(queries), "missing queries")
    truth = quality(teachers, labels)
    raw = {"exact": truth, "teachers": teachers}
    report = {"input": sha(path), "exposed": True, "queries": len(teachers),
              "teacher_quality": truth.mean(axis=0).tolist(), "profiles": {}}
    for tag in routes:
        routed = hits(teachers, routes[tag])
        window = hits(teachers, pools[tag])
        fp = quality(ranking[tag, "fp"], labels)
        profile = {"route_rows": sum(map(len, routes[tag])), "shortlist": digest(
            np.asarray(pools[tag], dtype="<u4")), "route_losses": int((10-routed).sum()),
            "filter_losses": int((routed-window).sum()), "arms": {}}
        raw[tag + "_route"] = routed
        raw[tag + "_window"] = window
        for arm in sorted(METHODS):
            top = ranking[tag, arm]
            scores = quality(top, labels)
            retained = hits(teachers, top)
            require(np.all(retained <= window) and np.all(window <= routed), "invalid stages")
            changed = hits(top, ranking[tag, "fp"]) < 10
            delta = scores - fp
            loss = window - retained
            profile["arms"][arm] = {
                "teacher_hits": int(retained.sum()), "final_losses": int(loss.sum()),
                "loss_histogram": np.bincount(loss, minlength=11).tolist(),
                "changed_top10": int(changed.sum()),
                "changed_same_quality": int((changed & (np.abs(delta).max(axis=1) < 1e-12)).sum()),
                "ndcg": float(scores[:, 0].mean()), "mrr": float(scores[:, 1].mean()),
                "ndcg_vs_local_fp": distribution(delta[:, 0]), "mrr_vs_local_fp": distribution(delta[:, 1]),
                "ndcg_vs_exact": distribution(scores[:, 0]-truth[:, 0]),
                "mrr_vs_exact": distribution(scores[:, 1]-truth[:, 1])}
            raw[tag + "_" + arm] = np.column_stack((retained, scores, top))
        report["profiles"][tag] = profile
    print(name, report["profiles"]["r4"]["route_rows"])
    for arm in ("fp", "pq"):
        row = report["profiles"]["r4"]["arms"][arm]
        print(arm, row["ndcg"], row["mrr"], row["final_losses"], row["ndcg_vs_local_fp"])
    np.savez(out / (name + ".npz"), **raw)
    (out / (name + ".json")).write_text(json.dumps(report, indent=2, allow_nan=False) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("results", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    for corpus in ("cran", "arg"):
        summarize(args.source, args.results / ("live831-gnu-" + corpus) / "rows.txt",
                  corpus, args.out)
