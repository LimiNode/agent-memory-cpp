from functools import partial
import unittest

from corpus import EVENTS, TASKS, frontier
from policy_control import explicit_template, population
from search import materialize, retrieve


class ExplicitAccess(unittest.TestCase):
    def setUp(self):
        self.q = TASKS[52]
        self.scope = explicit_template(self.q)
        self.approve = partial(population, self.q, EVENTS, grants=self.scope,
                               country="XX", role="member")

    def test_explicit_matches_panel(self):
        for q in TASKS:
            requested = explicit_template(q)
            self.assertEqual(frontier(q), population(q, EVENTS, requested,
                             grants=requested, country="XX", role="member"))

    def test_defaults(self):
        for scopes, default in [([], None), ([], ""), ([], "closed"),
                                (["stage"], "club"), (["stage", "closed"], None)]:
            with self.assertRaises(ValueError):
                self.approve(scopes, default)
        self.assertEqual(self.approve([], "dm:p"), frontier(self.q, policy="same"))
        self.assertEqual(self.approve(["stage"], "stage"), self.approve([], "stage"))
        self.assertLess(len(self.approve([], "stage")), len(self.approve(self.scope)))
        self.assertEqual(self.approve(self.scope, cross=False), frontier(self.q, policy="same"))

    def test_metadata_and_role_change(self):
        cactus = EVENTS[49]
        for value in (None, float("nan"), 0.69, 1.5):
            self.assertFalse(self.approve(self.scope, minimum=0.7,
                                          trust={cactus.signature: value}))
        self.assertFalse(self.approve(self.scope, minimum=0.1))
        eligible = self.approve(self.scope, minimum=0.7, trust={cactus.signature: 0.7})
        self.assertEqual(eligible, (cactus,))
        for arm in ("R0", "R2", "R3", "D", "R4", "formal", "link"):
            selected = retrieve(self.q, arm, {}, "lexical", events=eligible)
            self.assertEqual([r.source for r in selected], [cactus])
            for refusal in (dict(role="guest"), dict(role=None), dict(country="YY"),
                            dict(country=None), dict(minimum=0.8)):
                denied = self.approve(self.scope, **refusal)
                self.assertFalse(retrieve(self.q, arm, {}, "lexical", events=denied))
                self.assertEqual(materialize(self.q, arm, selected, events=denied), ([], ""))
