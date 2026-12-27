"""batcheck - the checks of battery.sh (Settings > Battery): the traces of
the runs, the files they wrote, and a few pixels of the snapshots.

    python3 batcheck.py <log dir> <snapshot dir>
"""
import os
import re
import sys

LOG, OUT = sys.argv[1], sys.argv[2]
fails = 0


def ok(cond, what):
    global fails
    if cond:
        print('ok: BAT %s' % what)
    else:
        print('FAIL: BAT %s' % what)
        fails += 1


def err(tag):
    p = os.path.join(LOG, tag + '.err')
    return open(p, encoding='utf-8', errors='replace').read() if os.path.exists(p) else ''


def text(name):
    p = os.path.join(LOG, name)
    return open(p, encoding='utf-8', errors='replace').read() if os.path.exists(p) else ''


def ppm(name):
    """(w, h, bytes) of OUT/name.ppm, or None"""
    p = os.path.join(OUT, name + '.ppm')
    if not os.path.exists(p):
        return None
    d = open(p, 'rb').read()
    parts = d.split(maxsplit=4)
    w, h = int(parts[1]), int(parts[2])
    return w, h, parts[4][-w * h * 3:]


def px(img, x, y):
    w, h, b = img
    i = (y * w + x) * 3
    return tuple(b[i:i + 3])


def shots(*names):
    missing = [n for n in names if not os.path.exists(os.path.join(OUT, n + '.ppm'))]
    ok(not missing, 'snapshots there' + (': missing %s' % missing if missing else ''))


def ran(tag):
    return os.path.exists(os.path.join(LOG, tag + '.err'))


def views(tag):
    return re.findall(r'x7fe: battery view=(\d) bar=(\d) focus=(-?\d+) rows=(\d+)', err(tag))


