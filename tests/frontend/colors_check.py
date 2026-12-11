"""colors_check - the checks of colors.sh (Settings > Customization >
Colors): the accents' contrast from the palettes the test build traces, the
pages drawn in every accent and theme, the choices used at once and saved,
the boot copy, Reset all settings, the R36S's shells.

    python3 colors_check.py <log dir> <snapshot dir>
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fillcheck  # noqa: E402

LOG, OUT = sys.argv[1], sys.argv[2]
fails = 0
ACCENTS = 'purple blue teal green orange red pink graphite'.split()
SHELLS = ('transparent_purple transparent_black white transparent_orange '
          'transparent_red transparent_green transparent_blue red yellow').split()


def ok(cond, what):
    global fails
    print('%s: CL %s' % ('ok' if cond else 'FAIL', what))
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


def rgb565(v):
    r5, g6, b5 = (v >> 11) & 31, (v >> 5) & 63, v & 31
    return ((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2))


def lum(c):
    def ch(v):
        v /= 255.0
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    r, g, b = (ch(v) for v in c)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def ratio(a, b):
    la, lb = sorted((lum(a), lum(b)), reverse=True)
    return (la + 0.05) / (lb + 0.05)


def count(img, colour, box, tol=8):
    """pixels within tol of colour in box (x0, y0, x1, y1)"""
    w, h, b = img
    n = 0
    for y in range(box[1], box[3]):
        for x in range(box[0], box[2]):
            i = (y * w + x) * 3
            if all(abs(b[i + k] - colour[k]) <= tol for k in range(3)):
                n += 1
    return n


# ----------------------------------------------- every palette, its contrast
pals = {}
for f in sorted(os.listdir(LOG)):
    if f.endswith('.err'):
        for m in re.finditer(r'x7fe: accent (?!state )(\w+) dark=(\d) (.*)', text(f)):
            vals = dict(kv.split('=') for kv in m.group(3).split())
            pals[(m.group(1), int(m.group(2)))] = {k: rgb565(int(v, 16)) for k, v in vals.items()}
ok(len(pals) == 16, 'every accent traced in both themes (%d of 16)' % len(pals))
for (a, d), p in sorted(pals.items()):
    th = 'dark' if d else 'light'
    r = (ratio(p['accent'], p['bg']), ratio(p['on'], p['fill']),
         ratio(p['accent'], p['sel']), ratio(p['ink'], p['sel']),
         ratio(p['accent'], p['panel']))
    ok(r[0] >= 4.5 and r[1] >= 4.5 and r[2] >= 3.5 and r[3] >= 7.0 and r[4] >= 4.5,
       '%s %s contrast: accent on the page %.2f, white on the accent %.2f, '
       'accent on the tint %.2f, text on the tint %.2f, accent on a panel %.2f'
       % (a, th, r[0], r[1], r[2], r[3], r[4]))
if ('purple', 0) in pals:
    p = pals[('purple', 0)]
    # #4F43AE as the screen holds it (RGB565)
    ok(p['accent'] == (0x4A, 0x41, 0xAD),
       'purple: the frontend\'s own accent, unchanged (%s)' % (p['accent'],))

# ------------------------------------------- the pages, every accent, both
for a in ACCENTS:
    for th, d in (('L', 0), ('D', 1)):
        p = pals.get((a, d))
        names = ['CL-%s-%s-%s' % (a, th, s) for s in ('home', 'list', 'settings', 'colors')]
        imgs = [ppm(n) for n in names]
        ok(all(imgs), '%s %s: Home, the list, Settings and Colors drawn' % (a, th))
        if not all(imgs) or not p:
            continue
        # the Settings tab's name in the accent, the L/R pills in the tint
        st = imgs[2]
        ok(count(st, p['accent'], (170, 10, 260, 40)) > 30 and
           count(st, p['sel'], (10, 10, 40, 40)) > 300,
           '%s %s: the header in the accent (the tab) and the tint (the pills)'
           % (a, th))
        # the picked row of the list view and of Colors in the tint
        ok(count(imgs[1], p['sel'], (0, 40, 640, 470)) > 2000,
           '%s %s: the list view\'s picked row in the tint' % (a, th))
        # the rows start where every page's do; the accent row first
        ok(count(imgs[3], p['sel'], (0, 70, 640, 174)) > 5000,
           '%s %s: Colors: the picked row in the tint' % (a, th))
        # the accent's card fills the room under the rows and swatches
        room = fillcheck.rooms(err('cl_%s%s' % (a, th))).get(names[3])
        good, what = (fillcheck.check(imgs[3][2], p['bg'], room, foot=1)
                      if room else (False, 'no room traced'))
        ok(good, '%s %s: Colors: the accent card fills the free area (%s)'
           % (a, th, what))
for th in 'LD':
    base = ppm('CL-purple-%s-settings' % th)
    others = [ppm('CL-%s-%s-settings' % (a, th)) for a in ACCENTS[1:]]
    ok(base and all(o and o[2] != base[2] for o in others),
       '%s: each accent draws otherwise than the purple' % th)

# ---------------------------------------------------- live, saved, the copy
e = err('cl_live')
seq = re.findall(r'x7fe: accent (?!state )(\w+) dark=0', e)
ok(seq[:3] == ['purple', 'blue', 'teal'],
   'live: Right, Right: purple, blue, teal at once (%s)' % seq[:4])
ok('accent=teal' in text('cl_live.cfg'), 'live: saved (accent=teal)')
ok(text('cl_live.mirror').strip() == 'teal',
   'live: the boot copy follows (%r)' % text('cl_live.mirror'))
b, a2, home = ppm('CL-live-before'), ppm('CL-live-after'), ppm('CL-live-home')
pt = pals.get(('teal', 0))
ok(b and a2 and b[2] != a2[2], 'live: the page drawn again in the new accent')
ok(home and pt and count(home, pt['sel'], (10, 10, 40, 40)) > 300,
   'live: Home in the new accent (the L pill in its tint)')
ok('accent=graphite' in text('cl_radio.cfg') and ppm('CL-radio'),
   'the list of the presets: the last one picked and saved')

# ------------------------------- Storage's legend, the Dark mode cards
pu, bl, rd = pals.get(('purple', 0)), pals.get(('blue', 0)), pals.get(('red', 0))
sp, sb = ppm('CL-store-purple'), ppm('CL-store-blue')


def tint_hue(img, box):
    """the mean hue (degrees) of the pale, tinted pixels in box: the
    legend's pick, on the shelf's shaded front (never the exact tint)"""
    import colorsys
    w, h, b = img
    hs = []
    for y in range(box[1], box[3]):
        for x in range(box[0], box[2]):
            i = (y * w + x) * 3
            hh, ll, ss = colorsys.rgb_to_hls(b[i] / 255.0, b[i + 1] / 255.0, b[i + 2] / 255.0)
            if 0.2 < ss < 0.7 and 0.55 < ll < 0.88:
                hs.append(hh * 360)
    return sum(hs) / len(hs) if len(hs) > 150 else None


def hue_of(c):
    import colorsys
    return colorsys.rgb_to_hls(*(v / 255.0 for v in c))[0] * 360


LEGEND = (60, 205, 600, 305)	# the legend's two rows on the shelf's front
hp = tint_hue(sp, LEGEND) if sp else None
hb = tint_hue(sb, LEGEND) if sb else None
ok(hp is not None and hb is not None and pu and bl and
   abs(hp - hue_of(pu['sel'])) < 15 and abs(hb - hue_of(bl['sel'])) < 15 and
   abs(hp - hb) > 8,
   'Storage: the legend\'s pick in the accent\'s tint, the new one after a '
   'change (hue %s, the purple\'s %.0f; then %s, the blue\'s %.0f)' % (
       hp and '%.0f' % hp, hue_of(pu['sel']) if pu else -1,
       hb and '%.0f' % hb, hue_of(bl['sel']) if bl else -1))
cr = ppm('CL-cards-red')
ok(cr and rd and pu and count(cr, rd['accent'], (0, 60, 640, 240)) > 50 and
   count(cr, pu['accent'], (0, 60, 640, 240)) == 0,
   'Display: the Dark mode cards in the accent (red %d)' % (
       count(cr, rd['accent'], (0, 60, 640, 240)) if cr and rd else -1))

# -------------------------------------------------------- the shells
for th in 'LD':
    e = err('cl_hand' + th)
    rend = re.findall(r'x7fe: handheld render (\w+)', e)
    ok(all(s in rend for s in SHELLS),
       'shells %s: every shell drawn on the card (%d)' % (th, len(set(rend))))
    shots = [ppm('CL-hand-%s-%d-%s' % (th, i, s)) for i, s in enumerate(SHELLS)]
    ok(all(shots) and len(set(s[2] for s in shots)) == len(SHELLS),
       'shells %s: nine snapshots, each its own' % th)
    # Right past the last goes round to the first (the choices wrap)
    ok('handheld_color=transparent_purple' in text('cl_hand%s.cfg' % th),
       'shells %s: round again to the first, saved' % th)
    # each picture drawn in 3D once and kept: the three shown when the row
    # is reached, then one new one (the next) per Right - nine Rights
    ok(len(rend) <= 3 + len(SHELLS),
       'shells %s: drawn only on a change (%d 3D drawings for the row and '
       '%d Rights, at most %d)' % (th, len(rend), len(SHELLS), 3 + len(SHELLS)))
    # the shells' card fills the room under the rows and swatches
    rm = fillcheck.rooms(e)
    pd = pals.get(('purple', th == 'D'))
    for i, s in enumerate(SHELLS):
        name = 'CL-hand-%s-%d-%s' % (th, i, s)
        good, what = (fillcheck.check(shots[i][2], pd['bg'], rm[name], foot=1)
                      if shots[i] and pd and name in rm else (False, 'no room traced'))
        ok(good, 'shells %s %s: the card fills the free area (%s)' % (th, s, what))
def reds(img):
    """clearly red pixels (the shaded shell: red high, green and blue low)"""
    w, h, b = img
    return sum(1 for i in range(0, w * h * 3, 3)
               if b[i] > 130 and b[i + 1] < 90 and b[i + 2] < 90)


red = ppm('CL-egg-red')
dflt = ppm('CL-egg-default')
ok(red and dflt and reds(red) > reds(dflt) + 5000,
   'the Easter egg\'s R36S in the shell set (red: %d red pixels, the '
   'default %d)' % (reds(red) if red else 0, reds(dflt) if dflt else 0))

# ------------------------------------------------------- reset, the copy
cfg = text('cl_reset.cfg')
ok('accent=' not in cfg and 'handheld_color=' not in cfg,
   'reset: the accent and the shell settings gone')
ok(re.findall(r'x7fe: accent (?!state )(\w+)', err('cl_reset'))[-1:] == ['purple'],
   'reset: the purple again at once')
ok(text('cl_reset.mirror').strip() == 'purple',
   'reset: the boot copy says purple (%r)' % text('cl_reset.mirror'))
first = re.findall(r'x7fe: accent (?!state )(\w+)', err('cl_mirror'))
ok(first[:1] == ['green'] and first[-1:] == ['purple'] and
   text('cl_mirror.mirror').strip() == 'purple',
   'the boot copy: green until the settings are read, then theirs (%s)' % first)

# ------------------------------------- the in-game pills' state file
PURPLE = 'accent=purple\nfill=6A5EE0\ntrack=2C2C33\ntext=F0F0F4\n'
ok(text('cl_purpleL.state') == PURPLE,
   'pills: the purple exactly as the emulators had it (%r)' % text('cl_purpleL.state'))
ok(all(text('cl_%s%s.mode' % (a, th)).strip() == '644' for a in ACCENTS for th in 'LD'),
   'pills: the file is 0644')
for a in ACCENTS:
    st = text('cl_%sL.state' % a)
    kv = dict(l.split('=', 1) for l in st.split('\n') if '=' in l)
    fill = kv.get('fill', '')
    p = pals.get((a, 1))
    near = p and len(fill) == 6 and all(
        abs(int(fill[2 * k:2 * k + 2], 16) - p['fill'][k]) <= 8 for k in range(3))
    ok(kv.get('accent') == a and near and kv.get('track') == '2C2C33' and
       kv.get('text') == 'F0F0F4' and st == text('cl_%sD.state' % a),
       'pills %s: fill=%s (the dark filled accent), track and text fixed, '
       'the same in both themes' % (a, fill))
ok(text('cl_live.state').startswith('accent=teal\n') and
   re.findall(r'x7fe: accent state (\w+)', err('cl_live'))[:3] == ['purple', 'blue', 'teal'],
   'pills: written at the start (purple), again on each change (blue, teal)')
ok(re.findall(r'x7fe: accent state (\w+)', err('cl_mirror'))[:2] == ['green', 'purple'] and
   text('cl_mirror.state') == PURPLE,
   'pills: from the start the boot copy\'s accent (green), then the settings\' (purple)')

print('colors_check: %s (%d failed)' % ('PASS' if not fails else 'FAIL', fails))
sys.exit(1 if fails else 0)
