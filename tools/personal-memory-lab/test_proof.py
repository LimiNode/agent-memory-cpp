import unittest
from dataclasses import replace

from corpus import EVENTS
from projection import extract
from proof import Attestation, controlled, licensed, reviewed_claim
from receipts import verify
from run import prompt
from search import materialize, rows
from test_lab import fixture
from transfer import score


class InferenceAdmission(unittest.TestCase):
    def setUp(self):
        self.parents = EVENTS[31:34]
        self.facts = list(map(extract, self.parents))
        self.permits = list(map(controlled, self.facts))

    def test_strict_vs_open(self):
        result = score()
        self.assertIn((127, 133), result["pairs"])  # Known false inference in naive arm.
        self.assertEqual(result["guarded"], [(125, 126)])

    def test_same_terms_wrong_predicate(self):
        # Expected failures of E, not examples used to alter its scored output.
        cases = [
            (1, 1, "Егор", "report", "fear:stage", "Петя не боится выступать перед публикой."),
            (1, 1, "Егор", "report", "fear:stage", "Петя выступал в театре."),
            (4, 3, "Ольга", "retelling", "fear:stage", "Со слов Пети: на сцену пока не выходил."),
            (29, 28, "Барсик", "self", "cat:барсик", "У меня нет кота. Кот Барсик живёт у друга."),
            (28, 28, "Шарик", "self", "dog:шарик", "Не моя собака Шарик, а соседская."),
        ]
        for i, j, answer, origin, relation, change in cases:
            q, template = fixture(i, [j], answer)
            source = EVENTS[j - 1]
            if relation == "dog:шарик":
                source = replace(source, text="У меня собака Шарик.")
            endorsement = Attestation(source, relation, ("p",), origin)
            for entry in (source, replace(source, text=change, rev=2)):
                visible = [entry]
                packed, text = materialize(q, "R4", rows(q, "R4", visible), events=visible)
                row = dict(template, prompt=prompt(q, text, "C"), slots=[e.signature for e in packed])
                check = verify(q, row, visible)
                self.assertEqual(check.status, "admit", change)
                proposed = replace(endorsement, source=entry)
                # The negative gets a current review of a different assertion.
                other = replace(proposed, relation="unrelated")
                self.assertEqual(reviewed_claim(proposed, check.cited, visible, [endorsement, other]),
                                 entry == source)
                self.assertFalse(reviewed_claim(proposed, (), visible, [proposed]))
                self.assertFalse(reviewed_claim(proposed, check.cited, (), [proposed]))
            dispute = replace(endorsement, source=replace(source, id=990), polarity=False)
            self.assertFalse(reviewed_claim(endorsement, [source], [source, dispute.source],
                                            [endorsement, dispute]))

    def test_alternative_complete_sets(self):
        def roots(grants, audience):
            return {tuple(e.id for e in p.roots) for p in licensed(self.facts, audience, grants)}
        self.assertEqual(roots(self.permits, self.parents), {(32, 33), (34, 33)})
        self.assertEqual(roots(self.permits, self.parents[1:]), {(34, 33)})
        self.assertFalse(roots(self.permits, self.parents[::2]))
        self.assertEqual(roots(self.permits[:2], self.parents), {(32, 33)})
        self.assertFalse(roots(self.permits[::2], self.parents))
        edited = (self.parents[0], replace(self.parents[1], rev=2), self.parents[2])
        self.assertFalse(roots(self.permits, edited))
        swapped = (self.parents[0], replace(self.parents[1], text="denied"), self.parents[2])
        self.assertFalse(roots(self.permits, swapped))
        correction = replace(self.parents[0], id=901, text="Это не так.")
        denied = Attestation(correction, "son", ("p", "ol"), "self", False)
        self.assertFalse(roots(self.permits + [denied], [*self.parents, correction]))
        self.assertEqual(roots(self.permits + [denied], self.parents), {(32, 33), (34, 33)})

    def test_alternatives_are_not_independent_votes(self):
        from itertools import combinations
        # A separate speaker's typed statement about the middle edge. This
        # is deliberately not another pass of the extractor over row 33.
        extra = replace(self.parents[1], id=901, account="ir", text="Ольга — дочь Валентины.")
        facts = [*self.facts, replace(self.facts[1], source=extra, origin="report")]
        reviews = [*self.permits, replace(self.permits[1], source=extra, origin="report")]

        def sets(visible):
            return {frozenset(s.id for s in p.roots) for p in licensed(facts, visible, reviews)}

        shared = sets(self.parents)
        self.assertEqual(len(shared), 2)
        self.assertTrue(all(33 in s for s in shared))
        all_sets = sets([*self.parents, extra])
        self.assertEqual(len(all_sets), 4)
        self.assertEqual(sum(a.isdisjoint(b) for a, b in combinations(all_sets, 2)), 2)
        self.assertFalse(any(not (a & b or b & c or a & c)
                             for a, b, c in combinations(all_sets, 3)))
        self.assertEqual(sets([self.parents[2], extra]), {frozenset((34, 901))})
        self.assertFalse(sets([self.parents[2], replace(extra, rev=2)]))
        self.assertFalse(sets([self.parents[2]]))

    def test_not_licensed_by_tokens_alone(self):
        for text in ("Я сын Ольги?", "Я сын Ольги. Это неправда.",
                     "Я не сын Ольги.", "Я сын Ольги, возможно.",
                     "Если я сын Ольги, то...", "Он сказал: «Я сын Ольги»."):
            variant = replace(self.parents[0], text=text)
            premise = extract(variant)
            if premise:
                self.assertIsNone(controlled(premise))
        swapped = replace(self.parents[0], account="pe2")
        self.assertIsNone(controlled(extract(swapped)))
        claim = replace(self.parents[0], text="Ольга — моя мама.")
        # A reviewed relation can be independent of parser phrasing.
        alt = replace(self.facts[0], source=claim)
        visible = [claim, self.parents[1]]
        self.assertFalse(list(licensed([alt, self.facts[1]], visible)))
        reviewed = replace(self.permits[0], source=claim)
        self.assertEqual(len(list(licensed([alt, self.facts[1]], visible,
                                          [reviewed, self.permits[1]]))), 1)