if ran('batL'):
    for th in 'LD':
        tag = 'bat' + th
        shots(*['BAT-%s-%s' % (th, s) for s in
                ('graph', 'apps', 'apps-row', 'details', 'apps-row3', 'apps-bar',
                 'options', 'options-row', 'options-end', 'back')])
        v = views(tag)
        ok(v and v[0] == ('0', '1', '-1', '0'), '%s: opens on Graph, the bar focused (%s)' % (tag, v[:1]))
        ok(('1', '1', '-1', '6') in v, '%s: Apps: 6 rows, none picked from the bar' % tag)
        ok(('1', '0', '0', '6') in v, '%s: Down from the bar: the first app' % tag)
        ok(('2', '1', '-1', '4') in v, '%s: Options: 4 rows with standby off' % tag)
        # the hint lines (hints.c's trace): the bar, the Apps list (A opens
        # the details panel: OPEN), a switch, a choice, the panel
        hl = re.findall(r'x7fe: hints (.*)', err(tag))
        want = ['[DPAD-H VIEW] [B BACK]', '[DPAD-V MOVE] [B BACK] [A OPEN]',
                '[DPAD-V MOVE] [B BACK] [A TOGGLE]', '[B CLOSE]']
        miss = [w for w in want if w not in hl]
        ok(not miss and not any('DETAILS' in h for h in hl),
           '%s: the hint lines, A OPEN on the Apps list (missing %s; seen %s)'
           % (tag, miss, sorted(set(hl))))
        # the unfocused Low-battery warning row: a choice, "< At 15% >"
        # (wlist.c's arrows, not a chevron): its left arrow is there
        o = ppm('BAT-%s-options-row' % th)
        bg = px(o, 300, 415) if o else None
        arrow = o and any(px(o, x, y) != bg for x in range(526, 550)
                          for y in range(409, 422))
        ok(arrow, '%s: the warning row is a choice: its left arrow drawn' % tag)
        # the fill's frames as it opens, then once at 63 %: never again
        # while it does not change
        r = re.findall(r'x7fe: battery render pct=(-?\d+) charging=(\d)', err(tag))
        pcts = [int(p) for p, c in r]
        ok(r and r[-1] == ('63', '0') and pcts.count(63) == 1 and
           pcts == sorted(pcts) and pcts[0] == 0,
           '%s: rendered for the fill (0 up to 63), then not again while it '
           'does not change (%s)' % (tag, pcts))

    # the options
    cfg = text('batopt.cfg')
    ok('battery_pct=0' in cfg, 'batopt: the percent switched off in x7-settings.cfg')
    req = text('batopt.req')
    ok('use_standby=1' in req, 'batopt: use_standby=1 asked (%r)' % req)
    ok('off_after_standby_s=14400' in req, 'batopt: off after standby 4 h asked')
    ok('low_warn_pct=20' in req, 'batopt: the low-battery warning 15 -> 20 %')
    hl = re.findall(r'x7fe: hints (.*)', err('batopt'))
    ok('[DPAD-V MOVE] [B BACK] [A CHANGE]' in hl,
       'batopt: a choice row says A CHANGE (%s)' % sorted(set(hl)))
    req2 = text('batopt2.req')
    ok('off_after_standby_s=0' in req2, 'batopt2: A on 8 h steps round to Never (%r)' % req2)

    # charging, none
    for name in ('BAT-charging', 'BAT-full', 'BAT-none-graph', 'BAT-none-apps',
                 'BAT-none-options', 'BAT-live', 'BAT-again'):
        shots(name)
    r = re.findall(r'x7fe: battery render pct=(-?\d+) charging=(\d)', err('batlive'))
    ok(r[-1:] == [('62', '1')], 'batlive: the new state drawn (%s)' % r)
    # the status line: a cable in that carries nothing is not "Fully charged"
    def draw_tags(name):
        p = os.path.join(OUT, name + '.draw')
        if not os.path.exists(p):
            return []
        return [l.split('\t', 11)[-1] for l in
                open(p, encoding='utf-8', errors='replace').read().splitlines()
                if l[:1] in ('T', 'P') and '\t' in l]

    shots('BAT-plugged-discharging')
    nc = draw_tags('BAT-plugged-discharging')
    ok('Plugged in' in nc and 'Discharging' in nc and 'Fully charged' not in nc,
       'batnc: 97 %% on a cable that carries nothing says Discharging and '
       'Plugged in, not Fully charged (%s)' % nc[-4:])
    ok('Fully charged' in draw_tags('BAT-full'),
       'batfull: 100 %% on the cable still says Fully charged')
    # the bar row mirrors the header row: the bar's left edge is the L
    # pill's, the subtitle's last ink column the header battery's
    def ink_cols(img, y0, y1, x0, x1, bgxy):
        bg = px(img, *bgxy)
        return [x for x in range(x0, x1)
                if any(px(img, x, y) != bg for y in range(y0, y1))]

    for name in ('BAT-L-graph', 'BAT-D-graph', 'BAT-L-apps'):
        g = ppm(name)
        if not g:
            ok(False, '%s: snapshot there' % name)
            continue
        pill = ink_cols(g, 10, 40, 0, 60, (5, 5))
        bar = ink_cols(g, 200, 228, 0, 60, (5, 214))
        batt = ink_cols(g, 16, 34, 595, 640, (636, 25))
        sub = ink_cols(g, 204, 226, 400, 640, (636, 214))
        ok(pill and bar and pill[0] == bar[0] == 10,
           '%s: the tab bar starts at the L pill\'s x (%s, %s)'
           % (name, bar[:1], pill[:1]))
        ok(batt and sub and abs(sub[-1] - batt[-1]) <= 1,
           '%s: the subtitle ends at the header battery\'s right edge '
           '(%s, %s)' % (name, sub[-1:], batt[-1:]))
    # the glow: the light the battery adds spills past the glass (the
    # mock-up's soft halo): green over the page 6 px below the glass's
    # bottom edge at x 60, and past the cap end at y 125
    for th in 'LD':
        g = ppm('BAT-glow-%s-87' % th)
        if not g:
            ok(False, 'glow %s: snapshot there' % th)
            continue
        pg = px(g, 300, 75)

        def greener(x, y):
            c = px(g, x, y)
            return (c[1] - pg[1]) - ((c[0] - pg[0]) + (c[2] - pg[2])) / 2.0

        edge = max(y for y in range(140, 190) if greener(60, y) > 20)
        ok(greener(60, edge + 6) > 3,
           'glow %s: the halo spills below the glass (+%.0f at 6 px)' % (th, greener(60, edge + 6)))
    v = views('batagain')
    ok(v and v[-1][:2] == ('0', '1'), 'batagain: opened again on Graph, the bar focused (%s)' % v[-1:])
