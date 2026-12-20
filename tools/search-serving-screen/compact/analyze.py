"""Cross-run parity, development-only shortlist diagnostics and measured costs."""
import argparse
import csv
import json
from pathlib import Path
import numpy as np
from audit import GRID, FINAL
from prepare_nf import require, sha
from layout_lab import record


def continuity(root, matched, live, observed):
    with (matched/"matched.json").open() as f:
        raw = json.load(f)["raw"]
    require(all(sha(matched/k) == v for k, v in raw.items()), "bad #829 receipt")
    source = np.load(live/"candidates.npz")
    sizes = np.diff(np.fromfile(matched/"offsets", "<u4"))
    require(np.array_equal(sizes, np.diff(source["offsets_8192"])) and
            np.array_equal(np.fromfile(matched/"ids", "<u4"), source["ids_8192"]), "route ID drift")
    ids = np.loadtxt(matched/"selection.txt")[:, 3:].astype(int)
    require(ids.shape == (152, 128), "old shortlist")
    selected = np.unique(ids)
    side = np.memmap(root/"de.pq", "u1", "r").reshape(-1, 64)
    require(np.array_equal(side[selected].ravel(), np.fromfile(matched/"side64.bin", "u1")),
            "new encoder not identical")
    table = np.load(matched/"per-query.npz")
    same = {}
    for k in ("fp", "pq", "tq", "lsq32", "plsq4", "plsq6", "int8", "rslm1", "thq"):
        new = observed["ff8192_128_"+("adc" if k == "thq" else k)]
        same[k] = int((new[:, 5:15] == table[k][:, 3:13]).all(axis=1).sum())
        require(same[k] == len(ids) and np.array_equal(table[k][:, 0], new[:, 15]) and
                np.allclose(new[:, 16:18], table[k][:, 1:3], atol=1e-12, rtol=0), "matched "+k)
    return dict(raw=raw, min=int(sizes.min()), max=int(sizes.max()), over=int((sizes>5000).sum()),
                unique=len(selected), exact_lists=same)

def write(path, rows):
    with path.open("x", encoding="utf-8", newline="") as out:
        w = csv.DictWriter(out, list(rows[0]))
        w.writeheader()
        w.writerows(rows)


def shortlist(data, route, k):
    return [(v, data[f"{route}_{v}_{k}"]) for v in GRID if f"{route}_{v}_{k}" in data]


def diagnostic(all_data):
    # Descriptive only: earliest maximum teacher retention among the eight
    # widths on exposed DE 0..31, no tie breaker chosen on transfer labels.
    cuts, changes, tails = [], [], []
    for route in ("scan", "ff8192", "ff16384", "ff16", "ivf5k", "ivf393"):
        for k in FINAL:
            options = shortlist(all_data["de"], route, k)
            width, ref = max(options, key=lambda p: p[1][:32, 15].sum())
            row = dict(route=route, codec=k, limit=width, train=int(ref[:32, 15].sum()),
                       rest=int(ref[32:, 15].sum()), rest_ndcg=ref[32:, 16].mean(),
                       rest_mrr=ref[32:, 17].mean())
            for name in ("sci", "nf"):
                values = all_data[name].get(f"{route}_{width}_{k}")
                row.update({name+"_top": "" if values is None else int(values[:, 15].sum()),
                            name+"_ndcg": "" if values is None else values[:, 16].mean(),
                            name+"_rr": "" if values is None else values[:, 17].mean()})
            cuts.append(row)
    for name, data in all_data.items():
        for route in sorted(set(k.split("_")[0] for k in data if not k.startswith(("all_", "int8_")))):
            for codec in FINAL:
                items = shortlist(data, route, codec)
                for (a, x), (b, y) in zip(items, items[1:]):
                    require((x[:, 1] <= y[:, 1]).all(), "non-nested ADC hits")
                    d = y[:, 15:18]-x[:, 15:18]
                    changes.append(dict(dataset=name, route=route, codec=codec, small=a, large=b,
                        teacher_down=int((d[:, 0]<0).sum()), teacher_up=int((d[:, 0]>0).sum()),
                        relevance_down=int((d[:, 1]<-1e-12).sum()), relevance_up=int((d[:, 1]>1e-12).sum()),
                        mrr_down=int((d[:, 2]<-1e-12).sum()), mrr_up=int((d[:, 2]>1e-12).sum())))
                for width, table in items:
                    for col, metric in ((18, "ndcg"), (19, "mrr"), (20, "local_ndcg"), (21, "local_mrr")):
                        idx = int(np.argmin(table[:, col]))
                        tails.append(dict(dataset=name, route=route, limit=width, codec=codec,
                                          metric=metric, worst_ordinal=idx, difference=table[idx, col],
                                          router_dropped=10-int(table[idx, 0]),
                                          filter_dropped=int(table[idx, 0]-table[idx, 1]),
                                          final_dropped=int(table[idx, 1]-table[idx, 15])))
    return cuts, changes, tails

