#!/usr/bin/env python3
"""rtlcheck - rtl.sh's checks: <log dir> <snapshot dir> <walk>...

Each walk ran left to right (snapshots RTLL-<walk>-<name>) and mirrored
(RTLR-<walk>-<name>: X7FE_FORCE_RTL=1, the side keys swapped). For each
pair (docs/RTL-PLAN.md 4.3):

  behaviour  the trace lines up to the snapshot (hints, pages, picks,
             states, ripples) are the same; a ripple's x is mirrored;
  geometry   every record of the left-to-right draw log (text, paragraph
             box, icon, rect, circle, shape) has a partner in the mirrored
             one: same tag, top and height, at x' = 640 - x - w (+-1); a
             directional icon (the chevron) is drawn flipped there, any
             other is not;
  pixels     the left-to-right picture flipped against the mirrored one,
             the text boxes, the unflipped icons and the page's
             stay-left-to-right regions masked: at most 0.1 % of the
             pixels differ by more than a small channel delta.

A snapshot is "expected mirrored" (EXPECT below) or "not yet". An
expected page fails on any check; a not-yet page only reports, and says
when it already passes (it can be flipped). A snapshot without its partner
fails either way.

stdlib only; Pillow makes the pixel check fast when it is there."""
import os
import re
import sys

LOG, OUT = sys.argv[1], sys.argv[2]
WALKS = sys.argv[3:]
W, H = 640, 480
PIX_DELTA = 48		# a channel further off than this differs
PIX_RATIO = 0.001	# at most this share of the compared pixels may differ
SRC = os.environ.get('SRC') or os.path.join(
    os.path.dirname(os.path.abspath(__file__)), '..', '..', 'br2-external',
    'package', 'x7-frontend', 'src')

# --------------------------------------------------------------- the pages
#
# "<walk>-<snapshot>": 'mirrored' once the page's batch has landed; every
# other snapshot is "not yet" (it reports, it does not fail). To flip a
# page: add it here (docs/RTL-PLAN.md 4.3, "Flipping a page").
EXPECT = {
    # B2 (ui.c header, nav.c tabs): the Apps tab of the test tree is its
    # "No apps yet" page (nav.c), the header and the hints
    'tabs-apps': 'mirrored',
    # B1 + B2 (the list widgets, the header, tabs and breadcrumb)
    'tabs-settings': 'mirrored',
    'settings-root': 'mirrored',
    'settings-set-about': 'mirrored',
    'settings-set-customization': 'mirrored',
    'settings-set-display': 'mirrored',
    'settings-set-security': 'mirrored',
    'settings-set-sound': 'mirrored',
    'settings-set-system': 'mirrored',
    'widgets-autodim': 'mirrored',
    'widgets-bright': 'mirrored',
    'widgets-hide': 'mirrored',
    'widgets-hide-on': 'mirrored',
    'widgets-move': 'mirrored',
    'widgets-volume': 'mirrored',
}

# The regions that stay left to right (docs/RTL-PLAN.md 1.3), in the
# left-to-right design's screen coordinates (x0, y0, x1, y1, why). Each is
# exempt where it is and where it would be mirrored: an object picture that
# moves to the other side is not flipped, and one that stays (the pill)
# stays. GLOBAL applies to every snapshot.
GLOBAL = [
    # the glyph's own box (body 602..630, nub from 600, rows 16..34): no
    # wider, or the R badge next to it would be exempt too
    (599, 15, 631, 35, 'the status bar battery glyph: placed, not flipped'),
]
CAROUSEL_3D = (0, 74, 640, 440, 'the 3D carousel: models, not flipped; '
               'their slots are checked by the boxes')
SHELF_3D = (396, 74, 640, 444, 'the list view\'s 3D shelf column: the ledge '
            'and its model, placed, not flipped')
KEYBOARD = (20, 298, 620, 442, 'the keyboard: Latin QWERTY, unmirrored (D4)')
ALLOW = {
    'home-home': [CAROUSEL_3D],
    'home-home-opt': [CAROUSEL_3D],
    'home-search': [KEYBOARD],
    'home-game': [CAROUSEL_3D],
    'home-game-opt': [CAROUSEL_3D],
    'lists-hlist': [SHELF_3D],
    'lists-glist': [SHELF_3D],
    'settings-set-battery': [(0, 74, 640, 300,
                              'the 3D battery: placed, not flipped')],
    'settings-set-storage': [(0, 74, 640, 300,
                              'Storage\'s 3D bar model: placed, not flipped')],
}
# the Dark mode cards' mocks (themecards.c) on Display: each mock's battery
# moves as a box and is not flipped, as the status bar's is not (the rows:
# the chosen card lifted or not)
MOCK_BATTERIES = [(272, 94, 290, 114, 'the Light card mock\'s battery: '
                   'moved, not flipped'),
                  (522, 94, 540, 114, 'the Dark card mock\'s battery: '
                   'moved, not flipped')]
