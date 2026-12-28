"""On Windows, bypass the system file cache while COPYING a CLOSED disposable fixture.
Retrieval still uses only the managed API. Verify disk counter deltas instead of
assuming this made the destination completely cold.
"""
import argparse
import ctypes
import hashlib
import json
from pathlib import Path
import subprocess

from judge import read, rows, compare
from prepare_nf import require, sha


def fresh_copy(source, path):
    from ctypes import wintypes as w

    require(not path.exists() and source.is_file() and source.name == "data.mdb", "old copy")
    path.parent.mkdir(exist_ok=False)
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    create = kernel.CreateFileW
    create.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, ctypes.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
    create.restype = w.HANDLE
    write = kernel.WriteFile
    write.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD, ctypes.POINTER(w.DWORD), ctypes.c_void_p]
    kernel.CloseHandle.argtypes = [w.HANDLE]
    # CREATE_NEW + GENERIC_WRITE; no buffering and write-through. No volume
    # access. Writes only the newly created copy, never the source.
    handle = create(str(path), 0x40000000, 0, None, 1, 0xA0000080, None)
    if handle == w.HANDLE(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    size = 4 << 20
    buf = ctypes.create_string_buffer(size+4095)
    address = (ctypes.addressof(buf)+4095) & ~4095
    digest = hashlib.sha256()
    try:
        with source.open("rb") as stream:
            while chunk := stream.read(size):
                require(len(chunk)%4096 == 0, "unaligned file")
                digest.update(chunk)
                ctypes.memmove(address, chunk, len(chunk))
                written = w.DWORD()
                if not write(handle, address, len(chunk), ctypes.byref(written), None):
                    raise ctypes.WinError(ctypes.get_last_error())
                require(written.value == len(chunk), "short unbuffered write")
    finally:
        kernel.CloseHandle(handle)
    require(path.stat().st_size == source.stat().st_size, "copy extent")
    return digest.hexdigest()


def run(args):
    build = read(args.build)
    template = build["parameters"]
    require(template["action"] == "build" and args.directory.is_absolute(), "use absolute paths")
    reference = read(args.reference)
    prior = rows(reference)
    require(args.arm in prior and reference["population"] == build["population"] and
            reference["parameters"]["input"] == template["input"] and
            not reference["parameters"].get("held_queries"), "wrong reference")
    data = args.directory / "data.mdb"
    observed = args.directory.with_suffix(".json")
    require(not observed.exists() and not observed.is_symlink(), "destination present")
    source = Path(template["database"])/"data.mdb"
    require(source.stat().st_size == build["file_bytes"], "source extent")
    copied = fresh_copy(source, data)
    request = dict(template, action="run", database=str(args.directory),
                   suite=reference["parameters"]["suite"],
                   disk=args.disk, only=[args.arm], count=1, warm=0, reps=2, prime=args.prime,
                   readahead=args.readahead, output=str(observed))
    subprocess.run([args.exe, "-"], input=json.dumps(request), text=True, check=True)
    results = read(observed)
    sample = rows(results)
    require(results["parameters"] == request and args.arm in sample, "unverified arm")
    compare(sample, prior)
    print("open, model, pretouch", results["open_us"], results["disk_open_bytes"],
          results["disk_index_bytes"], results["disk_warm_bytes"])
    for batch in results["batches"]:
        print(batch["arm"], batch["pass"], batch["disk_read_bytes"], batch["disk_reads"],
              batch["faults"], batch["samples"][0][4])
    audit = dict(raw=sha(observed), reference=sha(args.reference), build=sha(args.build),
                 copied_from=copied,
                 exe=sha(args.exe), source=sha(Path(__file__)))
    with observed.with_suffix(".first.json").open("x", encoding="utf-8") as f:
        print(json.dumps(audit, sort_keys=True), file=f)
    print("verified", audit["raw"])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("exe", "build", "reference", "directory"):
        p.add_argument(key, type=Path)
    p.add_argument("disk")
    p.add_argument("arm")
    p.add_argument("prime", type=int)
    p.add_argument("--readahead", action="store_true")
    run(p.parse_args())
