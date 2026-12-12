# SPDX-License-Identifier: GPL-3.0-or-later
"""x7stats and compare.py: the statistics, the verdicts and the exit status."""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "..", "..", "tools", "perf"))

import compare  # noqa: E402
import x7stats  # noqa: E402


def scene(fps, instr=None, cycles=None, frames=600, ok=True, name="s"):
    runs = []
    for i, f in enumerate(fps):
        r = {"run": i + 1, "frames": frames, "fps": f, "seconds": frames / f}
        if instr is not None:
            r["counters"] = {"instructions": int(instr * frames),
                             "cycles": int((cycles or instr * 2) * frames),
                             "branch_misses": 100, "icache_misses": 50,
                             "dcache_misses": 200}
        runs.append(r)
    rec = {"name": name, "ok": ok, "frames": frames, "runs": runs}
    if not ok:
        rec = {"name": name, "ok": False, "error": "x7-bench exit status 139"}
    return rec


def results(scenes, device=None):
    return {"schema": 1, "device": device or {"clock": 900, "charger": "off", "temp": 40},
            "scenes": {k: dict(v, name=k) for k, v in scenes.items()}}


A = [50.0, 50.2, 49.9, 50.1, 50.0]
FASTER = [55.0, 55.2, 54.9, 55.1, 55.0]
NOISY_A = [50.0, 52.0, 48.0, 51.0, 49.0]
NOISY_B = [50.5, 52.5, 48.5, 51.5, 49.5]


def run_main(base, cand, *args):
    with tempfile.TemporaryDirectory() as d:
        pa, pb = os.path.join(d, "a.json"), os.path.join(d, "b.json")
        for p, doc in ((pa, base), (pb, cand)):
            with open(p, "w") as f:
                json.dump(doc, f)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = compare.main([pa, pb] + list(args))
        return rc, out.getvalue()


class Stats(unittest.TestCase):
    def test_basics(self):
        self.assertEqual(x7stats.median([3, 1, 2]), 2)
        self.assertEqual(x7stats.median([4, 1, 2, 3]), 2.5)
        self.assertAlmostEqual(x7stats.stddev([2, 4, 4, 4, 5, 5, 7, 9]), 2.13809, places=4)
        self.assertEqual(x7stats.stddev([5]), 0.0)

    def test_mann_whitney_exact(self):
        # complete separation: p = 2 / C(n+m, n)
        _, p = x7stats.mann_whitney([1, 2, 3], [4, 5, 6])
        self.assertAlmostEqual(p, 2 / 20.0)
        _, p = x7stats.mann_whitney([1, 2, 3, 4, 5], [6, 7, 8, 9, 10])
        self.assertAlmostEqual(p, 2 / 252.0)
        # n=m=4: U = 3 (of 70 arrangements, 7 give U <= 3): two-sided p = 0.2
        u, p = x7stats.mann_whitney([1.1, 2.2, 3.3, 7.4], [4.5, 5.6, 6.7, 8.8])
        self.assertEqual(u, 3.0)
        self.assertAlmostEqual(p, 0.2)
        # identical samples say nothing
        self.assertEqual(x7stats.mann_whitney([1, 1, 1], [1, 1, 1])[1], 1.0)
        # symmetric
        self.assertAlmostEqual(x7stats.mann_whitney([4, 5, 6], [1, 2, 3])[1], 0.1)

    def test_mann_whitney_ties_and_big_samples(self):
        # ties: normal approximation, still sensible
        _, p = x7stats.mann_whitney([1, 2, 2, 3, 3, 3], [8, 8, 9, 9, 9, 10])
        self.assertLess(p, 0.01)
        _, p = x7stats.mann_whitney(list(range(30)), list(range(30)))
        self.assertGreater(p, 0.9)
        _, p = x7stats.mann_whitney(list(range(30)), list(range(100, 130)))
        self.assertLess(p, 1e-6)

    def test_run_metrics(self):
        m = x7stats.run_metrics({"fps": 60, "frames": 100, "counters": {
            "instructions": 1000, "cycles": 2000, "branch_misses": 10,
            "icache_misses": 5, "dcache_misses": 20}}, 100)
        self.assertEqual(m["instr"], 10)
        self.assertEqual(m["cycles"], 20)
        self.assertAlmostEqual(m["ipc"], 0.5)
        self.assertAlmostEqual(m["bmiss"], 10.0)
        self.assertAlmostEqual(m["dmiss"], 20.0)
        self.assertEqual(x7stats.run_metrics({"fps": 60}, 100), {"fps": 60.0})

    def test_device_facts(self):
        f = x7stats.device_facts({"summary": True, "system": {
            "nzclk_mhz": 900, "cpufreq_khz": None, "temp_c": 41.5,
            "battery": {"percent": 80, "charging": True, "charger": True}}})
        self.assertEqual(f, {"clock": 900, "charger": True, "charging": True, "temp": 41.5})
        # unknown values (null) are left out, a missing summary is no facts
        f = x7stats.device_facts({"system": {"nzclk_mhz": 900, "temp_c": None}})
        self.assertEqual(f, {"clock": 900})
        self.assertEqual(x7stats.device_facts(None), {})

    def test_baseline_subtraction(self):
        # start-up: 1000 instructions in 10 frames; then 100 a frame
        base = {"frames": 10, "counters": {"instructions": 2000, "cycles": 4000}}
        run = {"fps": 50, "frames": 110, "counters": {"instructions": 12000, "cycles": 24000,
                                                      "l1d_miss": 120}}
        m = x7stats.run_metrics(run, 110, base)
        self.assertAlmostEqual(m["instr"], 100.0)
        self.assertAlmostEqual(m["cycles"], 200.0)
        self.assertAlmostEqual(m["ipc"], 0.5)
        # without it the start-up is in the numbers
        self.assertAlmostEqual(x7stats.run_metrics(run, 110)["instr"], 12000 / 110.0)
        # a counter the baseline lacks is dropped, not mis-subtracted
        self.assertNotIn("dmiss", x7stats.run_metrics(run, 110, base))


