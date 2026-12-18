"""Small counterexamples for the unsealed, offline selection experiment."""
import unittest

import numpy as np

from r4_selection_audit import attribute, choose, native_record
from r4_rolling_selection import live_heads, verify_timeline


class Attribution(unittest.TestCase):
    def test_paired_rolling_contract(self):
        # A reordered cut, lost visit or different surviving ID must fail
        # even when the aggregate number of hits stays the same.
        cuts = [{"hits": 1, "visits": 3}, {"hits": 1, "visits": 5}]
        digest = "2b5ab4af724238bec07808cd817f8d8c0d5b3bc2e8f55bf342f0b7e17033b94f"
        pins = ("rows", digest)
        verify_timeline(cuts, "rows", pins)
        with self.assertRaises(ValueError):
            verify_timeline(cuts[::-1], "rows", pins)
        with self.assertRaises(ValueError):
            verify_timeline(cuts, "different", pins)
        cuts[1]["visits"] -= 1
        with self.assertRaises(ValueError):
            verify_timeline(cuts, "rows", pins)

    def test_suppress_before_coarse_and_rank_ties_by_live_uid(self):
        # Physical rows 2,0,1 are in UID order. Suppressing row 2 changes
        # the winning cell; it must not influence the new coarse mean.
        vectors = np.array([[1.], [2.], [10.]])
        live = np.array([2, 0, 1])
        uids = np.array([6, 8, 3])
        stream = [{1: np.array([2, 0]), 2: np.array([1])}]
        heads = live_heads(stream, live, uids, vectors, np.ones(1), {3}, np.array([10., 1., 2.]))
        self.assertEqual([x.tolist() for x in heads], [[2], [1]])

    def test_native_must_charge_and_match_the_ordered_cut(self):
        ids = list(range(11))
        finals = [ids[:10]]*4
        prefix = "5 r4 1 1 22 11 2 0.1 2.0 0.3 0.4 0.5 0.6 0.7"
        def verify(text, docs=ids):
            line = text + " " + " ".join(map(str, docs+ids+sum(finals, [])))
            return native_record(line, 5, "r4", True, True, (22, 2), 11, ids, ids, finals)
        self.assertEqual(verify(prefix)[0], 11)
        with self.assertRaises(ValueError):
            verify(prefix, ids[::-1])
        for bad in ["22 10 2", "22 11 3", "23 11 2", "22 11 2 nan"]:
            with self.assertRaises(ValueError):
                verify(prefix.replace("22 11 2", bad))

    def test_loss_belongs_to_first_missing_stage(self):
        target = list(range(10))
        self.assertEqual(attribute(target, range(1, 200), range(2, 200),
                                   range(3, 131), range(4, 14)), (1, 1, 1, 1, 6))

    def test_no_resurrection_or_duplicate_credit(self):
        for final in [list(range(10)), [3]*10, list(range(4, 13))]:
            with self.assertRaises(ValueError):
                attribute(range(10), range(1, 200), range(2, 200), range(3, 131), final)

    def test_skip_merge_budget_and_tie(self):
        groups = [np.array([3, 4, 2, 0]), np.array([3, 1, 5, 6])]
        # Two prefix hits for 3, 4 is suppressed. No tail score may be consulted.
        scores = np.array([np.nan, 1., np.nan, 1., 9., np.nan, np.nan])
        got, work = choose(groups, scores, {4}, 2, 3, 1, 2)
        self.assertEqual(got, [1, 3, 2])
        self.assertEqual(work, (4, 1))
        self.assertEqual(choose(groups, scores, {4}, 2, 3, 0, 2)[0], [1, 3])
        self.assertEqual(choose(groups, scores, {4}, 2, 3, 1, 0)[0], [3])
        with self.assertRaises(ValueError):
            choose(groups, scores, set(), 2, 3, 1, 4)


if __name__ == "__main__":
    unittest.main()
