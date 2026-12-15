"""Recheck the frozen integration cut. No network, branch updates, or approvals."""
import argparse
from collections import Counter
import csv
from functools import lru_cache
import hashlib
from pathlib import Path
import re
import subprocess

BASE = Path(__file__).resolve().parents[2]
MAIN = "3a24d614cf53eeaacb8bce79210e02bdc2cbf91c"
INPUT = BASE / "guides/experiments/search-queue-2026-12-15.tsv"
OWNER = "8de3c9e203ca4f19d391bfaa8320ff6b30a664e3"
CATEGORIES = {"independently promotable component", "dependency blocked",
              "Product profile blocked", "release blocked", "evidence-only", "superseded"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def git(*args):
    return subprocess.check_output(["git", *args], cwd=BASE)


def ids(raw):
    return set(map(int, filter(None, raw.split(","))))


def graph(rows):
    tips = {r[k] for r in rows.values() for k in ("head", "current_base")} | {MAIN}
    lines = git("rev-list", "--parents", *sorted(tips)).decode().splitlines()
    parents = {rev: links for rev, *links in (line.split() for line in lines)}

    @lru_cache(None)
    def ancestors(rev):
        result = set()
        todo = [rev]
        while todo:
            node = todo.pop()
            if node not in result:
                result.add(node)
                todo.extend(parents[node])
        return result

    main = ancestors(MAIN)
    for n, row in rows.items():
        h, b = ancestors(row["head"]), ancestors(row["current_base"])
        require(list(map(int, [row[k] for k in ("ahead", "behind", "behind_main")])) ==
                [len(h - b), len(b - h), len(main - h)], f"drift at #{n}")
        common = h & b
        previous = {p for x in common for p in parents[x]}
        require(set(row["merge_bases"].split(",")) == common - previous, f"merge bases #{n}")
        prior = {m: v["head"] for m, v in rows.items() if m != n and v["head"] in b - main}
        frontier = {m for m, parent in prior.items()
                    if not any(other != parent and parent in ancestors(other)
                               for other in prior.values())}
        require(frontier == ids(row["stacked_on"]), f"stack #{n}")
        also = {m for m, v in rows.items() if m != n and v["head"] in h - b - main}
        require(also == ids(row["extra_ancestors"]), f"extras #{n}")
    print(f"Verified ancestry: {len(parents)} objects")


def inventory(rows):
    # Use only the scanner pinned by this review. A new inventory is a new cut.
    source = git("show", OWNER + ":tools/validate-mdbx-substrate.py")
    require(hashlib.sha256(source).hexdigest() == "840be7012e01304e1e3f6d896b0c1e42775fd11ecb6b3a104e7e43894c5b2268", "unexpected inventory checker")
    unit = {"__file__": str(BASE / "tools/validate-mdbx-substrate.py"), "__name__": "inventory"}
    exec(compile(source, "pinned-substrate", "exec"), unit)
    unit["self_test"]()
    cache = {}

    @lru_cache(None)
    def debt(rev):
        return unit["inventory"](unit["sources_at"](rev, ["src"], cache))

    require(sum(debt(MAIN).values()) == 322, "wrong base inventory")
    for n, row in rows.items():
        current = debt(row["head"])
        multi = "," in row["merge_bases"]
        require(row["compared_to"] == ("base-tip" if multi else "merge-base"), "bad baseline")
        previous = debt(row["current_base"] if multi else row["merge_bases"])
        counts = [sum(x.values()) for x in (current, current - previous, previous - current)]
        require(counts == [int(row[k]) for k in ("native_tokens", "new_markers", "removed_markers")],
                f"unexpected inventory #{n}")
    print("Verified statement fingerprints")


def run(history, substrate):
    contents = INPUT.read_text(encoding="utf-8").encode("utf-8")
    require(hashlib.sha256(contents).hexdigest() ==
            "d934c2cbcb259ea5eb22f61d8b871091cd264b8b92521e938a44175e76667f75",
            "changed review snapshot")
    with INPUT.open(encoding="utf-8", newline="") as stream:
        raw = list(csv.DictReader(stream, delimiter="\t"))
    rows = {int(row["pr"]): row for row in raw}
    require(len(rows) == len(raw) == 137, "incomplete cut or duplicate")
    require(set(rows) == {
        518, 534, 544, 549, 550, 551, 552, 553, 554, 555, 556, 557, 558, 561, 618, 626, 629, 637, 644,
        648, 649, 650, 651, 674, 676, 677, 678, 679, 680, 681, 708, 711, 712, 713, 714, 716, 720, 722,
        723, 724, 725, 726, 727, 728, 731, 733, 734, 736, 737, 738, 739, 740, 741, 742, 743, 746, 747,
        749, 750, 751, 752, 753, 754, 755, 756, 758, 759, 760, 761, 762, 764, 765, 766, 768, 769, 770,
        771, 772, 773, 775, 779, 780, 784, 786, 787, 788, 789, 790, 791, 792, 793, 794, 795, 796, 797,
        798, 800, 802, 803, 805, 806, 807, 808, 809, 810, 811, 812, 813, 814, 815, 816, 817, 818, 819,
        820, 821, 822, 823, 824, 825, 826, 827, 828, 829, 830, 831, 832, 833, 834, 835, 836, 837, 838,
        839, 840, 841, 842
    }, "different queue")
    for n, row in rows.items():
        require(row["disposition"] in CATEGORIES and row["reason"], f"class #{n}")
        for key in ("current_base", "recorded_base", "head"):
            require(re.fullmatch("[0-9a-f]{40}", row[key]), "bad ref")
        require(row["base"] != "main" or row["current_base"] == MAIN, "wrong base")
        require(row["draft"] in ("true", "false") and int(row["unresolved"]) >= 0, "review")
    if history:
        graph(rows)
    if substrate:
        inventory(rows)
    print(Counter(r["disposition"] for r in raw))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--history", action="store_true")
    cli.add_argument("--substrate", action="store_true")
    args = cli.parse_args()
    run(args.history, args.substrate)