def summary(out, key, values):
    out[key+"_n"] = len(values)
    for p in (50, 95, 99):
        out[key+"_p"+str(p)] = float(np.percentile(values, p))


def layout(path):
    item = json.loads((path/"evidence.json").read_bytes())
    for name, digest in item["results"].items():
        require(sha(path/name) == digest, "damaged evidence")
    reads = json.loads((path/"read.json").read_bytes())
    writes = json.loads((path/"writes.json").read_bytes())
    spec = item["spec"]
    info = reads["initial"]
    require(item["reopen"]["initial"] == writes["after"], "lost change")
    result = dict(name=path.name, **spec, file=info["file"], active=info["active"],
                  payload=item["create"]["bytes_per_document"]*spec["rows"],
                  records=item["create"]["blocks"], keys_values=item["create"]["keys_and_values"],
                  post_file=writes["after"]["file"], post_active=writes["after"]["active"])
    w = np.array(writes["writers"])
    require(np.all(w[:, 1]>=w[:, 0]) and np.all(w[1:, 0] == w[:-1, 1]+1) and
            w[0, 0] == writes["before"]["txn"]+1 and w[-1, 1]==writes["after"]["txn"],
            "unexplained transaction changes")
    result.update(writers=len(w), jumps=int(np.sum(w[:, 1]!=w[:, 0])),
                  largest=int(np.max(w[:, 1]-w[:, 0])))
    for key, events in reads["runs"].items():
        if isinstance(events, list):
            require(events[0]["checksum"] == item["reopen"]["runs"][key][0]["checksum"], "reopen")
            result[key+"_first_us"] = events[0]["us"]
            for field in ("us", "records", "bytes"):
                summary(result, key+"_"+field, [e[field] for e in events[1:]])
    for event in ("update", "delete", "reinsert"):
        for field in ("us", "bytes", "process_write"):
            summary(result, event+"_"+field, [e[field] for e in writes[event][1:]])
    for field in ("reread_us", "write_us"):
        summary(result, "pinned_"+field, [e[field] for e in writes["pinned"]])
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("root", "matched", "live", "layouts", "out"):
        p.add_argument(key, type=Path)
    args = p.parse_args()
    args.out.mkdir(exist_ok=False)
    tables = {}
    for task in ("de", "sci", "nf"):
        folder = args.root/("audit-"+task)
        manifest = json.loads((folder/"audit.json").read_bytes())
        require(not manifest["changed"] and
                all(sha(folder/f) == h for f, h in manifest["artifacts"].items()), "foreign quality")
        with np.load(folder/"gnu.npz") as f:
            tables[task] = dict(f)
    c = continuity(args.root, args.matched, args.live, tables["de"])
    record(args.out/"continuity.json", c)
    for k, rows in zip(("choices", "directions", "worst"), diagnostic(tables), strict=True):
        write(args.out/(k+".csv"), rows)
    stats = [layout(d.parent) for d in sorted(args.layouts.glob("*/evidence.json"))]
    require(len(stats) == 52 and len({d["name"] for d in stats}) == len(stats), "incomplete layouts")
    write(args.out/"layouts.csv", stats)
    print(c["exact_lists"], len(stats), sum(v["jumps"] for v in stats))
