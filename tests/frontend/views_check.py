#!/usr/bin/env python3
"""views_check - the checks of views.sh: <log dir> <snapshot dir>.

stdlib only: the snapshots are read as PPM; colours are compared with a
tolerance (the frame is RGB565)."""
import os
import re
import sys

LOG, OUT = sys.argv[1], sys.argv[2]
fails = 0

# the palettes (theme.c)
SEL = {'L': (0xB5, 0xB6, 0xE4), 'D': (0x2D, 0x2A, 0x5A)}
BG = {'L': (0xFF, 0xFF, 0xFF), 'D': (0x12, 0x12, 0x14)}
LIST_Y, ROW_H, ROWS = 78, 56, 6	# listkit.h: lk_rows56
VIEW = ROW_H * ROWS		# the rows' pixels on screen
SHORT_H = 40			# lk_rows56_short: a name alone
BAND_DY = {56: 4, 40: 3}	# the band's inset in each
SEL_X = 375		# inside a picked row's band, right of any text
TRACK_X = 396		# inside the track (listview.c: TRACK_X 395, 4 wide)
COL = (404, 74, 640, 210)	# the shelf column above its front


def ck(msg, cond):
    global fails
    print(('ok: ' if cond else 'FAIL: ') + msg)
    if not cond:
        fails += 1


def ppm(name):
    p = os.path.join(OUT, name + '.ppm')
    try:
        d = open(p, 'rb').read()
    except OSError:
        return None
    f = d.split(None, 4)
    w, h = int(f[1]), int(f[2])
    px = f[4][-w * h * 3:]
    return (w, h, px)


def at(img, x, y):
    if img is None:
        return (-999, -999, -999)
    w, _, px = img
    i = (y * w + x) * 3
    return tuple(px[i:i + 3])


def near(a, b, tol=12):
    return all(abs(p - q) <= tol for p, q in zip(a, b))