class Verdicts(unittest.TestCase):
    OPTS = {"method": "both", "sigma": 2.0, "alpha": 0.05, "noise_floor": 0.5,
            "higher_better": True}

    def v(self, a, b, **kw):
        return compare.analyse_metric(a, b, dict(self.OPTS, **kw))

    def test_clear_win_and_loss(self):
        self.assertEqual(self.v(A, FASTER)["verdict"], "better")
        self.assertEqual(self.v(FASTER, A)["verdict"], "worse")
        self.assertAlmostEqual(self.v(A, FASTER)["delta"], 0.1, places=2)

    def test_lower_is_better_flips_it(self):
        self.assertEqual(self.v(FASTER, A, higher_better=False)["verdict"], "better")

    def test_noise_is_same(self):
        self.assertEqual(self.v(NOISY_A, NOISY_B)["verdict"], "same")
        # identical
        self.assertEqual(self.v(A, A)["verdict"], "same")

    def test_a_small_but_consistent_change_and_the_floor(self):
        b = [x * 1.01 for x in A]
        self.assertEqual(self.v(A, b)["verdict"], "better")
        self.assertEqual(self.v(A, b, noise_floor=2.0)["verdict"], "same")
        # +0.2% is under the default floor, and under two sigma anyway
        self.assertEqual(self.v(A, [x * 1.002 for x in A])["verdict"], "same")

    def test_few_repeats(self):
        self.assertEqual(self.v([50.0], [60.0])["verdict"], "inconclusive")
        r = self.v([50.0, 50.1, 49.9], [55.0, 55.1, 54.9])
        self.assertEqual(r["verdict"], "better")      # the sigma rule alone
        self.assertIn("fewer than 4", r["rule"])
        self.assertEqual(self.v([50.0, 50.1, 49.9], [55.0, 55.1, 54.9],
                                method="mwu")["verdict"], "inconclusive")

    def test_a_wide_spread_hides_a_small_shift(self):
        a = [40, 50, 60, 45, 55]
        b = [41, 51, 61, 46, 56]
        self.assertEqual(self.v(a, b)["verdict"], "same")


