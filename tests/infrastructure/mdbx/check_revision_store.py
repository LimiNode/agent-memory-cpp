"""Supply a fresh path. Test actions and all product reads are native C++17."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def main():
    with tempfile.TemporaryDirectory(prefix="am-revision-") as tmp:
        subprocess.run([sys.argv[1], str(Path(tmp) / "profiles")], check=True)
        base = Path(tmp) / "original.mdbx"

        def run(path, *modes):
            for mode in modes:
                expected = {"cut-before": 32, "cut-after": 33, "group-no-reply": 34}.get(mode, 0)
                rc = subprocess.run([sys.argv[2], str(path), mode], check=False).returncode
                if rc != expected:
                    raise RuntimeError(f"{mode}: expected {expected}, got {rc}")

        run(base, "create", "cut-before", "check-original")
        grouped = Path(tmp) / "grouped.mdbx"
        shutil.copyfile(base, grouped)
        run(grouped, "group-no-reply", "group-advance", "group-replay", "drop-receipt", "refuse")
        legacy = Path(tmp) / "legacy.mdbx"
        shutil.copyfile(base, legacy)
        run(legacy, "legacy", "check-legacy", "check-after")
        race = Path(tmp) / "race.mdbx"
        shutil.copyfile(base, race)
        run(race, "group-race")
        cascade = Path(tmp) / "cascade.mdbx"
        shutil.copyfile(base, cascade)
        run(cascade, "cascade", "inspect-cascade")
        fork = Path(tmp) / "fork.mdbx"
        shutil.copyfile(base, fork)
        run(fork, "seed-fork", "restore", "fork", "check-fork")
        full = Path(tmp) / "max.mdbx"
        shutil.copyfile(base, full)
        run(full, "max-sequence", "check-max")
        for mode in ("missing", "tag", "trailing", "schema", "two-handles"):
            copy = Path(tmp) / (mode + ".mdbx")
            shutil.copyfile(base, copy)
            run(copy, mode)
            if mode != "two-handles":
                run(copy, "refuse")
        backup = Path(tmp) / "older.mdbx"
        shutil.copyfile(base, backup)
        run(base, "cut-after", "check-after")
        short = Path(tmp) / "short.mdbx"
        shutil.copyfile(base, short)
        run(short, "shorten", "check-short")
        journal = Path(tmp) / "journal.mdbx"
        shutil.copyfile(base, journal)
        run(journal, "journal", "check-journal")
        run(base, "erase", "check-erased")
        run(backup, "restore", "reconcile", "check-restored")
        run(Path(tmp) / "order.mdbx", "wrong-order", "refuse-create")
        run(Path(tmp) / "empty.mdbx", "empty-table", "refuse")
        run(Path(tmp) / "options.mdbx", "open-options", "check-original")
        for mode in ("open-race", "create-race"):
            run(Path(tmp) / (mode + ".mdbx"), mode)
        print("PASS fresh-process revisions, rollback, restore, rights and live rows")


if __name__ == "__main__":
    main()
