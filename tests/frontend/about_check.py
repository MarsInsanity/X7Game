"""about_check - the checks of about.sh (Settings > About handheld's top:
the banner and the Device facts cards, aboutcards.c).

    python3 about_check.py <log dir> <snapshot dir>
"""
import os
import re
import sys

LOG, OUT = sys.argv[1], sys.argv[2]
fails = 0


def ok(cond, what):
    global fails
    print('%s: AB %s' % ('ok' if cond else 'FAIL', what))
    fails += not cond


def text(name):
    p = os.path.join(LOG, name)
    return open(p, encoding='utf-8', errors='replace').read() if os.path.exists(p) else ''


def err(tag):
    return text(tag + '.err')


def ppm(name):
    p = os.path.join(OUT, name + '.ppm')
    if not os.path.exists(p):
        return None
    d = open(p, 'rb').read()
    parts = d.split(maxsplit=4)
    w, h = int(parts[1]), int(parts[2])
    return w, h, parts[4][-w * h * 3:]


def q565(r, g, b):
    r5, g6, b5 = r >> 3, g >> 2, b >> 3
    return ((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2))


SEL = {'L': q565(0xB5, 0xB6, 0xE4), 'D': q565(0x2D, 0x2A, 0x5A)}
BG = {'L': q565(255, 255, 255), 'D': q565(0x12, 0x12, 0x14)}


def px(img, x, y):
    w, _, b = img
    i = (y * w + x) * 3
    return b[i], b[i + 1], b[i + 2]


def near(a, b, tol=8):
    return all(abs(a[k] - b[k]) <= tol for k in range(3))


def count(img, col, box, tol=8):
    w, _, b = img
    n = 0
    for y in range(box[1], box[3]):
        for x in range(box[0], box[2]):
            i = (y * w + x) * 3
            if all(abs(b[i + k] - col[k]) <= tol for k in range(3)):
                n += 1
    return n


def bbox(img, col, box, tol=8):
    """the bounding box of the pixels near col inside box, or None"""
    w, _, b = img
    x0 = y0 = 10 ** 6
    x1 = y1 = -1
    for y in range(box[1], box[3]):
        for x in range(box[0], box[2]):
            i = (y * w + x) * 3
            if all(abs(b[i + k] - col[k]) <= tol for k in range(3)):
                x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
    return (x0, y0, x1 + 1, y1 + 1) if x1 >= 0 else None


def longest_run(img, col, box, tol=4):
    """the longest horizontal run of pixels near col in box"""
    best = 0
    for y in range(box[1], box[3]):
        run = 0
        for x in range(box[0], box[2]):
            if near(px(img, x, y), col, tol):
                run += 1
                best = max(best, run)
            else:
                run = 0
    return best


def diff(a, b, box):
    n = 0
    for y in range(box[1], box[3]):
        for x in range(box[0], box[2]):
            if px(a, x, y) != px(b, x, y):
                n += 1
    return n


def pages(tag):
    return re.findall(r'x7fe: page ([^:]+):', err(tag))


def draw_log(name):
    p = os.path.join(OUT, name + '.draw')
    if not os.path.exists(p):
        return None
    recs = []
    for ln in open(p, encoding='utf-8', errors='replace').read().splitlines():
        f = ln.split('\t', 11)
        if len(f) >= 12:
            recs.append((f[0], int(f[1]), int(f[2]), int(f[3]), int(f[4]), f[11]))
    return recs


LRM = '‎'
BANNER = (20, 74, 620, 224)
PILL_ROWS = (0, 276, 640, 283)	# a card's top margin: the pill alone, no text or icon
STRIP = (0, 274, 640, 402)

# ------------------------------------------------------------ the facts
e = err('ab_L').replace(LRM, '')
m = re.findall(r'x7fe: facts cards (.*)', e)
facts = re.findall(r'\[([^|\]]*) \| ([^\]]*)\]', m[0]) if m else []
ok(facts == [('1× MIPS 74Kc', '900 MHz'), ('114 MB', '73 MB free'),
             ('37.8/64 GB', 'TF card'), ('3.5" 640×480', 'size, resolution'),
             ('3500 mAh', '86% now')],
   'the five cards\' texts: CPU at the kernel\'s 900 MHz (nzclk=), the memory '
   'from /proc/meminfo, X7DATA used/total, the panel, the battery (%s)' % (facts,))

