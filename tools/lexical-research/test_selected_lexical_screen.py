"""Exercise native TAAT/DAAT and reject corrupted rows without SciPy or external corpora."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
from unittest.mock import patch

from compare_selected_lexical import compare_run, golden, manually_judged, ranks, require
from check_selected_walker_order import order


def rejected(function, message):
    try:
        function()
    except ValueError as exc:
        require(message in str(exc), f"unexpected refusal: {exc}")
        return
    raise AssertionError(f"accepted mutation: {message}")


def test_native(work, binary):
    require(golden(work, binary) == 44, "incomplete oracle")
    log = work / "chunk_level.log"
    require(len(order(log, 6)) == 6, "incomplete order trace")
    with patch.object(Path, "read_text", return_value="\n".join(f"order {i} TDTD" for i in range(6))):
        rejected(lambda: order(log, 6), "incorrect walker order")
    manual = manually_judged(work, binary)
    require(manual == manually_judged(work, binary, verify=True), "manual replay differs")

    # Preserve shape and numeric order. Counting rows or testing traversal
    # agreement alone must not accept a wrong rank or a wrong contribution.
    real_reader = Path.read_text
    for field, reason in ((0, "oracle order"), (1, "oracle score")):
        def mutate(path, *args, **kwargs):
            rows = real_reader(path, *args, **kwargs).splitlines()
            if path.name == "chunk_level.rows":
                columns = rows[0].split()
                hit, score = columns[6].split(":")
                columns[6] = "3:" + score if not field else hit + ":1.25"
                rows[0] = " ".join(columns)
            return "\n".join(rows)
        with patch.object(Path, "read_text", mutate):
            rejected(lambda: golden(work, binary, verify=True), reason)


def test_rows():
    good = "0 0 1 1 2 3 1:2 2:2"
    other = ["0 " + str(i) + " 1 1 0 0" for i in range(1, 4)]

    def check(row):
        with patch.object(Path, "read_text", return_value="\n".join([row, *other])):
            ranks(Path("in-memory"), 3, 1)
    check(good)
    for row, reason in (
        (good + "\n" + good, "repeated row"),
        (good.replace("1:2 2:2", "2:2 1:2"), "numeric order"),
        (good.replace("2:2", "1:2"), "missing hits"),
        (good.replace("2:2", "4:2"), "invalid hit"),
        (good.replace("2:2", "2:nan"), "invalid hit"),
        (good.replace("2:2", "2:0"), "invalid hit"),
        (good.replace("2 3 ", "2 -1 "), "invalid accounting"),
        (good.replace(" 2:2", ""), "missing hits"),
    ):
        rejected(lambda: check(row), reason)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
        test_native(Path(temp), Path(sys.argv[1]).resolve())
    test_rows()
    original = {"scope": "internal", "binary": "old", "reader": "parser", "runner": "a" * 64,
                "controls": 44, "collections": {"tech": {"n": 8}}, "manual": {"hits": 1}}
    data = json.dumps(original).encode()
    digest = hashlib.sha256(data).hexdigest()
    path = Path("in-memory")
    with patch.object(Path, "read_bytes", return_value=data):
        for key in original:
            rejected(lambda: compare_run({**original, key: "changed"}, path), "mismatch: " + key)
        rejected(lambda: compare_run({**original, "manual": {"hits": True}}, path), "mismatch: manual")
        incomplete = original.copy()
        del incomplete["manual"]
        rejected(lambda: compare_run(incomplete, path), "receipt fields")
        newer = {**original, "runner": "b" * 64}
        rejected(lambda: compare_run(newer, path, "c" * 64), "digest")
        compare_run(newer, path, digest)
        require(newer["verified_against"] == digest and newer["producer_runner"] == original["runner"],
                "pinned cross-version replay")
    for suffix, reason in ((b', "controls": 44}', "duplicate key"),
                           (b', "x": 1}', "receipt fields"), (b', "verified_against": null}', "receipt fields")):
        with patch.object(Path, "read_bytes", return_value=data[:-1] + suffix):
            rejected(lambda: compare_run(original.copy(), path), reason)
    print("44 oracle comparisons, 4 manual policies and 24 negative controls passed")
