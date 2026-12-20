#!/usr/bin/env python3
"""Compare sweep results ($X7PCSX_OUT/sweep-<label>.jsonl) game by game.
   cmpsweep.py BASE_LABEL LABEL [LABEL...]
Prints average and slowest-stretch fps per game, and each label's change
against BASE_LABEL; then the geometric mean change over games all ran."""
import json, math, os, sys

OUT = os.environ.get("X7PCSX_OUT") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "out")

def load(label):
    rows = {}
    p = os.path.join(OUT, "sweep-%s.jsonl" % label)
    if os.path.exists(p):
        for l in open(p):
            r = json.loads(l)
            rows[r["game"]] = r
    return rows

def main():
    labels = sys.argv[1:]
    data = [load(l) for l in labels]
    games = sorted(set().union(*[set(d) for d in data]))
    w = 34
    print("%-*s" % (w, "game") + "".join("%18s" % l[:18] for l in labels))
    ratios = {l: [] for l in labels[1:]}
    for g in games:
        cells = []
        base = data[0].get(g, {}).get("summary")
        for l, d in zip(labels, data):
            s = d.get(g, {}).get("summary")
            if not s:
                cells.append("%18s" % ("FAILED" if g in d else "-"))
                continue
            c = "%6.1f/%5.1f" % (s["fps"], s["min_fps"] or 0)
            if l != labels[0] and base:
                r = s["fps"] / base["fps"]
                ratios[l].append(r)
                c += " %+4.0f%%" % ((r - 1) * 100)
            cells.append("%18s" % c)
        print("%-*s" % (w, g[:w]) + "".join(cells))
    print("%-*s" % (w, "geomean vs " + labels[0][:20]) + "%18s" % "" + "".join(
        "%18s" % ("%+.1f%% (%d)" % ((math.exp(sum(map(math.log, r)) / len(r)) - 1) * 100, len(r))
                  if r else "-") for r in ratios.values()))
    print("(avg fps / slowest 300-frame stretch fps)")

if __name__ == "__main__":
    main()