# ------------------------------------------------------- the cards' A target
seq = pages('ab_L')
tail = seq[seq.index('About handheld'):] if 'About handheld' in seq else []
ok(tail[:6] == ['About handheld', 'CPU', 'Memory', 'Storage', 'Display', 'Battery'],
   'A on each card opens its page: CPU, Memory (Settings > Memory), Storage, '
   'Display (the details), Battery (%s)' % (tail[:7],))
hints = re.findall(r'x7fe: hints (.*)', err('ab_L'))
ok(any('MOVE' in h and '[A OPEN]' in h for h in hints),
   'on the cards the hints say MOVE, BACK, OPEN')
ok(not any('CONFIRM' in h for h in hints), 'no hint says CONFIRM here')

# ------------------------------------------------ light and dark, the top
for th in 'LD':
    top, top2 = ppm('AB-%s-top' % th), ppm('AB-%s-top2' % th)
    ok(top and top2 and top[2] == top2[2],
       '%s: the page at rest is the same picture a second later (the reading '
       'again every second draws nothing new)' % th)
    if not top:
        continue
    ok(near(px(top, 100, 100), (0, 0, 0), 4) and near(px(top, 30, 220), (0, 0, 0), 4),
       '%s: the banner is black in both themes' % th)
    ok(near(px(top, 5, 100), BG[th], 4),
       '%s: the page beside the banner is the theme\'s' % th)
    bx = bbox(top, SEL[th], PILL_ROWS)
    ok(bx and abs(bx[0] - 20) <= 1 and abs(bx[2] - 170) <= 1 and
       count(top, SEL[th], (20, 274, 170, 402)) > 9000,
       '%s: the picked card is a selection pill 150 wide, from the margin (%s)' % (th, bx))
    # the mark: white X, lavender 7 (the boot picture's colours)
    ok(count(top, (0xF0, 0xF0, 0xF4), (56, 104, 190, 190)) > 600 and
       count(top, (0xB3, 0xAC, 0xFF), (56, 104, 190, 190)) > 300,
       '%s: the X7 mark: a white X and a lavender 7' % th)
    ok(count(top, (0x44, 0x3A, 0x94), (440, 74, 620, 224), 10) > 2500,
       '%s: the purple colourway\'s band (the boot picture\'s) on the art side' % th)

# the row scrolled to Battery: the picked card at the margin, Right at the end
# does nothing, the way back (B) finds it there
for th in 'LD':
    b, b2, bp = ppm('AB-%s-battery' % th), ppm('AB-%s-battery2' % th), ppm('AB-%s-battery-page' % th)
    ok(b and b2 and b[2] == b2[2], '%s: Right at the last card changes nothing' % th)
    if b:
        bx = bbox(b, SEL[th], PILL_ROWS)
        ok(bx and abs(bx[0] - 470) <= 1 and abs(bx[2] - 620) <= 1,
           '%s: the row slid so that the picked Battery card is whole inside '
           'the margins (%s)' % (th, bx))
    cpu = ppm('AB-%s-cpu-again' % th)
    top = ppm('AB-%s-top' % th)
    ok(cpu and top and diff(cpu, top, STRIP) == 0,
       '%s: Left four times is the top again' % th)
    low, up = ppm('AB-%s-low' % th), ppm('AB-%s-up' % th)
    ok(low and longest_run(low, (0, 0, 0), (0, 70, 640, 450)) < 40 and
       longest_run(top, (0, 0, 0), (0, 70, 640, 450)) > 300,
       '%s: walked down the list the banner and the cards scrolled out of view' % th)
    ok(up and top and diff(up, top, (0, 70, 640, 450)) == 0,
       '%s: and walked back up they are there again, as they were' % th)

