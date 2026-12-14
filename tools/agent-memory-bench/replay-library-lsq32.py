#!/usr/bin/env python3
"""Bounded LSQ32 library/native parity using frozen full-corpus model/row bytes.

Reuses 152 supplied top128 lists; does not repeat the 1M flat scan, training,
quality evaluation, codec bakeoff or production-profile selection.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import platform
import statistics
import struct
import subprocess
from pathlib import Path

EXPECTED = {
    "payload": "04d4a744788e5789ad4e92f3a15122f8b2ce48d3ad82e5744e8c64ccc2645698",
    "thq": "0a0c825720bccef97a0fd1af5c7727671b5e0a79be09b643e0fcb558236e2b70",
    "queries": "abe14a8790bd488fc91b01b4b1d6ab664db1d2f2d69e67147ed8439f54c73191",
    "shortlists": "66b7d21e11be91b6db79a979a905ff8bb23e25c098d0b1d2c84b14a2ec2caa85",
}
NATIVE_SOURCE = "b91543177354a99517e0c1de09bcb69f30ccd490105ad5a620b1382ddf2e162b"
PROFILE = (b"lsq32/native-additive-lut-v1;d384;cosine;thq96;stages32x256;"
           b"row132;fp32le;double-lut;reduce:thq-byte+stage;norm:fp32-final")
TOLERANCE = 1e-10


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def sha256(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def compare(actual: tuple[float, ...], control: tuple[float, ...], ids: list[list[int]]) -> dict:
    require(len(actual) == len(control) == 19456, "score count mismatch")
    maximum_error = 0.0
    for lhs, rhs in zip(actual, control, strict=True):
        require(math.isfinite(lhs) and math.isfinite(rhs), "non-finite score")
        error = abs(lhs - rhs)
        require(error <= TOLERANCE, f"score mismatch: {error}")
        maximum_error = max(maximum_error, error)
    for index, documents in enumerate(ids):
        for narrow in (False, True):
            rankings = []
            for scores in (actual, control):
                values = scores[index * 128:(index + 1) * 128]
                if narrow:
                    values = tuple(struct.unpack("<f", struct.pack("<f", value))[0] for value in values)
                rankings.append(sorted(zip(values, documents, strict=True), key=lambda x: (-x[0], x[1]))[:10])
            require([x[1] for x in rankings[0]] == [x[1] for x in rankings[1]], "top10 mismatch")
    return {"scores_compared": 19456, "maximum_absolute_error": maximum_error,
            "tolerance": TOLERANCE, "double_top10_exact": 152, "fp32_narrowed_top10_exact": 152}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (*EXPECTED, "library", "native", "build_cache", "workspace", "output_dir"):
        parser.add_argument("--" + name.replace("_", "-"), type=Path, required=True)
    args = parser.parse_args()
    require(args.library.resolve() != args.native.resolve() and sha256(args.library) != sha256(args.native),
            "library/native controls must be distinct binaries, not a self-comparison")
    args.output_dir.resolve().relative_to(args.workspace.resolve())
    root = Path(__file__).resolve().parents[2]
    native_source = root / "tools/agent-memory-bench/native-full-corpus-codec-benchmark.cpp"
    require(sha256(native_source) == NATIVE_SOURCE, "frozen native source digest mismatch")
    inputs = {name: sha256(getattr(args, name)) for name in EXPECTED}
    require(inputs == EXPECTED, "frozen input digest mismatch")
    records = [json.loads(line) for line in args.shortlists.read_text(encoding="utf-8").splitlines()]
    require([row["query"] for row in records] == list(range(152)), "shortlist query coverage mismatch")
    ids = [row["thq4_top128_ids"] for row in records]
    require(all(len(row) == len(set(row)) == 128 and all(0 <= doc < 1_000_000 for doc in row)
                for row in ids), "invalid supplied IDs")
    payload = args.payload.read_bytes()
    require(payload[:7] == b"AMLSQ01" and struct.unpack_from("<III", payload, 8) == (32, 384, 1_000_000),
            "full-corpus LSQ32 payload shape mismatch")
    count = 1_000_000
    codes = 20 + count * 4
    books = codes + count * 32
    centers = books + 12582912
    norms = centers + 6144
    require(len(payload) == norms + count * 4, "payload length mismatch")
    require(all(value[0] == index for index, value in enumerate(
        struct.iter_unpack("<i", memoryview(payload)[20:codes]))), "payload IDs not row-aligned")
    query_bytes = args.queries.read_bytes()
    require(len(query_bytes) >= 152 * 1536, "truncated queries")
    model_identity = hashlib.sha256(PROFILE + payload[centers:norms] + payload[books:centers]).hexdigest()
    fixture = bytearray(b"AMLSRP1\0" + struct.pack("<II", 152, 128))
    fixture.extend(payload[centers:norms])
    fixture.extend(payload[books:centers])
    row_digest = hashlib.sha256()
    with args.thq.open("rb") as thq:
        for index, documents in enumerate(ids):
            fixture.extend(query_bytes[index * 1536:(index + 1) * 1536])
            for doc in documents:
                thq.seek(doc * 96)
                base = thq.read(96)
                require(len(base) == 96, "truncated THQ row")
                row = base + payload[codes + doc * 32:codes + (doc + 1) * 32] + payload[norms + doc * 4:norms + (doc + 1) * 4]
                fixture.extend(row)
                row_digest.update(struct.pack("<II", index, doc) + row)
    args.workspace.mkdir(parents=True, exist_ok=True)
    fixture_path = args.workspace / "replay-input.bin"
    if fixture_path.exists():
        require(sha256(fixture_path) == hashlib.sha256(fixture).hexdigest(), "existing replay input differs")
    else:
        with fixture_path.open("xb") as stream:
            stream.write(fixture)
    args.output_dir.mkdir(parents=True, exist_ok=True)
    runs = {}
    for name in ("library", "native"):
        executable = getattr(args, name)
        output = args.output_dir / (name + ".scores.f64le")
        require(not output.exists(), "use a new run output directory")
        command = [str(executable.resolve()), str(fixture_path.resolve()), str(output.resolve())]
        process = subprocess.run(command, capture_output=True, text=True, check=True)
        (args.output_dir / (name + ".stdout.json")).write_text(process.stdout, encoding="utf-8")
        (args.output_dir / (name + ".stderr.txt")).write_text(process.stderr, encoding="utf-8")
        timing = json.loads(process.stdout)
        require(timing["queries"] == 152 and timing["rows_per_query"] == 128, "runner coverage mismatch")
        if name == "library":
            require(timing["model_identity"] == model_identity, "model/profile binding mismatch")
        raw = output.read_bytes()
        require(len(raw) == 19456 * 8, "output byte count mismatch")
        runs[name] = {"scores": struct.unpack("<19456d", raw), "timing": timing,
                      "binary_sha256": sha256(executable),
                      "invocation": [f"<{name}-executable>", "<workspace>/replay-input.bin",
                                     f"<run>/{name}.scores.f64le"]}
    result = compare(runs["library"]["scores"], runs["native"]["scores"], ids)
    controls = {}
    for name, value in (("score_delta", runs["library"]["scores"][0] + 1e-3), ("score_nan", math.nan)):
        try:
            compare((value, *runs["library"]["scores"][1:]), runs["native"]["scores"], ids)
        except ValueError:
            controls[name] = "REJECTED"
        else:
            raise ValueError(f"mutation accepted: {name}")
    sources = [Path("CMakeLists.txt"), Path("tests/CMakeLists.txt"),
               Path("src/agent_memory/index/PackedLsq32ScorerInternal.hpp"),
               Path("src/agent_memory/index/PackedLsq32ScorerInternal.cpp"),
               Path("src/agent_memory/domain/Sha256.cpp"), Path("tests/index/packed_lsq32_scorer_test.cpp"),
               Path("tests/index/packed_lsq32_replay.cpp"), Path(__file__).resolve().relative_to(root),
               native_source.relative_to(root)]
    receipt = {"status": "EXECUTED_PASS", "scope": "bounded library/native LSQ32 kernel parity",
               "qualified_native_source_sha256_before_main_guard": "402a4cde0c89b8168fe9dc5f98d469245ccaa9b25c1365cce909c170c211208f",
               "result": result, "mutation_controls": controls, "frozen_inputs": inputs,
               "path_notation": "logical placeholders; inputs/builds are admitted by SHA-256, not absolute paths",
               "model_identity": model_identity, "query_id_row_bytes_sha256": row_digest.hexdigest(),
               "fixture_sha256": sha256(fixture_path), "fixture_bytes": fixture_path.stat().st_size,
               "source_sha256": {str(path).replace("\\", "/"): sha256(root / path) for path in sources},
               "build_cache_sha256": sha256(args.build_cache),
               "platform": platform.platform(), "python": platform.python_version(),
               "raw_sha256": {path.name: sha256(path) for path in args.output_dir.iterdir() if path.is_file()},
               "logical_bytes": {"thq": 96, "lsq_codes_and_norm": 36, "row": 132,
                                 "model": 12589056, "query_luts": 262144, "lookups_per_row": 128},
               "runs": {name: {"binary_sha256": run["binary_sha256"], "invocation": run["invocation"],
                                "model_ms": run["timing"]["model_ms"],
                                "timing_ms": {key: {"median": statistics.median(run["timing"][key]),
                                                    "p95_nearest_rank": sorted(run["timing"][key])[144]}
                                              for key in ("prepare_ms", "score_ms")}} for name, run in runs.items()},
               "timing_scope": "single warm-buffer pass, 152 exposed-query samples; no stable tail or speedup claim",
               "not_checked": ["full 1M scan", "routing", "fresh qrels", "MDBX", "row authentication",
                               "reopen/update/stale/crash/migration", "product path", "production default"]}
    (args.output_dir / "receipt.json").write_text(json.dumps(receipt, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
