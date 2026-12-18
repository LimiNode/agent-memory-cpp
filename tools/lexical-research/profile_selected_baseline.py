"""Paired MinGW profiling of the pinned selected walkers, without editing src/."""
import argparse
import hashlib
import json
from pathlib import Path
import statistics
import subprocess as sp

BASE = "14d24a805b2c808a55f4dc93d67b37a49b8788cf"
DIGEST = {
    "tech": "3f4a6d41164e4c6fc178a91ef55f9a6586a76b39b23dc45d88ad09014c64d5e6",
    "arg": "ec440b2e9aa6de52c4d2a04732c53b5763676ffb149690b13aba4ed6ae64f974",
    "cran": "cd6fbc912791d60490cf13ad21b48883c8a1bb7f773e81052fab114a4545c41c"
}
CATEGORIES = "lookup eligibility revision idf score fields construct sort traversal".split()
PROBE = r"""
#include <chrono>
#include <cstdio>
namespace observation {
using Timer = std::chrono::steady_clock;
long long last, total[9], calls[9];
double floor_ns;
long long now() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Timer::now().time_since_epoch()).count();
}
void mark(int k) {
    auto t = now();
    total[k] += t - last;
    ++calls[k];
    last = t;
}
void begin() {
    for(int k = 0; k < 9; ++k) total[k] = calls[k] = 0;
    last = now();
}
void emit(int q, int p, int d, int terms, int peak) {
    mark(8);
    std::fprintf(stderr, "profile %d %d %d %d %d %.3f", q, p, d, terms, peak, floor_ns);
    for(int k = 0; k < 9; ++k) std::fprintf(stderr, " %lld %lld", total[k], calls[k]);
    std::fprintf(stderr, "\n");
}
void calibrate() {
    begin();
    for(int i = 0; i < 100000; ++i) mark(i%9);
    floor_ns = 0;
    for(auto time : total) floor_ns += static_cast<double>(time) / 100000;
}
}
"""


def pinned(path):
    return sp.check_output(["git", "show", f"{BASE}:{path}"]).decode()


def swap(text, old, new, n=1):
    if text.count(old) != n:
        raise ValueError(f"probe site {old}: found {text.count(old)}")
    return text.replace(old, new)

def instrument():
    reader = pinned("src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.cpp")
    lex = pinned("src/agent_memory/lexical/Lexical.cpp")
    runner = pinned("tools/lexical-research/selected_lexical_screen.cpp")
    # Exclusive, successive markers; code between a return/continue and
    # the next marker is charged to traversal. No production hot-path probes.
    def mark(key):
        return "observation::mark(" + str(CATEGORIES.index(key)) + ");\n"

    def before(text, at, key, n=1):
        return swap(text, at, mark(key) + at, n)

    runner = before(runner, "rows[daat] = daat", "traversal")
    runner = swap(runner, "const auto start = Clock::now();",
                  "observation::begin(); const auto start = Clock::now();")
    runner = swap(runner, "check(rows[daat].completeness",
                  "observation::emit(i, idx, daat, terms.size(), rows[daat].candidates.capacity()); "
                  "check(rows[daat].completeness")
    runner = swap(runner, "Corpus corpus;", "observation::calibrate(); Corpus corpus;")
    lex = before(lex, "const auto count = static_cast<float>(document_count);", "score")
    lex = before(lex, "const auto tf = static_cast<float>(term_frequency);", "idf")
    reader = before(reader, "const double count = static_cast<double>(n);", "score")
    reader = before(reader, "const double k1 = options.k1;", "idf")
    for at, key, count in [
            ("const auto collection = view.collection_stats();", "fields", 2),
            ("const auto token_id = view.find_token_id(token.text);", "traversal", 2),
            ("const auto posting_limit = posting_count", "lookup", 1),
            ("const auto postings = view.postings_prefix(", "traversal", 1),
            ("if(eligible && eligible->find", "traversal", 1),
            ("auto found = accumulated.find", "eligibility", 1),
            ("float contribution = static_cast<float>", "construct", 1),
            ("if(!stats || stats->resource_id", "lookup", 1),
            ("contribution = selected_score(", "revision", 1),
            ("found->second.score += contribution;", "score", 1),
            ("response.candidates.reserve(", "traversal", 1),
            ("std::stable_sort(", "construct", 1),
            ("cursors.push_back(Cursor", "lookup", 1),
            ("const bool eligible = eligible_ids.count", "traversal", 1),
            ("if(eligible && result.scored_units", "eligibility", 1),
            ("float score = 0.0F;\n        for(auto& cursor", "lookup", 1),
            ("if(unit->resource_id != posting", "traversal", 1),
            ("score += selected_score(", "revision", 1),
            ("if(!std::isfinite(score))", "score", 1),
            ("const auto& ref = view.frontier.index_descriptor.ref;\n        response", "traversal", 1),
            ("result.retained_peak =", "construct", 1),
            ("std::sort(response.candidates", "traversal", 1)]:
        reader = before(reader, at, key, count)
    reader = swap(reader, "    );\n    return response;\n}",
                  "    );\n    " + mark("sort") + "return response;\n}")
    reader = swap(reader, "    });\n    return result;\n}",
                  "    });\n    " + mark("sort") + "return result;\n}")
    return PROBE + lex + reader + runner

