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
LIST_Y, ROW_H, ROWS = 78, 40, 9
SEL_X = 375		# inside a picked row's band, right of any text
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
    """the screen row (0..8) whose band has the selection colour; None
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
    ck('%s: R2 jumps five systems (row 6)' % th,
       picked_row(ppm('VW-%s-home-r2' % th), th) == 6)
    games = ppm('VW-%s-games' % th)
    ck('%s: A on the list opens the system\'s list, first game picked' % th,
       games is not None and picked_row(games, th) == 0)
    ck('%s: Down: Aladdin, and its information' % th,
       picked_row(ppm('VW-%s-games-meta' % th), th) == 1)
    ck('%s: bomberman picked (row 3)' % th,
       picked_row(ppm('VW-%s-games-3' % th), th) == 3)
    badge = ppm('VW-%s-badge' % th)
    ck('%s: R2 jumps to the next letter (castlevania, row 4)' % th,
       picked_row(badge, th) == 4)
    ck('%s: the letter badge is up' % th,
       near(at(badge, 296, 214), SEL[th]))
    opt = ppm('VW-%s-opt' % th)
    ck('%s: X opens the options panel over the list' % th,
       opt is not None and region(opt, (100, 90, 540, 400)) !=
       region(badge, (100, 90, 540, 400)) and
       picked_row(opt, th) != 4)
    srch = ppm('VW-%s-search' % th)
    ck('%s: START opens Search' % th,
       srch is not None and region(srch, (0, 60, 640, 440)) !=
       region(badge, (0, 60, 640, 440)))
    back = ppm('VW-%s-back-home' % th)
    ck('%s: B back to the Home list, the system still picked' % th,
       back is not None and picked_row(back, th) == 1)
    ck('%s: list -> list: the system opens at once (<= 50 ms)' % th,
       (move_ms(tag, 0, 1, 2) or 999) <= 50)
    ck('%s: and Home comes back at once' % th,
       (move_ms(tag, 2, 3, 0) or 999) <= 50)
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
ck('Home list: R2 stops at the last system (row 8 of the scrolled list)',
   picked_row(ppm('VW-sys-end'), 'L') == 8)
ck('Home list: L2 jumps five back (system 4, row 3)',
   picked_row(ppm('VW-sys-l2'), 'L') == 3)
ck('Home list: Right a page and Left a page back to the first',
   picked_row(ppm('VW-sys-rl'), 'L') == 0)
t = move_ms('vwsys', 0, 1, 2)
ck('list -> cartridges: only the cartridges\' move (%s ms, about 400)' % t,
   t is not None and 350 <= t <= 450)
ck('the cartridges show (no list on the Game page)',
   picked_row(ppm('VW-sys-carts'), 'L') is None)
ck('B: back to the Home list', picked_row(ppm('VW-sys-back'), 'L') == 0)

# ------------------------------------------------------ the Game page's list
g = 'vwgame'
t = move_ms(g, 0, 1, 2)
ck('carousel -> list: only the consoles\' move (%s ms, about 350)' % t,
   t is not None and 300 <= t <= 400)
ck('the list opens on the first game', picked_row(ppm('VW-g-list'), 'L') == 0)
ck('R2 x3: #, A, B -> C (castlevania)',
   picked_row(ppm('VW-g-r2x3'), 'L') == 4)
ck('L2 from the first C: the first B (bomberman)',
   picked_row(ppm('VW-g-l2'), 'L') == 3)
ck('Right: a page down (metroid, the last row)',
   picked_row(ppm('VW-g-page'), 'L') == 8)
st = [s[2] for s in states(g)]
ck('A launches: the stage, the game, the return, the list (2 4 5 2)',
   '2,4,5,2' in ','.join(map(str, st)))
early = ppm('VW-g-launch-early')
ck('the list is gone at once when the stage starts',
   early is not None and picked_row(early, 'L') is None)
ck('the black frame came', 'snapshot black' in err(g))
ret = [s for s in states(g) if s[1] == 5 and s[2] == 2]
lau = [s for s in states(g) if s[2] == 5]
ck('the return ends without the carousel\'s coming back',
   bool(ret and lau) and ret[0][0] - lau[0][0] < 2200)
ck('after the return: the list, the game still picked',
   picked_row(ppm('VW-g-returned'), 'L') == 0)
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
e = err('vwheld')
drawn = [(int(t), int(gm), int(lb)) for t, gm, lb in re.findall(
    r't=(\d+) ms: listview model drawn media sys=\d+ game=(-?\d+) '
    r'label=(\d)', e)]
shelves = re.findall(r'listview shelf media sys=(\d+)', e)
ck('one shelf for the system, however far the list goes (%d)' %
   len(shelves), len(shelves) == 1)
# the drawings after the list opened on game 0 (a frame draws every 33 ms,
# the presses come every 16: some picks are never drawn)
moved = [d for d in drawn if d[1] > 0]
ck('the first press reads its label at once',
   bool(moved) and moved[0][2] == 1)
ck('a held button runs on with the plain label',
   len(moved) >= 3 and not any(lb for _, gm, lb in moved[1:-1]))
last = [d for d in drawn if d[1] == 6]
ck('the pick rests: its label is read and the model drawn again',
   len(last) == 2 and last[0][2] == 0 and last[1][2] == 1 and
   last[1][0] - last[0][0] >= 150)
ck('at rest the model is not drawn again (one drawing per pick)',
   len(drawn) <= 8 and drawn[-1][1] == 6)
e = err('vwheldsys')
cons = [(int(t), int(s)) for t, s in re.findall(
    r't=(\d+) ms: listview shelf console sys=(\d+)', e)]
ck('a held button: the consoles\' shelves wait for the rest (%d built)' %
   len(cons), len(cons) == 2 and cons[-1][1] == 5)
e = err('vwL')
picks = [int(t) for t in re.findall(r't=(\d+) ms: listview pick sys=1\b', e)]
cons = [int(t) for t in re.findall(
    r't=(\d+) ms: listview shelf console sys=1 ', e)]
ck('a single press: the row moves at once, the console\'s shelf comes a '
   'frame later', bool(picks and cons) and 0 < cons[0] - picks[0] <= 70)
ck('the console shown while moving is the one before',
   ppm('VW-heldsys-moving') is not None and
   region(ppm('VW-heldsys-moving'), COL) != region(ppm('VW-heldsys-rest'),
                                                   COL))

# ------------------------------------------------------- Customization
card = (244, 82, 396, 194)
sysc, slide = ppm('VW-cust-sys'), ppm('VW-cust-slide')
lst = ppm('VW-cust-sys-list')
ck('the card is up on Systems view', sysc is not None)
ck('Right: the card slides (mid-way it is neither picture)',
   slide is not None and region(slide, card) != region(sysc, card) and
   region(slide, card) != region(lst, card))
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
ck('the card follows the rows below it too (Systems)',
   region(ppm('VW-cust-colors2'), card) == region(col, card))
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
   picked_row(ppm('VW-live-games'), 'L') == 0)
for n in ('VW-D-cust-sys', 'VW-D-cust-sys-list', 'VW-D-cust-games',
          'VW-D-cust-colors'):
    img = ppm(n)
    ck('dark: %s drawn on the dark page' % n,
       img is not None and near(at(img, 100, 120), BG['D']))
cfg = open(os.path.join(LOG, 'vwreset.cfg'), encoding='utf-8').read()
ck('Reset all settings: the views go back to the carousels',
   'systems_view' not in cfg and 'games_view' not in cfg and
   picked_row(ppm('VW-reset-home'), 'L') is None)

print('views checks: %s' % ('PASS' if not fails else '%d FAILED' % fails))
sys.exit(1 if fails else 0)
