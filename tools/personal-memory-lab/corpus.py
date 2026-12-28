"""Synthetic event stream and explicit host grants; no access to the oracle."""

import csv
from dataclasses import dataclass, replace
from pathlib import Path

HERE = Path(__file__).resolve().parent
NAMES = dict(p="Петя", p2="Петя", alex="Алексей", dasha="Даша", ol="Ольга",
             eg="Егор", iv="Иван", bot="Агент", ira="Ира", nick="Никита",
             zoya="Зоя", lev="Лев", mar="Марина", nel="Нелли", s1="Саша",
             s2="Саша", val="Валентина", lena="Лена")
# Authenticated external account bindings; anon only has a display name.
BOUND = dict(pe="p", pe3="p", pe2="p2", al="alex", da="dasha", ol="ol",
             eg="eg", iv="iv", bot="bot", ir="ira", ni="nick", zo="zoya",
             le="lev", ma="mar", ne="nel", sa="s1", sb="s2")
DISPLAY = {"anon": "Петя", "pe3": "Ветер"}
GROUPS = {
    "stage": {"p", "alex", "eg", "iv", "ol", "mar", "ira"},
    "family": {"p", "ol", "eg", "iv", "ira", "zoya"},
    "club": {"p", "p2", "dasha", "ira", "ol", "zoya"},
    "office": {"nick", "lev", "nel", "s1", "s2"},
}


def read(name):
    with (HERE / (name + ".tsv")).open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream, delimiter="\t"))


@dataclass(frozen=True)
class Event:
    id: int
    day: int
    seen: int
    chat: str
    account: str
    text: str
    rev: int = 1
    deleted: bool = False
    observer: str = "bot"

    @property
    def author(self):
        return BOUND.get(self.account)

    @property
    def signature(self):
        return (self.chat, self.id, self.rev)

    @property
    def label(self):
        return DISPLAY.get(self.account, NAMES.get(self.author, "неизвестно"))


@dataclass(frozen=True)
class Request:
    id: int
    day: int
    chat: str
    viewer: str
    focus: str
    question: str


EVENTS = tuple(Event(int(r["id"]), int(r["day"]), int(r["seen"]),
                     r["chat"], r["account"], r["text"]) for r in read("messages"))
TASKS = tuple(Request(int(r["id"]), int(r["day"]), r["chat"], r["viewer"],
                      r["focus"], r["question"]) for r in read("questions"))


def allowed(q, e, transfer=True, revoked=frozenset()):
    """Synthetic purpose = answer to viewer in chat. No grants by focus/name."""
    if e.deleted or e.seen > q.day or e.chat in revoked or q.chat in revoked:
        return False
    if q.chat == "dm:" + q.viewer:
        return e.chat == q.chat or (transfer and q.viewer in GROUPS.get(e.chat, ()))
    return e.chat == q.chat and q.viewer in GROUPS.get(q.chat, ())


def frontier(q, events=EVENTS, policy="cross", revoked=frozenset()):
    if policy not in {"cross", "same", "moved"}:
        raise ValueError(policy)
    visible = tuple(e for e in events if allowed(q, e, policy != "same", revoked))
    if policy == "moved":
        # Counterfactual clone, never a new grant on the original timeline.
        return tuple(replace(e, chat=q.chat) for e in visible)
    return visible
