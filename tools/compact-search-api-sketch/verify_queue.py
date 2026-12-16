"""Recheck frozen integration cuts. No network, branch updates, or approvals."""
import argparse
from collections import Counter
import csv
from functools import lru_cache
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tempfile

BASE = Path(__file__).resolve().parents[2]
CUTS = {
    # Date: main, owner scanner SHA, scanner source digest, normalized TSV digest.
    "2026-12-15": (
        "3a24d614cf53eeaacb8bce79210e02bdc2cbf91c",
        "8de3c9e203ca4f19d391bfaa8320ff6b30a664e3",
        "840be7012e01304e1e3f6d896b0c1e42775fd11ecb6b3a104e7e43894c5b2268",
        "d934c2cbcb259ea5eb22f61d8b871091cd264b8b92521e938a44175e76667f75",
    ),
    "2026-12-16": (
        "fc77aa510ec90f7ab3fd68fe36675ba5afecb298",
        "c400440d8f94133674360fe639f2418af49fb4a6",
        "1ef153cfd97ba0531467940bd75bd5c61fb3ac1453c9cd7b039dab981a695c37",
        "77bd53ecec10228d252b8a307b717fd851ba97f014a8714fd2925e2be232b909",
    ),
    "2026-12-16-post831": (
        "906923e8870083828b3739e4f6640633530f7d3e",
        "906923e8870083828b3739e4f6640633530f7d3e",
        "1ef153cfd97ba0531467940bd75bd5c61fb3ac1453c9cd7b039dab981a695c37",
        "bc035c21bb5fd0f1b778854f2717f10f40ae0e2e8bbfbc7f711c14d409fbe170",
    ),
}
RUNS = {
    # Normalized workflow digest and additional heads checked for this cut.
    "2026-12-16": ("8bbf4d5e95fe5fc7a0accd7f5f45b6379d214b8bd227705fc5ad00af39c3d03d", ()),
    "2026-12-16-post831": (
        "055c453e2bc48efaa85d8587bc28d0e89f40e797f97a89f42605c828195308e4", (784, 839, 840, 846)),
}
CATEGORIES = {"independently promotable component", "dependency blocked",
              "Product profile blocked", "release blocked", "evidence-only", "superseded"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def git(*args):
    return subprocess.check_output(["git", *args], cwd=BASE)


def evidence_tree():
    main = "906923e8870083828b3739e4f6640633530f7d3e"
    product = "f311eb2d187def6b64be119ad253bbcb8a539314"
    sources = (
        ("36b82d7ab8e548d7762405acf2ecf03bcee0125a", 64),
        ("aa15519b248cf51d2cfaf567f81cf57c86f17e94", 16),
        ("9a2bb61aeed7baf3186a13b1990c728d21ae5973", 7),
    )
    lexical = "2f05062dfc629cbb35809b13d3825f40a4ab3993"
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, GIT_INDEX_FILE=str(Path(tmp).resolve() / "index"))

        def stage(*args):
            return subprocess.check_output(["git", "-c", "core.splitIndex=false", *args],
                                           cwd=BASE, env=env)

        stage("read-tree", main)
        seen = set()
        for tip, count in (*sources, (lexical, 10)):
            select = (["--diff-filter=A", product, tip, "--", "guides/experiments",
                       "tools/lexical-research/*.py"] if tip == lexical else
                      [main + "..." + tip, "--", "guides/experiments", "tools"])
            paths = git("diff", "--name-only", *select).decode().splitlines()
            require(len(paths) == count and seen.isdisjoint(paths), "wrong evidence slice")
            stage("restore", "--source=" + tip, "--staged", "--", *paths)
            seen.update(paths)
        tree = stage("write-tree").decode().strip()
    require(tree == "395d4f5f2b254a9081988ea85993a42dce81a23d", "unexpected evidence tree")
    print(f"Evidence only: {tree}, {len(seen)} paths")