def sample(path, kind, output, size=32):
    data = path.read_bytes()
    name = "arg" if kind == "short" else kind
    if hashlib.sha256(data).hexdigest() != DIGEST[name]:
        raise ValueError(f"{name} input identity")
    lines = data.decode().splitlines()
    n, q = map(int, lines[:2])
    index = 2 + 2*n
    queries = []
    for _ in range(q):
        k = index + 2 + int(lines[index+1])
        fields = lines[index:k]
        if kind == "short":
            fields[0] = " ".join(fields[0].split()[:3])
        queries.append(fields)
        index = k
    if index != len(lines):
        raise ValueError("trailing data")
    if len(queries) > size:
        queries = [queries[(2*i+1)*q//(2*size)] for i in range(size)]
    items = [str(n), str(len(queries))] + lines[2:2+2*n] + sum(queries, [])
    output.write_bytes(("\n".join(items)+"\n").encode())
    return len(queries)


def launch(exe, path, prefix):
    rows = prefix.with_suffix(".rows")
    tokens = prefix.with_suffix(".words")
    result = sp.run([exe, path, rows, tokens, "1.2", "0.5"], stderr=sp.PIPE, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr[-1200:])
    table = [line.split() for line in rows.read_text().splitlines()]
    return result.stderr, table, hashlib.sha256(tokens.read_bytes()).hexdigest()


def measure(args, exe, name):
    path = args.output / f"{name}.input"
    original = "arg" if name == "short" else name
    count = sample(args.input / f"{original}.input", name, path)
    _, wall, baseline = launch(args.build / "bin/agent_memory_selected_lexical_screen.exe", path,
                               args.output / (name+"-wall"))
    log, observed, checksum = launch(exe, path, args.output / (name+"-profile"))
    key = lambda x: [r[:2] + r[4:] for r in x]
    if len(wall) != count*4 or key(wall) != key(observed) or baseline != checksum:
        raise ValueError("probe changed outputs")
    times = {(int(r[0]), int(r[1])): r for r in wall}
    samples = {}
    for line in log.splitlines():
        if not line.startswith("profile "):
            continue
        _, q, formula, walker, terms, capacity, floor, *stats = line.split()
        record = times[int(q), int(formula)]
        row = dict(query=int(q), terms=int(terms), capacity=int(capacity),
                   wall_us=float(record[2+int(walker)]), hits=int(record[4]), visits=int(record[5]),
                   floor_ns=float(floor))
        for i, stage in enumerate(CATEGORIES):
            raw, calls = map(int, stats[i*2:i*2+2])
            row[stage] = max(0, raw-calls*float(floor))/1000
            row[stage+"_calls"] = calls
            row[stage+"_raw_ns"] = raw
        samples.setdefault(f"{formula}-{walker}", []).append(row)
    if len(samples) != 8 or any(sorted(r["query"] for r in v) != list(range(count))
                                for v in samples.values()):
        raise ValueError("incomplete samples")
    return samples

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("build", "input", "output", "containers", "mdbx"):
        parser.add_argument("--"+key, type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    exe = args.output / "instrumented.exe"
    src = Path("src/agent_memory")
    # Compile generated probes directly from stdin. No project source
    # file is edited. Link to the pinned, uninstrumented dependency closure.
    sp.run(["g++", "-std=c++17", "-O3", "-DNDEBUG", "-DAGENT_MEMORY_HAS_MDBX=1",
            "-DAGENT_MEMORY_ENABLE_JSON=0", "-DAGENT_MEMORY_ENABLE_ZSTD=0",
            "-Isrc", "-I"+str(src/"lexical"), "-I"+str(src/"infrastructure/mdbx"),
            "-I"+str(args.containers/"include"), "-I"+str(args.mdbx/"include"),
            "-x", "c++", "-", "-x", "none", str(args.build/"libagent_memory.a"),
            str(args.mdbx/"lib/libmdbx.a"), "-lntdll", "-o", str(exe)],
           input=instrument().encode(), check=True)
    result = dict(base=BASE, digests=DIGEST, stages=CATEGORIES)
    for name in ("tech", "short", "arg"):
        rows = measure(args, exe, name)
        result[name] = rows
        for method in ("0-0", "0-1", "3-1"):
            print(name, method, [round(statistics.median(r[k] for r in rows[method]), 2)
                                 for k in ["wall_us", "terms", "visits"] + CATEGORIES], flush=True)
    (args.output/"cost.json").write_text(json.dumps(result, indent=2, sort_keys=True)+"\n",
                                         encoding="utf-8")


if __name__ == "__main__":
    main()
