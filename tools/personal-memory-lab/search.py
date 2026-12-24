"""Matched root-level retrieval. No evaluation labels or provider in this module."""

import math
import re
from collections import Counter
from dataclasses import dataclass
from time import perf_counter

import numpy as np

from corpus import EVENTS, NAMES, frontier
from projection import derive, extract, possible_links, topic
from view import View

ARMS = ("none", "same", "moved", "R0", "R1", "R2", "R3", "D", "R4", "link", "formal")
K, CHARS = 4, 1100


class Encoder:
    def __init__(self, path):
        start = perf_counter()
        import torch
        from transformers import AutoModel, AutoTokenizer
        self.torch = torch
        torch.set_num_threads(4)
        self.tok = AutoTokenizer.from_pretrained(path, local_files_only=True)
        self.model = AutoModel.from_pretrained(path, local_files_only=True).eval()
        self.init_s = perf_counter() - start
        self.cache = {}
        self.samples = []

    def warm(self, strings):
        pending = sorted(set(strings) - self.cache.keys())
        for begin in range(0, len(pending), 16):
            start = perf_counter()
            batch = pending[begin:begin + 16]
            with self.torch.inference_mode():
                args = self.tok(batch, padding=True, truncation=True, max_length=512,
                                return_tensors="pt")
                mask = args["attention_mask"].unsqueeze(-1)
                hidden = self.model(**args).last_hidden_state
                means = (hidden * mask).sum(1) / mask.sum(1)
                matrix = self.torch.nn.functional.normalize(means, dim=1).numpy()
                self.cache.update(zip(batch, matrix))
            self.samples.append((len(batch), perf_counter() - start))


def words(text):
    return re.findall(r"\w+", text.lower().replace("ё", "е"))


def lexical(text, docs):
    # Rebuild tiny BM25 statistics only on the authorized partition.
    query = set(words(text))
    counts = [Counter(words(d)) for d in docs]
    length = [sum(c.values()) for c in counts]
    avg = max(1, sum(length) / len(docs))
    df = Counter(term for c in counts for term in query.intersection(c))
    return [sum(math.log1p((len(docs) - df[t] + 0.5) / (df[t] + 0.5))
                * (2.2 * c[t]) / (c[t] + 1.2 * (0.25 + 0.75 * size / avg))
                for t in sorted(query.intersection(c)))
            for size, c in zip(length, counts)]



def scores(text, docs, vectors, backend):
    if not docs:
        return []
    order = range(len(docs))
    fused = [0.] * len(docs)
    if backend in ("lexical", "hybrid"):
        bm = lexical(text, docs)
        for i, j in enumerate(sorted(order, key=lambda j: -bm[j])):
            if bm[j] > 0:
                fused[j] += 1 / (60 + i + 1)
    if backend in ("dense", "hybrid", "ann"):
        query = vectors["query: " + text]
        matrix = np.stack([vectors["passage: " + d] for d in docs])
        if backend == "ann":
            import faiss
            index = faiss.IndexHNSWFlat(matrix.shape[1], 4, faiss.METRIC_INNER_PRODUCT)
            index.hnsw.efSearch = 8
            index.add(matrix)
            order = [int(x) for x in index.search(query[None], min(8, len(docs)))[1][0] if x >= 0]
        else:
            values = matrix @ query
            order = sorted(order, key=lambda j: -values[j])
        for i, j in enumerate(order):
            fused[j] += 1 / (60 + i + 1)
    return fused


@dataclass
class Row:
    source: object
    fact: object
    document: str
    in_card: bool


def rows(q, arm, events=EVENTS, revoked=frozenset()):
    policy = arm if arm in ("same", "moved") else "cross"
    items = frontier(q, events, policy, revoked)
    view = None if arm in ("R0", "R1", "moved", "same", "none") else View(items)
    card = view.card(q.focus) if view and arm not in ("R2", "R3") else {}
    member = {f.source.id for bucket in card.values() for f in bucket}
    result = []
    for e in items:
        f = view.by_source.get(e.id) if view else None
        if arm == "D" and e.id not in member:
            continue
        description = ""
        if f and arm not in {"same", "moved", "R0", "R1", "none"}:
            description = f.description(arm != "R2") + ". "
        result.append(Row(e, f, description + e.text, e.id in member))
    return result