def ids(raw):
    return set(map(int, filter(None, raw.split(","))))


def graph(rows, base):
    tips = {r[k] for r in rows.values() for k in ("head", "current_base")} | {base}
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

    main = ancestors(base)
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


def inventory(rows, base, owner, digest):
    # Use only the scanner pinned by this review. A new inventory is a new cut.
    source = git("show", owner + ":tools/validate-mdbx-substrate.py")
    require(hashlib.sha256(source).hexdigest() == digest, "unexpected inventory checker")
    unit = {"__file__": str(BASE / "tools/validate-mdbx-substrate.py"), "__name__": "inventory"}
    exec(compile(source, "pinned-substrate", "exec"), unit)
    unit["self_test"]()
    cache = {}

    @lru_cache(None)
    def debt(rev):
        return unit["inventory"](unit["sources_at"](rev, ["src"], cache))

    require(sum(debt(base).values()) == 322, "wrong base inventory")
    for n, row in rows.items():
        current = debt(row["head"])
        multi = "," in row["merge_bases"]
        require(row["compared_to"] == ("base-tip" if multi else "merge-base"), "bad baseline")
        previous = debt(row["current_base"] if multi else row["merge_bases"])
        counts = [sum(x.values()) for x in (current, current - previous, previous - current)]
        require(counts == [int(row[k]) for k in ("native_tokens", "new_markers", "removed_markers")],
                f"unexpected inventory #{n}")
    print("Verified statement fingerprints")


def workflows(rows, evidence, extra=()):
    sample = {734, 755, 769, 770, 771, 772, 788, 789, 790, 792, 795, 802, 817, 818,
              819, 823, 824, 825, 826, 827, 829, 830, 833, 843, 844}.union(extra)
    seen = set()
    grouped = {}
    for r in evidence:
        n, run_id = int(r["pr"]), r["run_id"]
        require(run_id not in seen and r["head"] == rows[n]["head"], f"duplicate or stale run #{n}")
        require(r["event"] == "pull_request" and r["status"] == "completed" and
                r["conclusion"] == "success" and int(r["attempt"]) > 0, f"bad workflow #{n}")
        grouped.setdefault(n, {})[run_id] = r["workflow"]
        seen.add(run_id)
    require(set(grouped) == sample, "incomplete workflow sample")
    for n, row in rows.items():
        if row["disposition"] == "independently promotable component":
            require(n in grouped and row["unresolved"] == "0", f"missing review evidence #{n}")
        if n in grouped:
            runs = row["exact_runs"].split(";")
            # PR 770 was checked twice. Do not accept 3 Packaging + 1 CI.
            pairs = 2 if n == 770 else 1
            require(Counter(grouped[n].values()) == {"ci": pairs, "cmake packaging": pairs} and
                    set(grouped[n]) == {run.partition(":")[0] for run in runs} and
                    len(grouped[n]) == len(runs) and row["rollup"] == "SUCCESS" and
                    all(re.fullmatch(r"[1-9]\d*:(?:SKIPPED=[1-9]\d*,)?SUCCESS=[1-9]\d*", run)
                        for run in runs), f"non-green or incomplete snapshot #{n}")
    print(f"Matched {len(seen)} workflow records on {len(grouped)} heads")


def check_refusals(rows, evidence, extra):
    pair = [i for i, record in enumerate(evidence)
            if record["pr"] == "770" and record["workflow"] == "ci"]
    first, second = pair
    for changed in ({"workflow": "cmake packaging"}, {"head": "0" * 40},
                    {"run_id": evidence[second]["run_id"]}, {"conclusion": "cancelled"},
                    {"status": "in_progress"}, {"event": "push"}, {"attempt": "0"}):
        broken = evidence.copy()
        broken[first] = {**evidence[first], **changed}
        try:
            workflows(rows, broken, extra)
        except ValueError:
            continue
        raise ValueError(f"accepted invalid workflow: {changed}")
    print("Workflow negative controls passed")


