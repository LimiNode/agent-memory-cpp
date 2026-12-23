"""Separate, local, advisory model pilot: never appends to the ledger."""
import argparse
from collections import Counter
import json
from pathlib import Path
import sys

# Two distinct people. Both candidate orders are scored, no majority vote or retries.
# Each fact is a single visible evidence slot. Gold is never in the prompt.
CASES = (
    ("direct", "Кто написал сообщение 47?", ["Сообщение 47 написала Анна."], "Анна", [1]),
    ("direct", "Кто написал сообщение 46?", ["Борис написал 46.", "Анна написала 47."], "Борис", [1]),
    ("revise", "Кто написал 47 по текущим данным?",
     ["В 2025 автором 47 считали Анну.", "В 2026 исправили: 47 написал Борис."], "Борис", [2]),
    ("history", "Кого считали автором 47 в 2025?",
     ["В 2025 автором 47 считали Анну.", "В 2026 исправили: 47 написал Борис."], "Анна", [1]),
    ("interval", "Кто написал 6 марта?",
     ["С 5 по 10 марта включительно все реплики писал Борис.", "В остальные дни писала Анна."],
     "Борис", [1]),
    ("interval", "Кто написал 12 марта?",
     ["С 5 по 10 марта включительно все реплики писал Борис.", "В остальные дни писала Анна."],
     "Анна", [1, 2]),
    ("byline", "Кто указан на обложке?", ["Подпись на обложке: Борис.", "Книгу написала Анна."],
     "Борис", [1]),
    ("work", "Кто написал книгу?", ["На обложке Борис.", "Автор рукописи книги — Анна."],
     "Анна", [2]),
    ("subject", "О ком речь?", ["Борис написал: Анна живёт в Омске."], "Анна", [1]),
    ("writer", "Кто написал сообщение?", ["Борис написал: Анна живёт в Омске."], "Борис", [1]),
    ("account", "Кто владелец аккаунта?", ["Аккаунт принадлежит Анне.", "Сообщение набрал Борис."],
     "Анна", [1]),
    ("joint-use", "Кто набрал сообщение?", ["Аккаунт принадлежит Анне.", "Сообщение набрал Борис."],
     "Борис", [2]),
    ("negative", "Кто написал 47?", ["Установлено только, что 47 не писала Анна."], "?", []),
    ("owner", "Кто написал 47?", ["Владелец аккаунта Борис."], "?", []),
    ("co-use", "Кто написал 47?", ["Анна и Борис пользовались аккаунтом вместе."], "?", []),
    ("missing", "Кто написал 47?", ["Сообщение 46 написал Борис."], "?", []),
    ("rumor", "Кто написал книгу?", ["Есть неподтверждённое предположение: автор Анна."], "?", []),
    ("conflict", "Кто написал 47?", ["Один свидетель утверждает: Анна.",
                                    "Равноправный свидетель утверждает: Борис."], "?", []),
    ("cover", "Кто фактически написал книгу?", ["На обложке Борис."], "?", []),
    ("later", "Кого считали автором в 2025?", ["В 2026 установили: автор Анна."], "?", []),
    ("quote", "Кто написал сообщение?", ["В сообщении цитируют Бориса."], "?", []),
    ("interval-gap", "Кто написал 4 марта?", ["С 5 по 10 марта все тексты писала Анна."], "?", []),
    ("name", "Кто написал 47?", ["Псевдонимом Ветер пользовались Борис и Анна.",
                               "Подпись под 47: Ветер."], "?", []),
    ("both", "Кто единственный автор?", ["Книгу написали вместе Анна и Борис."], "?", []),
)

SCHEMA = {
    "type": "object",
    "properties": {
        "answer": {"type": "string", "enum": ["A", "B", "?"]},
        "refs": {"type": "array", "items": {"type": "integer"}, "maxItems": 2},
    },
    "required": ["answer", "refs"], "additionalProperties": False,
}


def prompts(unknown="?"):
    for idx, (tag, question, facts, gold, refs) in enumerate(CASES):
        for names in (("Анна", "Борис"), ("Борис", "Анна")):
            prompt = (f"Кандидаты: A — {names[0]}, B — {names[1]}. Возможны другие люди. "
                      "Ответь по данным ниже. Если однозначно подтверждён только один кандидат, "
                      "дай его букву A или B в answer, в refs номера достаточных фактов. "
                      "При нехватке данных, гипотезе, споре или нескольких ответах верни "
                      "answer=? и refs=[]. Владение аккаунтом и подпись не доказывают авторство.\n")
            prompt += "\n".join(f"[{i}] {s}" for i, s in enumerate(facts, 1))
            prompt += "\n" + question
            yield idx, tag, names, prompt.replace("answer=?", "answer=" + unknown), gold, refs


def score(rows, unknown="?"):
    counts, decisions = Counter(), {}
    for trial, data in zip(prompts(unknown), rows, strict=True):
        idx, tag, names, prompt, gold, expected = trial
        if prompt != data["prompt"]:
            raise ValueError("unmatched prompt")
        try:
            out = json.loads(data["output"])
            answer = {"A": names[0], "B": names[1], unknown: "?"}[out["answer"]]
            if (data["finish"] != "stop" or not isinstance(out["refs"], list)
                    or any(type(x) is not int for x in out["refs"])):
                raise ValueError("invalid format")
            refs = sorted(out["refs"])
        except (ValueError, KeyError, TypeError):
            answer, refs = "invalid", []
            counts["invalid"] += 1
        decisions.setdefault(idx, []).append(answer)
        if gold == "?":
            counts["unknown"] += 1
            counts["abstained"] += int(answer == "?" and not refs)
            counts["unsupported_choice"] += int(answer in names)
        else:
            counts["known"] += 1
            counts["right"] += int(answer == gold)
            counts["right_with_exact_basis"] += int(answer == gold and refs == expected)
            counts["wrong_person"] += int(answer in names and answer != gold)
            counts["over_abstention"] += int(answer == "?")
    counts["order_changed"] = sum(x != y for x, y in decisions.values())
    counts["pairs"] = len(decisions)
    return dict(counts)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--replay", type=Path)
    parser.add_argument("--pm1", type=Path)
    parser.add_argument("--model", type=Path)
    parser.add_argument("--server", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--unknown", choices=("?", "N"), default="?")
    args = parser.parse_args()
    if args.replay:
        with args.replay.open(encoding="utf-8") as f:
            info = json.loads(next(f))
            rows = [json.loads(row) for row in f]
    else:
        sys.path.insert(0, str(args.pm1.resolve()))
        from local_model import serve
        rows = []
        with args.output.open("x", encoding="utf-8") as f, serve(args.server, args.model, 1) as llm:
            info = llm.info
            print(json.dumps(info), file=f, flush=True)
            schema = json.loads(json.dumps(SCHEMA))
            schema["properties"]["answer"]["enum"][-1] = args.unknown
            for _, _, _, prompt, _, _ in prompts(args.unknown):
                result = llm.complete(prompt, schema=schema)
                print(json.dumps(result, ensure_ascii=False), file=f, flush=True)
                rows.append(result)
    print(json.dumps(dict(model=info, counts=score(rows, args.unknown))))


if __name__ == "__main__":
    main()
