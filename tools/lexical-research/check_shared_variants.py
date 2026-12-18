"""Verify the frozen prepared-screen records before/after extracting private BM25 math."""
import argparse
import json
import math
from pathlib import Path

from check_classic_idf_delta import REFERENCE, fingerprint
from compare_selected_lexical import require, sha
from profile_selected_baseline import DIGEST

# MSVC 19.44 Release, f28b81ce; capacity and scratch differ from MinGW.
MSVC = {
    "tech": "b3411f27e4669cb3188008b9891318d7f80dfd1de2317cceb5126a894d4be009",
    "cran": "9c50c5724d4dc990aef91dbd01bf968fc8251a219aac65a071b99e16690bcf1e",
    "arg": "5f972199575162b931348183159d869e8cc064657ea51523e57f79a2454895b2"
}
RECEIPT = Path(__file__).resolve().parents[2] / "guides/experiments/selected-walker-profile.receipt.json"
# Fixed independently by the previous IDF-only transfer (not the run under test).
# Keep the historical default strict: no auto-detection or mixed revisions.
CORRECTED = (
    {**REFERENCE, "cran": "62ccf19d5c59ddb5f1c6983b733be6b01175143033ef961d26b643b30fd06969",
     "arg": "b698685a826fc4603339592a7bd0070722b4aca8569af884be823efc3a0148cf"},
    {**MSVC, "cran": "f5d70a5844a5972e8aa1ff680929de303123ec08e9df2dedb597e71bb2e48d9f",
     "arg": "8108f9be833af838efa3422f26aa12711a3f3dd3860a956cdcef0915f99bcdcd"},
)


def audit(inputs, gnu, msvc, name, *, corrected=False):
    require(sha(inputs / f"{name}.input") == DIGEST[name], "input drift")
    tokens = json.loads(RECEIPT.read_bytes())["walks"][name]["tokens"]
    records = []
    references = CORRECTED if corrected else (REFERENCE, MSVC)
    for root, pins in zip((gnu, msvc), references, strict=True):
        path = root / f"{name}.rows"
        require(sha(path.with_suffix(".words")) == tokens, "token drift")
        require(fingerprint(path) == pins[name], "non-clock drift")
        records.append([row.split() for row in path.read_text().splitlines()])
    hits = differences = 0
    for a, b in zip(*records, strict=True):
        for row in (a, b):
            require(all(math.isfinite(float(row[i])) and float(row[i]) >= 0
                        for i in (7, 10, 13, 16)), "invalid clock")
        require(a[:7] == b[:7] and a[19:] == b[19:], "score, order or visit drift")
        hits += len(a) - 19
        differences += any(a[i] != b[i] for i in (8, 9, 11, 12, 14, 15, 17, 18))
    return dict(rows=len(records[0]), hits=hits, allocation_differences=differences)


def controls(inputs, gnu, msvc, *, corrected=False):
    from unittest.mock import patch

    read = Path.read_text
    for root in (gnu, msvc):
        path = root / "tech.rows"
        for col in (3, 5, 8, 18, 19, 7):
            lines = read(path).splitlines()
            row = lines[0].split()
            row[col] = "nan" if col == 7 else row[col] + "1"
            lines[0] = " ".join(row)
            with patch.object(Path, "read_text", lambda p: "\n".join(lines) if p == path else read(p)):
                try:
                    audit(inputs, gnu, msvc, "tech", corrected=corrected)
                except ValueError as exc:
                    require(str(exc) == ("invalid clock" if col == 7 else "non-clock drift"), "wrong refusal")
                    continue
                raise ValueError(f"accepted column {col}")
    # Technical scores coincide, so use Cranfield to detect a wrong arithmetic profile.
    try:
        audit(inputs, gnu, msvc, "cran", corrected=not corrected)
    except ValueError as exc:
        require(str(exc) == "non-clock drift", "wrong profile refusal")
    else:
        raise ValueError("accepted wrong Classic reference")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--self-test", action="store_true")
    cli.add_argument("--idf-790", action="store_true", help="require the corrected Classic reference")
    for key in ("inputs", "gnu", "msvc"):
        cli.add_argument(key, type=Path)
    args = cli.parse_args()
    roots = args.inputs, args.gnu, args.msvc
    result = {name: audit(*roots, name, corrected=args.idf_790) for name in REFERENCE}
    if args.self_test:
        controls(*roots, corrected=args.idf_790)
    print(json.dumps(result, indent=2))