def run(date, history, substrate):
    base, owner, scanner_digest, tsv_digest = CUTS[date]
    path = BASE / f"guides/experiments/search-queue-{date}.tsv"
    print(f"{date}: main {base}")
    contents = path.read_text(encoding="utf-8").encode("utf-8")
    require(hashlib.sha256(contents).hexdigest() == tsv_digest, "changed review snapshot")
    with path.open(encoding="utf-8", newline="") as stream:
        raw = list(csv.DictReader(stream, delimiter="\t"))
    rows = {int(row["pr"]): row for row in raw}
    require(len(rows) == len(raw), "duplicate proposal")
    expected = {
        518, 534, 544, 549, 550, 551, 552, 553, 554, 555, 556, 557, 558, 561, 618, 626, 629, 637, 644,
        648, 649, 650, 651, 674, 676, 677, 678, 679, 680, 681, 708, 711, 712, 713, 714, 716, 720, 722,
        723, 724, 725, 726, 727, 728, 731, 733, 734, 736, 737, 738, 739, 740, 741, 742, 743, 746, 747,
        749, 750, 751, 752, 753, 754, 755, 756, 758, 759, 760, 761, 762, 764, 765, 766, 768, 769, 770,
        771, 772, 773, 775, 779, 780, 784, 786, 787, 788, 789, 790, 791, 792, 793, 794, 795, 796, 797,
        798, 800, 802, 803, 805, 806, 807, 808, 809, 810, 811, 812, 813, 814, 815, 816, 817, 818, 819,
        820, 821, 822, 823, 824, 825, 826, 827, 828, 829, 830, 831, 832, 833, 834, 835, 836, 837, 838,
        839, 840, 841, 842
    }
    if date in RUNS:
        expected.update({843, 844})
    if date == "2026-12-16-post831":
        expected.remove(831)
        expected.update({846, 847})
    require(set(rows) == expected, "different queue")
    require((rows[831]["head"] if 831 in rows else base) == owner,
            "inventory checker disagrees with owner")
    for n, row in rows.items():
        require(row["disposition"] in CATEGORIES and row["reason"], f"class #{n}")
        for key in ("current_base", "recorded_base", "head"):
            require(re.fullmatch("[0-9a-f]{40}", row[key]), "bad ref")
        require(row["base"] != "main" or row["current_base"] == base, "wrong base")
        require(row["draft"] in ("true", "false") and int(row["unresolved"]) >= 0, "review")
        if row["disposition"] == "independently promotable component":
            require(int(row["new_markers"]) == 0, f"new production markers #{n}")
            require(not row["extra_ancestors"], f"extra preflight ancestry #{n}")
            require(row["exact_runs"], f"missing workflow evidence #{n}")
    if date in RUNS:
        digest, extra = RUNS[date]
        runs_path = path.with_name(f"search-runs-{date}.tsv")
        raw_runs = runs_path.read_text(encoding="utf-8").encode("utf-8")
        require(hashlib.sha256(raw_runs).hexdigest() == digest, "changed workflow sample")
        with runs_path.open(encoding="utf-8", newline="") as stream:
            evidence = list(csv.DictReader(stream, delimiter="\t"))
        workflows(rows, evidence, extra)
        check_refusals(rows, evidence, extra)
    if history:
        graph(rows, base)
    if substrate:
        inventory(rows, base, owner, scanner_digest)
    print(Counter(r["disposition"] for r in raw))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--cut", choices=sorted(CUTS), help="only check one snapshot (default: all)")
    cli.add_argument("--history", action="store_true")
    cli.add_argument("--substrate", action="store_true")
    cli.add_argument("--evidence-tree", action="store_true",
                     help="rebuild the 97-path evidence tree in a temporary Git index")
    args = cli.parse_args()
    for selected in ([args.cut] if args.cut else sorted(CUTS)):
        run(selected, args.history, args.substrate)
    if args.evidence_tree:
        evidence_tree()
