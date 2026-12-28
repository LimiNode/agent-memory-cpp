"""Frozen distractor QA; this is neither a generation backend nor Product search."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import string
import time

from adaptive_qa_inputs import check
from adaptive_reference_holdout import require

ARMS = ("closed", "lexical", "follow", "role", "lazy", "eager", "second")
MAX_SENTENCES = 4
MAX_NEW = 24


def digest(obj):
    return hashlib.sha256(json.dumps(obj, ensure_ascii=False, sort_keys=True).encode()).hexdigest()


def take(path):
    import pyarrow.parquet as pq

    table = pq.read_table(path, columns=["id", "type"])
    keys = table["id"].to_pylist()
    kinds = table["type"].to_pylist()
    require(len(keys) == len(set(keys)) == 7405, "invalid split")
    ordered = sorted(range(len(keys)), key=lambda i: hashlib.sha256(keys[i].encode()).digest())
    chosen = []
    for kind, n in [("bridge", 48), ("comparison", 16)]:
        chosen.extend([i for i in ordered if kinds[i] == kind][:n])
    require(len(set(chosen)) == 64, "selection")
    return pq.read_table(path).take(chosen).to_pylist()


def words(text):
    return set(re.findall(r"\w+", text.casefold()))


def pool(ctx):
    entries = sorted(zip(ctx["title"], ctx["sentences"], strict=True))
    docs = dict(entries)
    require(len(docs) == len(entries) >= 2, "duplicate paragraph")
    return docs


def rank(query, docs):
    tokens = words(query)
    def score(key):
        overlap = len(tokens & words(key))
        return 3 * overlap + len(tokens & words(" ".join(docs[key])))
    return sorted(docs, key=lambda key: (-score(key), key))


def extract(query, key, docs):
    tokens = words(query)
    lines = docs[key]
    order = sorted(range(len(lines)), key=lambda i: (-len(tokens & words(lines[i])), i))
    return [(key, i, lines[i]) for i in sorted(order[:MAX_SENTENCES])]


def links(key, docs):
    # Literal title occurrences only. Do not equate co-occurrence with
    # inference or a human annotation. Include both content versions.
    source = digest(docs[key])
    for title in docs:
        if title == key:
            continue
        token = re.compile(r"(?<!\w)" + re.escape(title) + r"(?!\w)", re.IGNORECASE)
        for i, line in enumerate(docs[key]):
            if match := token.search(line):
                yield (source, i, match.start(), match.end(), title, digest(docs[title]))
                break


def validate_link(key, row, docs):
    source, i, start, end, title, version = row
    require(source == digest(docs[key]) and version == digest(docs[title]) and
            0 <= i < len(docs[key]) and 0 <= start < end <= len(docs[key][i]) and
            docs[key][i][start:end].casefold() == title.casefold(), "wrong reference")


def render(rows):
    return "\n".join(f"{key}: {sent}" for key, _, sent in rows)


def answer_prompt(question, rows):
    return ("Answer the question with only a short name, date, number, phrase, yes or no. "
            "No reasoning. If unsupported, answer Unknown.\n" + render(rows) +
            "\nQuestion: " + question + "\nAnswer:")


def follow_prompt(question, rows):
    return ("Write just one short search query for the missing fact needed to answer the question. "
            "No reasoning.\n" + render(rows) + "\nQuestion: " + question + "\nQuery:")


def model(path):
    import torch
    from transformers import AutoModelForCausalLM, AutoTokenizer

    torch.set_num_threads(4)
    torch.manual_seed(20261215)
    tokenizer = AutoTokenizer.from_pretrained(path, local_files_only=True)
    net = AutoModelForCausalLM.from_pretrained(path, local_files_only=True,
                                               use_safetensors=True, dtype=torch.float32).eval()
    require(net.num_parameters() == 494032768 and not net.training, "different model")

    @torch.inference_mode()
    def generate(prompt):
        start = time.perf_counter()
        x = tokenizer.apply_chat_template([{"role": "user", "content": prompt}],
                                          add_generation_prompt=True, tokenize=True, return_tensors="pt")
        length = x.shape[1]
        require(length <= 8192, "context budget")
        ids = net.generate(x, max_new_tokens=MAX_NEW, do_sample=False, attention_mask=torch.ones_like(x),
                           temperature=None, top_k=None, top_p=None)[0, length:].tolist()
        decoded = tokenizer.decode(ids, skip_special_tokens=True).strip()
        return dict(text=decoded, prompt=digest(prompt), tokens_in=length, tokens_out=len(ids),
                    seconds=time.perf_counter()-start)
    return generate


def retrieve(arm, docs, question, llm):
    require(arm in ARMS, "unknown arm")
    work = Counter()
    if arm == "closed":
        return [], work

    order = rank(question, docs)
    first, second = order[:2]
    selected = extract(question, first, docs)
    work.update(queries=1, paragraphs=len(docs))
    if arm == "follow":
        query = llm(follow_prompt(question, selected))
        work.update(queries=1, paragraphs=len(docs), blank_queries=int(not query))
        second = next(t for t in rank(query or question, docs) if t != first)
    elif arm != "lexical":
        # Each question has its own pool and a single read. No warm reuse
        # across distractor sets, even if they contain the same title.
        materialized, seen = {}, set()
        for title in docs if arm == "eager" else [first]:
            rows = tuple(links(title, docs))
            work["title_probes"] += len(docs)-1
            if arm == "second" and title not in seen:
                seen.add(title)
                work.update(popularity_written=len(json.dumps(title).encode()))
            elif arm in ("second", "lazy", "eager"):
                materialized[title] = rows
                work.update(written=len(rows), bytes_written=len(json.dumps([title, rows]).encode()))
            if title == first:
                online = rows
        rows = materialized.get(first, online)
        related = set()
        for row in rows:
            validate_link(first, row, docs)
            related.add(row[4])
        work.update(links=len(related), with_links=int(bool(related)))
        second = next((t for t in order[1:] if t in related), second)
        work["changed"] = int(second != order[1])
    selected += extract(question, second, docs)
    require(len(selected) <= 8 and all(docs[t][i] == text for t, i, text in selected), "evidence")
    work.update(sentences=len(selected), opened_bytes=len(render(selected).encode()))
    return selected, work


def normalized(text):
    text = text.lower().translate(str.maketrans("", "", string.punctuation))
    return re.sub(r"\b(a|an|the)\b", " ", text).split()


def grade(row, evidence, output):
    gold = row["supporting_facts"]
    labels = set(zip(gold["title"], gold["sent_id"], strict=True))
    require(labels, "empty support labels")
    titles = {t for t, _ in labels} <= {t for t, _ in evidence}
    sentences = labels <= set(evidence)
    answer, guess = normalized(row["answer"]), normalized(output)
    correct = guess == answer and guess not in ([], ["unknown"])
    overlap = sum((Counter(answer) & Counter(guess)).values())
    if not correct and any(x in (["yes"], ["no"], ["noanswer"], ["unknown"]) for x in (guess, answer)):
        overlap = 0
    return dict(em=int(correct), f1=2*overlap/max(1, len(guess)+len(answer)),
                unknown=int(guess in ([], ["unknown"])), titles=int(titles), support=int(sentences),
                joint=int(sentences and correct))


def execute(rows, generate):
    for i, row in enumerate(rows):
        docs = pool(row["context"])
        reference = None
        for arm in ARMS:
            calls = []

            def ask(prompt):
                calls.append(generate(prompt))
                return calls[-1]["text"]

            selected, work = retrieve(arm, docs, row["question"], ask)
            if arm == "role":
                reference = selected
            elif arm in ("lazy", "eager", "second"):
                require(selected == reference, "cache changed evidence")
            ask(answer_prompt(row["question"], selected))
            yield dict(question=row["id"], arm=arm, calls=calls, work=work,
                       evidence=[[title, j] for title, j, _ in selected])
        if i % 4 == 3:
            print("questions", i+1, flush=True)


def verify(rows, path, expected=None):
    raw = path.read_bytes()
    receipt = hashlib.sha256(raw).hexdigest()
    require(expected is None or expected == receipt, "run digest")
    records = [json.loads(line) for line in raw.splitlines()]
    require(len(records) == len(rows)*len(ARMS), "incomplete run")
    stream = iter(call for record in records for call in record["calls"])
    stats = {arm: Counter() for arm in ARMS}
    by_kind = {arm: {} for arm in ARMS}
    paired = {arm: Counter() for arm in ARMS[2:]}

    def replay(prompt):
        call = next(stream)
        require(call["prompt"] == digest(prompt) and 1 <= call["tokens_out"] <= MAX_NEW and
                0 < call["tokens_in"] <= 8192 and 0 < call["seconds"] < float("inf"), "model call")
        return call

    for idx, (saved, computed) in enumerate(zip(records, execute(rows, replay), strict=True)):
        require(saved == computed, "retrieval replay")
        row = rows[idx//len(ARMS)]
        scores = grade(row, [tuple(t) for t in saved["evidence"]], saved["calls"][-1]["text"])
        name = saved["arm"]
        group = by_kind[name].setdefault(row["type"], Counter())
        group.update(scores)
        group["n"] += 1
        if name == "lexical":
            baseline = scores
        elif name in paired:
            for field in ("em", "support", "joint"):
                delta = scores[field] - baseline[field]
                if delta:
                    paired[name][field + ("_gained" if delta > 0 else "_lost")] += 1
        arm = stats[name]
        arm.update(scores)
        arm.update(saved["work"])
        arm.update(n=1, calls=len(saved["calls"]))
        for call in saved["calls"]:
            arm.update({k: call[k] for k in ("tokens_in", "tokens_out", "seconds")})
    return dict(selected=digest([r["id"] for r in rows]), arms=stats,
                sha256=receipt, by_kind=by_kind, changes_vs_lexical=paired)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("inputs", type=Path)
    cli.add_argument("output", type=Path)
    cli.add_argument("--verify", action="store_true")
    cli.add_argument("--expected-sha256")
    args = cli.parse_args()
    require(args.verify or not args.expected_sha256, "digest only for replay")
    questions = take(check(args.inputs))
    if not args.verify:
        generator = model(args.inputs / "model")
        with args.output.open("x", encoding="utf-8") as file:
            for sample in execute(questions, generator):
                file.write(json.dumps(sample, allow_nan=False, sort_keys=True)+"\n")
                file.flush()
    print(json.dumps(verify(questions, args.output, args.expected_sha256), allow_nan=False, sort_keys=True))
