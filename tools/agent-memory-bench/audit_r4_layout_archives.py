"""Read local artifact names and manifest hashes without restoring payloads."""
from collections import Counter
import argparse
from hashlib import sha256
import io
import json
import stat
from pathlib import Path
import re
import tarfile
import zipfile


TARGET = "95886a3b62eb0c2fc9182b721e94a252097395edc34d7604f7d11872bb5c039c"
MEMBERS = {"occupied.u32le", "address-offsets.u32le", "address-counts.u32le",
           "physical-to-document.i32le", "document-to-physical.u32le"}
MAX_MANIFEST = 32 << 20
MATCH = re.compile(
    r"model-raw-euclidean-16bit-202608270[123]|document[-_]addresses|"
    r"width[-_]?16|physical[-_]to[-_]document|(?:^|/)assignments?\.npy$|"
    r"(?:neuroute|/r4[-_/]|202608270[123]).*(?:assignment|median|threshold).*\."
    r"(?:npy|npz|u32le|bin|f32le|f32|u32)$", re.I)


def audit(root):
    counts, matches, hits, archives = Counter(), [], [], []
    skipped = []

    def inspect(name, size, read):
        base = name.replace("\\", "/").split("/")[-1].lower()
        if base in MEMBERS or MATCH.search(name):
            matches.append(name)
        if base.endswith(".json") and ("manifest" in base or "layout" in base):
            if size > MAX_MANIFEST:
                skipped.append(name)
                return
            data = read()
            if len(data) != size:
                raise ValueError(f"incomplete read: {name}")
            counts["manifests"] += 1
            if sha256(data).hexdigest() == TARGET:
                hits.append(name)
            elif TARGET.encode() in data:
                counts["references_not_manifest"] += 1

    def walk_zip(name, source, depth=0):
        with zipfile.ZipFile(source) as archive:
            manifest = []
            for item in archive.infolist():
                if item.is_dir():
                    continue
                key = f"{name}/{item.filename}"
                manifest.append((item.filename, item.file_size, item.CRC))
                counts["archived_members"] += 1
                inspect(key, item.file_size, lambda: archive.read(item))
                if key.lower().endswith((".npz", ".zip")):
                    if depth == 2 or item.file_size > 128 << 20:
                        skipped.append(key)
                    else:
                        counts["nested"] += 1
                        walk_zip(key, io.BytesIO(archive.read(item)), depth + 1)
                elif key.lower().endswith((".tar.gz", ".tgz", ".7z", ".tar")):
                    skipped.append(key)
        archives.append((name, manifest))

    def local_files(folder):
        for entry in sorted(folder.iterdir()):
            if (entry.is_symlink() or
                    getattr(entry.lstat(), "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
                skipped.append(entry.relative_to(root).as_posix())
            elif entry.is_dir():
                yield from local_files(entry)
            else:
                yield entry

    for path in local_files(root):
        if path.is_symlink() or not path.is_file():
            continue
        name = path.relative_to(root).as_posix()
        suffix = path.suffix.lower()
        inspect(name, path.stat().st_size, path.read_bytes)
        if suffix in (".zip", ".npz"):
            walk_zip(name, path)
            counts[suffix] += 1
        elif name.lower().endswith((".tar.gz", ".tgz", ".tar")):
            with tarfile.open(path, "r:*") as archive:
                manifest = []
                for item in archive:
                    if not item.isfile():
                        continue
                    key = f"{name}/{item.name}"
                    manifest.append((item.name, item.size))
                    counts["archived_members"] += 1
                    inspect(key, item.size, lambda: archive.extractfile(item).read())
                    if key.lower().endswith((".npz", ".zip", ".tar.gz", ".tgz", ".7z", ".tar")):
                        skipped.append(key)
            counts["tar"] += 1
            archives.append((name, manifest))
        elif suffix in (".7z", ".rar", ".zst"):
            skipped.append(name)
    return {"target": TARGET, "exact_manifest": hits, "names_to_review": sorted(matches),
            "counts": counts, "skipped": skipped, "index_sha256": sha256(
                json.dumps(archives, separators=(",", ":")).encode()).hexdigest()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifacts", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    result = audit(args.artifacts.resolve(strict=True))
    if not sum(result["counts"].get(x, 0) for x in (".npz", ".zip", "tar")):
        raise SystemExit("empty inventory")
    if args.out:
        with args.out.open("x", encoding="utf-8") as file:
            json.dump(result, file, sort_keys=True, indent=2)
    print(result["counts"], len(result["names_to_review"]), len(result["skipped"]), result["exact_manifest"])
