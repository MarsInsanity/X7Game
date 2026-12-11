#!/usr/bin/env python3
"""artour - the real-Arabic tour's checks (docs/RTL-PLAN.md 4.4):
<log dir> <snapshot dir> <run tag>...

Each run (tests/frontend/rtlwalks.sh's walks, language=ar, X7FE_DRAWLOG=1
X7FE_FULLDIRTY=1) left snapshots AR-<walk>-<name> with their draw logs.
For each snapshot:

  * no character drawn as '?' (the snapshot line's missing=0);
  * no text off either edge of the screen (every text record within
    0..640; until now only the left edge was looked at);
  * on the hint row, no two texts overlap (the hints and the Game page's
    counter, which a mirrored page moves to the right).

stdlib only."""
import os
import re
import sys

LOG, OUT, TAGS = sys.argv[1], sys.argv[2], sys.argv[3:]
HINT_Y = 440		# the hint row's texts start below this
fails = 0

# What the tour finds that a batch to come fixes: (snapshot, check) ->
# the batch. Reported, not failed; once one passes, it says so, and the
# line goes (a regression after that fails).
KNOWN = {
    ('AR-lists-hlist', 'overlap'): 'B3: listview.c moves its counter',
    ('AR-lists-glist', 'overlap'): 'B3: listview.c moves its counter',
}


def ck(ok, msg, known=None):
    global fails
    if known and not ok:
        print('known: %s (until %s)' % (msg, known))
        return
    if known:
        print('ok: %s - fixed: drop it from artour.py\'s KNOWN' % msg)
        return
    print(('ok: ' if ok else 'FAIL: ') + msg)
    if not ok:
        fails += 1


def texts(name):
    try:
        lines = open(os.path.join(OUT, name + '.draw'), encoding='utf-8',
                     errors='replace').read().splitlines()
    except OSError:
        return None
    out = []
    for ln in lines:
        # kind x y w h bx bw clipx0 clipy0 clipx1 clipy1 tag (gfx.c); a
        # text's rows: top .. top + size, as far as its clip shows them
        f = ln.split('\t', 11)
        if len(f) == 12 and f[0] in 'TP':
            y, h = int(f[2]), int(f[4])
            y0, y1 = max(y, int(f[8])), min(y + h, int(f[10]))
            if y1 > y0:
                out.append((int(f[1]), y0, int(f[3]), y1, f[11]))
    return out


shots = []
for tag in TAGS:
    try:
        e = open(os.path.join(LOG, tag + '.err'), encoding='utf-8',
                 errors='replace').read()
    except OSError:
        ck(False, '%s: no log' % tag)
        continue
    for name, miss in re.findall(r'snapshot (AR-\S+) missing=(\d+)', e):
        shots.append((name, int(miss)))

ck(len(shots) >= 10, 'the Arabic tour: %d snapshots' % len(shots))
for name, miss in shots:
    ck(miss == 0, '%s: every character has a glyph (missing=%d)' %
       (name, miss))
    t = texts(name)
    if t is None:
        ck(False, '%s: no draw log' % name)
        continue
    off = [(x, w, s[:30]) for x, y0, w, y1, s in t if x < 0 or x + w > 640]
    ck(not off, '%s: no text off either edge%s' %
       (name, '' if not off else ': %s' % off[:3]))
    # the texts that show on the hint row, and any two of them that meet
    row = [(x, x + w, y0, y1, s) for x, y0, w, y1, s in t if y1 > HINT_Y]
    over = [(a[4][:20], b[4][:20]) for i, a in enumerate(row)
            for b in row[i + 1:]
            if a[0] < b[1] and b[0] < a[1] and a[2] < b[3] and b[2] < a[3]]
    ck(not over, '%s: the hint row\'s texts do not overlap%s' %
       (name, '' if not over else ': %s' % over[:3]),
       KNOWN.get((name, 'overlap')))
print('arabic tour: %s' % ('PASS' if not fails else '%d FAILED' % fails))
sys.exit(1 if fails else 0)