for _k in ('settings-set-display', 'widgets-bright', 'widgets-autodim'):
    ALLOW[_k] = MOCK_BATTERIES

# The shoulder badges' letters name physical buttons (docs/RTL-PLAN.md 1.2,
# 1.4): right to left the badge at the tab group's left end still says L,
# so the partner of the header's "L" at x is the "R" at 640 - x - w, and
# the other way round.
PHYSICAL = {'L': 'R', 'R': 'L'}
HEADER_Y1 = 50

fails = 0


def partner_tag(r):
    """the tag a record's mirrored partner carries"""
    if r['k'] == 'T' and r['y'] < HEADER_Y1:
        return PHYSICAL.get(r['tag'], r['tag'])
    return r['tag']


def say(ok, msg):
    global fails
    print(('ok: RTL: ' if ok else 'FAIL: RTL: ') + msg)
    if not ok:
        fails += 1


# ------------------------------------------------------------ the icons


def directional_icons():
    """the icon ids that turn round (rtl_icon(..., 1)): the chevron"""
    try:
        h = open(os.path.join(SRC, 'icons.h'), encoding='utf-8').read()
    except OSError:
        return set()
    body = h[h.find('enum icon_id {'):]
    body = body[:body.find('}')]
    names = re.findall(r'^\s*(ICON_\w+)', body, re.M)
    return {'icon%d' % names.index(n) for n in ('ICON_CHEVRON',)
            if n in names}


DIRECTIONAL = directional_icons()

# ------------------------------------------------------------ the logs


def err(tag):
    try:
        return open(os.path.join(LOG, tag + '.err'), encoding='utf-8',
                    errors='replace').read()
    except OSError:
        return ''


TRACE = re.compile(r'^x7fe: (?:t=\d+ ms: )?((?:hints |page |pick |ripple at |'
                   r'settings |listview pick|state |snapshot ).*)$')


def traces(tag, prefix):
    """the trace lines, times dropped, a ripple's x mirrored back for the
    mirrored run; split at the snapshots: {snapshot: lines before it}"""
    out, cur = {}, []
    for line in err(tag).splitlines():
        m = TRACE.match(line)
        if not m:
            continue
        t = m.group(1)
        if t.startswith('snapshot '):
            name = t.split()[1]
            if name.startswith(prefix):
                out[name[len(prefix):]] = list(cur)
            continue
        r = re.match(r'ripple at (-?\d+),(-?\d+) (\d+)x(\d+)', t)
        if r and prefix.startswith('RTLR'):
            x, y, w, h = map(int, r.groups())
            t = 'ripple at %d,%d %dx%d' % (W - x - w, y, w, h)
        cur.append(t)
    return out


def draw_log(name):
    try:
        lines = open(os.path.join(OUT, name + '.draw'),
                     encoding='utf-8', errors='replace').read().splitlines()
    except OSError:
        return None
    recs = []
    for ln in lines:
        # kind x y w h bx bw clipx0 clipy0 clipx1 clipy1 tag (gfx.c)
        f = ln.split('\t', 11)
        if len(f) < 12:
            continue
        recs.append(dict(k=f[0], x=int(f[1]), y=int(f[2]), w=int(f[3]),
                         h=int(f[4]), bx=int(f[5]), bw=int(f[6]),
                         cy0=int(f[8]), cy1=int(f[10]), tag=f[11]))
    return recs


def mirrored_rect(r):
    x0, y0, x1, y1 = r[:4]
    return (W - x1, y0, W - x0, y1)


def inside(rec, rects):
    for r in rects:
        x0, y0, x1, y1 = r[:4]
        if (rec['x'] >= x0 - 1 and rec['x'] + rec['w'] <= x1 + 1 and
                rec['y'] >= y0 - 1 and rec['y'] + rec['h'] <= y1 + 1):
            return True
    return False


GROUP = {'T': 'T', 'P': 'P', 'I': 'I', 'F': 'I', 'R': 'R', 'C': 'C',
         'V': 'V'}


