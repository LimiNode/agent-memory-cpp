"""Join the generated layers to the exact source order and router files."""
import argparse
import json
from pathlib import Path
from layout_lab import fingerprint, record
from prepare_nf import require, sha

# These are identities for the exact runs, not a way to accept new models.
LOCKS = {
    "de": "ab06d8c8d309c0ac6a425fd92250d1aa07376a4d5a2b7f0c782a2c185d28a809",
    "sci": "a1cbf9850e0f15014a0c2103e29b1cb5d56b4e914d876d088f87f5b51a7f1f1b",
    "nf": "fd2f239198a8b27bb63907534f6f6a21a3aaae1d45dab7cd23cc12f0beb0c915",
}

MODELS = ("base", "thresholds", "pq.book", "lsq32.book", "plsq4.book", "plsq6.book")
FILES = ("fp", "adc", "queries", "pq", "tq", "int8", "lsq32", "plsq4", "plsq6", "rslm1")


def config(root, name, screen):
    books = root/"layers"
    other = books if name == "de" else root/name
    source = json.loads((other/(name+".json")).read_bytes())
    original = json.loads((books/"de.json").read_bytes())["hashes"]
    index = json.loads(screen.read_bytes()) if name == "de" else source
    require(all(v == original[k] for k, v in source.get("models", {}).items()), "book drift")
    require(source["n"] == index["n"], "index population")
    result = dict(n=source["n"], q=source["q"], queries=source["queries"], ivf=index["ivf"],
                  fp=source["docs"], adc=source["thq"], books=books.as_posix())
    if name == "de":
        result["seeds"] = index["seeds"]
        require(index["docs_sha"] == source["source"][0], "foreign document order")
    for kind in FILES[3:]:
        result[kind] = ((root if kind in FILES[3:6] else other)/(name+"."+kind)).as_posix()
    return result


def signatures(cfg, digest=sha):
    def group(head, names):
        return {key: digest(Path(head[key])) for key in names}

    return dict(payload=group(cfg, FILES),
                books={k: digest(Path(cfg["books"])/k) for k in MODELS},
                ivf=group(cfg["ivf"], ["counts", "order", "mean"]),
                seeds=[group(h, ["counts", "order", "coarse", "scale", "fine"])
                       for h in cfg.get("seeds", [])])


def check(cfg, name, locks, digest=sha):
    actual = signatures(cfg, digest)
    require(fingerprint(actual) == locks[name], "foreign payload, model or routing order")
    return actual

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("screen", type=Path, help="DE-1M manifest.json")
    p.add_argument("out", type=Path)
    args = p.parse_args()
    args.out.mkdir(exist_ok=False)
    for name in ("de", "sci", "nf"):
        data = config(args.root.resolve(), name, args.screen)
        digests = check(data, name, LOCKS)
        print(name, fingerprint(digests), flush=True)
        record(args.out/(name+"-bindings.json"), digests)
        record(args.out/(name+".json"), data)