else:
    ok(False, 'the page runs happened (batL missing)')

# the toast
toasts = re.findall(r'x7fe: battery low toast pct=(-?\d+)', err('batwarn'))
ok(toasts == ['14'], 'batwarn: one toast, for the rise only (%s)' % toasts)

if ran('batgame'):
    toasts = re.findall(r'x7fe: battery low toast', err('batgame'))
    ok('warn_seq=4' in text('batgame.state') and not toasts,
       'batgame: the warning raised during the game, no toast after it (%d)' % len(toasts))
else:
    ok(False, 'the toast-after-a-game run happened (batgame missing)')

# the float: the battery's top edge in the box (the first row in x 20..170
# that is not the page's colour)
BOX0, BOX1 = 66, 190


def top_edge(img):
    bg = px(img, 180, 70)
    for y in range(BOX0, BOX1):
        for x in range(20, 170, 2):
            if px(img, x, y) != bg:
                return y
    return None


def same_outside(a, b):
    w, h, ba = a
    bb = b[2]
    row = w * 3
    return ba[:BOX0 * row] == bb[:BOX0 * row] and ba[BOX1 * row:] == bb[BOX1 * row:]


if ran('batfloat0'):
    for rm in '012':
        tag = 'batfloat' + rm
        e = err(tag)
        dys = [int(v) for v in re.findall(r'x7fe: battery float dy=(-?\d+)', e)]
        a, b = ppm('BAT-float%s-a' % rm), ppm('BAT-float%s-b' % rm)
        if rm == '2':
            ok(not dys, '%s: Max: the battery holds still (%d moves)' % (tag, len(dys)))
            ok(a and b and a[2] == b[2], '%s: Max: the two snapshots the same' % tag)
            continue
        ok(len(set(dys)) >= 5 and all(-3 <= v <= 3 for v in dys),
           '%s: the bob over -3..3 px (%s)' % (tag, sorted(set(dys))))
        ta, tb = (top_edge(a), top_edge(b)) if a and b else (None, None)
        ok(ta is not None and tb is not None and ta != tb,
           '%s: the battery at another y a moment later (%s -> %s)' % (tag, ta, tb))
        ok(a and b and same_outside(a, b), '%s: nothing outside its box changed' % tag)
        # the seconds with the page up and only the battery moving: frames
        # redrawn, none of them full (its box only)
        reps = re.findall(r'x7fe: t=(\d+) s: (\d+) frames, (\d+) redrawn, ([\d.]+) ms '
                          r'CPU per frame, (\d+) full', e)
        idle = [r for r in reps if 3 <= int(r[0]) <= 5]
        ok(idle and all(int(r[2]) > 0 and int(r[4]) == 0 for r in idle),
           '%s: box-only frames while it floats (%s)' % (tag, [(r[0], r[2], r[4]) for r in idle]))
        print('info: %s CPU per frame while floating (host, ASan): %s ms' %
              (tag, ', '.join(r[3] for r in idle)))
    dys = re.findall(r'x7fe: battery float dy=', err('batfloatpanel'))
    pa, pb = ppm('BAT-floatpanel-a'), ppm('BAT-floatpanel-b')
    ok(pa and pb and pa[2] == pb[2], 'batfloatpanel: still under the details panel')
else:
    ok(False, 'the float runs happened (batfloat0 missing)')

# the fill growing as the page opens: the battery's box (x 0..188) and the
# number's (x 190..330 at the caps' rows)
NUM = (190, 88, 330, 140)


def sat_px(img):
    """the box's saturated pixels (the fill and its glow core)"""
    out = []
    for y in range(BOX0, BOX1):
        for x in range(0, 188):
            c = px(img, x, y)
            if max(c) - min(c) > 80:
                out.append(c)
    return out


def hue(pxs):
    import colorsys
    hs = [colorsys.rgb_to_hsv(*(v / 255.0 for v in c))[0] for c in pxs]
    return 360.0 * sum(hs) / len(hs) if hs else None


def region_bytes(img, x0, y0, x1, y1):
    w = img[0]
    return b''.join(img[2][(y * w + x0) * 3:(y * w + x1) * 3] for y in range(y0, y1))