def geometry(ltr, rtl, allow):
    """(matched, total, misses): each left-to-right record's mirrored
    partner; records in an allowed region (or its mirror) are exempt"""
    rects = allow + [mirrored_rect(r) for r in allow]
    pool = {}
    for r in rtl:
        if inside(r, rects):
            continue
        pool.setdefault((GROUP.get(r['k']), r['tag'], r['y'], r['h']),
                        []).append(r)
    matched, total, misses = 0, 0, []
    for r in ltr:
        if inside(r, rects):
            continue
        total += 1
        cand = pool.get((GROUP.get(r['k']), partner_tag(r), r['y'], r['h']),
                        [])
        hit = None
        for c in cand:
            if r['k'] == 'P':
                ok = abs(c['bx'] - (W - r['bx'] - r['bw'])) <= 1 and \
                     c['bw'] == r['bw']
            else:
                ok = abs(c['x'] - (W - r['x'] - r['w'])) <= 1 and \
                     abs(c['w'] - r['w']) <= 1
            if ok and GROUP[r['k']] == 'I':
                want_flip = (r['k'] == 'I') == (r['tag'] in DIRECTIONAL)
                ok = (c['k'] == 'F') == want_flip
            if ok:
                hit = c
                break
        if hit is not None:
            cand.remove(hit)
            matched += 1
        else:
            misses.append('%s %r at %d,%d %dx%d' % (r['k'], r['tag'][:24],
                                                    r['x'], r['y'], r['w'],
                                                    r['h']))
    return matched, total, misses


# ------------------------------------------------------------ the pixels


def ppm(name):
    try:
        d = open(os.path.join(OUT, name + '.ppm'), 'rb').read()
    except OSError:
        return None
    f = d.split(None, 4)
    return f[4][-W * H * 3:]


def masks(ltr, rtl, allow):
    """the boxes not compared, in the mirrored picture's coordinates"""
    boxes = []
    rects = GLOBAL + allow
    for r in rects:
        boxes.append(r[:4])
        boxes.append(mirrored_rect(r))
    for recs, flip in ((ltr, True), (rtl, False)):
        for r in recs or []:
            if r['k'] in 'TP' or (r['k'] == 'I' and r['tag'] not in
                                  DIRECTIONAL):
                # the text reads the same way in both; an icon that does
                # not turn is not flipped (+-2: anti-aliasing)
                x0, y0 = r['x'] - 2, r['y'] - 2
                x1, y1 = r['x'] + r['w'] + 2, r['y'] + r['h'] * 2 + 2
                if r['k'] in 'TP':
                    y0 = r['y'] - r['h'] // 2
                if flip:
                    x0, x1 = W - x1, W - x0
                boxes.append((x0, y0, x1, y1))
    return boxes


def pixel_diff(a, b, boxes):
    """the share of the unmasked pixels that differ: the left-to-right
    picture a flipped against b"""
    try:
        from PIL import Image, ImageChops, ImageDraw
    except ImportError:
        Image = None
    if Image is not None:
        ia = Image.frombytes('RGB', (W, H), a).transpose(Image.FLIP_LEFT_RIGHT)
        ib = Image.frombytes('RGB', (W, H), b)
        m = Image.new('L', (W, H), 255)
        dr = ImageDraw.Draw(m)
        for x0, y0, x1, y1 in boxes:
            dr.rectangle((x0, y0, x1 - 1, y1 - 1), fill=0)
        d = ImageChops.difference(ia, ib)
        r, g, bb = d.split()
        mx = ImageChops.lighter(ImageChops.lighter(r, g), bb)
        hit = mx.point(lambda v: 255 if v > PIX_DELTA else 0)
        hit = ImageChops.multiply(hit, m)
        n = hit.histogram()[255]
        total = m.histogram()[255]
        return n / max(1, total)
    # without Pillow: row by row
    mask = bytearray(b'\x01') * (W * H)
    for x0, y0, x1, y1 in boxes:
        for y in range(max(0, y0), min(H, y1)):
            for x in range(max(0, x0), min(W, x1)):
                mask[y * W + x] = 0
    n = total = 0
    for y in range(H):
        ra = a[y * W * 3:(y + 1) * W * 3]
        rb = b[y * W * 3:(y + 1) * W * 3]
        for x in range(W):
            if not mask[y * W + x]:
                continue
            total += 1
            pa = ra[(W - 1 - x) * 3:(W - x) * 3]
            pb = rb[x * 3:x * 3 + 3]
            if max(abs(pa[i] - pb[i]) for i in range(3)) > PIX_DELTA:
                n += 1
    return n / max(1, total)


# ------------------------------------------------------- the self-test


