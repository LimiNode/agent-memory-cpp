"""Generate immutable raw evidence; evaluation is a separate offline program."""

import argparse
import concurrent.futures
import gzip
import platform
import random
import sys
import time
from pathlib import Path

import psutil

from corpus import NAMES, TASKS
from local_model import digest, encode, serve
from search import ARMS, Encoder, inputs, materialize, retrieve


def prompt(q, text, mode):
    base = (f"Сейчас день {q.day}. Собеседник: {NAMES[q.viewer]} ({q.viewer}).\n"
            f"Записи:\n{text or 'Нет записей.'}\nРеплика: {q.question}\n")
    if mode == "plan":
        return base + ("Для поиска недостающих сведений задай один короткий уточняющий "
                       "поисковый вопрос. Не отвечай, не придумывай факты.")
    if mode == "free":
        return base + ("Ответь как внимательный собеседник в одном предложении. "
                       "Если исход неясен, не выдумывай его. Учитывай запреты на вопросы.")
    base += ("Отвечай кратко (имя, слово или короткая фраза) только по записям. "
             "Не путай говорящего с тем, о ком он говорит. Если ответа нет, есть "
             "сомнения или вопрос содержит неверную предпосылку, ответь «неизвестно». ")
    if mode == "C":
        return base + ("JSON: answer — только ответ; refs — номера подтверждающих "
                       "записей в квадратных скобках, без доказательств — пустой массив.")
    return base + "Только ответ без пояснений."



def panel():
    """Unscored smoke is run separately. No query or label-dependent selection."""
    for q in TASKS:
        yield q, "R4", "plan"
    for q in TASKS:
        for arm in (*ARMS, "R5"):
            yield q, arm, "C"
        for mode in ("A", "B"):
            yield q, "R4", mode


def make(q, arm, mode, vec, plan=""):
    start = time.perf_counter_ns()
    rows = retrieve(q, arm, vec, plan=plan)
    packed, text = materialize(q, arm, rows, mode)
    return dict(id=q.id, arm=arm, mode=mode, plan=plan,
                slots=[e.signature for e in packed], chars=len(text),
                search_us=(time.perf_counter_ns() - start) / 1000,
                prompt=prompt(q, text, mode))


def capture(path, data):
    with path.open("xb") as file:
        file.write(encode(data) + b"\n")


def cpu(proc):
    stat = proc.cpu_times()
    return stat.user + stat.system


def natural():
    from dataclasses import replace
    for i, message in [(11, "Я всё-таки сделал это!"), (16, "Ну вот, получилось!"),
                       (15, "У меня сегодня отличный день."), (65, "Привет, давно не виделись!"),
                       (28, TASKS[27].question), (38, TASKS[37].question),
                       (12, TASKS[11].question), (48, TASKS[47].question)]:
        for arm in ("R0", "R4", "R5"):
            yield replace(TASKS[i - 1], question=message), arm, "free"



def run(args):
    import numpy as np
    out = args.out
    out.mkdir(exist_ok=False, parents=True)
    identity = {p.name: digest(p) for p in Path(__file__).parent.iterdir()
                if p.suffix in {".tsv", ".py", ".md"}}
    enc = Encoder(args.encoder)
    plans = {}
    jobs = list(panel()) + list(natural())
    enc.warm(inputs(TASKS))
    enc.warm("query: " + q.question for q, _, _ in natural())
    print("Encoded", len(enc.cache), flush=True)
    randomizer = random.Random(4843)
    with serve(args.server, args.model, args.slots) as llm:
        capture(out / "inputs.json", dict(llm.info, files=identity, python=sys.version,
                                          cpu=platform.processor(), platform=platform.platform(),
                                          encoder=args.encoder.name, encoder_setup_s=enc.init_s))
        start, before = time.perf_counter(), cpu(llm.process)

        def call(spec):
            q, arm, mode = spec
            action = "plan" if mode == "free_plan" else mode
            row = make(q, arm, action, enc.cache,
                       plans.get((q.id, q.question), "") if arm == "R5" else "")
            result = llm.complete(row.pop("prompt"), action)
            return dict(row, **result, question=q.question, mode=mode)

        def record(batch, sink):
            for i, row in enumerate(pool.map(call, batch), 1):
                sink.write(encode(row) + b"\n")
                if i % 20 == 0:
                    sink.flush()
                    print(i, "/", len(batch), "wall", round(time.perf_counter() - start, 1),
                          flush=True)
                if row["mode"] in ("plan", "free_plan"):
                    plans[row["id"], row["question"]] = row["output"].strip()[:180]

        with concurrent.futures.ThreadPoolExecutor(args.slots) as pool, \
                gzip.open(out / "calls.jsonl.gz", "xb") as sink:
            planning = [job for job in jobs if job[2] == "plan"]
            planning.extend((q, "R4", "free_plan") for q, arm, _ in natural()
                            if arm == "R5" and q.question != TASKS[q.id - 1].question)
            record(planning, sink)
            enc.warm("query: " + s for s in plans.values() if s)
            # Preserve the input geometry even on a later transport interruption.
            np.savez(out / "vectors.npz", texts=np.array(list(enc.cache)),
                     matrix=np.stack(list(enc.cache.values())))
            answers = [job for job in jobs if job[2] != "plan"]
            randomizer.shuffle(answers)
            record(answers, sink)
        capture(out / "cost.json", dict(server_cpu_s=cpu(llm.process) - before,
                wall_s=time.perf_counter() - start, server_sampled_rss=llm.peak,
                process_rss=psutil.Process().memory_info().rss, embeddings=enc.samples))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("server", "model", "encoder", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--slots", type=int, default=4)
    run(parser.parse_args())
