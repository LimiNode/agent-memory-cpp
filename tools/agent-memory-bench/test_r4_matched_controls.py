"""Small offline negative controls; no sealed inputs or model execution."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np

from r4_confirmation import ids, judged
from r4_drift_replay import replay
from r4_drift_full_pass import audit_live, winners
from r4_stage_losses import separate
from r4_drift_stream import audit_overlay
from r4_screen_stream import DELETE, INSERT, UPDATE
from r4_match_codes import windows
from r4_match_bounds import certify
from r4_match_quality import refine, sorted_top
from r4_match_recode import chunk
from r4_match_summary import PIN, eq, replay as matrix_replay, summarize_route
from r4_match_cascade import checked
from r4_matched_k1 import wide_scores
from r4_matched_sweep import choose, layout
from r4_match_visits import price, within
from r4_reindex import build, decode
from r4_screen_inputs import sha
from r4_screen_verify_codecs import normalized


class MatchedControls(unittest.TestCase):
    def test_stripes(self):
        means = np.arange(65537, dtype=np.int32)
        def fake(args, name, part, q):
            self.assertEqual(name, "stream-" + str(part[0]))
            return dict(thq=part[None, :], tqpq=-part[None, :])

        with patch("r4_matched_k1.native", side_effect=fake) as run:
            data = wide_scores(None, "stream", means, None)
            self.assertEqual(run.call_count, 2)
        self.assertEqual(choose(data["thq"][0], 2).tolist(), [65536, 65535])
        self.assertEqual(choose(data["tqpq"][0], 2).tolist(), [0, 1])

    def test_native_replay(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            for tag in ("k1", "k2"):
                base = root / (tag+"-test-7")
                base.mkdir()
                for file, count in (("means", 1536), ("queries", 256), ("rows", 1984)):
                    (base/file).write_bytes(bytes(count))
                receipt = dict(binary=tag, queries=sha(base/"queries"), means=sha(base/"means"),
                               rows=1, sha256=sha(base/"rows"), max_pq_error=0, interval_queries=152)
                (base/"receipt.json").write_text(json.dumps(receipt), encoding="utf-8")
            with patch.dict(PIN, {"queries.f32": receipt["queries"]}):
                self.assertEqual(matrix_replay(root, "test", 7, "k2")["first_binary"], "k1")
                for field, value in (("interval_queries", 3), ("max_pq_error", .1),
                                     ("rows", 2), ("sha256", "0"*64), ("binary", "k1")):
                    with self.subTest(field=field), self.assertRaises(ValueError):
                        (base/"receipt.json").write_text(json.dumps({**receipt, field: value}),
                                                        encoding="utf-8")
                        matrix_replay(root, "test", 7, "k2")

    def test_sweep_totals(self):
        axes = (4096, 2, 128)
        row = dict(depth=4096, streams=2, target=128, reached=1, unique=135, visits=141,
                   duplicate=6, coarse=10, hits=9, clipped=8, refine=10240, postings=15)
        sample = {k: np.full(152, v) for k, v in row.items()}
        sample["q"] = np.arange(152)
        totals = summarize_route(sample, *axes)
        self.assertEqual(totals, [152*i for i in (1, 10, 8, 9, 10240, 141, 135, 15)])
        for field, value in (("q", 1), ("visits", 140), ("hits", 7), ("coarse", 8),
                             ("reached", 0), ("streams", 3)):
            with self.subTest(field=field), self.assertRaises(ValueError):
                bad = dict(sample)
                bad[field] = sample[field].copy()
                bad[field][0] = value
                summarize_route(bad, *axes)
        with self.assertRaisesRegex(ValueError, "loss drift"):
            eq(dict(mean=0., worst=.3), dict(mean=0., worst=0.))

    def test_numeric_refusal(self):
        order = np.arange(32)[::-1]
        same = np.zeros(32)
        never = lambda _: self.fail("read outside budget")
        # A tie between exact endpoints needs no reads. Overlapping
        # intervals with indistinguishable leaders do not license a tie.
        self.assertEqual(certify(order, same, same, never, 0), (list(range(10)), 0))
        self.assertEqual(certify(order, same, same+1, never, 0), (None, 0))
        self.assertEqual(certify(order, same, same+1, lambda _: 0), (None, 20))
        with self.assertRaisesRegex(ValueError, "invalid bound"):
            certify(order, same, same+1, lambda _: 2)
        with self.assertRaisesRegex(ValueError, "repeated ordinal"):
            certify(order//2, same, same, never)
        for invalid in (-1, np.inf, np.nan):
            with self.assertRaisesRegex(ValueError, "interval"):
                certify(order, same, same+invalid, never)

    def test_certified_order(self):
        rng = np.random.default_rng(1401)
        for n in (11, 64, 128, 256, 512):
            for step in (0., .001, .1, 1.):
                for _ in range(10):
                    ids = rng.permutation(n)
                    exact = rng.normal(size=n)
                    error = rng.random(n)*step
                    estimate = exact+rng.uniform(-1, 1, n)*error
                    reads = []
                    def lookup(i):
                        self.assertNotIn(i, reads)
                        reads.append(i)
                        return exact[i]
                    ranked, cost = certify(ids, estimate, error, lookup)
                    self.assertEqual(len(reads), cost)
                    if ranked is None:
                        self.assertEqual(cost, 20)
                    else:
                        self.assertEqual(ranked, ids[np.lexsort((ids, -exact))[:10]].tolist())

    def test_recovered_visibility(self):
        heads = {1: 0, 3: 1}
        log = np.array([[3, UPDATE], [4, INSERT], [4, UPDATE], [1, DELETE]])
        result, high = replay(log, heads, 2, 3)
        self.assertEqual((result, high), ({3: 2, 4: 4}, 4))
        for bad in ([[3, DELETE], [3, INSERT]], [[2, INSERT]], [[1, UPDATE]], [[4, 17]]):
            with self.assertRaises(ValueError):
                replay(np.array(bad), result, 6, high)
        previous = [{0: np.array([0, 1])}]
        visible = np.array([2, 4])
        mask = np.array([False, False, True, False, True, False])
        ids = np.array([1, 3, 3, 4, 4, 1])
        audit_overlay(previous, visible, mask, visible, ids)
        for invalid in ([2], [2, 2], [2, 3], [2, 4, 0], [1, 4]):
            with self.assertRaisesRegex(ValueError, "duplicate or stale"):
                audit_overlay(previous, visible, mask, np.array(invalid), ids)

    def test_full_pass_visibility_and_ties(self):
        log = np.array([[8, INSERT], [2, INSERT], [3, INSERT], [8, UPDATE],
                        [3, DELETE], [9, INSERT], [10, INSERT]])
        live = np.array([3, 5, 6, 1])
        self.assertEqual(audit_live(log, live).tolist(), [1, 3, 5, 6])
        for bad in ([0, 5, 6, 1], [3, 5, 6, 1, 2], [3, 5, 6, 1, 4], [3, 3, 6, 1], [3, 5, 6]):
            with self.assertRaisesRegex(ValueError, "missing, stale or duplicate"):
                audit_live(log, np.array(bad))
        scores = np.array([100., 2., 4., 2., 0., 3., 1.])
        self.assertEqual(winners(scores, log[:, 0], live, {9}, 2).tolist(), [1, 3])
        for invalid in (np.nan, np.inf, -np.inf):
            scores[3] = invalid
            with self.assertRaisesRegex(ValueError, "incomplete eligible"):
                winners(scores, log[:, 0], live, {9}, 2)

    def test_distinct_stage_losses(self):
        route = list(range(1, 150))
        keep = route[1:129]
        final = keep[1:11]
        teacher = list(range(10))
        self.assertEqual(separate(teacher, route, keep, final),
                         dict(missed_route=1, lost_filter=1, lost_final=1, retained=7))
        for rows in (route + [5], route[3:], list(range(1025))):
            with self.assertRaisesRegex(ValueError, "changed candidate"):
                separate(teacher, rows, keep, final)
        for rows in (final[:-1], [1]+final[1:], [4]+final[1:]):
            with self.assertRaisesRegex(ValueError, "changed candidate"):
                separate(teacher, route, keep, rows)

    def test_resume(self):
        def fail():
            self.fail("attempted to re-encode or conceal corrupt data")

        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            args = (directory, "frozen", 3, 5, 2)
            path, receipt = chunk(*args, lambda: np.ones((2, 5), "u1"))
            self.assertEqual(chunk(*args, fail), (path, receipt))
            with self.assertRaisesRegex(ValueError, "resume block"):
                chunk(directory, "frozen", 3, 4, 2, fail)
            path.write_bytes(b"0123456789")
            with self.assertRaisesRegex(ValueError, "resume block"):
                chunk(*args, fail)
            path.with_suffix(".json").unlink()
            with self.assertRaisesRegex(ValueError, "incomplete block"):
                chunk(*args, fail)
            with self.assertRaisesRegex(ValueError, "width"):
                chunk(directory, "other", 3, 5, 2, lambda: np.ones((2, 5), "i8"))

    def test_qrels(self):
        with self.assertRaisesRegex(ValueError, "duplicate id"):
            ids(["a", "a"])
        docs, queries = ids(["a", "b", "c"]), ids(["a", "z"])
        yes, no = ("a", "c", "1"), ("a", "b", "0")
        keys, pos, seen = judged(docs, queries, [yes, no])
        self.assertEqual((keys, pos, seen), (["a"], [[2]], {"a": {"b": 0, "c": 1}}))
        for bad in ([yes, yes], [yes, ("a", "c", "0")], [no], [("a", "a", "1")],
                    [("a", "x", "1")], [("x", "b", "1")], [("a", "b", "-1")], []):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                judged(docs, queries, bad)

    def test_candidates_and_norm(self):
        with tempfile.TemporaryDirectory() as tmp:
            np.savez(Path(tmp)/"de.npz", legacy_ids=np.arange(128, dtype="u4"))
            with self.assertRaisesRegex(ValueError, "different candidates"):
                windows(Path(tmp), "de")
        with self.assertRaisesRegex(ValueError, "wrong stored norm"):
            normalized(np.ones((4, 3)), np.ones(4))
        with self.assertRaisesRegex(ValueError, "zero norm"):
            normalized(np.zeros((1, 384)))

    def test_reindex_without_originals(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            # No FP32 corpus, queries or other side. Identical codes also
            # force empty cells and lowest-ID tie breaking.
            path = root / "fp16"
            path.write_bytes(np.ones((1400, 384), "<f2").tobytes())
            pins = {"fp16": sha(path)}
            (_, order, ends), report = build(root, "fp16", "cran", pins)
            self.assertEqual(order.tolist(), list(range(1400)))
            self.assertEqual(ends.tolist(), [1400]*256)
            self.assertEqual(report["rows"], 1400*768)
            with self.assertRaisesRegex(ValueError, "extent"):
                decode(root, "fp16", 1401, pins)
            path.write_bytes(np.zeros((1400, 384), "<f2").tobytes())
            with self.assertRaisesRegex(ValueError, "changed fp16"):
                build(root, "fp16", "cran", pins)
            with self.assertRaisesRegex(ValueError, "zero norm"):
                decode(root, "fp16", 1400, {"fp16": sha(path)})

    def test_population(self):
        # Matching file digest, wrong population: do not leave any
        # element of a physical-to-logical inverse unassigned.
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            data = directory / "rebuilt-16-2026082701-ff.npz"
            np.savez(data, counts=np.array([2, 1]), starts=np.array([0, 2]),
                     order=np.array([0, 0, 2]), occupied=np.array([1, 2]),
                     mean=np.ones((2, 384), "<f4"))
            meta = dict(sha256=sha(data), family="rebuilt", bits=16, seed=2026082701, n=2)
            data.with_suffix(".json").write_text(json.dumps(meta))
            with self.assertRaisesRegex(ValueError, "layout census"):
                layout(directory, "rebuilt", 16, 2026082701)
        route = np.arange(5000, dtype="i8")
        self.assertTrue(np.array_equal(checked(route), route))
        for bad in (route[:-1], np.r_[route, 1], np.r_[route, -1], np.r_[route, 1000000],
                    route.astype("f8"), np.arange(65537)):
            with self.assertRaisesRegex(ValueError, "route shape"):
                checked(bad)
        with self.assertRaises(ValueError):
            choose(np.ones(2), 0)

    def test_work_cap(self):
        order = np.array([1, 0, 2])
        sizes = np.array([3, 78, 4])
        with self.assertRaisesRegex(ValueError, "insufficient FF32"):
            within(sizes, order, 31)
        self.assertEqual([within(sizes, order, c) for c in (32, 34, 35, 38, 39)], [1, 1, 2, 2, 3])
        # Stream [7, 3] + [7, 1, 2]. The second 7 is not free.
        rows = (np.array([7, 3, 1, 2]), np.array([0, 1, 3, 4]), np.array([2, 5]), np.array([1, 7]))
        self.assertEqual(price(*rows, 1), [1, 1, 0, 1, 0, 0])
        self.assertEqual(price(*rows, 3), [3, 2, 1, 1, 2, 1])
        self.assertEqual(price(*rows, 4), [4, 3, 1, 2, 2, 1])
        self.assertEqual(price(*rows, 8), [5, 4, 1, 2, 5, 2])

    def test_ties_and_refine(self):
        order = choose(np.array([2., 1., 1., 2., 1.]), 3)
        self.assertEqual(order.tolist(), [0, 3, 1])
        with self.assertRaisesRegex(ValueError, "nonfinite"):
            choose(np.array([1., np.nan]), 1)
        keys = np.arange(21, dtype="i8")[None, :]
        prior = -keys.astype("f8")
        high = prior.copy()
        high[0, 20], high[0, 11] = 100, 99
        for trigger in (False, True):
            if trigger:
                prior[0, 10] = prior[0, 9] - .0001
            keep, calls = refine(sorted_top(prior, keys), prior, high, keys)
            self.assertEqual(calls.tolist(), [trigger])
            self.assertEqual(keep[0, 0], 11 if trigger else 0)
            self.assertNotIn(20, keep)


if __name__ == "__main__":
    unittest.main()
