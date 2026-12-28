"""Receipt controls, independent of the availability of the DE-1M artifacts."""
import tempfile
from pathlib import Path
import unittest

from check import audit, compare_copy, parse
from inverse import check_cost, compare, leaders, proof_cost


class Receipt(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.file = Path(temp.name) / "rows.csv"
        self.header = ["# staged,split,100,10,524288", "# active,split,30,1,300000000"]
        keys = [(q, k, cache, 0, rep) for rep in (0, 1) for q in range(32, 48)
                for k in (128, 64, 256, 0) for cache in (0, 1)]
        keys += [(q, 128, 0, 0, 2) for q in range(32, 48)]
        keys += [(q, 0, 0, 1, 0) for q in range(32, 35)]
        self.rows = []
        entries = 0
        for key in keys:
            _, k, cache, dense, sample = key
            pins = 32 if dense else 5128 if sample == 2 else 2
            hits = entries if cache else 0
            if cache:
                entries = 200
            reads = 714300 if dense else 5000 + (k or 5000) + 200 - hits
            size = 200000000 if dense else 2000000 - 288*hits
            mapped = size + 52*reads + 124*pins
            self.rows.append(["split", *key, 1, 8, 10, size, mapped, reads,
                              hits, entries, entries*288, *range(10)])

    def save(self, rows, header=None):
        data = (self.header if header is None else header) + [",".join(map(str, row)) for row in rows]
        self.file.write_text("\n".join(data), encoding="ascii")
        return {"split": self.file}

    def test_population(self):
        info = audit(self.save(self.rows))["split"]
        self.assertEqual(info["measurements"], 275)
        self.assertGreater(info["groups"]["priming128"]["reads"]["maximum"],
                           info["groups"]["warm128"]["reads"]["maximum"])
        for incomplete in (self.rows[:-1], self.rows[:256]+self.rows[-3:], self.rows+self.rows[:1]):
            with self.assertRaises(ValueError):
                audit(self.save(incomplete))
        for bad in ([], self.header[:1], self.header[::-1], self.header + self.header,
                    ["# active"], [""]):
            with self.assertRaises(ValueError):
                audit(self.save(self.rows, bad))

    def test_copy_receipt(self):
        image = "a" * 64
        header = [f"# verified,split,{image},378"]
        fresh = self.save(self.rows)["split"]
        replay = fresh.with_name("reopen.csv")

        def verify(rows, prefix=header):
            lines = prefix + [",".join(map(str, row)) for row in rows]
            replay.write_text("\n".join(lines), encoding="ascii")
            return compare_copy("split", fresh, replay, image, 378)

        self.assertEqual(verify(self.rows)["measurements"], 275)
        for bad in (self.header, header * 2, [header[0].replace("378", "0")],
                    [header[0].replace("378", "379")],
                    [header[0].replace(image, "b" * 64)]):
            with self.assertRaises(ValueError):
                verify(self.rows, bad)
        repeats = [r.copy() for r in self.rows]
        repeats[0][8] = 50
        self.assertEqual(verify(repeats)["publication"], 378)
        for changed in (repeats[:-1], repeats[::-1], repeats + repeats[:1]):
            with self.assertRaises(ValueError):
                verify(changed)
        # A replay may have new timers but cannot spend 3 + 8 ms in 10 ms.
        for pos, value in [(6, "nan"), (6, 3), (8, "inf"), (9, 1), (10, 124), (13, 1), (15, 42)]:
            row = self.rows[0].copy()
            row[pos] = value
            with self.subTest(pos=pos, value=value), self.assertRaises(ValueError):
                verify([row] + self.rows[1:])

    def test_schedule(self):
        for index in (2, 128, 256, 272):
            rows = self.rows.copy()
            rows[index], rows[index+1] = rows[index+1], rows[index]
            with self.subTest(index=index), self.assertRaisesRegex(ValueError, "reordered"):
                audit(self.save(rows))

    def test_change(self):
        rounded = self.rows[0].copy()
        rounded[6:9] = [1.00001, 9.0, 10.0]
        audit(self.save([rounded] + self.rows[1:]))
        for pos, value in [(0, "tq1-split"), (1, 50), (6, "nan"), (7, 9.5), (8, "inf"), (9, 1),
                           (10, 200), (11, 0), (12, 1), (13, 30), (15, 1), (16, 1000000)]:
            row = self.rows[0].copy()
            row[pos] = value
            with self.subTest(pos=pos, value=value), self.assertRaises(ValueError):
                audit(self.save([row]+self.rows[1:]))
        self.rows[0][-2:] = [9, 8]
        with self.assertRaisesRegex(ValueError, "results change"):
            audit(self.save(self.rows))
        with self.assertRaisesRegex(ValueError, "mixed scorers"):
            audit({"tq1-split": self.file, "split": self.file})

    def test_fictitious_reuse(self):
        for line, col, change in [(1, 14, -36), (2, 13, -1), (3, 12, -1), (129, 12, -1),
                                  (129, 10, -1), (256, 10, -124), (-1, 10, -124)]:
            with self.subTest(line=line, col=col), self.assertRaises(ValueError):
                rows = [r.copy() for r in self.rows]
                rows[line][col] += change
                audit(self.save(rows))
        with self.assertRaisesRegex(ValueError, "paired proof reuse"):
            rows = [r.copy() for r in self.rows]
            for row in rows:
                if row[3]:
                    row[9:12] = self.rows[0][9:12]
                row[12:15] = [0, 0, 0]
            audit(self.save(rows))

    def test_consistent_wrong_order(self):
        import numpy as np
        for row in self.rows:
            row[15:17] = [1, 0]
        audit(self.save(self.rows))
        rows, _ = parse(self.file, "split")
        ref = leaders(np.arange(11)[::-1], np.ones(11))
        with self.assertRaisesRegex(ValueError, "split q32"):
            compare(rows, {(32, 128, 0): ref}, "split")

    def test_maintenance_receipt(self):
        import csv
        import math
        import numpy as np
        receipt = Path(__file__).resolve().parents[2] / "guides/experiments/managed-compact-maintenance.receipt.csv"
        with receipt.open(encoding="ascii", newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), 72)
        ops = ["post_open", "edit", "intervening commit", "post_gap",
               "restore", "invalid mutation or retention limit"]
        slots = np.arange(1_000_000)
        for prefix, width in [("", 36), ("tq1-", 64)]:
            for scheme, group in [("paired", 2), ("split", 8), ("packed", 8)]:
                layout = prefix + scheme
                def expected(ids):
                    one = proof_cost(ids, 96, 2, None)
                    two = proof_cost(ids, width, group, None)
                    return one[0] + two[0], one[1] + two[1]
                full = expected(slots)
                path = expected(slots[-1:])
                for compiler in ("MinGW", "MSVC"):
                    cuts = [r for r in rows if r["layout"] == layout and r["compiler"] == compiler]
                    self.assertEqual([r["operation"] for r in cuts], ops)
                    self.assertEqual([int(r["generation"]) for r in cuts], [1, 2, 2, 2, 3, 3])
                    pub = [int(r["publication"]) for r in cuts]
                    self.assertTrue(0 < pub[0] and pub[3] > pub[1] + 1 and pub[5] < 2**64)
                    for i, row in enumerate(cuts):
                        self.assertTrue(0 < float(row["elapsed_ms"]) < math.inf)
                        actual = tuple(int(row[x]) for x in ("blocks", "value_bytes", "writes"))
                        cost = [(*full, 1), (*path, path[0]+1), (0, 0, 0)][i % 3]
                        self.assertEqual(actual, cost, (compiler, layout, ops[i]))
                        if i % 3:
                            self.assertEqual(pub[i], pub[i-1] + (i % 3 == 1))

    def test_independent_proof(self):
        import numpy as np
        # Two sibling ordinals have one shared leaf. Repeat with
        # point reads, then batch against the warm directory.
        pair = np.array([999998, 999999])
        cold = proof_cost(pair, 96, 2, None)
        self.assertEqual(proof_cost(pair, 96, 2, None, True)[:2],
                         (2*cold[0], 2*cold[1]))
        cache = {}
        self.assertEqual(proof_cost(pair, 96, 2, cache)[:2], cold[:2])
        self.assertEqual(proof_cost(pair, 96, 2, cache), (1, 192, cold[0]-1, 0, 0))
        # A fabricated but internally balanced row ledger passes the
        # cheap checks. Its physical addresses cannot incur those charges.
        audit(self.save(self.rows))
        rows, _ = parse(self.file, "split")
        with self.assertRaisesRegex(ValueError, "proof trace differs"):
            check_cost(rows, "split", None, {(32, 0): np.arange(5000), (32, 128): np.arange(128)})


if __name__ == "__main__":
    unittest.main()
