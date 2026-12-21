"""Fast controls on synthetic sources; no weights or external service needed."""

import json
import unittest
from dataclasses import replace

import numpy as np

from corpus import EVENTS, TASKS, frontier, read
from lifecycle import Session, commit_if_current
from projection import derive, employer, extract, possible_links, stories
from receipts import Claim, action_claim, licenses, references, verify
from run import prompt
from search import ARMS, inputs, materialize, retrieve, rows
from view import View


def fixture(question, sources, answer, refs=(1,)):
    """Force an adversarial output; do not use model answers to define controls."""
    q = TASKS[question - 1]
    pool = {r.source.id: r for r in rows(q, "R4")}
    events, text = materialize(q, "R4", [pool[i] for i in sources])
    return q, dict(id=q.id, mode="C", arm="R4", prompt=prompt(q, text, "C"),
                   slots=[e.signature for e in events], finish="stop",
                   output=json.dumps(dict(answer=answer, refs=refs)))


def facts(q, events=EVENTS):
    return list(filter(None, map(extract, frontier(q, events))))


class Contract(unittest.TestCase):
    def test_denominators(self):
        self.assertEqual(len(TASKS), 80)
        for q, gold in zip(TASKS, read("oracle"), strict=True):
            self.assertEqual(q.id, int(gold["id"]))
            if gold["supports"] != "-":
                roots = set(map(int, gold["supports"].replace("/", "+").split("+")))
                self.assertLessEqual(roots, {e.id for e in frontier(q)})

    def test_author_subject_observer(self):
        reported, inferred, retold, quoted, own = map(extract, EVENTS[:5])
        self.assertEqual([f.origin for f in (reported, inferred, retold, quoted, own)],
                         ["report", "hypothesis", "retelling", "quote", "self"])
        self.assertEqual(reported.source.author, "eg")
        self.assertEqual(reported.subjects, ("p",))
        self.assertEqual(reported.source.observer, "bot")
        self.assertEqual((retold.quoted, quoted.quoted), ("p", "ira"))
        self.assertEqual(extract(EVENTS[38]).subjects, ("p", "ira"))
        self.assertEqual(extract(EVENTS[39]).subjects, ("p", "eg"))
        self.assertIsNone(extract(EVENTS[40]))
        self.assertNotEqual(EVENTS[42].author, EVENTS[43].author)
        self.assertEqual(EVENTS[43].author, EVENTS[45].author)
        self.assertIsNone(EVENTS[44].author)

    def test_scoped_negation(self):
        ivan = EVENTS[35]
        nested = "SAY(iv,NOT(arrival(p)))"
        self.assertEqual(extract(ivan).formula(), nested)
        self.assertTrue(licenses(Claim("says", "p", nested, "iv"), [ivan]))
        self.assertFalse(licenses(Claim("says", "p", nested, "p"), [ivan]))
        self.assertFalse(licenses(Claim("self", "p", "denial"), [ivan]))
        self.assertFalse(licenses(Claim("self", "p", "denial"), []))
        self.assertFalse(licenses(Claim("school", "p", "yes"), EVENTS[31:34]))
        self.assertFalse(licenses(Claim("self", "p", "fear"), EVENTS[:4]))
        self.assertTrue(licenses(Claim("self", "p", "fear"), [EVENTS[4]]))

    def test_support_sets(self):
        q = TASKS[33]
        def proofs(events):
            return {tuple(e.id for e in p.roots) for p in derive(facts(q, events))}
        self.assertEqual(proofs(EVENTS), {(32, 33), (34, 33)})
        change = list(EVENTS)
        change[31] = replace(change[31], rev=2, text="Ошибка, я не её сын.")
        self.assertEqual(proofs(change), {(34, 33)})
        change[32] = replace(change[32], rev=2, deleted=True)
        self.assertFalse(proofs(change))
        self.assertFalse(proofs([replace(EVENTS[31], text="Возможно, Петя — сын Ольги."),
                                 EVENTS[32]]))
        self.assertFalse(proofs([EVENTS[31], replace(EVENTS[32], chat="closed")]))
        self.assertNotEqual(proofs(EVENTS), proofs([EVENTS[32]]))

    def test_story_and_silence(self):
        def state(index):
            q = TASKS[index - 1]
            return stories(facts(q), q.focus, q.day)
        self.assertEqual(state(11)["stage"][:2], ("open", True))
        self.assertEqual(state(13)["stage"][:2], ("done", False))
        self.assertEqual(state(14)["stage"][:2], ("reopen", True))
        self.assertEqual(state(15)["stage"][:2], ("reopen", False))
        self.assertEqual(state(65)["driving"][:2], ("open", False))
        self.assertEqual(len(possible_links(facts(TASKS[15]), "dasha", 8)), 2)
        self.assertEqual(state(17)["thesis"][0], "delay")
        self.assertEqual(state(18)["run"][0], "cancel")
        self.assertEqual(state(19)["thesis"][0], "change")
        self.assertEqual(state(59)["loan"][0], "promise")
        self.assertEqual(state(60)["loan"][0], "done")
        self.assertEqual(state(61)["loan"][0], "reopen")
        self.assertEqual(state(62)["study"][0], "done")
        self.assertEqual(state(63)["study"][0], "reopen")
        self.assertEqual(state(67)["trip"][0], "change")

    def test_effective_and_observation_time(self):
        def job(seen, effective):
            q = replace(TASKS[19], day=seen)
            f = employer(facts(q), "nick", effective)
            return f and f.source.id
        self.assertEqual(job(76, 76), 22)
        self.assertIsNone(job(78, 76))
        self.assertIsNone(job(160, 160))
        self.assertIsNone(job(205, 205))
        self.assertEqual(job(320, 320), 26)
        self.assertEqual(job(320, 74), 22)
        self.assertIsNone(job(320, 75))

    def test_receipt_mutants(self):
        for question, source, answer in ((28, 28, "Барсик"), (2, 1, "да"),
                                         (30, 30, "шахматы"), (12, 8, "нет"),
                                         (32, 31, "да")):
            q, row = fixture(question, [source], answer)
            self.assertEqual(references(q, row).status, "admit")
            self.assertEqual(verify(q, row).status, "unproved")
        q, row = fixture(29, [28], "Барсик")
        self.assertEqual(verify(q, row).status, "admit")
        altered = list(EVENTS)
        altered[27] = replace(EVENTS[27], deleted=True)
        self.assertEqual(verify(q, row, altered).status, "missing")
        altered[27] = replace(EVENTS[27], rev=2)
        self.assertEqual(verify(q, row, altered).status, "stale")
        self.assertEqual(verify(q, row, revoked={"club"}).status, "denied")
        self.assertEqual(verify(q, dict(row, prompt="no citation here")).status, "not_sent")
        for refs in ([], [0], [1, 1], [True], [1, 2], [-1], ["1"]):
            self.assertNotEqual(references(*fixture(29, [28], "Барсик", refs)).status, "admit")
        self.assertEqual(verify(*fixture(33, [32, 33], "Валентина", [1, 2])).status, "admit")
        self.assertEqual(verify(*fixture(33, [32, 33], "Валентина")).status, "unproved")

    def test_actions(self):
        journal = [dict(action="write", seq=1, ok=False), dict(action="search", seq=4, ok=True)]
        self.assertFalse(action_claim("write", 5, journal))
        self.assertFalse(action_claim("search", 5, []))
        self.assertFalse(action_claim("search", 4, journal))
        self.assertTrue(action_claim("search", 5, journal))

    def test_partition_and_transport(self):
        for q in TASKS:
            same = frontier(q, policy="same")
            cross = frontier(q)
            self.assertTrue(all(e.chat == q.chat for e in same))
            self.assertTrue(set(same) <= set(cross))
            self.assertEqual([e.id for e in cross], [e.id for e in frontier(q, policy="moved")])
        self.assertNotIn(50, {e.id for e in frontier(TASKS[51])})
        self.assertIn(50, {e.id for e in frontier(TASKS[52])})
        self.assertNotIn(51, {e.id for e in frontier(TASKS[53])})
        self.assertNotIn(53, {e.id for e in frontier(TASKS[54])})
        self.assertNotIn(55, {e.id for e in frontier(TASKS[57])})
        self.assertIn(8, {e.id for e in frontier(TASKS[10])})
        self.assertNotIn(8, {e.id for e in frontier(TASKS[10], policy="same")})
        self.assertFalse(frontier(replace(TASKS[0], viewer="anonymous")))
        self.assertFalse(frontier(replace(TASKS[0], chat="dm:ira")))
        self.assertFalse(frontier(TASKS[0], revoked={"dm:p"}))

    def test_cache_and_late_jobs(self):
        cache = Session()
        q = TASKS[10]
        active = cache.get(q, EVENTS)
        self.assertIn(8, active.by_source)
        self.assertIs(active, cache.get(q, EVENTS))
        self.assertNotIn(8, cache.get(q, EVENTS, revoked={"stage"}).by_source)
        self.assertNotIn(8, cache.get(q, EVENTS, "same").by_source)
        self.assertNotIn(8, cache.get(TASKS[16], EVENTS).by_source)
        changed = list(EVENTS)
        changed[7] = replace(changed[7], rev=2, text="Забег отменён.")
        self.assertFalse(commit_if_current(active, EVENTS[7], frontier(q, changed)))
        self.assertTrue(commit_if_current(active, changed[7], frontier(q, changed)))
        self.assertEqual(active.sections, View(frontier(q, changed)).sections)
        active.drop(8)
        changed[7] = replace(changed[7], rev=3, deleted=True)
        self.assertFalse(commit_if_current(active, EVENTS[7], frontier(q, changed)))
        self.assertEqual(active.sections, View(frontier(q, changed)).sections)

    def test_denied_top_hit(self):
        import faiss
        faiss.omp_set_num_threads(1)
        q = replace(TASKS[51], question="кактус сцене Сапфир")
        hidden = replace(EVENTS[49], id=901, text=q.question)
        # No vector for the hidden row: trying to score it would also fail.
        vector = np.eye(1, 16, dtype=np.float32)[0]
        vec = {s: vector for s in inputs([q])}
        for backend in ("lexical", "dense", "ann", "hybrid"):
            for arm in (*ARMS, "R5"):
                audit = []
                first = retrieve(q, arm, vec, backend)
                second = retrieve(q, arm, vec, backend, events=(hidden, *EVENTS), trace=audit)
                self.assertNotIn(hidden.signature, audit)
                self.assertEqual(first, second)
                self.assertNotIn("Сапфир", materialize(q, arm, second)[1])
                self.assertEqual(materialize(q, arm, second, revoked={"stage"}), ([], ""))
        moved = replace(hidden, chat=q.chat)
        self.assertIn(moved, frontier(q, [moved]))
        self.assertEqual(retrieve(q, "R0", {}, "lexical", events=[moved])[0].source, moved)

    def test_structural_limits(self):
        q = TASKS[52]
        pool = rows(q, "R4")
        source = next(row for row in pool if row.source.id == 50)
        changed = replace(source.source, text="x" * 1400, rev=2)
        self.assertEqual(materialize(q, "R4", [source], events=[changed]), ([], ""))
        self.assertEqual(materialize(q, "R4", rows(q, "R4", [changed]), events=[changed]), ([], ""))
        self.assertNotIn(50, {r.source.id for r in rows(TASKS[51], "R4")})




