"""Disposable, per-frontier section index for comparisons; never authoritative."""

from collections import defaultdict

from projection import extract


class View:
    def __init__(self, visible):
        self.by_source = {}
        self.sections = defaultdict(dict)
        for event in visible:
            self.update(event)

    def update(self, event):
        old = self.by_source.get(event.id)
        if old is not None and old.source.rev > event.rev:
            raise ValueError("late result")
        self.drop(event.id)
        fact = extract(event)
        if fact:
            self.by_source[event.id] = fact
            for person in fact.subjects:
                self.sections[person, fact.topic][event.id] = fact

    def drop(self, key):
        old = self.by_source.pop(key, None)
        if old:
            for person in old.subjects:
                section = self.sections[person, old.topic]
                del section[key]
                if not section:
                    del self.sections[person, old.topic]

    def card(self, person, depth=2):
        result = {}
        for (actor, topic), bucket in self.sections.items():
            if person == actor:
                result[topic] = sorted(bucket.values(),
                                       key=lambda f: (-f.source.day, -f.source.id))[:depth]
        return result