# the CPU and Display details: G3's dialog over the page (scrim, a card with
# the title, a line "name: value" for each fact, OK)
for th in 'L':
    cpu = ppm('AB-%s-cpu' % th)
    top = ppm('AB-%s-top' % th)
    ok(cpu and top and diff(cpu, top, (0, 70, 640, 450)) > 20000,
       '%s: the CPU details: a dialog over the page, dimmed by its scrim' % th)
dlog = draw_log('AB-L-cpu') or []
tags = [r[5].replace(LRM, '') for r in dlog if r[0] in 'TP']
ok(all(t in tags for t in ('CPU', 'Model: MIPS 74Kc', 'Cores: 1', 'Clock speed: 900 MHz',
                           'Architecture: MIPS32r2 + FPU', 'OK')),
   'the CPU details: title, model, cores, clock (900 MHz), MIPS32r2 + FPU, OK (%s)' % (tags[-10:],))
dlog = draw_log('AB-L-display') or []
tags = [r[5].replace(LRM, '') for r in dlog if r[0] in 'TP']
ok(all(t in tags for t in ('Display', 'Size: 3.5"', 'Resolution: 640×480',
                           'Color depth: 16-bit', 'OK')),
   'the Display details: size, resolution, colour depth, OK (%s)' % (tags[-8:],))

# ---------------------------------------------------- the animation
mx, mr = ppm('AB-M-r3'), ppm('AB-M-r3-rest')
of, orst = ppm('AB-O-r3'), ppm('AB-O-r3-rest')
ok(mx and mr and diff(mx, mr, STRIP) == 0,
   'Reduce motion Max: the row is at its place at once (no slide)')
ok(of and orst and diff(of, orst, STRIP) > 500,
   'Reduce motion Off: the row slides (a frame on the way is not the one at rest)')

# ---------------------------------------------------- the colourway
base = ppm('AB-L-top')
ART = (440, 74, 620, 224)
for c, band in (('red', (0x9A, 0x2A, 0x30)), ('transparent_green', (0x15, 0x84, 0x74)),
                ('white', (0x3E, 0x45, 0x74))):
    im = ppm('AB-c-%s' % c)
    ok(im and base and diff(im, base, ART) > 4000 and count(im, band, ART, 10) > 2500,
       'the banner follows the handheld colour %s: its band (%s) and its R36S' % (c, band))
    ok(im and base and diff(im, base, (20, 262, 640, 420)) == 0 and
       diff(im, base, (20, 74, 440, 224)) == 0,
       'and nothing else on the page changes with it (%s)' % c)
live_b, live_a = ppm('AB-live-before'), ppm('AB-live-after')
ok(live_b and live_a and diff(live_b, live_a, ART) > 4000 and
   'handheld_color=' in text('ab_live.cfg'),
   'the colour changed in Customization > Colors shows in the banner when About is '
   'open again')
r1 = re.findall(r'x7fe: handheld render (\w+) 180x150', err('ab_live'))
ok(len(r1) == 2 and r1[0] != r1[1],
   'the banner was made twice: once per colour (%s), not on every frame' % (r1,))
r2 = re.findall(r'x7fe: handheld render (\w+) 180x150', err('ab_idle'))
ok(len(r2) == 1, 'idle for 3 s, then Right four times: the banner is made once (%d)' % len(r2))

# ---------------------------------------------------------- legibility
small = []
shots = sorted(f[:-5] for f in os.listdir(OUT) if f.startswith('AB-') and f.endswith('.draw'))
for s in shots:
    for k, x, y, w, h, tag in draw_log(s) or []:
        if k in ('T', 'P') and h < 15 and tag.strip():
            small.append((s, tag, h))
ok(shots and not small, 'nothing drawn under 15 px in %d snapshots (%s)' % (len(shots), small[:4]))

# ---------------------------------------------------- the other languages
for lang in 'de es fr it ja pt-BR ru zh-CN'.split():
    top, bat = ppm('AB-%s-top' % lang), ppm('AB-%s-battery' % lang)
    sm = err('ab_' + lang)
    ok(top and bat and 'missing=0' in ''.join(re.findall(r'snapshot AB-%s-top.*' % lang, sm)),
       '%s: every glyph of the page is there' % lang)
    cut = []
    for s in ('AB-%s-top' % lang, 'AB-%s-battery' % lang):
        for k, x, y, w, h, tag in draw_log(s) or []:
            if k == 'T' and 280 <= y <= 400 and '...' in tag:
                cut.append((s, tag))
    ok(not cut, '%s: no card text is cut with "..." (%s)' % (lang, cut[:3]))