class Delivery(unittest.TestCase):
    def test_self_reports_bind_this_result_not_the_last_success(self):
        from release import action_receipt, bind
        q, row = fixture(29, [28, 1], "Барсик")
        cat, report = EVENTS[27], EVENTS[0]
        sent = bind(q, row)
        item = dict(request=q, call="a", action="search", status="ok", returned=(cat, report),
                    start=2, finish=3)

        def claim(verb, journal, source=cat, **options):
            return action_receipt(q, "a", 4, journal, verb, source, sent, **options)

        self.assertTrue(claim("checked", [item]))
        empty = dict(item, returned=(), status="not_found")
        self.assertTrue(claim("checked", [empty]))
        self.assertFalse(claim("provided", [empty]))
        self.assertTrue(claim("provided", [item], report))
        self.assertFalse(claim("authored", [item], report))
        self.assertTrue(claim("authored", [item]))
        self.assertFalse(claim("authored", [item], revoked={"club"}))
        self.assertFalse(claim("provided", [dict(item, returned=(report,))]))
        self.assertFalse(claim("provided", [dict(item, returned=(EVENTS[1],))], EVENTS[1]))
        for invalid in [[], [item, item], [dict(item, finish=4)],
                        [dict(item, start=3)], [dict(item, request=TASKS[27])],
                        [dict(item, call="b"), dict(item, status="failed")]]:
            self.assertFalse(claim("checked", invalid))
        self.assertFalse(claim("saved", [item]))
        save = dict(item, action="write", committed=True, returned=(cat,))
        self.assertTrue(claim("saved", [save]))
        self.assertFalse(claim("saved", [dict(save, committed=False)]))
        self.assertFalse(claim("saved", [dict(save, status="failed")]))
        self.assertFalse(claim("provided", [save]))

    def test_planner_dependencies_are_not_answer_citations(self):
        from release import bind, plan_current, plan_dependency, release, staged
        q, first = fixture(29, [1, 28], "Барсик")
        plan = plan_dependency(q, dict(first, mode="plan", question=q.question, output="Кот?"))
        _, second = fixture(29, [28], "Барсик")
        answer = dict(second, arm="R5", plan="Кот?")
        sent = bind(q, answer)
        self.assertEqual(staged(q, answer, sent, plan).status, "admit")
        self.assertEqual(staged(q, answer, sent, None).status, "outdated")
        self.assertEqual(staged(q, dict(answer, plan="other"), sent, plan).status, "wrong_request")
        self.assertFalse(plan_current(replace(q, viewer="eg"), plan))
        self.assertEqual(release(q, answer, sent, revoked={"stage"}).status, "admit")
        self.assertEqual(staged(q, answer, sent, plan, revoked={"stage"}).status, "outdated")
        self.assertEqual(staged(q, answer, sent, plan, EVENTS[1:]).status, "outdated")
        self.assertEqual(staged(q, answer, sent, plan, revoked={"closed"}).status, "admit")
        fake = dict(answer, output=json.dumps(dict(answer="Барсик", refs=[2])))
        self.assertEqual(staged(q, fake, sent, plan).status, "bad_slot")

    def test_release_checks_uncited_dependencies(self):
        from release import bind, release
        q, row = fixture(29, [28, 1], "Барсик")
        bound = bind(q, row)
        self.assertEqual(release(q, row, bound).status, "admit")
        self.assertEqual(release(q, row, bound, revoked={"stage"}).status, "outdated")
        self.assertEqual(release(q, row, bound, revoked={"club"}).status, "outdated")
        self.assertEqual(release(q, row, bound, revoked={"closed"}).status, "admit")
        modified = list(EVENTS)
        modified[0] = replace(modified[0], account="ol")
        self.assertEqual(release(q, row, bound, modified).status, "outdated")
        self.assertEqual(release(q, row, bound, modified[1:]).status, "outdated")
        self.assertEqual(release(replace(q, viewer="eg"), row, bound).status, "wrong_request")
        edited = dict(row, prompt=row["prompt"].replace("Егор", "Петя"))
        self.assertEqual(release(q, edited, bound).status, "not_sent")


if __name__ == "__main__":
    unittest.main()
