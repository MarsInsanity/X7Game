#!/usr/bin/env python3
"""Per-instruction sample counts for one function of a profiled build.
usage: annotate.py PROFILE.txt DISASM.txt FUNCTION_SUBSTRING [min_pct]
DISASM.txt: objdump -d --no-show-raw-insn of the same build."""
import sys, re
prof, dis, fname = sys.argv[1:4]
minpct = float(sys.argv[4]) if len(sys.argv) > 4 else 0.0
pcs, total = {}, 0
for line in open(prof):
    p = line.split()
    if p and p[0] == "P":
        pcs[int(p[1], 16)] = int(p[2]); total += int(p[2])
cur, rows = None, []
for line in open(dis):
    m = re.match(r"^([0-9a-f]+) <(.*)>:$", line)
    if m:
        cur = m.group(2); continue
    if cur and fname in cur:
        m = re.match(r"^\s*([0-9a-f]+):\s*(.*)$", line)
        if m:
            rows.append((int(m.group(1), 16), m.group(2).strip()))
fn_total = sum(pcs.get(a, 0) for a, _ in rows)
print("function samples %d = %.2f%% of %d" % (fn_total, 100.0 * fn_total / max(total, 1), total))
for a, ins in rows:
    n = pcs.get(a, 0)
    pct = 100.0 * n / max(fn_total, 1)
    if pct >= minpct or minpct == 0:
        print("%6.2f%% %08x  %s" % (pct, a, ins))
