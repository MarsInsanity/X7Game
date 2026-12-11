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
    counter, which a mirrored page moves to the right);
  * the header as D1 lays it out: the L badge left of the R badge, the
    tabs from the right (Games' box right of Apps', Apps' right of
    Settings'); the breadcrumb from the right, each chevron turned;
  * the box order: every snapshot rtl.sh expects mirrored (its EXPECT)
    is held to the same walk laid out right to left in English (FR-,
    X7FE_FORCE_RTL=1): the records of a row are paired in draw order, and
    any two boxes that lie apart on a line must lie in the same order in
    Arabic. A label or a group laid out in logical order and then
    reordered once more by the bidi engine (mirrored twice) shows as a
    pair the wrong way round; only the text inside one box may reorder.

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

# ------------------------------------------------------ the box order


def records(name):
    """every record but a paragraph's lines (they wrap per language):
    dicts k x y w h, in draw order, or None"""
    try:
        lines = open(os.path.join(OUT, name + '.draw'), encoding='utf-8',
                     errors='replace').read().splitlines()
    except OSError:
        return None
    out = []
    for ln in lines:
        f = ln.split('\t', 11)
        if len(f) == 12 and f[0] != 'P':
            out.append(dict(k='I' if f[0] == 'F' else f[0], f=f[0],
                            x=int(f[1]), y=int(f[2]), w=int(f[3]),
                            h=int(f[4]), tag=f[11]))
    return out


def paired(a, b):
    """(fr, ar) pairs: within each (kind, top, height) group, in draw
    order, where both runs have as many; and the groups that could not be
    paired"""
    ga, gb = {}, {}
    for r in a:
        ga.setdefault((r['k'], r['y'], r['h']), []).append(r)
    for r in b:
        gb.setdefault((r['k'], r['y'], r['h']), []).append(r)
    out, lost = [], []
    for key, ra in ga.items():
        rb = gb.get(key, [])
        if len(ra) == len(rb):
            out += list(zip(ra, rb))
        else:
            lost.append(key)
    return out, lost


def order_misses(pairs):
    """the pairs of boxes on one line that lie apart in forced RTL and
    the other way round in Arabic"""
    bad = []
    for i, (a, a2) in enumerate(pairs):
        for b, b2 in pairs[i + 1:]:
            if a['y'] >= b['y'] + b['h'] or b['y'] >= a['y'] + a['h']:
                continue	# not on one line
            if a['x'] + a['w'] <= b['x']:
                left, right, l2, r2 = a, b, a2, b2
            elif b['x'] + b['w'] <= a['x']:
                left, right, l2, r2 = b, a, b2, a2
            else:
                continue	# they overlap: no order
            if l2['x'] >= r2['x'] + r2['w']:
                bad.append('%s %r left of %s %r, in Arabic right of it' %
                           (left['k'], left['tag'][:16], right['k'],
                            right['tag'][:16]))
    return bad


def expected_mirrored():
    """the snapshots rtl.sh expects mirrored: rtlcheck.py's EXPECT"""
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..',
                     'frontend', 'rtlcheck.py')
    try:
        s = open(p, encoding='utf-8').read()
    except OSError:
        return set()
    return set(re.findall(r"'([\w-]+)': 'mirrored'", s))


def header_checks(name, recs):
    """D1's header and the breadcrumb, from the draw log"""
    badge = {r['tag']: r for r in recs if r['k'] == 'T' and r['y'] == 13
             and r['tag'] in ('L', 'R')}
    if len(badge) == 2:
        ck(badge['L']['x'] < badge['R']['x'],
           '%s: the L badge at the left, R at the right (D1)' % name)
    tabs = [r for r in recs if r['k'] == 'T' and r['y'] == 14 and
            r['h'] == 20]
    if len(tabs) == 3:
        ck(tabs[0]['x'] > tabs[1]['x'] > tabs[2]['x'],
           '%s: the tabs from the right: Games, Apps, Settings (%s)' %
           (name, [t['x'] for t in tabs]))
    # the breadcrumb: names and chevrons drawn one after the other (nav.c),
    # a name first and last (a page's own text on that line is not in it)
    crumbs, chev, i = [], [], 0
    while i < len(recs):
        run, j = [], i
        while j < len(recs):
            r = recs[j]
            want_t = len(run) % 2 == 0
            if want_t and r['k'] == 'T' and r['y'] == 48 and r['h'] == 15:
                run.append(r)
            elif not want_t and r['k'] == 'I' and r['y'] == 51 and \
                    r['h'] == 12:
                run.append(r)
            else:
                break
            j += 1
        if len(run) >= 3:
            if len(run) % 2 == 0:
                run = run[:-1]
            crumbs, chev = run[0::2], run[1::2]
            break
        i = j if j > i else i + 1
    if len(crumbs) >= 2:
        ck(all(crumbs[i]['x'] > crumbs[i + 1]['x']
               for i in range(len(crumbs) - 1)) and
           all(c['f'] == 'F' for c in chev),
           '%s: the breadcrumb from the right, its chevrons turned (%s)' %
           (name, [c['x'] for c in crumbs]))


want = expected_mirrored()
checked = 0
proven = False
for name, miss in shots:
    recs = records(name)
    if recs is None:
        continue
    header_checks(name, recs)
    key = name[len('AR-'):]
    if key not in want:
        continue
    fr = records('FR-' + key)
    if fr is None:
        ck(False, '%s: no forced right-to-left partner FR-%s' % (name, key))
        continue
    checked += 1
    if not proven and len(fr) > 10:
        # the check proven on the first page: forced RTL against itself
        # passes, and against itself mirrored once more (what a page
        # mirrored twice gives) does not
        proven = True
        twice = [dict(r, x=640 - r['x'] - r['w']) for r in fr]
        p0, _ = paired(fr, fr)
        p1, _ = paired(fr, twice)
        ck(not order_misses(p0) and order_misses(p1),
           'the box order\'s self-test on %s: the same passes, mirrored '
           'twice does not (%d misses)' % (key, len(order_misses(p1))))
    pairs, lost = paired(fr, recs)
    bad = order_misses(pairs)
    ck(not bad, '%s: the boxes in forced RTL\'s order (%d paired%s)%s' %
       (name, len(pairs), ', %d rows unpaired' % len(lost) if lost else '',
        '' if not bad else ': %s' % bad[:3]),
       KNOWN.get((name, 'order')))
ck(checked >= len(want) // 2 or not want,
   'the box order: %d of the %d expected-mirrored snapshots compared' %
   (checked, len(want)))
print('arabic tour: %s' % ('PASS' if not fails else '%d FAILED' % fails))
sys.exit(1 if fails else 0)
