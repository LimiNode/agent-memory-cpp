"""Exercise native TAAT/DAAT and reject corrupted rows without SciPy or external corpora."""
import json
from pathlib import Path
import sys
import tempfile
from unittest.mock import patch

from compare_selected_lexical import compare_run, golden, manually_judged, ranks, require


def rejected(function, message):
    try:
        function()
    except ValueError as exc:
        require(message in str(exc), f"unexpected refusal: {exc}")
        return
    raise AssertionError(f"accepted mutation: {message}")


def test_native(work, binary):
    require(golden(work, binary) == 44, "incomplete oracle")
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
    original = {"binary": "old", "runner": "original", "collections": {"tech": {"n": 8}}}
    with patch.object(Path, "read_bytes", return_value=json.dumps(original).encode()):
        for key in ("binary", "collections"):
            rejected(lambda: compare_run({**original, key: "changed"}, Path("in-memory")), "mismatch: " + key)
    print("44 oracle comparisons, 4 manual policies and 12 negative controls passed")