def picked_row(img, th):
    """the screen row (0..5) whose band has the selection colour; None
    when no row has it, -1 without the snapshot"""
    if img is None:
        return -1
    rows = [r for r in range(ROWS)
            if near(at(img, SEL_X, LIST_Y + r * ROW_H + ROW_H // 2), SEL[th])]
    return rows[0] if len(rows) == 1 else (rows if rows else None)


def region(img, box):
    if img is None:
        return None
    x0, y0, x1, y1 = box
    w, _, px = img
    return b''.join(px[(y * w + x0) * 3:(y * w + x1) * 3]
                    for y in range(y0, y1))


def err(tag):
    try:
        return open(os.path.join(LOG, tag + '.err'), encoding='utf-8',
                    errors='replace').read()
    except OSError:
        return ''


def states(tag):
    """(t, from, to) of every state change"""
    return [(int(t), int(a), int(b)) for t, a, b in
            re.findall(r't=(\d+) ms: state (-?\d+) -> (\d+)', err(tag))]


def move_ms(tag, frm, mid, to, nth=0):
    """how long the nth move frm -> mid -> to took, in ms"""
    st = states(tag)
    found = 0
    for i in range(len(st) - 1):
        if st[i][1] == frm and st[i][2] == mid and st[i + 1][2] == to:
            if found == nth:
                return st[i + 1][0] - st[i][0]
            found += 1
    return None


def missing(tag):
    return {n: int(m) for n, m in
            re.findall(r'snapshot (\S+) missing=(\d+)', err(tag))}


ROWS_RE = (r'listview rows (\w+) sel=(\d+) off=(\d+) y=(-?\d+) h=(\d+) '
           r'n=(\d+)')


def rests(tag, what='games'):
    """every resting place the test build said for a list, in order:
    dicts of sel, off, y (the pick's row's top on screen), h, n"""
    return [dict(sel=int(s), off=int(o), y=int(y), h=int(h), n=int(n))
            for w, s, o, y, h, n in re.findall(ROWS_RE, err(tag)) if w == what]


def rest_at(tag, snap, what='games'):
    """the list's resting place last said before the snapshot snap"""
    e = err(tag)
    i = e.find('snapshot %s missing=' % snap)
    if i < 0:
        return None
    r = [m for m in re.finditer(ROWS_RE, e[:i]) if m.group(1) == what]
    if not r:
        return None
    s, o, y, h, n = (int(r[-1].group(k)) for k in range(2, 7))
    return dict(sel=s, off=o, y=y, h=h, n=n)


def sel_runs(img, th, x=SEL_X, y0=LIST_Y, y1=LIST_Y + VIEW):
    """the runs (first, last) of the selection colour down column x"""
    runs, cur = [], None
    for y in range(y0, y1):
        if near(at(img, x, y), SEL[th]):
            cur = [y, y] if cur is None else [cur[0], y]
        elif cur is not None:
            runs.append(tuple(cur))
            cur = None
    if cur is not None:
        runs.append(tuple(cur))
    return runs


def band_ok(img, th, r):
    """the picture has the pick's band where the resting place says, whole
    on the screen: the only band, from y + inset to y + h - inset"""
    if img is None or r is None or r['h'] not in BAND_DY:
        return False
    d = BAND_DY[r['h']]
    want = (r['y'] + d, r['y'] + r['h'] - d - 1)
    runs = sel_runs(img, th)
    return (LIST_Y <= r['y'] and r['y'] + r['h'] <= LIST_Y + VIEW and
            len(runs) == 1 and abs(runs[0][0] - want[0]) <= 1 and
            abs(runs[0][1] - want[1]) <= 1)


def gpick(tag, snap, th='L', what='games'):
    """the picked row of the list in the snapshot (its index in the list),
    the picture checked against what the test build said: None when they
    disagree or the pick is not whole on the screen"""
    r = rest_at(tag, snap, what)
    return r['sel'] if band_ok(ppm(snap), th, r) else None


def track_colours(img):
    """the track's colour at its top and at its foot (x TRACK_X)"""
    return at(img, TRACK_X, LIST_Y + 4), at(img, TRACK_X, LIST_Y + VIEW - 4)


# ---------------------------------------------------- the lists themselves
for th in ('L', 'D'):
    tag = 'vw' + th
    home = ppm('VW-%s-home' % th)
    ck('%s: the Home list is up' % th, home is not None)
    if home is None:
        continue
    ck('%s: the page is the theme\'s colour' % th,
       near(at(home, 200, 462), BG[th]))
    ck('%s: Home list: the first system picked' % th,
       picked_row(home, th) == 0)
    snes = ppm('VW-%s-home-snes' % th)
    ck('%s: Down picks the second system' % th, picked_row(snes, th) == 1)
    ck('%s: another system, another console on the shelf' % th,
       region(home, COL) != region(snes, COL))
    ck('%s: R2 jumps five systems (system 6, row 5)' % th,
       picked_row(ppm('VW-%s-home-r2' % th), th) == 5)
    games = ppm('VW-%s-games' % th)
    ck('%s: A on the list opens the system\'s list, first game picked' % th,
       games is not None and gpick(tag, 'VW-%s-games' % th, th) == 0)
    ck('%s: Down: Aladdin, and its information (a 56 px row under the '
       '40 px 1942)' % th,
       gpick(tag, 'VW-%s-games-meta' % th, th) == 1 and
       rest_at(tag, 'VW-%s-games-meta' % th) ==
       dict(sel=1, off=0, y=LIST_Y + 40, h=56, n=19))
    ck('%s: bomberman picked (a short row)' % th,
       gpick(tag, 'VW-%s-games-3' % th, th) == 3)
    badge = ppm('VW-%s-badge' % th)
    ck('%s: R2 jumps to the next letter (castlevania)' % th,
       gpick(tag, 'VW-%s-badge' % th, th) == 4)
    ck('%s: the letter badge is up' % th,
       near(at(badge, 296, 214), SEL[th]))
    opt = ppm('VW-%s-opt' % th)
    ck('%s: X opens the options panel over the list' % th,
       opt is not None and region(opt, (100, 90, 540, 400)) !=
       region(badge, (100, 90, 540, 400)) and
       gpick(tag, 'VW-%s-opt' % th, th) is None)
    srch = ppm('VW-%s-search' % th)
    ck('%s: START opens Search' % th,
       srch is not None and region(srch, (0, 60, 640, 440)) !=
       region(badge, (0, 60, 640, 440)))
    back = ppm('VW-%s-back-home' % th)
    ck('%s: B back to the Home list, the system still picked' % th,
       back is not None and picked_row(back, th) == 1)
    t = move_ms(tag, 0, 1, 2)
    ck('%s: list -> list: the lists\' move, Home down and the Game page '
       'down from above (%s ms, about 750)' % (th, t),
       t is not None and 700 <= t <= 800)
    t = move_ms(tag, 2, 3, 0)
    ck('%s: and back: the Game page up, Home up from below (%s ms, about '
       '650)' % (th, t), t is not None and 600 <= t <= 700)
    ck('%s: no character without a glyph' % th,
       not any(v for k, v in missing(tag).items() if k.startswith('VW-')))

for lg in ('de', 'ja'):
    m = missing('vw' + lg)
    ck('%s: both lists drawn' % lg,
       ppm('VW-%s-home' % lg) is not None and
       ppm('VW-%s-games' % lg) is not None)
    ck('%s: every character has a glyph' % lg,
       m.get('VW-%s-home' % lg) == 0 and m.get('VW-%s-games' % lg) == 0)

# ---------------------------------------------------------- Home's list
ck('Home list: Up at the top stays', picked_row(ppm('VW-sys-top'), 'L') == 0)
ck('Home list: R2 stops at the last system (row 5 of the scrolled list)',
   picked_row(ppm('VW-sys-end'), 'L') == 5)
ck('Home list: L2 jumps five back (system 4, row 0: the list stays)',
   picked_row(ppm('VW-sys-l2'), 'L') == 0)
ck('Home list: Right a page and Left a page back to the first',
   picked_row(ppm('VW-sys-rl'), 'L') == 0)
t = move_ms('vwsys', 0, 1, 2)
ck('list -> cartridges: the list goes down, the cartridges come (%s ms, '
   'about 750)' % t, t is not None and 700 <= t <= 800)
ck('the cartridges show (no list on the Game page)',
   picked_row(ppm('VW-sys-carts'), 'L') is None)
ck('B: back to the Home list', picked_row(ppm('VW-sys-back'), 'L') == 0)

# ------------------------------------------------------ the Game page's list
g = 'vwgame'
t = move_ms(g, 0, 1, 2)
ck('carousel -> list: the consoles go, the list comes down (%s ms, about '
   '750)' % t, t is not None and 700 <= t <= 800)
ck('the list opens on the first game', gpick(g, 'VW-g-list') == 0)
ck('R2 x3: #, A, B -> C (castlevania)', gpick(g, 'VW-g-r2x3') == 4)
ck('L2 from the first C: the first B (bomberman)',
   gpick(g, 'VW-g-l2') == 3)
# a page is a screen's height of pixels: from bomberman's top (152) 336
# down is megaman's (488; seven short rows and Contra's tall one between),
# which comes up as the last row, its foot on the list's
r = rest_at(g, 'VW-g-page')
ck('Right: a page down (megaman, the last row: %s)' % r,
   gpick(g, 'VW-g-page') == 11 and r['y'] + r['h'] == LIST_Y + VIEW)
st = [s[2] for s in states(g)]
ck('A launches: the stage, the game, the return, the list (2 4 5 2)',
   '2,4,5,2' in ','.join(map(str, st)))
early = ppm('VW-g-launch-early')
# (the press's ripple is on the band then: its middle only)
r = rest_at(g, 'VW-g-launch-early')
ck('Left: a page up, bomberman again at the top, as the stage starts '
   '(the list still there: it slides out; %s)' % r,
   early is not None and r is not None and r['sel'] == 3 and
   r['y'] == LIST_Y and near(at(early, SEL_X, r['y'] + r['h'] // 2), SEL['L']))
ck('the black frame came', 'snapshot black' in err(g))
ck('the launch slides the list out and the return brings it back',
   'list page 1 moves in state 4' in err(g) and
   'list page 1 moves in state 5' in err(g))
ck('after the return: the list, the game still picked in its place',
   gpick(g, 'VW-g-returned') == 3 and
   rest_at(g, 'VW-g-returned')['y'] == LIST_Y)
ck('B: Home (the carousel)', picked_row(ppm('VW-g-home'), 'L') is None)

# ------------------------------------------------- the cartridge colours


def reds(img):
    n = 0
    x0, y0, x1, y1 = COL
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            r, gg, b = at(img, x, y)
            if r > 150 and gg < 90 and b < 90:
                n += 1
    return n


plain, red = ppm('VW-color-plain'), ppm('VW-color-red')
ck('a game without a label: its own grey on the shelf',
   plain is not None and reds(plain) < 20)
ck('a red label with automatic colours: a red cartridge on the shelf',
   red is not None and reds(red) > 200)

# ------------------------------------------------ the work the shelf does
def swaps(e, what):
    """(t, sys, game, ledge) of every swap on a column (the first: the
    page coming up as it rests)"""
    return [(int(t), int(s), int(gm), float(lg)) for t, s, gm, lg in
            re.findall(r't=(\d+) ms: listview swap %s sys=(\d+) game=(-?\d+) '
                       r'ledge=(-?[\d.]+)' % what, e)]


def shelves(e, what):
    """(t, sys, panel) of every shelf worked out (its shadows)"""
    return [(int(t), int(s), int(p)) for t, s, p in re.findall(
        r't=(\d+) ms: listview shelf %s sys=(\d+) model=\d panel=(\d+)' %
        what, e)]


e = err('vwheld')
ck('one shelf for the system, however far the list goes (%d)' %
   len(shelves(e, 'media')), len(shelves(e, 'media')) == 1)
sw = swaps(e, 'media')
picks = [int(t) for t in re.findall(r't=(\d+) ms: listview pick game=', e)]
ck('a held button: the model waits edge-on and becomes the last pick once '
   '(%s)' % [s[2] for s in sw], [s[2] for s in sw[1:]] == [6])
ck('it waits for the pick to rest (150 ms after the last press)',
   len(sw) == 2 and bool(picks) and sw[1][0] - picks[-1] >= 140)
e = err('vwheldsys')
cs = [s[1] for s in shelves(e, 'console')]
ck('a held button: a shelf for the first pick a frame saw, then only the '
   'rested one\'s (%s)' % cs,
   len(cs) == 3 and cs[0] == 0 and 0 < cs[1] < 5 and cs[2] == 5)
ck('and the console becomes the rested pick\'s once',
   [s[1] for s in swaps(e, 'console')[1:]] == [5])
e = err('vwL')
picks = [int(t) for t in re.findall(r't=(\d+) ms: listview pick sys=1\b', e)]
cons = [int(t) for t, s, p in shelves(e, 'console') if s == 1]
sw = [s for s in swaps(e, 'console') if s[1] == 1]
ck('a single press: the row moves at once, the console\'s shelf comes a '
   'frame later', bool(picks and cons) and 0 < cons[0] - picks[0] <= 70)
ck('the spin swaps the model edge-on, half its 0.4 s after the press (%s)' %
   ([s[0] - picks[0] for s in sw[:1]] if picks else None),
   bool(picks and sw) and 170 <= sw[0][0] - picks[0] <= 260)
ck('the console shown while moving is the one before',
   ppm('VW-heldsys-moving') is not None and
   region(ppm('VW-heldsys-moving'), COL) != region(ppm('VW-heldsys-rest'),
                                                   COL))

# ------------------------------------------------------ the ledge's height
e = err('vwmvL')
cp = {s: p for t, s, p in shelves(e, 'console')}
mp = [p for t, s, p in shelves(e, 'media')]
ck('the front\'s top leaves the text its room (consoles <= 330, '
   'cartridges <= 282: %s %s)' % (sorted(cp.values()), mp),
   bool(cp and mp) and max(cp.values()) <= 330 and max(mp) <= 282)
ck('the ledge goes with the model: the NES and SNES cartridges\' fronts '
   'differ (%s)' % mp, len(set(mp)) >= 2)
sw = [s for s in swaps(e, 'console') if s[1] == 1]
ck('NES -> SNES: the ledge moves from one height to the other (%s)' %
   [s[3] for s in sw],
   bool(sw) and 0 in cp and 1 in cp and
   abs(sw[0][3] - (cp[0] - cp[1]) / 2.0) < 0.6 and sw[0][3] != 0)

# ----------------------------------------------- the moves, the spin, launch
for th in ('L', 'D'):
    e = err('vwmv' + th)
    mv = [ppm('VW-%s-mv-%d' % (th, i)) for i in range(6)]
    ck('%s: Home -> Game: the lists move (every key frame differs)' % th,
       all(m is not None for m in mv) and
       len({region(m, (0, 60, 640, 444)) for m in mv}) == 6)
    for page, st in ((0, 1), (1, 1), (1, 3), (0, 3), (1, 4), (1, 5)):
        ck('%s: list page %d moves in state %d' % (th, page, st),
           'list page %d moves in state %d' % (page, st) in e)
    mvb = [ppm('VW-%s-mvb-%d' % (th, i)) for i in range(1, 6)]
    ck('%s: Game -> Home: the lists move back (every key frame differs)' %
       th, all(m is not None for m in mvb) and
       len({region(m, (0, 60, 640, 444)) for m in mvb}) == 5)
    ck('%s: back Home, the first system picked again' % th,
       picked_row(mvb[-1], th) == 0)
    sp = [ppm('VW-%s-sp-%d' % (th, i)) for i in range(1, 6)]
    ck('%s: a pick spins the console (the column changes all the way)' % th,
       all(m is not None for m in sp) and
       len({region(m, COL) for m in sp}) == 5)
    ck('%s: the row moves at once' % th, picked_row(sp[0], th) == 1)
    gs = [ppm('VW-%s-gs-%d' % (th, i)) for i in range(1, 5)]
    ck('%s: a game\'s pick spins its cartridge' % th,
       all(m is not None for m in gs) and
       len({region(m, COL) for m in gs}) == 4)
    ln = [ppm('VW-%s-ln-%d' % (th, i)) for i in range(1, 6)]
    # the band at x 60 as tall as the pick's row says (Axelay: 56 px)
    rl = rest_at('vwmv' + th, 'VW-%s-ln-2' % th)
    run60 = sel_runs(ln[1], th, x=60) if ln[1] is not None else []
    ck('%s: the launch: the rows go left (the picked one\'s band at x 60, '
       'not at its place, its height: %s %s)' % (th, run60, rl),
       ln[1] is not None and not sel_runs(ln[1], th) and
       rl is not None and len(run60) == 1 and
       run60[0][1] - run60[0][0] + 1 == rl['h'] - 2 * BAND_DY[rl['h']] and
       abs(run60[0][0] - (rl['y'] + BAND_DY[rl['h']])) <= 1)
    ck('%s: the model\'s shadow fades as it lifts off (the ledge without '
       'it worked out once per launch and return)' % th,
       e.count('listview shadow fades bare=1') == 2)
    ck('%s: the ledge goes right (its front gone from x 430)' % th,
       ln[1] is not None and near(at(ln[1], 430, 330), BG[th], 16))
    ck('%s: the stage takes the screen, then the list comes back' % th,
       ln[4] is not None and picked_row(ln[4], th) is None and
       gpick('vwmv' + th, 'VW-%s-ln-back' % th, th) == 2)

# ---------------------------------------------------- carousel <-> list
e = err('vwmx1')
t = move_ms('vwmx1', 0, 1, 2)
ck('carousel Home -> a list: the consoles go, the list comes (%s ms)' % t,
   t is not None and 700 <= t <= 800 and
   'list page 1 moves in state 1' in e and
   'list page 0 moves' not in e)
ck('and back: the list goes up', 'list page 1 moves in state 3' in e)
ck('the list is on its way in, then up',
   region(ppm('VW-mx1-2'), (0, 60, 640, 444)) !=
   region(ppm('VW-mx1-3'), (0, 60, 640, 444)) and
   gpick('vwmx1', 'VW-mx1-3') == 0)
e = err('vwmx2')
t = move_ms('vwmx2', 0, 1, 2)
ck('a list Home -> cartridges: the list goes, the cartridges come (%s ms)' %
   t, t is not None and 700 <= t <= 800 and
   'list page 0 moves in state 1' in e and 'list page 1 moves' not in e)
ck('and back: the list rises', 'list page 0 moves in state 3' in e)
ck('the list on its way out is not the resting list',
   region(ppm('VW-mx2-1'), (0, 60, 640, 444)) is not None and
   picked_row(ppm('VW-mx2-1'), 'L') != 0)

# ------------------------------------------- Reduce motion, the idle list


def reports(tag):
    """(second, frames, redrawn, ms CPU per frame, full) of the test build's
    once-a-second report"""
    return [(int(s), int(f), int(r), float(c), int(u)) for s, f, r, c, u in
            re.findall(r'x7fe: t=(\d+) s: (\d+) frames, (\d+) redrawn, '
                       r'([\d.]+) ms CPU per frame, (\d+) full', err(tag))]


rp = reports('vwidle')
idle = [r for r in rp if r[0] >= 2]
ck('idle list: the model floats, every frame its rows only (%s)' %
   [(r[1], r[2], r[4]) for r in idle],
   bool(idle) and all(r[1] >= 15 and r[2] == r[1] and r[4] == 0
                      for r in idle))
ck('Mild: the system opens at once and Home comes back at once',
   (move_ms('vwmild', 0, 1, 2) or 999) <= 50 and
   (move_ms('vwmild', 2, 3, 0) or 999) <= 50)
e = err('vwmild')
picks = [int(t) for t in re.findall(r't=(\d+) ms: listview pick sys=1\b', e)]
sw = [s for s in swaps(e, 'console') if s[1] == 1]
ck('Mild: a pick switches the model in its first frame (%s ms), no spin '
   '(%d spin starts)' % ((sw[0][0] - picks[0]) if picks and sw else None,
                         e.count('listview spin ')),
   bool(picks and sw) and sw[0][0] - picks[0] <= 40 and
   'listview spin ' not in e)
f1, f2 = ppm('VW-mild-float1'), ppm('VW-mild-float2')
ck('Mild: the model still floats at rest (the column moves between two '
   'still moments)',
   f1 is not None and f2 is not None and region(f1, COL) != region(f2, COL))
ck('Off: a pick still spins',
   'listview spin console' in err('vwL') and
   'listview spin media' in err('vwL'))


def move_ks(tag):
    """(state, k) of each frame of a move between Home and a Game page"""
    return [(int(s), float(k)) for s, k in re.findall(
        r'views move state=(\d) k=([\d.]+)', err(tag))]


for tag, what in (('vwmild', 'list views'), ('vwopen1', 'carousels')):
    mk = move_ks(tag)
    ck('Mild, %s: opening and closing a system draw no frame of the move, '
       'only its end (%s)' % (what, mk),
       {s for s, _ in mk} == {1, 3} and all(k >= 1.0 for _, k in mk))
mk = move_ks('vwopen0')
ck('Off, carousels: the console turns into its cartridges frame by frame, '
   'and back (%d frames of the move)' % len([k for _, k in mk if k < 1]),
   len([k for s, k in mk if s == 1 and k < 1]) >= 20 and
   len([k for s, k in mk if s == 3 and k < 1]) >= 20)
rp = [r for r in reports('vwmild') if r[0] >= 3]
ck('Mild: the idle model floats (%s)' % [(r[2], r[4]) for r in rp],
   bool(rp) and rp[-1][2] >= 15 and rp[-1][4] == 0)
ck('Max: the system opens at once and Home comes back at once',
   (move_ms('vwmax', 0, 1, 2) or 999) <= 50 and
   (move_ms('vwmax', 2, 3, 0) or 999) <= 50)
e = err('vwmax')
picks = [int(t) for t in re.findall(r't=(\d+) ms: listview pick sys=1\b', e)]
sw = [s for s in swaps(e, 'console') if s[1] == 1]
ck('Max: a pick swaps at once, no spin',
   bool(picks and sw) and sw[0][0] - picks[0] <= 40 and
   'listview spin ' not in e)
ck('Max: opening and closing a system draw only the end',
   all(k >= 1.0 for _, k in move_ks('vwmax')) and bool(move_ks('vwmax')))
rp = [r for r in reports('vwmax') if r[0] >= 3]
ck('Max: the idle list costs nothing (%s)' % [(r[1], r[2]) for r in rp],
   bool(rp) and rp[-1][2] == 0)

# ------------------------------------------------------- Customization
# the preview under the two rows (viewcards.c): the focused row's views as
# cards side by side, from the margins down to the hints; on Cartridge
# Colors (three rows) the shelf's card under the third
card = (20, 186, 620, 442)
shelf = (20, 286, 620, 442)
sysc, slide = ppm('VW-cust-sys'), ppm('VW-cust-slide')
lst = ppm('VW-cust-sys-list')
ck('the cards are up on Systems view', sysc is not None)
ck('Right: the outline goes to the List card at once, nothing slides (the '
   'cards show both views)',
   slide is not None and region(slide, card) != region(sysc, card) and
   region(slide, card) == region(lst, card))
ck('Right: the card shows the list',
   lst is not None and region(lst, card) != region(sysc, card))
ck('Games view: its own picture',
   region(ppm('VW-cust-games'), card) != region(lst, card))
ck('Games view, Right: the list picture',
   region(ppm('VW-cust-games-list'), card) !=
   region(ppm('VW-cust-games'), card))
col = ppm('VW-cust-colors')
ck('Cartridge colors: the shelf of cartridges',
   col is not None and region(col, card) != region(lst, card))
ck('the card follows the rows above it too (Systems)',
   region(ppm('VW-cust-colors2'), shelf) == region(col, shelf))
ck('Reduce motion Max: no slide, the new picture at once',
   region(ppm('VW-M-cust-slide'), card) == region(lst, card))
cfg = open(os.path.join(LOG, 'vwcust.cfg'), encoding='utf-8').read()
ck('A and the list: Carousel again (no line), Games view saved as list',
   'systems_view' not in cfg and 'games_view=list' in cfg)
ck('the Games tab follows: Home is the carousel',
   picked_row(ppm('VW-cust-home'), 'L') is None)
cfg = open(os.path.join(LOG, 'vwlive.cfg'), encoding='utf-8').read()
ck('Left/Right saved both views',
   'systems_view=list' in cfg and 'games_view=list' in cfg)
ck('used at once: Home is a list', picked_row(ppm('VW-live-home'), 'L') == 0)
ck('and the Game page is a list',
   gpick('vwlive', 'VW-live-games') == 0)
for n in ('VW-D-cust-sys', 'VW-D-cust-sys-list', 'VW-D-cust-games',
          'VW-D-cust-colors'):
    img = ppm(n)
    # the page's left margin, beside the preview
    ck('dark: %s drawn on the dark page' % n,
       img is not None and near(at(img, 8, 300), BG['D']))
cfg = open(os.path.join(LOG, 'vwreset.cfg'), encoding='utf-8').read()
ck('Reset all settings: the views go back to the carousels',
   'systems_view' not in cfg and 'games_view' not in cfg and
   picked_row(ppm('VW-reset-home'), 'L') is None)

# ------------------------------------------------- rows of two heights


def tops_of(tall):
    t = [0]
    for x in tall:
        t.append(t[-1] + (ROW_H if x else SHORT_H))
    return t


def max_off(t):
    """the last offset: the first row top at or past total - view"""
    if t[-1] <= VIEW:
        return 0
    return min(x for x in t[:-1] if x >= t[-1] - VIEW)


# the snes list (views.sh): 1942, Aladdin*, Axelay*, bomberman,
# castlevania, Contra III*, donkey ... starfox, Super Mario World*, tetris,
# zelda; * with a second line
WALKS = (('mix', 'vwmix', [i in (1, 2, 5, 16) for i in range(19)], 7),
         ('short', 'vwshort', [False] * 14, 8),
         ('tall', 'vwtall', [True] * 14, 6))
for name, tag, tall, page in WALKS:
    t = tops_of(tall)
    mo = max_off(t)
    rs = rests(tag)
    bad = [r for r in rs if r['n'] == len(tall) and not (
        r['h'] == t[r['sel'] + 1] - t[r['sel']] and r['off'] in t and
        0 <= r['off'] <= mo and r['y'] == LIST_Y + t[r['sel']] - r['off'] and
        LIST_Y <= r['y'] and r['y'] + r['h'] <= LIST_Y + VIEW)]
    ck('%s: %d resting places, each pick whole on the screen at its row\'s '
       'real place (tops worked out here too; bad: %s)' % (name, len(rs),
                                                            bad[:2]),
       len(rs) >= len(tall) and not bad)
    ck('%s: the heights: %s' % (name, sorted({r['h'] for r in rs})),
       {r['h'] for r in rs} == {ROW_H if x else SHORT_H for x in tall})
    for s in ('top', 'page', 'end'):
        ck('%s: the picture %s agrees (band where the pick rests)' %
           (name, s), gpick(tag, 'VW-%s-%s' % (name, s)) is not None)
    r = rest_at(tag, 'VW-%s-page' % name)
    ck('%s: Right from the top: a screen of pixels down, row %d (%s)' %
       (name, page, r and r['sel']),
       r is not None and r['sel'] == page and t[page] <= VIEW < t[page + 1])
    r = rest_at(tag, 'VW-%s-end' % name)
    ck('%s: Down to the end: the last row, the list at its last offset '
       '(%d) (%s)' % (name, mo, r),
       r is not None and r['sel'] == len(tall) - 1 and r['off'] == mo)
    top, end = ppm('VW-%s-top' % name), ppm('VW-%s-end' % name)
    tt, te = track_colours(top), track_colours(end)
    ck('%s: the track: its thumb at the top first, at the foot at the end '
       '(%s %s)' % (name, tt, te),
       top is not None and end is not None and not near(tt[0], tt[1]) and
       near(te[0], tt[1]) and near(te[1], tt[0]))

print('-- the work of one move')
e = err('vwone')
p = [int(t) for t in re.findall(r't=(\d+) ms: listview pick game=', e)]
r = [(int(t), int(f)) for t, f in
     re.findall(r't=(\d+) ms: card read full=(\d)', e)
     if len(p) == 2 and int(t) >= p[1]]
ck('one move: one picture read, not in a whole frame %s' % r,
   len(r) == 1 and r[0][1] == 0)
ck('timing off: no slow-frame line', 'slow frame' not in e)
e = err('vwslow')
n = len(re.findall(r'log slow frame \d+ ms \(cpu \d+\): tick \d+, 3D \d+, '
                   r'page \d+, present \d+ \(vsync \d+\); \d+ pictures '
                   r'read \d+ ms, \d+ ledges built \d+ ms; rows \d+-\d+; '
                   r'list games snes #\d+', e))
total = e.count('log slow frame ')
ck('timing on: the frames\' parts are logged (%d of the list)' % n, n > 0)
ck('timing on: the log stops at 60 lines (%d)' % total, total == 60)

print('views checks: %s' % ('PASS' if not fails else '%d FAILED' % fails))
sys.exit(1 if fails else 0)
