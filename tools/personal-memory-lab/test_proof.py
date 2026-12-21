import unittest
from dataclasses import replace

from corpus import EVENTS
from projection import extract
from proof import Attestation, controlled, licensed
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
