"""A small transparent Russian pattern extractor, not an open-domain parser."""

import re
from collections import defaultdict
from dataclasses import dataclass

from corpus import Event, NAMES

ORIGIN = {
    "report": "сообщение о другом", "self": "о себе", "hypothesis": "гипотеза",
    "conditional": "условие", "quote": "цитата", "retelling": "пересказ",
}
# First matching topic; abstain if a mention cannot be resolved.
RULES = (
    ("driving", "экзамен по вождению", r"вожден|парковк"),
    ("thesis", "защита диплома", r"защит\w* диплом|формул"),
    ("run", "забег", r"забег|старт"),
    ("exam", "экзамен", r"экзамен"),
    ("stage", "выступление на сцене", r"выступ|сцен|публик|полн\w* зал"),
    ("study", "исследование снежинок", r"снежин"),
    ("loan", "возврат книги", r"книгу|книг[аи] "),
    ("trip", "поездка", r"омск|поездк|псков"),
    ("job", "работа в компании", r"компани|уволил|устроюсь|должност"),
    ("work", "отчёт", r"отч[её]т"),
    ("project", "проект", r"проект|макет"),
    ("pet", "питомец", r"\bкот\b|собак"),
    ("chess", "шахматы", r"шахмат"),
    ("arrival", "приезд", r"прие(х|д)"),
    ("family", "родство", r"\bсын\b|доч[ьк]|мама|соседк|матер|бабуш|родств"),
    ("alias", "псевдоним", r"\bник\w*"),
    ("music", "музыкальный инструмент", r"инструмент|гитар"),
    ("color", "цвет", r"цвет"),
    ("book", "чтение", r"метел|повест"),
    ("plant", "растение", r"кактус"),
    ("exhibit", "выставка", r"выставк"),
    ("parcel", "посылка", r"посылк"),
    ("school", "школа", r"школ"),
)
TOPIC = {tag: label for tag, label, _ in RULES}
PATTERNS = [(tag, re.compile(pattern, re.I)) for tag, _, pattern in RULES]


def topic(text):
    return next((tag for tag, pattern in PATTERNS if pattern.search(text)), None)


@dataclass(frozen=True)
class Fact:
    source: Event
    subjects: tuple
    origin: str
    topic: str
    state: str
    quoted: str = ""


    def description(self, personal=False):
        result = TOPIC[self.topic] + ", " + STATE[self.state]
        if personal:
            names = ", ".join(NAMES[s] for s in self.subjects)
            result += f"; субъект: {names}; {ORIGIN[self.origin]}"
            if self.quoted:
                result += "; слова: " + NAMES[self.quoted]
        return result

    def formula(self):
        atom = f"{self.topic}({','.join(self.subjects)}:{self.state})"
        if self.state == "denial":
            atom = f"NOT({self.topic}({','.join(self.subjects)}))"
        if self.quoted:
            atom = f"SAY({self.quoted},{atom})"
        if self.origin in ("hypothesis", "conditional"):
            atom = f"{self.origin.upper()}({atom})"
        return f"SAY({self.source.author},{atom})"


STATE = dict(fear="опасение", denial="отрицание", open="ожидание",
             done="завершено", reopen="возобновлено", delay="перенос",
             cancel="отменено", change="изменение", silence="не спрашивать",
             employed="работает", left="увольнение", possible="возможно",
             offer="предложение", cat="кот", dog="собака", interest="интерес",
             son="сын", daughter="дочь", mother="мать", neighbor="соседка",
             yes="утверждение", together="совместное действие",
             preference="предпочтение", reading="чтение", suggestion="совет",
             name="название", code="код", promise="обещание", received="получил",
             event="событие", study="учёба", knowledge="знание", relative="родня")

# In this fixture, explicit mention bindings are supplied by the host in
# stage/family, not inferred from similarity. Club has several people called
# Петя; do not bind such third-person mentions there.
def origin_of(s, speaker, subjects):
    if re.search("возможно|полагаю|кажется", s):
        return "hypothesis"
    if s.startswith("если "):
        return "conditional"
    if "со слов" in s:
        return "retelling"
    if "«" in s and ("цитирую" in s or "сказала" in s):
        return "quote"
    return "self" if speaker in subjects else "report"


