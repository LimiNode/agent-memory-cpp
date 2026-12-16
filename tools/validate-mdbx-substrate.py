#!/usr/bin/env python3
"""Ratchet direct MDBX production dependencies; audit pinned trees without checking them out."""

import argparse
import collections
import hashlib
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
DEBT = "guides/audits/mdbx-substrate/temporary-native.tsv"
HEADER = "file\tsymbol\tstatement_sha256\toccurrences"
LEX = re.compile(
    r'//[^\n]*|/\*.*?\*/|R"([^()\\\s]{0,16})\(.*?\)\1"|'
    r'"(?:\\.|[^"\\])*"|(?<![A-Za-z0-9_])\'(?:\\.|[^\'\\])*\'',
    re.S,
)
NATIVE = re.compile(
    r"\b(?:mdbx_(?!containers\b|detail\b)\w+|MDBX_\w+)\b"
    r"|(?:\.|->)\s*(?:env_handle|handle)\s*(?=\()"
)
INCLUDE = re.compile(r'^\s*#\s*(?:include|import)\s*[<"](?:[^>"\n]*/)?(mdbx\.h(?:\+\+)?)[>"]', re.M)
MANAGED = re.compile(r"\bmdbxc\s*::\s*(\w+)")


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)


def scan(source):
    # Translation phase 2 precedes comment handling. Recognize direct header
    # includes before removing quoted strings, but never inside a comment.
    code = re.sub(r"\\\r?\n", "", source)
    entries = collections.Counter()

    def remove(match):
        if match[0].startswith('"') and re.search(
                r"#\s*(?:include|import)\s*$", code[code.rfind("\n", 0, match.start()) + 1:match.start()]):
            return match[0]
        return " " + "\n" * match[0].count("\n")

    code = LEX.sub(remove, code)
    for name in INCLUDE.findall(code):
        entries[(name, hashlib.sha256(name.encode()).hexdigest())] += 1
    code = re.sub(r"\s*##\s*", "", code)
    for statement in re.split(r"[;{}]", code):
        names = NATIVE.findall(statement)
        if names:
            fingerprint = hashlib.sha256("".join(statement.split()).encode()).hexdigest()
            for name in names:
                entries[(name.strip().lstrip(".->").strip(), fingerprint)] += 1
    return entries, set(MANAGED.findall(code))


def inventory(sources):
    return collections.Counter({
        (path, name, stamp): n for path, (entries, _) in sources.items()
        for (name, stamp), n in entries.items()
    })


def manifest(counter):
    return "\n".join([HEADER] + [
        f"{path}\t{name}\t{stamp}\t{counter[path, name, stamp]}"
        for path, name, stamp in sorted(counter)
    ]) + "\n"


def sources_at(ref, folders, cache):
    listing = git("ls-tree", "-r", "-z", ref, "--", *folders)
    paths = {}
    for row in listing.split(b"\0"):
        if not row:
            continue
        meta, name = row.split(b"\t", 1)
        mode, kind, oid = meta.split()
        path = name.decode()
        if kind != b"blob" or mode == b"120000":
            raise ValueError(f"{path}: production/source tree entry is not a regular blob")
        if path.startswith("src/") or Path(path).suffix.lower() in (
                ".c", ".h", ".cc", ".cpp", ".hpp", ".hxx", ".cxx", ".ipp", ".inl", ".inc"):
            paths[path] = oid
    missing = sorted(set(paths.values()) - cache.keys())
    if missing:
        raw = subprocess.check_output(["git", "cat-file", "--batch"], cwd=ROOT,
                                      input=b"\n".join(missing) + b"\n")
        start = 0
        for oid in missing:
            end = raw.index(b"\n", start)
            actual, kind, size = raw[start:end].split()
            if actual != oid or kind != b"blob":
                raise ValueError("unexpected git batch response")
            start = end + 1
            cache[oid] = scan(raw[start:start + int(size)].decode("utf-8-sig"))
            start += int(size) + 1
    return {path: cache[oid] for path, oid in paths.items()}


def summary(files, managed=False):
    rows = []
    for path, (entries, names) in sorted(files.items()):
        if managed:
            values = ",".join(sorted(names))
        else:
            counts = collections.Counter()
            for (name, _), n in entries.items():
                counts[name] += n
            values = ",".join(f"{key}:{counts[key]}" for key in sorted(counts))
        if values:
            rows.append((path, values))
    return tuple(rows)


def audit(cuts):
    """Deduplicate identical API footprints; keep exact commits and paths for each cut."""
    cache, profiles, layouts = {}, {}, {}
    print("kind\tid\torigin\tvalues")
    for line in cuts.splitlines():
        if line.startswith("kind\t") or line.startswith(("profile\t", "file\t")):
            continue
        if line.startswith("cut\t"):
            _, label, ref, _ = line.split("\t")
        else:
            label, ref = line.split()
        if not re.fullmatch(r"[a-f0-9]{40}", ref):
            raise ValueError(f"{label}: use an immutable commit")
        files = sources_at(ref, ["src", "tests", "tools", "benchmarks", "examples"], cache)
        prod = {p: v for p, v in files.items() if p.startswith("src/")}
        controls = {p: v for p, v in files.items() if not p.startswith("src/")}
        ids = []
        for kind, rows in (("P", summary(prod)), ("M", summary(prod, True)), ("T", summary(controls))):
            digest = hashlib.sha256(repr(rows).encode()).hexdigest()[:16]
            key = kind + digest
            if profiles.setdefault(key, rows) != rows:
                raise ValueError("profile ID collision")
            ids.append(key)
        print("\t".join(["cut", label, ref, ",".join(ids)]))
    for key, rows in sorted(profiles.items()):
        members = []
        for path, symbols in rows:
            row_id = key[0] + hashlib.sha256(f"{path}\t{symbols}".encode()).hexdigest()[:16]
            if layouts.setdefault(row_id, (path, symbols)) != (path, symbols):
                raise ValueError("file profile ID collision")
            members.append(row_id)
        print(f"profile\t{key}\t{len(rows)}\t{','.join(members) or '-'}")
    for row_id, (path, symbols) in sorted(layouts.items()):
        print(f"file\t{row_id}\t{path}\t{symbols}")


