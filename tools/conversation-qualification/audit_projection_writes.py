#!/usr/bin/env python3
"""Compare all canonical key/value bytes in paired write arms outside timers."""
import argparse
import json
from pathlib import Path

from run_current_screen import invoke, sha256, write_new


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--screen", type=Path, required=True)
    parser.add_argument("--source-db", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    source_hash = sha256(args.source_db)
    source = invoke(args.exe, [args.source_db], args.output / "source.json")["result"]
    result = {"source": source, "executable_sha256": sha256(args.exe), "pairs": {}}
    for interval in (128, 1024, 0):
        directory = args.screen / f"candidate-{interval}"
        prepared = invoke(args.exe, [directory / "fixture.mdbx"],
                          args.output / f"prepared-{interval}.json")["result"]
        if prepared != source:
            raise RuntimeError("experimental preparation changed canonical rows/live pages")
        arms = []
        for publish in (0, 1):
            database = directory / f"write-publish{publish}.mdbx"
            before = sha256(database)
            arms.append(invoke(args.exe, [database], args.output / f"write-{interval}-{publish}.json")["result"])
            if sha256(database) != before:
                raise RuntimeError("read-only fingerprint changed database bytes")
        if any(arms[0][field] != arms[1][field] for field in
               ("canonical_rows", "canonical_raw_bytes", "fingerprint_sha256")):
            raise RuntimeError("paired write/correction arms differ in canonical key/value bytes")
        result["pairs"][str(interval)] = {"canonical_bytes_identical": True, "arms": arms}
    if sha256(args.source_db) != source_hash:
        raise RuntimeError("fingerprint changed source database")
    result["source_database_sha256"] = source_hash
    write_new(args.output / "summary.json", result)
    print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
