"""Independent small controls for rank, alternative supports and grounded yield."""

import math
import unittest

from corpus import read
from evaluate import judge, paired, ranking
from test_lab import fixture


class Metrics(unittest.TestCase):
    def test_gain(self):
        target = dict(supports="10+20/30+40")
        top = ranking([40, 30, 20, 10], target)
        self.assertEqual(top, dict(complete=1, rr=1, recall=1, ndcg=1))
        half = ranking([1, 10, 40], target)
        self.assertEqual(half["recall"], 0.5)
        self.assertEqual(half["complete"], 0)
        self.assertEqual(half["rr"], 0.5)
        self.assertAlmostEqual(half["ndcg"], 1 / (math.log2(3) + 1))
        self.assertEqual(ranking([], target), dict(complete=0, rr=0, recall=0, ndcg=0))

    def test_grounded(self):
        gold = read("oracle")[32]
        _, good = fixture(33, [32, 33], "Валентина", [1, 2])
        _, partial = fixture(33, [32, 33], "Валентина", [1])
        _, invalid = fixture(33, [32, 33], "Валентина", [2, 4])
        self.assertEqual(judge(good, gold)["E"]["backed"], 1)
        error = judge(partial, gold)
        self.assertEqual(error["D"]["unbacked"], 1)
        self.assertEqual(error["E"]["rejected_correct"], 1)
        self.assertFalse(judge(invalid, gold)["D"]["accepted"])

    def test_pairs(self):
        # Within-cluster pairs cancel, even if a single question is extreme.
        self.assertEqual(paired([1, -1, 1, -1], ["a", "a", "b", "b"])["ci95"], [0, 0])

    def test_role_formats(self):
        from roles import ask, decode, pair_prompt
        from corpus import EVENTS
        row = dict(id=1, mode="pair", prompt=pair_prompt(EVENTS[0]), finish="stop",
                   output='{"origin":"report","first":1,"second":0}')
        self.assertEqual(decode(row, EVENTS[0]), ("report", [1]))
        row.update(output='{"origin":"self","first":0,"second":1}')
        self.assertIsNone(decode(row, EVENTS[0])[1])
        row.update(mode="C", prompt=ask(EVENTS[0]), output='{"answer":"report","refs":[1]}')
        self.assertEqual(decode(row, EVENTS[0]), ("report", [1]))
