"""Representation retention and frozen local E5 regeneration. No network."""
import argparse
from collections import OrderedDict
import json
from pathlib import Path
import time

import numpy as np
from threadpoolctl import threadpool_limits

from r4_match_codes import windows
from r4_match_quality import EPSILON, distribution, gather, representations, sorted_top
from r4_screen_build import matrix
from r4_screen_inputs import MODEL, read_collection, require, sha


def run_encoder(folder, threads):
    require(folder.name == MODEL and sha(folder / "model.safetensors") ==
            "1a55775f53449dac10a2bcbc312469fac40b96d53198c407081a831f81c98477" and
            sha(folder / "tokenizer.json") ==
            "0b44a9d7b51c3c62626640cda0e2c2f70fdacdc25bbbd68038369d14ebdf4c39", "wrong recipe")
    import torch
    import transformers
    from transformers import AutoModel, AutoTokenizer

    torch.set_num_threads(threads)
    torch.use_deterministic_algorithms(True)
    tokenizer = AutoTokenizer.from_pretrained(folder, local_files_only=True)
    model = AutoModel.from_pretrained(folder, local_files_only=True, use_safetensors=True).eval()

    @torch.inference_mode()
    def embed(texts):
        start = time.perf_counter()
        encoded = tokenizer(texts, padding=True, truncation=True, max_length=512, return_tensors="pt")
        mask = encoded["attention_mask"]
        output = model(**encoded).last_hidden_state.masked_fill(~mask[..., None].bool(), 0.)
        rows = torch.nn.functional.normalize(output.sum(dim=1) / mask.sum(dim=1)[..., None],
                                              p=2, dim=1).numpy()
        return rows, time.perf_counter() - start, int(mask.sum())
    return embed, dict(threads=threads, torch=torch.__version__, transformers=transformers.__version__)


def latency(series, values):
    return dict(times_s=distribution(np.array(series)), rows=values,
                total_s=sum(series), average_s_per_row=sum(series) / values)


def regeneration(source, name, embed):
    docs = read_collection(source, name)[0]
    texts = ["passage: " + (title + " " + body).strip() for _, title, body in docs]
    values = matrix(source, name)
    # Choose one entire historical block from each octile of the original
    # length order. Never let retrieval outcomes pick input lengths.
    order = np.argsort(list(map(len, texts)), kind="stable")
    starts = np.linspace(0, len(order)//16-1, 8).round().astype(int) * 16
    timed, individual, ids, singles, batches, lengths = [], [], [], [], [], []
    for index in starts:
        group = order[index:index+16]
        result, spent, tokens = embed([texts[i] for i in group])
        timed.append(spent)
        batches.append(result)
        lengths.append(tokens)
        for i in group:
            ids.append(i)
            row, spent, _ = embed([texts[i]])
            singles.append(row[0])
            individual.append(spent)
    original = values[ids]
    paired = dict(batch=latency(timed, len(ids)), single=latency(individual, len(ids)))
    for key, rows in (("batch", np.vstack(batches)), ("single", np.vstack(singles))):
        error = np.linalg.norm(rows.astype("f8") - original, axis=1)
        require(float(error.max()) < .0001, "encoder identity drift")
        paired[key].update(identical=int(np.all(rows == original, axis=1).sum()),
                           l2_error=distribution(error))
    paired["token_counts"] = lengths
    return paired


def cache_cost(accesses, capacity):
    # Frozen revision and encoder for this replay. A production key must
    # additionally include space, publication, source and access identity.
    cache = OrderedDict()
    misses = []
    for group in accesses:
        cold = 0
        for key in group:
            if key not in cache:
                cold += 1
                cache[key] = True
                if len(cache) > capacity:
                    cache.popitem(last=False)
            else:
                cache.move_to_end(key)
        misses.append(cold)
    return dict(calls=len(misses), misses=sum(misses), hits=sum(map(len, accesses))-sum(misses),
                coldest=max(misses, default=0), resident_peak=len(cache)*1536)


def replay(args, name):
    ids, a = windows(args.windows, name)
    docs = matrix(args.source, name)
    queries = matrix(args.source, name, True).astype("f8")
    ordered = a["r4_ids"][:, :128]
    used = np.searchsorted(ids, ordered)
    require(np.array_equal(ids[used], ordered), "different window")
    measured = {}
    for key, decoded in representations(args, name, ids, docs):
        if key not in ("fp16", "int8", "pq", "lsq32"):
            continue
        scores = np.empty(used.shape, "f8")
        for lo in range(0, len(used), 16):
            rows = slice(lo, lo + 16)
            scores[rows] = np.einsum("qnd,qd->qn", decoded[used[rows]], queries[rows])
        ranking = sorted_top(scores, ordered)
        close = np.any(-np.diff(gather(scores, ranking[:, :11]), axis=1) <= EPSILON, axis=1)
        requests = gather(ordered, ranking[:, :20])[close]
        costs = {size: cache_cost(requests, size) for size in (0, 64, 256, 1024, 4096)}
        require(costs[0]["hits"] == 0 and costs[0]["misses"] == int(close.sum()) * 20,
                "zero-capacity control")
        measured[key] = costs
    return measured


def run(args):
    verify = cache_cost([[1, 2], [1, 3], [2, 1]], 2)
    require(verify["hits"] == 1 and verify["misses"] == 5, "invalid LRU accounting")
    start = time.perf_counter()
    embed, report = run_encoder(args.model, 10)
    report.update(load_s=time.perf_counter() - start, runner=sha(Path(__file__)), model=MODEL)
    for name in ("cran", "arg"):
        observed = regeneration(args.source, name, embed)
        print(name, observed, flush=True)
        measured = replay(args, name)
        report[name] = dict(regeneration=observed, lazy=measured, N=len(matrix(args.source, name)))
    with args.out.open("x", encoding="utf-8") as file:
        json.dump(report, file, indent=2, allow_nan=False)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("raw", "source", "previous", "windows", "archived", "model", "out"):
        cli.add_argument(key, type=Path)
    cli.set_defaults(transfer=None, refitted=None)
    with threadpool_limits(4):
        run(cli.parse_args())