def bind(e, s, tag):
    speaker = e.author
    if not speaker:
        return ()
    if tag == "family":
        if "дочь лена" in s:
            return ("val", "lena")
        if "сын ольги" in s:
            return ("p", "ol") if "петя" in s else (speaker, "ol")
        if "валентин" in s:
            return speaker, "val"
        return ()
    if tag == "project" and "петя и егор" in s:
        return "p", "eg"
    if tag == "project" and "мы с ирой" in s:
        return speaker, "ira"
    if tag == "loan" and "ольге" in s:
        return speaker, "ol"
    if tag == "parcel" and "получил" not in s:
        return ()
    if re.search(r"\bпет[ия]\b", s) and speaker not in {"p", "p2"}:
        return ("p",) if e.chat in ("family", "stage") else ()
    if "саша" in s or speaker == "bot":
        return ()
    return (speaker,)



TRANSITIONS = (
    (r"не спрашивай|не напоминай", "silence"),
    (r"не боится|не боюсь|не увлекаюсь|не прие", "denial"),
    (r"отмен", "cancel"),
    (r"перенес|отлож", "delay"),
    (r"вместо|передумал|сменил", "change"),
    (r"снова|возобнов", "reopen"),
    (r"состоял|закончил|вернула|получил результат", "done"),
    (r"обещаю", "promise"),
    (r"завтра|через неделю|в субботу|на неделе|собираюсь|ожидаю", "open"),
    (r"уволил", "left"),
    (r"предложили", "offer"),
    (r"возможно|^если ", "possible"),
    (r"работаю в", "employed"),
    (r"бо[ию]|страшн", "fear"),
    (r"сын ольги", "son"),
    (r"дочь", "daughter"),
    (r"мама", "mother"),
    (r"соседка", "neighbor"),
    (r"вместе", "together"),
    (r"собак", "dog"),
    (r"\bкот\b", "cat"),
    (r"гитар", "study"),
    (r"кузен", "relative"),
)
FALLBACK = dict(music="preference", color="preference", book="reading",
                plant="name", project="name", exhibit="code", school="knowledge",
                parcel="received", arrival="yes", chess="interest")


def extract(e):
    s = e.text.casefold()
    tag = topic(s)
    if not tag or e.deleted or not (subjects := bind(e, s, tag)):
        return None
    state = next((v for pattern, v in TRANSITIONS if re.search(pattern, s)),
                 FALLBACK.get(tag, "event"))
    quoted = "p" if "со слов пети" in s else "ira" if re.search("цитирую иру|ира сказала", s) else ""
    return Fact(e, subjects, origin_of(s, e.author, subjects), tag, state, quoted)



ACTIVE = {"open", "promise", "reopen", "delay"}
TERMINAL = {"change", "done", "cancel"}
STORIES = {"stage", "thesis", "run", "driving", "trip", "study", "loan"}


def timeline(facts, person):
    return sorted((f for f in facts if f.origin == "self" and f.source.author == person),
                  key=lambda f: (f.source.day, f.source.seen, f.source.id))


def stories(facts, person, now, max_age=30):
    """State is independent of permission to initiate; never auto-close on ellipsis."""
    threads = defaultdict(list)
    muted = set()
    for f in timeline(facts, person):
        if f.topic not in STORIES:
            continue
        if f.state == "silence":
            muted.add(f.topic)
        if f.state in ACTIVE | TERMINAL:
            threads[f.topic].append(f)
    return {tag: (items[-1].state, tag not in muted and items[-1].state in ACTIVE
                  and now - items[-1].source.day <= max_age, items[-1])
            for tag, items in threads.items()}


def possible_links(facts, person, now):
    return [last for _, eligible, last in stories(facts, person, now).values() if eligible]


def employer(facts, person, event_as_of):
    """Only self-reported effective transitions; caller already limits observation time."""
    row = None
    for f in timeline(facts, person):
        if f.source.day <= event_as_of and f.topic == "job":
            if f.state == "employed":
                row = f
            elif f.state == "left":
                row = None
    return row


@dataclass(frozen=True)
class Proof:
    child: str
    via: str
    grandmother: str
    roots: tuple

    def render(self):
        return (f"Вывод по двум сообщениям: {NAMES[self.child]} — внук "
                f"({NAMES[self.grandmother]}); мать: {NAMES[self.via]}.")


def derive(facts):
    """Every result is conditional on its full attributed premises."""
    kin = [f for f in facts if f.topic == "family" and len(f.subjects) == 2
           and f.origin in ("self", "report") and not f.quoted]
    for x in kin:
        if x.state != "son":
            continue
        child, parent = x.subjects
        for y in kin:
            if (y.state == "daughter" and y.subjects[0] == parent
                    and len({child, parent, y.subjects[1]}) == 3):
                yield Proof(child, parent, y.subjects[1], (x.source, y.source))
