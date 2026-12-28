"""Independent small controls for rank, alternative supports and grounded yield."""

import math
import unittest

from corpus import NAMES, TASKS, frontier, read
from evaluate import alternatives, judge, paired, ranking
from receipts import norm, references, verify
from test_lab import fixture


class Metrics(unittest.TestCase):
    def test_numeric_day_receipt_requires_exact_bytes(self):
        from unittest.mock import Mock
        from replay import match
        day = {7: [16], 30: [16], 365: [62]}
        path = Mock()
        original = b'{"7": [16], "30": [16], "365": [62]}\n'
        path.read_bytes.return_value = original
        match(path, day)
        for variant in (original.replace(b"62", b"16"), original.rstrip(),
                        b'{"30": [16], "365": [62], "7": [16]}\n'):
            path.read_bytes.return_value = variant
            with self.assertRaises(ValueError):
                match(path, day)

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

    def test_receipt_limits_on_the_original_panel(self):
        # Use the oracle to manufacture evaluations, never as verifier input.
        vocabulary = set(NAMES.values()) | {
            "да", "нет", "внук", "Барсик", "Шарик", "Альфа", "Бета", "Гамма",
            "в Перми", "в Уфе", "скрипка", "труба"}
        counts = dict(supports=0, admitted=0, wrong_source=0, wrong_answer=0)
        for q, label in zip(TASKS, read("oracle"), strict=True):
            targets = alternatives(label)
            keys = label["accepted"].split("|")
            invalid = {norm(x) for x in vocabulary} - {norm(y) for y in keys}
            for roots in targets:
                args = (q.id, sorted(roots))
                refs = list(range(1, len(roots) + 1))
                if keys != ["?"]:
                    counts["supports"] += 1
                    counts["admitted"] += verify(*fixture(*args, keys[0], refs)).status == "admit"
                for answer in sorted(invalid):
                    pair = fixture(*args, answer, refs)
                    self.assertEqual(references(*pair).status, "admit")
                    self.assertEqual(verify(*pair).status, "unproved", (q.id, roots, answer))
                    counts["wrong_answer"] += 1
            if keys != ["?"]:
                for event in frontier(q):
                    if {event.id} in targets:
                        continue
                    pair = fixture(q.id, [event.id], keys[0])
                    self.assertEqual(references(*pair).status, "admit")
                    self.assertEqual(verify(*pair).status, "unproved", (q.id, event.id))
                    counts["wrong_source"] += 1
        self.assertEqual(counts, dict(supports=67, admitted=19, wrong_source=1162, wrong_answer=2340))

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