def declared_inventory(tree, run=git):
    if tree is None:
        return (ROOT / DEBT).read_text(encoding="utf-8")
    entry = run("ls-tree", tree, "--", DEBT)
    if not entry:
        raise ValueError(f"{tree} has no {DEBT}; use --inventory for a pre-gate tree")
    mode, kind, oid = entry.split(b"\t", 1)[0].split()
    if kind != b"blob" or mode == b"120000":
        raise ValueError(f"{tree}:{DEBT} is not a regular blob")
    return run("cat-file", "blob", oid.decode()).decode("utf-8")


def check(counter, declared, base):
    if declared != manifest(counter):
        raise ValueError("stale or new production MDBX sites; compare --inventory with " + DEBT)
    if base:
        previous = collections.Counter()
        for line in base.splitlines()[1:]:
            path, name, stamp, count = line.split("\t")
            previous[path, name, stamp] = int(count)
        if counter - previous:
            raise ValueError("production MDBX debt may only shrink; extend mdbx-containers upstream")


def self_test():
    def require(value):
        if not value:
            raise ValueError("MDBX substrate self-test failed")

    def sample(body):
        return inventory({"src/sample.cpp": scan(body)})

    require(not sample('/* mdbx_del */ // mdbx_get\n"mdbx_put" R"xx(mdbx_get)xx"'))
    require(not sample('#include <mdbx_containers/KeyValueTable.hpp>\nmdbxc::KeyValueTable<A,B> kv;'))
    require(not sample('#include "infrastructure/mdbx.hpp"'))
    for code in ('mdbx_put (t,k,v);', 'auto fn = &::mdbx_get;', 'MDBX_val v;',
                 '#include "mdbx.h"', '#include <mdbx.h++>', "x->env_handle()",
                 't. /* gap */ handle ();', 'mdbx_ ## del', 'mdbx_\\\nget()'):
        require(bool(sample(code)))
    old = sample("mdbx_get(t,a); mdbx_get(t,b);")
    check(old, manifest(old), manifest(old))
    reduced = sample("mdbx_get(t,a);")
    check(reduced, manifest(reduced), manifest(old))
    # A pinned cut must not inherit the checkout's (possibly different) ledger.
    pinned = {
        ("ls-tree", "cut", "--", DEBT): b"100644 blob stored\t" + DEBT.encode(),
        ("cat-file", "blob", "stored"): manifest(reduced).encode(),
        ("ls-tree", "legacy", "--", DEBT): b"",
        ("ls-tree", "link", "--", DEBT): b"120000 blob stored\t" + DEBT.encode(),
    }

    def read(*args):
        return pinned[args]

    check(reduced, declared_inventory("cut", read), manifest(old))
    for ref in ("legacy", "link"):
        try:
            declared_inventory(ref, read)
        except ValueError:
            continue
        raise ValueError("pinned audit accepted a missing or non-file inventory")
    for changed in ("mdbx_put(t,a);", "mdbx_get(t,c);", "mdbx_get(t,a); mdbx_get(t,a);"):
        try:
            check(sample(changed), manifest(sample(changed)), manifest(old))
        except ValueError:
            continue
        raise ValueError("ratchet accepted changed sites")
    print("MDBX substrate negative controls passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--self-test", action="store_true")
    mode.add_argument("--release", action="store_true", help="reject all remaining production debt")
    mode.add_argument("--audit", type=Path, help="file of LABEL COMMIT lines")
    mode.add_argument("--inventory", action="store_true", help="print exact sites to stdout")
    parser.add_argument("--base", help="compare against a PR base even if the inventory was edited")
    parser.add_argument("--tree", help="read both sources and inventory from one Git tree")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if args.audit:
        return audit(args.audit.read_text(encoding="utf-8-sig"))
    tree = None
    if args.tree is not None:
        tree = git("rev-parse", "--verify", "--end-of-options", args.tree + "^{tree}").decode().strip()
        files = sources_at(tree, ["src"], {})
    else:
        files = {}
        for path in (ROOT / "src").rglob("*"):
            if path.is_symlink():
                raise ValueError(f"{path}: symlinks are not production sources")
            if path.is_file():
                files[path.relative_to(ROOT).as_posix()] = scan(path.read_text(encoding="utf-8-sig"))
    actual = inventory(files)
    if args.inventory:
        sys.stdout.write(manifest(actual))
        return
    before = None
    if args.base and not re.fullmatch("0+", args.base):
        if not re.fullmatch("[a-f0-9]{40}", args.base):
            raise ValueError("expected base commit SHA")
        if git("ls-tree", args.base, "--", DEBT):
            before = git("show", f"{args.base}:{DEBT}").decode()
    check(actual, declared_inventory(tree), before)
    if args.release and actual:
        raise ValueError(f"release blocked by {sum(actual.values())} native MDBX tokens")
    print(f"Production MDBX debt: {sum(actual.values())} tokens in "
          f"{len({key[0] for key in actual})} files; release requires zero")


if __name__ == "__main__":
    try:
        main()
    except ValueError as exc:
        sys.exit(str(exc))
