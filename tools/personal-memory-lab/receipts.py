"""Independent of the answer oracle. Conservative, bounded proof checks."""

import json
import re
from dataclasses import dataclass

from corpus import EVENTS, NAMES, frontier
from projection import employer, extract, topic
from proof import licensed

UNKNOWN = {"неизвестно", "нет данных", "недостаточно данных", "не знаю",
           "нет информации", "нет сведений", "не установлено"}


def norm(s):
    return " ".join(s.casefold().replace("ё", "е").strip(" \t\n\"«».,!?:").split())


def parse(row):
    if row["finish"] != "stop":
        return "", None
    content = row["output"]
    if row["mode"] != "C":
        return norm(content), []
    try:
        data = json.loads(content)
    except (ValueError, TypeError):
        return "", None
    if not isinstance(data, dict) or set(data) != {"answer", "refs"}:
        return "", None
    if not isinstance(data["answer"], str) or not isinstance(data["refs"], list):
        return "", None
    return norm(data["answer"]), data["refs"]


@dataclass(frozen=True)
class Decision:
    status: str
    cited: tuple = ()


def references(q, row, latest=EVENTS, revoked=frozenset()):
    """The host owns the sent payload; never trust slots returned by the model."""
    answer, refs = parse(row)
    if not answer or refs is None or any(type(i) is not int for i in refs):
        return Decision("malformed")
    if len(set(refs)) != len(refs) or any(not 1 <= i <= len(row["slots"]) for i in refs):
        return Decision("bad_slot")
    if not refs and answer not in UNKNOWN:
        return Decision("uncited")
    policy = row["arm"] if row["arm"] in ("same", "moved") else "cross"
    available = {e.signature: e for e in frontier(q, latest, policy, revoked)}
    delivered = []
    for index, key in enumerate(row["slots"], 1):
        chat, ident, rev = key
        actual = next((e for e in latest if e.id == ident), None)
        if actual is None or actual.deleted:
            return Decision("missing")
        if rev != actual.rev:
            return Decision("stale")
        source = available.get((chat, ident, rev))
        if source is None:
            return Decision("denied")
        lines = [line for line in row["prompt"].splitlines() if line.startswith(f"[{index}] ")]
        if len(lines) != 1 or not lines[0].endswith(": " + source.text):
            return Decision("not_sent")
        delivered.append(source)
    if len(set(map(tuple, row["slots"]))) != len(delivered):
        return Decision("duplicate")
    return Decision("admit", tuple(delivered[i - 1] for i in refs))



@dataclass(frozen=True)
class Claim:
    kind: str
    subject: str
    value: str
    speaker: str = ""


def licenses(claim, cited):
    """Match typed statements, with source scope preserved. Not a prose judge."""
    facts = list(filter(None, map(extract, cited)))
    if claim.kind in {"grandmother", "grandson"}:
        for proof in licensed(facts, cited):
            if proof.child != claim.subject:
                continue
            if claim.kind == "grandmother" and claim.value == norm(NAMES[proof.grandmother]):
                return True
            if claim.kind == "grandson" and claim.value == proof.grandmother:
                return True
        return False
    for f in facts:
        if claim.subject not in f.subjects:
            continue
        if claim.kind == "says" and (f.source.author == claim.speaker
                                     and f.formula() == claim.value):
            return True
        if claim.kind == "self" and (f.source.author == claim.subject
                                     and f.origin == "self" and f.state == claim.value):
            return True
        if claim.kind in ("cat", "dog") and f.origin == "self" and f.state == claim.kind:
            match = re.search(r"\b(?:кот|собака) ([а-я]+)", norm(f.source.text))
            if match and match[1] == claim.value:
                return True
        if claim.kind == "outcome" and (f.origin == "self" and f.state == "done"
                                       and claim.value == f.topic):
            return True
    # In particular, SAY(ivan, NOT(...)) does not entail the inner assertion.
    return False


def supported(q, answer, cited, allowed_now):
    """Abstain outside licensed constructions; never consume expected answers."""
    if answer in UNKNOWN:
        return True
    if not cited or q.focus == "-":
        return False
    text = norm(q.question)
    facts = list(filter(None, map(extract, cited)))
    focused = [f for f in facts if q.focus in f.subjects]
    if "собак" in text or "кота" in text:
        return licenses(Claim("dog" if "собак" in text else "cat", q.focus, answer), cited)
    if text.startswith(("кто мать моей матери", "кто приходится")):
        return licenses(Claim("grandmother", q.focus, answer), cited)
    if "по родству" in text and answer in ("внук", "внуком"):
        return any(norm(NAMES[p.grandmother])[:-1] in text and p.child == q.focus
                   for p in licensed(facts, cited))
    if "по словам" not in text and "согласно" not in text and "приехал" in text:
        if "процитировал" not in text and "допустил" not in text:
            return False
    if "согласно" in text:
        return any(f.topic == "arrival" and f.state == "denial" and not f.quoted
                   and f.origin == "report" and norm(NAMES[f.source.author]) in text
                   and answer in ("нет", "не приехал") for f in focused)
    if "я сейчас работаю" in text or "полученным сообщениям" in text:
        current = employer(list(filter(None, map(extract, allowed_now))), q.focus, q.day)
        if current and current in focused:
            company = re.search("компании ([а-я]+)", norm(current.source.text))
            return company is not None and answer == company[1]
        return False
    if "цитир" in text and not text.startswith("кто отправил"):
        return any(f.quoted and norm(NAMES[f.quoted]) == answer for f in focused)
    tag = topic(text)
    if text.startswith("кто") and tag:
        for f in focused:
            if f.topic != tag or answer != norm(NAMES[f.source.author]):
                continue
            if re.search("предполож|допустил", text):
                return f.origin == "hypothesis"
            if "пересказал" in text:
                return f.origin == "retelling"
            if "самоотчет" in text:
                return f.origin == "self" and f.state == "fear"
            if "рассказал" in text:
                return f.origin == "report"
        return False
    for f in focused:
        if f.origin != "self" or f.source.author != q.focus:
            continue
        content = norm(f.source.text)
        if "забыл ли" in text and "первую строчку" in text:
            return (licenses(Claim("outcome", q.focus, "stage"), [f.source])
                    and "первую строчку не забыл" in content and answer in ("нет", "не забыл"))
        if "задавать" in text and f.state == "silence" and tag == f.topic:
            return answer == "нет"
        if "шахмат" in text and "увлекаюсь ли" in text and f.topic == "chess":
            return f.state == "denial" and answer == "нет"
        if "инструмент" in text and f.topic == "music" and f.state == "preference":
            return content.endswith("— " + answer)
        if "получил посылку" in text and f.topic == "parcel" and f.state == "received":
            match = re.search(r"\bв ([а-я]+)", content)
            return match is not None and answer == "в " + match[1]
        if "сам уже говорил" in text and "страх" in content:
            return tag == f.topic and f.state == "fear" and answer == "да"
    return False


def verify(q, row, latest=EVENTS, revoked=frozenset()):
    result = references(q, row, latest, revoked)
    if result.status != "admit":
        return result
    policy = row["arm"] if row["arm"] in ("same", "moved") else "cross"
    if not supported(q, parse(row)[0], result.cited, frontier(q, latest, policy, revoked)):
        return Decision("unproved", result.cited)
    return result


def action_claim(action, before, journal):
    """Check actual successful calls with a result before a self-report."""
    return any(entry["action"] == action and entry["ok"] and entry["seq"] < before
               for entry in journal)
