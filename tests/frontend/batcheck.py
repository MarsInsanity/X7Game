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
        r = re.findall(r'x7fe: battery render pct=(-?\d+) charging=(\d)', err(tag))
        ok(len(r) == 1 and r[0] == ('63', '0'),
           '%s: the battery rendered once while it does not change (%s)' % (tag, r))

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
