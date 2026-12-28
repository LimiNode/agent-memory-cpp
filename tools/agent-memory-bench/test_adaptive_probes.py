"""Negative controls with no external model or QA data."""
from collections import Counter
import json
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import TestCase, main

import adaptive_qa_eval as qa
from adaptive_reference_cost import Bridges, joins, replace, trial
from adaptive_reference_holdout import build


class PinnedCost(TestCase):
    def test_recorded_navigation(self):
        path = (Path(__file__).resolve().parents[2] /
                "guides/experiments/adaptive-derived-cost.receipt.json")
        self.assertEqual(trial(), json.loads(path.read_bytes())["navigation"])


class Replacement(TestCase):
    def setUp(self):
        self.raw = {"A.md": b"[one](B.md)", "B.md": b"[old](C.md)", "C.md": b"", "D.md": b""}
        self.ids = {key: key for key in self.raw}
        self.index = build(self.ids, self.raw, materialize=False)

    def test_move_or_drop_last_edge(self):
        for body in (b"[new](D.md)", b""):
            ids = {**self.ids, "B.md": "v2"}
            raw = {**self.raw, "B.md": body}
            updated = replace(ids, raw, "B.md", self.index)
            self.assertEqual(updated, build(ids, raw, materialize=False))
            self.assertEqual(self.index, build(self.ids, self.raw, materialize=False))

    def test_create_first_edge(self):
        changed = {**self.ids, "D.md": "v2"}
        raw = {**self.raw, "D.md": b"[first](A.md)"}
        self.assertEqual(replace(changed, raw, "D.md", self.index),
                         build(changed, raw, materialize=False))

    def test_reject_cross_revision_and_remove_all_dependencies(self):
        one, two = next(joins(self.index[1], self.index[1], Counter()))
        for name in self.raw:
            cache, work = Bridges(), Counter()
            with self.assertRaises(ValueError):
                cache.add(one, (two[0], "other", *two[2:]), work)
            cache.add(one, two, work)
            original = cache.bytes
            cache.add(one, two, work)
            self.assertEqual(work["adds"], 1)
            cache.invalidate(name, work)
            if name == "D.md":
                self.assertEqual(cache.bytes, original)
            else:
                self.assertFalse(any(cache.reverse.values()) or cache.by_key)
                self.assertEqual(cache.bytes, 0)
                self.assertEqual(work["removed"], original)


class DistractorQA(TestCase):
    def setUp(self):
        self.row = dict(id="1", type="bridge", question="Who wrote Title?",
                        context=dict(title=["Title", "A Name", "Noise"],
                                     sentences=[["By A Name."], ["Person."], ["Other."]]),
                        supporting_facts=dict(title=["Title", "A Name"], sent_id=[0, 0]),
                        answer="A Name")

    def test_exact_answer_needs_its_evidence(self):
        partial = qa.grade(self.row, [("Title", 0)], "A Name")
        self.assertEqual((partial["em"], partial["support"], partial["joint"]), (1, 0, 0))
        for guess in ("", "Unknown!", "The", "no"):
            self.assertFalse(qa.grade(self.row, [], guess)["em"])
        self.assertEqual(qa.grade({**self.row, "answer": "yes"}, [], "yes and no")["f1"], 0)

    def test_refuse_changed_reference(self):
        docs = qa.pool(self.row["context"])
        row, = qa.links("Title", docs)
        qa.validate_link("Title", row, docs)
        for key in ("Title", "A Name"):
            with self.assertRaises(ValueError):
                qa.validate_link("Title", row, {**docs, key: ["Not the same."]})
        with self.assertRaises(ValueError):
            qa.pool(dict(title=["A", "A"], sentences=[["1"], ["2"]]))

    def test_end_to_end_and_changed_receipts(self):
        def answer(prompt):
            return dict(text="A Name", prompt=qa.digest(prompt), tokens_in=5, tokens_out=2, seconds=.1)
        rows = [self.row]
        results = list(qa.execute(rows, answer))
        self.assertFalse(results[0]["evidence"])
        with TemporaryDirectory() as work:
            path = Path(work) / "samples.jsonl"

            def check(samples):
                path.write_text("".join(json.dumps(s)+"\n" for s in samples), encoding="utf-8")
                return qa.verify(rows, path)["arms"]
            arms = check(results)
            self.assertEqual(arms["follow"]["calls"], 2)
            self.assertTrue(all(arms[x]["joint"] for x in ("role", "lazy", "eager", "second")))
            self.assertEqual(arms["closed"]["joint"], 0)
            self.assertGreater(arms["second"]["popularity_written"], 0)
            self.assertEqual(arms["second"]["written"], 0)
            with self.assertRaises(ValueError):
                qa.verify(rows, path, "0"*64)
            for bad in (results[:-1], list(reversed(results)),
                        [*results[:-1], {**results[-1], "evidence": []}]):
                with self.assertRaises(ValueError):
                    check(bad)
            results[-1]["calls"][0]["prompt"] = "wrong"
            with self.assertRaises(ValueError):
                check(results)


if __name__ == "__main__":
    main()
