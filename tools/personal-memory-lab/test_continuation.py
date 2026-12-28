import unittest
from dataclasses import replace
from functools import partial

from continuation import suggestion
from corpus import EVENTS, TASKS, frontier

follow = partial(suggestion, continuation_requested=True)


class Continuation(unittest.TestCase):
    def test_follow_up_needs_permission_and_current_sent_source(self):
        q = replace(TASKS[10], question="Я всё-таки сделал это!")
        sent = [EVENTS[7]]
        self.assertIsNone(follow(q, sent))
        self.assertIsNone(suggestion(q, sent, continuation_requested=False, permit_reply=True))
        self.assertIsNone(follow(q, [], permit_reply=True))
        self.assertIsNone(follow(q, sent, revoked={"stage"}, permit_reply=True))
        different = replace(q, focus="eg")
        self.assertIsNone(follow(different, sent, permit_reply=True))
        changed = list(EVENTS)
        changed[7] = replace(EVENTS[7], rev=2)
        self.assertIsNone(follow(q, sent, events=changed, permit_reply=True))
        reply, roots = follow(q, sent, permit_reply=True)
        self.assertIn("Первую строчку не забыл?", reply)
        self.assertEqual(roots, (EVENTS[7].signature,))

    def test_two_stories_do_not_license_a_guess(self):
        q = replace(TASKS[15], question="Ну вот, получилось!")
        for sent in (frontier(q), [EVENTS[16]]):
            self.assertEqual(follow(q, sent, permit_reply=True), ("Что именно получилось?", ()))

    def test_inactive_or_silent(self):
        for i in [13, 15, 19, 65]:
            q = TASKS[i-1]
            self.assertIsNone(follow(q, frontier(q), permit_reply=True))