# --------------------------------------------------------------- Arabic
ar, arb = ppm('AB-ar-top'), ppm('AB-ar-battery')
if ar:
    bx = bbox(ar, SEL['L'], PILL_ROWS)
    ok(bx and abs(bx[0] - 470) <= 1 and abs(bx[2] - 620) <= 1,
       'Arabic: the row starts at the right: the picked CPU card is the right-hand one (%s)' % (bx,))
    ok(count(ar, (0x44, 0x3A, 0x94), (20, 74, 200, 224), 10) > 2500 and
       count(ar, (0x44, 0x3A, 0x94), (440, 74, 620, 224), 10) < 300,
       'Arabic: the banner\'s art side (the band and the R36S) is at the left')
    ok(count(ar, (0xF0, 0xF0, 0xF4), (225, 104, 375, 190)) > 600 and
       count(ar, (0xF0, 0xF0, 0xF4), (376, 140, 590, 190)) > 200 and
       count(ar, (0xF0, 0xF0, 0xF4), (20, 74, 200, 224)) < 100,
       'Arabic: the X7 mark and its tagline sit at the start (the right), the mark not flipped')
if arb:
    bx = bbox(arb, SEL['L'], PILL_ROWS)
    ok(bx and abs(bx[0] - 20) <= 1 and abs(bx[2] - 170) <= 1,
       'Arabic: after four presses toward the left the picked Battery card is '
       'the left-hand one (%s)' % (bx,))
ok(pages('ab_ar')[-3:] == ['About handheld', 'Battery', 'About handheld'] or
   'Battery' in ' '.join(pages('ab_ar')) or 'البطارية' in ' '.join(pages('ab_ar')),
   'Arabic: A on the Battery card opens the Battery page (%s)' % (pages('ab_ar')[-3:],))

# ----------------------------------- the X7 mark is the boot picture's
here = os.path.dirname(os.path.abspath(__file__))
repo = os.path.normpath(os.path.join(here, '..', '..'))
try:
    py = open(os.path.join(repo, 'br2-external', 'board', 'r36sx', 'mklogo.py'),
              encoding='utf-8').read()
    cs = open(os.path.join(repo, 'br2-external', 'package', 'x7-frontend', 'src',
                           'aboutcards.c'), encoding='utf-8').read()

    def nums(s):
        return [float(v) for v in re.findall(r'-?\d+(?:\.\d+)?', s)]
    bars = nums(re.search(r'X_BARS = (\[.*?\])\nSEVEN', py, re.S).group(1))
    seven = nums(re.search(r'SEVEN = (\[.*?\])\nMARK_W', py, re.S).group(1))
    cbars = nums(re.search(r'X_BARS\[2\]\[4\]\[2\] = \{(.*?)\};', cs, re.S).group(1))
    cseven = nums(re.search(r'SEVEN\[6\]\[2\] = \{(.*?)\};', cs, re.S).group(1))
    ok(bars == cbars and seven == cseven,
       'the mark\'s polygons are mklogo.py\'s X_BARS and SEVEN (%d + %d numbers)' %
       (len(bars), len(seven)))
    cols = re.findall(r'\(0x([0-9A-F]{2}), 0x([0-9A-F]{2}), 0x([0-9A-F]{2})\)', py)
    ok(('F0', 'F0', 'F4') in cols and ('B3', 'AC', 'FF') in cols and
       'RGB(0xF0, 0xF0, 0xF4)' in cs and 'RGB(0xB3, 0xAC, 0xFF)' in cs,
       'and its colours are the boot picture\'s (F0F0F4, B3ACFF)')
except (OSError, AttributeError) as ex:
    ok(False, 'the mark against mklogo.py (%s)' % ex)

print('about_check: %s (%d failed)' % ('PASS' if not fails else 'FAIL', fails))
sys.exit(1 if fails else 0)