"""An ADELIA-side counterfactual, not another model answer or automatic outreach."""

from corpus import EVENTS, frontier
from projection import extract, possible_links, TOPIC


def suggestion(q, sent, *, continuation_requested, events=EVENTS, revoked=frozenset(),
               permit_reply=False):
    """Reply only to the current speaker, with every used root still in view."""
    if not continuation_requested or not permit_reply or q.viewer != q.focus:
        return None
    authorized = frontier(q, events, revoked=revoked)
    facts = list(filter(None, map(extract, authorized)))
    choices = possible_links(facts, q.focus, q.day)
    if not choices:
        return None
    if len(choices) > 1:
        return "Что именно получилось?", ()
    f = choices[0]
    if f.source not in sent:
        return None
    question = f"Речь про тему «{TOPIC[f.topic]}»?"
    if f.topic == "stage" and "Боюсь забыть первую строчку." in f.source.text:
        question = "Ты про выступление? Если да, как всё прошло? Первую строчку не забыл?"
    return question, (f.source.signature,)
