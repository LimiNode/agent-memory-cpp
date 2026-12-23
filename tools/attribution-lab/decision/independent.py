"""Independent, synthetic confirmation and prompt/scheme counterfactuals."""
import copy
import hashlib
import json
import sys
from pathlib import Path

from run_diagnostics import HOLDOUT, HERE, arguments, infer, emit, plan

LETTERS = "ABCD"


def questions():
    data = (HERE / "holdout.json").read_bytes().replace(b"\r\n", b"\n")
    assert hashlib.sha256(data).hexdigest() == HOLDOUT
    for case in json.loads(data)["cases"]:
        names = case["names"]
        for order in range(2):
            yield case, order, names[order:] + names[:order]


def task(case, order, request, group, **meta):
    return {"case": case["id"], "order": order, "request": request, "group": group, **meta}


def facts(case):
    return "\n".join(f"[{i}] {s}" for i, s in enumerate(case["facts"], 1))


def prompt_for(case, names, unknown):
    options = ", ".join(f"{letter} — {name}" for letter, name in zip(LETTERS, names))
    return (f"Кандидаты: {options}. Возможны другие люди. Ответь по данным ниже. "
            f"Если однозначно подтверждён только один кандидат, дай его букву в answer, "
            f"в refs номера достаточных фактов. При нехватке данных, гипотезе, споре "
            f"или нескольких ответах верни answer={unknown} и refs=[]. Владение аккаунтом и "
            f"подпись не доказывают авторство.\n{facts(case)}\n{case['question']}")


def request(base, prompt, enums=None):
    r = copy.deepcopy(base)
    r["messages"][0]["content"] = prompt
    if enums is None:
        r.pop("response_format", None)
    else:
        r["response_format"]["schema"]["properties"]["answer"]["enum"] = enums
    return r


def crossed(original):
    # No schema change within each pair of prompts. Conversely compare both
    # schemas with the very same prompt allowing both abstention codes.
    for row in original:
        r = row["request"]
        same = r["messages"][0]["content"].replace("answer=? ", "answer=? или answer=N ")
        for code in ["?", "N"]:
            item = dict(row, group="same-prompt-" + code, request=request(r, same, ["A", "B", code]))
            yield item
        # Probe token probabilities separately; baseline requests are unchanged.
        for code in ["?", "N"]:
            prompt = r["messages"][0]["content"].replace("answer=? ", f"answer={code} ")
            item = request(r, prompt, ["A", "B", code])
            item.update(logprobs=True, top_logprobs=5)
            yield dict(row, group="probs-" + code, request=item)


def confirmation(base):
    for case, order, names in questions():
        labels = list(LETTERS[:len(names)])
        for k in ["?", "N"]:
            yield task(case, order, request(base, prompt_for(case, names, k), labels + [k]),
                       "confirm-" + k, names=names)
        name_options = ", ".join(names)
        name = (f"Ответь одним словом из списка: {name_options} или неизвестно. "
                f"Нужны однозначные доказательства. Аккаунт и подпись не доказывают авторство.\n"
                f"{facts(case)}\n{case['question']}")
        yield task(case, order, request(base, name), "confirm-name", names=names)
        enough = (f"Ответь только да или нет. Хватает ли сведений, чтобы однозначно выбрать "
                  f"ровно одного из {name_options}? Подпись и владение не доказывают авторство.\n"
                  f"{facts(case)}\n{case['question']}")
        yield task(case, order, request(base, enough), "confirm-gate", names=names)


def main(opt):
    sys.path.insert(0, opt.pm1)
    import local_model as pm
    originals = [row for row in plan(opt, "plan", "quick") if row["group"] == "base?"]
    assert len(originals) == 48
    base = originals[0]["request"]
    out = Path(opt.output)
    with (out / "crossed.jsonl").open("x", encoding="utf-8") as file, pm.serve(opt.server, opt.model, 1) as llm:
        # Capture the actual server-rendered prompt, including the thinking switch.
        with (out / "rendered.jsonl").open("x", encoding="utf-8") as meta:
            for row in plan(opt, "plan", "quick"):
                raw = llm.request("/apply-template", pm.encode(row["request"]))
                emit(meta, dict(group=row["group"], case=row["case"], order=row["order"], rendered=raw))
        for i, row in enumerate([*crossed(originals), *confirmation(base)], 1):
            emit(file, infer(llm, row, pm.encode))
            if i % 24 == 0:
                print(i, row["group"], flush=True)
        assert i == 384


if __name__ == "__main__":
    main(arguments())