def box_shifted_same(a, b):
    """a's battery box is b's moved by the float (-3..3 px)"""
    for dy in range(-3, 4):
        if all(region_bytes(a, 0, y, 188, y + 1) == region_bytes(b, 0, y - dy, 188, y - dy + 1)
               for y in range(BOX0 + 4, BOX1 - 4)):
            return True
    return False


def renders(tag):
    return [int(p) for p in re.findall(r'x7fe: battery render pct=(-?\d+)', err(tag))]


if ran('batfill'):
    names = ['BAT-fill-%d' % i for i in range(1, 7)]
    shots(*names)
    imgs = [ppm(n) for n in names]
    if all(imgs):
        c = [len(sat_px(i)) for i in imgs]
        ok(c[0] < c[1] < c[2] < c[3] < c[4] <= c[5] and c[0] * 4 < c[5] and c[2] < c[5],
           'batfill: the fill grows from empty (the slide\'s last frame), '
           'partial on the way, never shrinks (saturated px %s)' % c)
        nums = [region_bytes(i, *NUM) for i in imgs]
        ok(nums[1] != nums[5] and nums[2] != nums[5] and nums[4] != nums[0],
           'batfill: the number counts with the fill (it differs on the way)')
        end = imgs[5]
        st = ppm('BAT-fill-rm2-end')
        ok(st is not None and same_outside(end, st) and
           region_bytes(end, *NUM) == region_bytes(st, *NUM) and box_shifted_same(end, st),
           'batfill: the end state is the static page (Max) - outside the box, '
           'the number, the battery up to the float')
    r = renders('batfill')
    ok(r and r[0] == 0 and r[-1] == 63 and r == sorted(r) and len(r) >= 8 and r.count(63) == 1,
       'batfill: drawn at a growing percent, 0 to 63, then left alone (%s)' % r)
    shown = [int(v) for v in re.findall(r'x7fe: battery float dy=-?\d+ pct=(-?\d+)', err('batfill'))]
    ok(shown and shown == sorted(shown) and shown[-1] == 63,
       'batfill: the number painted with the box, counting up to 63 (%s)' % sorted(set(shown)))
    # the fill's frames: the box alone, not whole frames
    t = [int(v) for v in re.findall(r'x7fe: battery render pct=\d+ charging=\d box=\S+ t=(\d+)',
                                     err('batfill'))]
    reps = re.findall(r'x7fe: t=(\d+) s: (\d+) frames, (\d+) redrawn, ([\d.]+) ms '
                      r'CPU per frame, (\d+) full', err('batfill'))
    if len(t) > 2:
        span = (t[1] // 1000, t[-1] // 1000)
        sec = [x for x in reps if span[0] < int(x[0]) <= span[1] + 1]
        print('info: batfill frames over the fill (s, frames, redrawn, ms CPU, full): %s' % sec)
        ok(sec and sum(int(x[4]) for x in sec) <= 3,
           'batfill: the fill painted in its box, at most the slide\'s end and the '
           'start whole (%s)' % [(x[0], x[4]) for x in sec])
else:
    ok(False, 'the fill run happened (batfill missing)')

if ran('batfilllow'):
    mid, end = ppm('BAT-filllow-mid'), ppm('BAT-filllow-end')
    if mid and end:
        pm, pe = sat_px(mid), sat_px(end)
        hm, he = hue(pm), hue(pe)
        ok(pm and pe and len(pm) < len(pe) and abs(hm - he) < 12,
           'batfilllow: on its way the fill has the charge\'s colour (hue %s vs %s, '
           '%d < %d px)' % (hm and round(hm), he and round(he), len(pm), len(pe)))
    else:
        ok(False, 'batfilllow: snapshots there')

for rm in '12':
    tag = 'batfillrm' + rm
    if not ran(tag):
        ok(False, '%s: ran' % tag)
        continue
    r = renders(tag)
    ok(r and set(r) == {63}, '%s: no fill on the way, the charge at once (%s)' % (tag, r))
    a, b = ppm('BAT-fill-rm%s-first' % rm), ppm('BAT-fill-rm%s-end' % rm)
    ok(a and b and region_bytes(a, *NUM) == region_bytes(b, *NUM) and
       abs(len(sat_px(a)) - len(sat_px(b))) <= len(sat_px(b)) // 50,
       '%s: the first frame is the end state (the number, the fill)' % tag)

if ran('batfillback'):
    r = renders('batfillback')
    k = r.index(63) if 63 in r else len(r)
    ok(len(r) > k + 1 and all(p == 63 for p in r[k:]),
       'batfillback: back from another tab the battery is drawn full at once (%s)' % r)
else:
    ok(False, 'the back-from-a-tab run happened (batfillback missing)')

if ran('batstby'):
    # standby: no frames between hold and woke
    e = err('batstby')
    h = re.search(r'x7fe: standby hold t=(\d+)', e)
    w = re.search(r'x7fe: standby woke t=(\d+)', e)
    ok(h and w, 'batstby: held and woke')
    if h and w:
        t0, t1 = int(h.group(1)), int(w.group(1))
        ok(t1 - t0 >= 1900, 'batstby: held about 2 s (%d ms)' % (t1 - t0))
        # the loop's report (once a second, after a frame) never runs while
        # held: no report line between the two
        held = e[h.end():w.start()]
        inside = re.findall(r'x7fe: t=\d+ s: \d+ frames', held)
        ok(not inside, 'batstby: no frame drawn while held (%s)' % inside[:2])
        after = e[w.end():]
        ok(re.search(r'x7fe: t=\d+ s: [1-9]\d* frames, \d+ redrawn, [\d.]+ ms '
                     r'CPU per frame, [1-9]\d* full', after),
           'batstby: a whole frame after it woke')
    shots('BAT-after-standby')
    # a key held into the standby: its release went to x7-hwmon's grab;
    # after waking it must not repeat by itself
    e = err('batheld')
    w = re.search(r'x7fe: standby woke t=\d+', e)
    before = len(re.findall(r'x7fe: key repeat', e[:w.start()])) if w else 0
    after = len(re.findall(r'x7fe: key repeat', e[w.end():])) if w else -1
    h = re.search(r'x7fe: standby hold t=\d+', e)
    # woke() lets go of the input, then says it woke
    ok(w and h and before > 0 and after == 0 and
       'x7fe: input released (held 1)' in e[h.end():w.start()],
       'batheld: repeats while held (%d), the hold let go at the wake, none after (%d)'
       % (before, after))
    e0 = err('batheld0')
    n0 = len(re.findall(r'x7fe: key repeat', e0))
    ok(n0 > before and 'input released' not in e0,
       'batheld0: held without a standby it repeats on (%d) until let go' % n0)
else:
    ok(False, 'the standby runs happened (batstby missing)')

if ran('bat_de'):
    for lang in ('de', 'ja'):
        shots('BAT-%s-graph' % lang, 'BAT-%s-apps' % lang, 'BAT-%s-details' % lang,
              'BAT-%s-options' % lang)
else:
    ok(False, 'the language runs happened (bat_de missing)')

# Arabic: the bar row mirrored, through mirror.h
ok(ran('bat_ar'), 'the Arabic run happened')
if ran('bat_ar'):
    a = ppm('BAT-ar-graph')
    ok(a is not None, 'ar: snapshot there')
    if a:
        bg = px(a, 320, 236)
        row = [x for x in range(0, 640) if px(a, x, 214) != bg]
        sub = [x for x in range(0, 320)
               if any(px(a, x, y) != bg for y in range(204, 226))]
        ok(row and row[-1] == 629 and sub and sub[0] in (10, 11),
           'ar: the bar row mirrored: the bar ends at 630, the subtitle starts '
           'at 10 (%s, %s)' % (row[-1:] and row[-1] + 1, sub[:1]))

# every glyph of every snapshot found (main.c's trace)
miss = []
for f in sorted(os.listdir(LOG)):
    if f.startswith('bat') and f.endswith('.err'):
        miss += re.findall(r'x7fe: snapshot (BAT-\S+) missing=([1-9]\d*)', err(f[:-4]))
ok(not miss, 'every glyph found in the BAT snapshots %s' % miss[:4])

print('batcheck: %s (%d failed)' % ('PASS' if not fails else 'FAIL', fails))
sys.exit(1 if fails else 0)
