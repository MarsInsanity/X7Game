#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""compare.py - did a candidate core get faster? Compares two bench.py result
files scene by scene, from their repeats, and answers with an exit status.

  compare.py base.json cand.json --goal fps:+10% --max-regress 2%

Exit status: 0 goal met (or no --goal given) and no regression
             1 goal not met
             2 a regression (a scene got slower by more than --max-regress,
               or a scene that worked in the baseline failed)
             3 unusable input

A change counts only when it is outside the noise: with `--method both`
(default) the medians must differ by more than SIGMA (2) times the larger
standard deviation AND a two-sided Mann-Whitney U test of the repeats must
give p < ALPHA (0.05); with fewer than 4 repeats on a side that test cannot
reach 0.05, so only the sigma rule is used (and says so). A relative change
below --noise-floor (0.5%) is always "same".

--goal METRIC:[+|-]N[%]   fps, instr (instructions per frame), cycles, ipc,
                          bmiss, imiss, dmiss (misses per 1000 instructions).
                          "fps:+10%" = at least 10% more; "instr:-20%" = at
                          least 20% fewer. --goal-mode mean (default): the
                          geometric mean over the scenes meets it and at
                          least one scene changed significantly the right way;
                          all: every scene meets it, significantly.
Regressions are always judged on fps.
"""
import argparse
import json
import math
import re
import sys

import x7stats

EXIT_MET, EXIT_NOT_MET, EXIT_REGRESSION, EXIT_ERROR = 0, 1, 2, 3


class CompareError(Exception):
    pass


def load(path):
    try:
        with open(path) as f:
            doc = json.load(f)
    except (OSError, ValueError) as e:
        raise CompareError("%s: %s" % (path, e))
    if not isinstance(doc, dict) or not isinstance(doc.get("scenes"), dict):
        raise CompareError("%s: not a bench.py results file" % path)
    return doc


def parse_goal(text):
    m = re.match(r"^(%s):([+-]?)(\d+(?:\.\d+)?)(%%?)$" % "|".join(x7stats.METRICS), text)
    if not m:
        raise CompareError("bad --goal %r: want METRIC:[+|-]N[%%] with METRIC one of %s" %
                           (text, ", ".join(x7stats.METRICS)))
    metric, sign, num, pct = m.groups()
    return {"metric": metric, "sign": -1 if sign == "-" else 1,
            "value": float(num), "percent": bool(pct), "text": text}


def parse_percent(text):
    m = re.match(r"^(\d+(?:\.\d+)?)%?$", text)
    if not m:
        raise CompareError("bad percentage %r" % text)
    return float(m.group(1))


def analyse_metric(a, b, opts):
    """Compare two lists of per-run values. Returns a dict with the medians,
    the change, the p-value and a verdict: better / worse / same /
    inconclusive (better and worse are relative to the metric's direction)."""
    r = {"n_base": len(a), "n_cand": len(b)}
    if not a or not b:
        r.update(verdict="inconclusive", why="no values")
        return r
    ma, mb = x7stats.median(a), x7stats.median(b)
    sa, sb = x7stats.stddev(a), x7stats.stddev(b)
    r.update(base=ma, cand=mb, base_sd=sa, cand_sd=sb, diff=mb - ma,
             delta=(mb / ma - 1.0) if ma else float("nan"))
    if min(len(a), len(b)) < 2:
        r.update(verdict="inconclusive", why="fewer than 2 repeats")
        return r
    sd = max(sa, sb)
    sig_sigma = abs(mb - ma) > opts["sigma"] * sd
    use_mwu = opts["method"] != "sigma" and min(len(a), len(b)) >= 4
    p = None
    if opts["method"] != "sigma":
        _, p = x7stats.mann_whitney(a, b)
        r["p"] = p
    sig_mwu = use_mwu and p is not None and p < opts["alpha"]
    if opts["method"] == "mwu":
        significant = sig_mwu
        if not use_mwu:
            r.update(verdict="inconclusive", why="fewer than 4 repeats for the U test")
            return r
    elif opts["method"] == "sigma" or not use_mwu:
        significant = sig_sigma
        r["rule"] = "sigma" + (" (fewer than 4 repeats)" if opts["method"] == "both" else "")
    else:
        significant = sig_sigma and sig_mwu
        r["rule"] = "sigma+mwu"
    small = ma and abs(r["delta"]) * 100.0 < opts["noise_floor"]
    if not significant or small:
        r["verdict"] = "same"
        return r
    r["verdict"] = "better" if (mb > ma) == opts["higher_better"] else "worse"
    return r


def analyse(base, cand, opts, only=None):
    names = [n for n in base["scenes"] if (not only or re.search(only, n))]
    out = {"scenes": {}, "missing": [], "skipped": [], "regressions": []}
    for n in names:
        bs = base["scenes"][n]
        cs = cand["scenes"].get(n)
        if not bs.get("ok"):
            out["skipped"].append((n, "failed in the baseline: %s" % bs.get("error", "")))
            continue
        if cs is None:
            out["missing"].append(n)
            continue
        if not cs.get("ok"):
            out["regressions"].append((n, "failed in the candidate: %s" % cs.get("error", "")))
            out["scenes"][n] = {"failed": cs.get("error", "")}
            continue
        sc = {}
        for metric, (_, hib) in x7stats.METRICS.items():
            a = x7stats.metric_samples(bs, metric)
            b = x7stats.metric_samples(cs, metric)
            if not a or not b:
                continue
            o = dict(opts, higher_better=hib)
            sc[metric] = analyse_metric(a, b, o)
        if "fps" not in sc:
            out["skipped"].append((n, "no fps in one of the files"))
            continue
        out["scenes"][n] = sc
        f = sc["fps"]
        if f["verdict"] == "worse" and -f["delta"] * 100.0 > opts["max_regress"]:
            out["regressions"].append(
                (n, "fps %.2f -> %.2f (%+.1f%%)" % (f["base"], f["cand"], f["delta"] * 100)))
    return out


def check_goal(res, goal, mode):
    """Is the goal met? Returns (met, text)."""
    m = goal["metric"]
    hib = x7stats.METRICS[m][1]
    rows = [(n, s[m]) for n, s in res["scenes"].items() if m in s and "base" in s[m]]
    if not rows:
        return False, "no scene has %s in both files" % m
    sign, val = goal["sign"], goal["value"]

    def meets(change):	# change: relative (fraction) or absolute
        want = val / 100.0 if goal["percent"] else val
        return change >= want if sign > 0 else change <= -want

    def change_of(r):
        return r["delta"] if goal["percent"] else r["diff"]

    def wanted_dir(r):
        return r["verdict"] == "better" if (sign > 0) == hib else r["verdict"] == "worse"

    if mode == "all":
        bad = [n for n, r in rows if not (meets(change_of(r)) and wanted_dir(r))]
        if bad:
            return False, "not met in: " + ", ".join(bad)
        return True, "met in all %d scenes" % len(rows)
    if goal["percent"]:
        gm = math.exp(sum(math.log(r["cand"] / r["base"]) for _, r in rows
                          if r["base"] > 0 and r["cand"] > 0) / len(rows)) - 1.0
        got = gm
        txt = "geometric mean %+.1f%%" % (gm * 100)
    else:
        got = sum(r["diff"] for _, r in rows) / len(rows)
        txt = "mean change %+.3g" % got
    if not meets(got):
        return False, "%s, wanted %s" % (txt, goal["text"])
    if not any(wanted_dir(r) for _, r in rows):
        return False, "%s, but no scene changed significantly the right way" % txt
    return True, "%s (wanted %s)" % (txt, goal["text"])


def device_warnings(base, cand):
    w = []
    a, b = base.get("device") or {}, cand.get("device") or {}
    if "clock" in a and "clock" in b and a["clock"] != b["clock"]:
        w.append("the CPU clock differs: %s vs %s: the numbers are not comparable"
                 % (a["clock"], b["clock"]))
    for key in ("charger", "charging"):
        if key in a and key in b and a[key] != b[key]:
            w.append("the %s state differs: %s vs %s (a discharging console may run "
                     "differently)" % (key, a[key], b[key]))
    try:
        if abs(float(a["temp"]) - float(b["temp"])) > 10:
            w.append("the temperatures differ by more than 10: %s vs %s" %
                     (a["temp"], b["temp"]))
    except (KeyError, TypeError, ValueError):
        pass
    return w


def fmt(v, digits=2):
    return "%.*f" % (digits, v)


def print_report(res, goal, goal_text, warnings, out):
    w = out.write
    for t in warnings:
        w("WARNING: %s\n" % t)
    show = ["fps"]
    if goal and goal["metric"] != "fps":
        show.append(goal["metric"])
    w("%-26s %-8s %12s %12s %8s %7s  %s\n" %
      ("scene", "metric", "base", "candidate", "change", "p", "verdict"))
    for n, sc in res["scenes"].items():
        if "failed" in sc:
            w("%-26s FAILED in the candidate: %s\n" % (n, sc["failed"][:80]))
            continue
        for m in show:
            r = sc.get(m)
            if not r or "base" not in r:
                continue
            digits = 3 if m in ("ipc", "bmiss", "imiss", "dmiss") else 2
            w("%-26s %-8s %12s %12s %+7.1f%% %7s  %s%s\n" % (
                n, m, "%s±%s" % (fmt(r["base"], digits), fmt(r["base_sd"], digits)),
                "%s±%s" % (fmt(r["cand"], digits), fmt(r["cand_sd"], digits)),
                r["delta"] * 100.0, ("%.3f" % r["p"]) if "p" in r else "-",
                r["verdict"].upper(), "  (%s)" % r["why"] if "why" in r else ""))
    # the counters, for understanding why (not for deciding)
    extra = [m for m in x7stats.METRICS if m != "fps" and m not in show]
    lines = []
    for n, sc in res["scenes"].items():
        parts = []
        for m in extra:
            r = sc.get(m) if "failed" not in sc else None
            if r and "base" in r:
                parts.append("%s %+.1f%%" % (m, r["delta"] * 100.0))
        if parts:
            lines.append("  %-24s %s\n" % (n, "  ".join(parts)))
    if lines:
        w("counters (change of the median; per frame, or per 1000 instructions):\n")
        for ln in lines:
            w(ln)
    for n in res["missing"]:
        w("note: %s is not in the candidate file (skipped)\n" % n)
    for n, why in res["skipped"]:
        w("note: %s skipped: %s\n" % (n, why))
    for n, why in res["regressions"]:
        w("REGRESSION: %s: %s\n" % (n, why))
    if goal_text:
        w("GOAL: %s\n" % goal_text)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("baseline")
    ap.add_argument("candidate")
    ap.add_argument("--goal", help="METRIC:[+|-]N[%%], e.g. fps:+10%%")
    ap.add_argument("--goal-mode", choices=("mean", "all"), default="mean")
    ap.add_argument("--max-regress", default="2%", help="the fps loss that counts as a "
                    "regression (default %(default)s)")
    ap.add_argument("--method", choices=("both", "mwu", "sigma"), default="both")
    ap.add_argument("--sigma", type=float, default=2.0)
    ap.add_argument("--alpha", type=float, default=0.05)
    ap.add_argument("--noise-floor", type=float, default=0.5,
                    help="relative changes below this many percent are 'same'")
    ap.add_argument("--scene", help="only the scenes whose name matches this regex")
    ap.add_argument("--json", help="also write the analysis here")
    ap.add_argument("-q", "--quiet", action="store_true", help="only the last line")
    args = ap.parse_args(argv)
    try:
        base, cand = load(args.baseline), load(args.candidate)
        goal = parse_goal(args.goal) if args.goal else None
        opts = {"method": args.method, "sigma": args.sigma, "alpha": args.alpha,
                "noise_floor": args.noise_floor,
                "max_regress": parse_percent(args.max_regress)}
        res = analyse(base, cand, opts, args.scene)
        if not res["scenes"] and not res["regressions"]:
            raise CompareError("no scene in common to compare")
    except CompareError as e:
        sys.stderr.write("compare: %s\n" % e)
        return EXIT_ERROR
    met, goal_text = (True, "") if not goal else check_goal(res, goal, args.goal_mode)
    if goal:
        goal_text = ("MET: " if met else "NOT MET: ") + goal_text
    warnings = device_warnings(base, cand)
    regression = bool(res["regressions"])
    status = EXIT_REGRESSION if regression else (EXIT_MET if met else EXIT_NOT_MET)
    if not args.quiet:
        print_report(res, goal, goal_text, warnings, sys.stdout)
    summary = {"goal": goal_text or None, "goal_met": met if goal else None,
               "regression": regression, "exit": status}
    print("RESULT: %s" % ("REGRESSION" if regression else
                           ("goal not met" if not met else
                            ("goal met" if goal else "no regression"))))
    if args.json:
        with open(args.json, "w") as f:
            json.dump(dict(res, summary=summary, warnings=warnings), f, indent=1,
                      default=str)
    return status


if __name__ == "__main__":
    sys.exit(main())
