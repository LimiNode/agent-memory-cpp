"""Narrow lab admission adapter. Extraction scores are not inference licenses."""

import re
from dataclasses import dataclass

from projection import derive


@dataclass(frozen=True)
class Attestation:
    # A caller-approved interpretation binds exact bytes, identity and revision.
    # This object is a fixture, not a way to authenticate or issue a grant.
    source: object
    relation: str
    actors: tuple
    origin: str
    polarity: bool = True


def controlled(f):
    """Recognize only complete, unambiguous forms in the controlled vocabulary.

    Unknown contexts, denial, quotes and guesses do not pass through as
    positive premises. A general host could instead pass reviewed typed input.
    """
    s = f.source
    if s.deleted or s.chat != "family" or f.topic != "family" or f.quoted:
        return None
    if s.author == "p" and re.fullmatch(r"Я (?:Петя, )?сын Ольги\.", s.text):
        return Attestation(s, "son", ("p", "ol"), "self")
    if s.author == "ol" and re.fullmatch(r"Я (?:Ольга, )?дочь Валентины\.", s.text):
        return Attestation(s, "daughter", ("ol", "val"), "self")
    if s.author and s.author not in {"bot", "p", "ol"} and s.text == "Петя — сын Ольги.":
        return Attestation(s, "son", ("p", "ol"), "report")
    return None



def licensed(facts, audience, attestations=None):
    """Treat separate (son, daughter) proofs as OR, never as fragments."""
    if attestations is None:
        attestations = list(filter(None, map(controlled, facts)))
    visible = set(audience)
    bindings = {(a.source, a.relation, a.actors, a.origin)
                for a in attestations if a.source in visible and a.polarity}
    opposed = {(a.relation, a.actors) for a in attestations
               if a.source in visible and not a.polarity}
    admitted = [f for f in facts if not f.source.deleted and not f.quoted
                and (f.source, f.state, f.subjects, f.origin) in bindings
                and (f.state, f.subjects) not in opposed]
    yield from derive(admitted)