def synthetic(ld):
    """the draw log a perfectly mirrored page would have: each box at
    640 - x - w, a paragraph's lines left in their mirrored box, a
    directional icon flipped"""
    out = []
    for r in ld:
        s = dict(r)
        s['tag'] = partner_tag(r)
        if r['k'] == 'P':
            s['bx'] = W - r['bx'] - r['bw']
            s['x'] = s['bx'] + (r['x'] - r['bx'])
        else:
            s['x'] = W - r['x'] - r['w']
        if r['k'] == 'I' and r['tag'] in DIRECTIONAL:
            s['k'] = 'F'
        out.append(s)
    return out


def flipped(a):
    rows = []
    for y in range(H):
        row = a[y * W * 3:(y + 1) * W * 3]
        rows.append(b''.join(row[i:i + 3] for i in range(len(row) - 3, -1, -3)))
    return b''.join(rows)


def selftest(key):
    """the checks themselves: a perfect mirror of a page must pass them,
    and the page against itself unmirrored must not"""
    ld, a = draw_log('RTLL-' + key), ppm('RTLL-' + key)
    if not ld or not a:
        say(False, 'self-test: no left-to-right snapshot %s' % key)
        return
    allow = ALLOW.get(key, [])
    m, tot, miss = geometry(ld, synthetic(ld), allow + GLOBAL)
    px = pixel_diff(a, flipped(a), masks(ld, synthetic(ld), allow))
    say(m == tot and px <= PIX_RATIO,
        'self-test: %s mirrored by hand passes (geometry %d/%d, pixels '
        '%.2f %%)%s' % (key, m, tot, 100.0 * px, '' if m == tot else
                        ': %s' % miss[:3]))
    m, tot, _ = geometry(ld, ld, allow + GLOBAL)
    px = pixel_diff(a, a, masks(ld, ld, allow))
    say(not (m == tot and px <= PIX_RATIO),
        'self-test: %s unmirrored does not pass (geometry %d/%d, pixels '
        '%.2f %%)' % (key, m, tot, 100.0 * px))


# ------------------------------------------------------------- the pairs
pairs = []
for w in WALKS:
    lt, rt = traces('rtl_%s_L' % w, 'RTLL-%s-' % w), \
        traces('rtl_%s_R' % w, 'RTLR-%s-' % w)
    names = sorted(set(lt) | set(rt), key=lambda n: (n not in lt, n))
    for n in names:
        pairs.append((w, n, lt.get(n), rt.get(n)))

# the checks are proven on a page with rows, text and icons (Settings)
for k in ('settings-root', 'tabs-settings'):
    if os.path.isfile(os.path.join(OUT, 'RTLL-%s.draw' % k)):
        selftest(k)
        break
else:
    say(False, 'self-test: no Settings snapshot to prove the checks on')

stats = {'mirrored': [0, 0], 'not yet': [0, 0]}
ready, report = [], []
for w, n, lt, rt in pairs:
    key = '%s-%s' % (w, n)
    want = EXPECT.get(key, 'not yet')
    if lt is None or rt is None:
        say(False, '%s: no %s partner' % (key, 'left-to-right' if lt is None
                                          else 'mirrored'))
        continue
    lname, rname = 'RTLL-' + key, 'RTLR-' + key
    ld, rd = draw_log(lname), draw_log(rname)
    if ld is None or rd is None or not ld:
        say(False, '%s: no draw log (X7FE_DRAWLOG)' % key)
        continue
    allow = ALLOW.get(key, [])
    beh = lt == rt
    m, tot, misses = geometry(ld, rd, allow + GLOBAL)
    a, b = ppm(lname), ppm(rname)
    px = pixel_diff(a, b, masks(ld, rd, allow)) if a and b else 1.0
    ok = beh and m == tot and px <= PIX_RATIO
    line = ('%s: behaviour %s, geometry %d/%d mirrored, pixels %.2f %% '
            'differ' % (key, 'same' if beh else 'differs', m, tot,
                        100.0 * px))
    stats[want][0] += 1
    stats[want][1] += ok
    if want == 'mirrored':
        say(ok, line + ('' if ok else '; first misses: %s' % misses[:3]))
    else:
        report.append('not yet: RTL: ' + line +
                      (' - passes: can be marked mirrored' if ok else
                       '; first misses: %s' % misses[:3] if misses else ''))
        if ok:
            ready.append(key)
for r in report:
    print(r)
print('info: RTL: %d expected mirrored (%d pass), %d not yet (%d already '
      'pass%s)' % (stats['mirrored'][0], stats['mirrored'][1],
                   stats['not yet'][0], stats['not yet'][1],
                   ': ' + ', '.join(ready) if ready else ''))
print('rtl checks: %s' % ('PASS' if not fails else '%d FAILED' % fails))
sys.exit(1 if fails else 0)