class Cli(unittest.TestCase):
    def test_goal_met(self):
        base = results({"x": scene(A, 4e6), "y": scene(A, 4e6)})
        cand = results({"x": scene(FASTER, 3.5e6), "y": scene(FASTER, 3.5e6)})
        rc, out = run_main(base, cand, "--goal", "fps:+8%")
        self.assertEqual(rc, 0, out)
        self.assertIn("MET", out)
        rc, out = run_main(base, cand, "--goal", "fps:+15%")
        self.assertEqual(rc, 1, out)
        self.assertIn("NOT MET", out)
        rc, out = run_main(base, cand, "--goal", "instr:-10%")
        self.assertEqual(rc, 0, out)
        rc, out = run_main(base, cand, "--goal", "instr:-20%")
        self.assertEqual(rc, 1, out)

    def test_no_goal_no_regression(self):
        base = results({"x": scene(A)})
        rc, out = run_main(base, results({"x": scene(FASTER)}))
        self.assertEqual(rc, 0)
        self.assertIn("RESULT: no regression", out)

    def test_regression(self):
        base = results({"x": scene(A), "y": scene(A)})
        cand = results({"x": scene(FASTER), "y": scene([48.0, 48.1, 47.9, 48.2, 48.0])})
        rc, out = run_main(base, cand, "--goal", "fps:+1%", "--max-regress", "2%")
        self.assertEqual(rc, 2, out)
        self.assertIn("REGRESSION: y", out)
        # a loss within the allowance is not a regression
        rc, out = run_main(base, cand, "--goal", "fps:+1%", "--max-regress", "5%")
        self.assertEqual(rc, 0, out)

    def test_a_failing_candidate_scene_is_a_regression(self):
        base = results({"x": scene(A)})
        cand = results({"x": scene(None or [], ok=False)})
        rc, out = run_main(base, cand)
        self.assertEqual(rc, 2, out)
        self.assertIn("failed in the candidate", out)

    def test_goal_all_needs_every_scene(self):
        base = results({"x": scene(A), "y": scene(A)})
        cand = results({"x": scene([60.0, 60.1, 59.9, 60.2, 60.0]), "y": scene(A)})
        rc, _ = run_main(base, cand, "--goal", "fps:+5%")           # mean +9%: met
        self.assertEqual(rc, 0)
        rc, _ = run_main(base, cand, "--goal", "fps:+5%", "--goal-mode", "all")
        self.assertEqual(rc, 1)

    def test_noise_alone_does_not_meet_a_goal(self):
        base = results({"x": scene(NOISY_A)})
        cand = results({"x": scene([51.0, 52.0, 53.0, 50.0, 52.5])})   # median +2.5%, noisy
        rc, out = run_main(base, cand, "--goal", "fps:+2%")
        self.assertEqual(rc, 1, out)

    def test_missing_and_baseline_failures_are_skipped(self):
        base = results({"x": scene(A), "gone": scene(A), "bad": scene([], ok=False)})
        cand = results({"x": scene(FASTER)})
        rc, out = run_main(base, cand, "--goal", "fps:+5%")
        self.assertEqual(rc, 0, out)
        self.assertIn("gone is not in the candidate", out)
        self.assertIn("bad skipped", out)

    def test_scene_filter(self):
        base = results({"x": scene(A), "y": scene(A)})
        cand = results({"x": scene(FASTER), "y": scene([40.0, 40.1, 39.9, 40.2, 40.0])})
        rc, _ = run_main(base, cand, "--scene", "^x$", "--goal", "fps:+5%")
        self.assertEqual(rc, 0)

    def test_absolute_goal(self):
        base = results({"x": scene(A)})
        cand = results({"x": scene(FASTER)})
        self.assertEqual(run_main(base, cand, "--goal", "fps:+4")[0], 0)
        self.assertEqual(run_main(base, cand, "--goal", "fps:+6")[0], 1)

    def test_bad_input(self):
        base = results({"x": scene(A)})
        self.assertEqual(run_main(base, results({"y": scene(A)}))[0], 3)
        self.assertEqual(run_main(base, base, "--goal", "speed:+10%")[0], 3)
        self.assertEqual(run_main(base, base, "--goal", "fps:+")[0], 3)
        self.assertEqual(run_main(base, {"nope": 1})[0], 3)

    def test_device_warnings(self):
        base = results({"x": scene(A)}, {"clock": 900, "charger": "off", "temp": 40})
        cand = results({"x": scene(FASTER)}, {"clock": 600, "charger": "on", "temp": 60})
        rc, out = run_main(base, cand)
        self.assertIn("CPU clock differs", out)
        self.assertIn("charger state differs", out)
        self.assertIn("temperatures differ", out)

    def test_json_output(self):
        base = results({"x": scene(A, 4e6)})
        cand = results({"x": scene(FASTER, 3e6)})
        with tempfile.TemporaryDirectory() as d:
            j = os.path.join(d, "o.json")
            rc, _ = run_main(base, cand, "--goal", "fps:+5%", "--json", j)
            with open(j) as f:
                doc = json.load(f)
        self.assertEqual(rc, 0)
        self.assertEqual(doc["summary"]["exit"], 0)
        self.assertEqual(doc["scenes"]["x"]["fps"]["verdict"], "better")
        self.assertEqual(doc["scenes"]["x"]["instr"]["verdict"], "better")


if __name__ == "__main__":
    unittest.main()