def inputs(tasks):
    for q in tasks:
        yield "query: " + q.question
        for arm in ("R0", "R2", "R3"):
            for row in rows(q, arm):
                yield "passage: " + row.document



def retrieve(q, arm, vec, backend="hybrid", plan="", events=EVENTS,
             revoked=frozenset(), trace=None):
    if arm == "none":
        return []
    choices = rows(q, arm, events, revoked)
    raw = arm in ("R0", "R1", "moved", "same")
    personal = not raw and arm != "R2"
    profile = personal and arm != "R3"
    if arm == "R1" and re.search(r"\bя сам\b|моим словам", q.question, re.I):
        choices = [r for r in choices if r.source.author == q.focus]
    if trace is not None:
        trace.extend(r.source.signature for r in choices)
    docs = [r.document for r in choices]
    ranks = scores(q.question, docs, vec, backend)
    if plan:
        more = scores(plan, docs, vec, backend)
        ranks = [0.55 * x + 0.45 * y for x, y in zip(ranks, more)]
    facts = [r.fact for r in choices if r.fact]
    active = {f.source.id for f in possible_links(facts, q.focus, q.day)} if profile else set()
    tag = topic(q.question)
    vague = re.search("сделал это|получилось|моих дел|предстоящ", q.question, re.I)
    by_id = {}
    for r, score in zip(choices, ranks):
        if score == 0:
            continue
        e, f = r.source, r.fact
        if arm == "R1" and e.author == q.focus:
            score += 0.005
        if personal and f and q.focus in f.subjects:
            score += 0.006
            if profile:
                if tag == f.topic:
                    score += 0.01
                if vague and e.id in active:
                    score += 0.03
                if r.in_card:
                    score += 0.002 + 0.002 / (1 + max(0, q.day - e.day))
        by_id[e.id] = (score, r)
    ordered = [v[1] for v in sorted(by_id.values(), key=lambda p: (-p[0], p[1].source.id))]
    if arm == "link" and ordered and ordered[0].fact:
        root = ordered[0].fact
        other = set(root.subjects) - {q.focus}
        linked = [r for r in ordered[1:] if r.fact and other.intersection(r.fact.subjects)]
        if linked:
            ordered.remove(linked[0])
            ordered.insert(1, linked[0])
    if arm == "formal" and tag == "family":
        proof = next((p for p in derive(facts) if p.child == q.focus), None)
        if proof:
            first = [e.id for e in proof.roots]
            ordered = ([r for i in first for r in choices if r.source.id == i]
                       + [r for r in ordered if r.source.id not in first])
    return ordered[:K]


def materialize(q, arm, selected, mode="C", events=EVENTS, revoked=frozenset()):
    """Revalidate revisions, then issue only request-local slots in actual prompt order."""
    current = {e.signature: e for e in frontier(q, events,
               arm if arm in ("same", "moved") else "cross", revoked)}
    packed, lines = [], []
    for row in selected:
        e, fact = row.source, row.fact
        if current.get(e.signature) != e:
            continue
        line = f"[{len(packed) + 1}] "
        if mode != "A":
            line += f"день {e.day}, {e.label}"
            if arm not in ("R0", "R2", "same", "moved"):
                line += " (" + (e.author or "не подтверждён") + ")"
            if fact and arm not in ("R0", "R1", "same", "moved"):
                line += "; " + fact.description(arm != "R2")
                if row.in_card and arm not in ("R2", "R3"):
                    line += " [карточка]"
            if arm == "formal" and fact:
                line += "; " + fact.formula()
            line += ": "
        line += e.text
        if len("\n".join(lines + [line])) <= CHARS:
            packed.append(e)
            lines.append(line)
    if arm == "formal":
        facts = list(filter(None, map(extract, packed)))
        for proof in derive(facts):
            extra = proof.render()
            if len("\n".join(lines + [extra])) <= CHARS:
                lines.append(extra)
                break
    return packed, "\n".join(lines)
