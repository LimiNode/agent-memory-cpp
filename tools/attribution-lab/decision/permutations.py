"""Repeat the N permutations with the non-saturated ? instruction, one change at a time."""
import sys
from pathlib import Path

from run_diagnostics import arguments, emit, infer, plan


def requests(opt):
    for row in plan(opt, "plan", "full"):
        if row["group"] == "base?":
            row["group"] = "repeat?"
        elif row["group"] in {"reverse-list", "reverse-enum", "facts-reversed"}:
            body = row["request"]
            message = body["messages"][0]
            assert message["content"].count("answer=N ") == 1
            message["content"] = message["content"].replace("answer=N ", "answer=? ")
            label = body["response_format"]["schema"]["properties"]["answer"]
            assert label["enum"].count("N") == 1
            label["enum"] = ["?" if k == "N" else k for k in label["enum"]]
            row["group"] += "?"
        else:
            continue
        yield row


def main(opt):
    sys.path.insert(0, opt.pm1)
    import local_model as pm
    out = Path(opt.output)
    with (out / "permutations.jsonl").open("x", encoding="utf-8") as file, pm.serve(opt.server, opt.model, 1) as llm:
        for i, row in enumerate(requests(opt), 1):
            emit(file, infer(llm, row, pm.encode))
            if i % 48 == 0:
                print(i, row["group"], flush=True)
        assert i == 192


if __name__ == "__main__":
    main(arguments())
