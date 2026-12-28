"""Direct Windows read control for fixed resident routes. No OS cache flush."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import importlib.util
import json
from pathlib import Path

import numpy as np


PAGE = 4096
HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("grid", HERE / "measure-neuroute-frontier.py")
grid = importlib.util.module_from_spec(spec)
spec.loader.exec_module(grid)
require = grid.require


def issue(path, requests):
    """Time one synchronous, page-aligned read per distinct page in a window."""
    kernel = c.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, c.c_void_p, w.DWORD, w.DWORD, w.HANDLE]
    kernel.CreateFileW.restype = w.HANDLE
    kernel.SetFilePointerEx.argtypes = [w.HANDLE, c.c_longlong, c.c_void_p, w.DWORD]
    kernel.ReadFile.argtypes = [w.HANDLE, c.c_void_p, w.DWORD, c.POINTER(w.DWORD), c.c_void_p]
    kernel.CloseHandle.argtypes = [w.HANDLE]
    # GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING
    handle = kernel.CreateFileW(str(path), 0x80000000, 1, None, 3, 0x20000000, None)
    if handle == w.HANDLE(-1).value:
        raise c.WinError(c.get_last_error())
    buf = c.create_string_buffer(2 * PAGE)
    aligned = (c.addressof(buf)+PAGE-1) & -PAGE
    size = path.stat().st_size
    actual = w.DWORD()
    try:
        for key, pages in requests:
            chunks = {}
            start = grid.tick()
            for page in pages:
                offset = int(page)*PAGE
                require(0 <= offset < size and page not in chunks, "duplicate or invalid page")
                if not kernel.SetFilePointerEx(handle, offset, None, 0) or not kernel.ReadFile(
                        handle, aligned, PAGE, c.byref(actual), None):
                    raise c.WinError(c.get_last_error())
                require(actual.value == min(PAGE, size-offset), "short direct read")
                chunks[page] = c.string_at(aligned, actual.value)
            yield key, chunks, grid.elapsed(start)
    finally:
        kernel.CloseHandle(handle)


def spans(ids, width):
    require(0 < width <= PAGE, "unsupported row size")
    starts = np.asarray(ids, dtype=np.int64)*width
    return np.unique(np.r_[starts//PAGE, (starts+width-1)//PAGE])


def prefix(ids, width, budget):
    chosen = set()
    for i, index in enumerate(ids):
        new = {int(index)*width//PAGE, ((int(index)+1)*width-1)//PAGE}
        if len(chosen | new) > budget:
            return ids[:i], sorted(chosen)
        chosen.update(new)
    return ids, sorted(chosen)


def direct(args):
    data, held = grid.live.dataset_and_split(args.artifacts / "legacy-tmp/native-ann-confirmation-v1")
    path = args.artifacts / "legacy-tmp/native-ann-confirmation-v1/de-1m/e5/evaluation-document-vectors.f32"
    approved = grid.read(args.run / "verified.json")
    with np.load(grid.live.verified(args.run / "candidates.npz", approved["candidates"])) as z:
        teachers = z["teachers"]
    require(grid.live.k8.digest(teachers) == grid.read(args.out / "frontier.json")["teacher_sha256"],
            "wrong exact reference")
    queries = data["queries"][held]
    windows = list(range(152))
    arms = {}
    with grid.threadpool_limits(1):
        for name, (tables, orders, _, _, _) in grid.routes(args, queries):
            if name not in ("ivf2048", "bank8", "nested8", "nested16", "ff16-A8192", "ff32-A8192"):
                continue
            arms[name] = {i: grid.fusion.fuse(tables, [s[i] for s in orders], 2048)[0] for i in windows}
    requests, data_ids = [], {}
    for j, i in enumerate(windows):
        names = list(arms)
        for name in names[j % len(names):] + names[:j % len(names)]:
            ids, pages = prefix(arms[name][i], 1536, 1024)
            require(1023 <= len(pages) <= 1024, "incomplete I/O window")
            key = i, name
            requests.append((key, pages))
            data_ids[key] = ids
    results = []
    with grid.threadpool_limits(1):
        for (i, name), chunks, times in issue(path, requests):
            ids = data_ids[i, name]
            payload = gather(chunks, ids, 1536)
            docs = np.frombuffer(payload, dtype="<f4").reshape(-1, 384)
            require(payload == data["documents"][ids].tobytes(), "direct read content mismatch")
            top = ids[grid.ranked(docs @ queries[i], data["document_ids"][ids], 10)]
            results.append({"name": name, "i": i, "rows": len(ids), "pages": len(chunks),
                            "bytes": sum(map(len, chunks.values())), "wall_cpu_ms": times,
                            "hits": len(np.intersect1d(top, teachers[i])),
                            "quality": grid.quality(data, held[i], top).tolist()})
    return {"scope": "resident route; 1024-page cap on final flat FP32 reads only",
            "source": grid.sha(Path(__file__)), "corpus": data["document_vectors_sha256"],
            "candidates": approved["candidates"], "windows": results}


def gather(chunks, ids, width):
    require(0 < width <= PAGE, "unsupported row size")
    result = bytearray()
    for i in ids:
        page, start = divmod(int(i)*width, PAGE)
        result.extend(chunks[page][start:start+width])
        if start+width > PAGE:
            result.extend(chunks[page+1][:start+width-PAGE])
    require(len(result) == len(ids)*width, "partial selected rows")
    return bytes(result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("artifacts", "run", "out", "receipt"):
        parser.add_argument("--"+name, type=Path, required=True)
    parsed = parser.parse_args()
    require(not parsed.receipt.exists(), "use a fresh receipt path")
    report = direct(parsed)
    with parsed.receipt.open("x") as f:
        json.dump(report, f, allow_nan=False, indent=2)
