#!/usr/bin/env python3
"""folderanim_check - the checks of folderanim.sh: <log dir> <snapshot dir>.

Pictures are the frontend's own P6 PPM frames (640x480). The colour
counts find the PICO-8 carts' red/green/blue labels (and the .x7l art);
the move checks look at where the page's own pixels are, above the hint
row and below the header."""
import os
import re
import sys

LOG, OUT = sys.argv[1], sys.argv[2]
fails = 0
oks = 0


def ck(msg, cond):
    global fails, oks
    if cond:
        oks += 1
        print("ok: " + msg)
    else:
        fails += 1
        print("FAIL: " + msg)


def err(tag):
    p = os.path.join(LOG, tag + ".err")
    return open(p, errors="replace").read() if os.path.exists(p) else ""


def ppm(name):
    p = os.path.join(OUT, name + ".ppm")
    if not os.path.exists(p):
        return None
    d = open(p, "rb").read()
    parts = d.split(b"\n", 3)
    w, h = (int(v) for v in parts[1].split())
    return w, h, parts[3]


def px(img, x, y):
    w, _, d = img
    i = 3 * (y * w + x)
    return d[i], d[i + 1], d[i + 2]


def color_count(img, pred, y0=75, y1=440):
    if img is None:
        return -1
    w, h, d = img
    n = 0
    for y in range(y0, min(y1, h)):
        ro = y * w * 3
        for x in range(w):
            o = ro + x * 3
            if pred(d[o], d[o + 1], d[o + 2]):
                n += 1
    return n


red = lambda r, g, b: r >= 130 and g <= 60 and b <= 60 and r >= 2 * g
green = lambda r, g, b: g >= 110 and r <= 70 and b <= 70 and g >= 2 * r
blue = lambda r, g, b: b >= 130 and r <= 70 and g <= 115 and b >= 2 * r
yellow = lambda r, g, b: r >= 160 and g >= 150 and b <= 110 and r - b > 80

# ---------------------------------------------------------------- FA1


print("-- FA1: cards inside folders are their own pictures")
for v in ("cartridges", "list", "shelf"):
    e = err("fa_p8_%s_top" % v)
    ck("%s: the folder's peeking carts are their cart pictures "
       "(sheets: %s)" % (v, re.findall(r'folder preview "Cat" sheet \d+: '
                                       r'[^\n]*', e)),
       re.search(r'folder preview "Cat" sheet 1: 112x144 0x', e) is not None
       and re.search(r'folder preview "Cat" sheet 2: 112x144 0x', e)
       is not None and 'sheet 1: none' not in e)
    ck("%s: the folder top shows red and green cart pictures (%s)" %
       (v, (color_count(ppm("FA-p8-%s-top" % v), red),
            color_count(ppm("FA-p8-%s-top" % v), green))),
       color_count(ppm("FA-p8-%s-top" % v), red) > 25 and
       color_count(ppm("FA-p8-%s-top" % v), green) > 25)
    ck("%s: a cart alone in a folder shows its own picture (%s)" %
       (v, color_count(ppm("FA-p8-%s-sub" % v), blue)),
       re.search(r'port art done 112x144 \S*Sub/solo\.p8\.png',
                 err("fa_p8_%s_top" % v)) is not None and
       color_count(ppm("FA-p8-%s-sub" % v), blue) > 100)
    ei = err("fa_p8_%s_in" % v)
    ck("%s: the carts inside the folder are their own pictures (%s)" %
       (v, re.findall(r'port art done \d+x\d+ \S*Cat/[ab]\.p8\.png',
                      ei)),
       re.search(r'port art done 112x144 \S*Cat/a\.p8\.png', ei) is not
       None and re.search(r'port art done 112x144 \S*Cat/b\.p8\.png', ei)
       is not None)
    ck("%s: inside the folder: a's red cart, then b's green (%s, %s)" %
       (v, color_count(ppm("FA-p8-%s-inside" % v), red),
        color_count(ppm("FA-p8-%s-inside2" % v), green)),
       color_count(ppm("FA-p8-%s-inside" % v), red) > 100 and
       color_count(ppm("FA-p8-%s-inside2" % v), green) > 100)

# a PICO-8 cart's label job whose folder closed before the decoder answered:
# the old picture is logged after the folder changed and is not put on the
# parent's cart; the parent's own cart gets its picture
for v in ("cartridges", "list", "shelf"):
    e = err("fa_p8late_%s" % v)
    closed = e.find('view folder pico8 ""')
    old = re.search(r'port art done 112x144 \S*Cat/a\.p8\.png', e)
    new = re.search(r'port art done 112x144 \S*top\.p8\.png', e)
    start = e.find('port art start Cat/a.p8.png')
    ck("%s: the closed folder's cart decode finished after it closed and "
       "did not stick (%s < %s < %s < %s)" %
       (v, start, closed, old.start() if old else -1,
        new.start() if new else -1),
       start >= 0 and closed >= 0 and old is not None and new is not None
       and start < closed < old.start() < new.start())
    img = ppm("FA-p8late-%s" % v)
    ck("%s: the parent's cart shows its own picture, not Cat/a's "
       "(yellow %s)" % (v, color_count(img, yellow)),
       color_count(img, yellow) > 100)

e = err("fa_nest")
ck("a game's .x7l under a nested folder path is its folder's picture "
   "(Nest sheet 1: %s)" %
   re.findall(r'folder preview "Nest" sheet 1: [^\n]*', e),
   'folder preview "Nest" sheet 1: 8x8 0xFFE0' in e)

# ---------------------------------------------------------------- FA2


def mode_bg(img):
    """the page colour: the most common sample colour of the frame"""
    if img is None:
        return (255, 255, 255)
    w, h, d = img
    cnt = {}
    for y in range(4, h, 8):
        for x in range(4, w, 8):
            o = (y * w + x) * 3
            c = (d[o], d[o + 1], d[o + 2])
            cnt[c] = cnt.get(c, 0) + 1
    return max(cnt, key=cnt.get)


def diff_from(img, bg, tol=10):
    """coordinates of the page's pixels (below the header, above the
    hints): the rows that hold any, and the count"""
    if img is None:
        return None
    w, h, d = img
    rows = []
    n = 0
    for y in range(75, 440):
        ro = y * w * 3
        c = 0
        for x in range(0, w, 2):
            o = ro + x * 3
            if (abs(d[o] - bg[0]) > tol or abs(d[o + 1] - bg[1]) > tol or
                    abs(d[o + 2] - bg[2]) > tol):
                c += 1
        if c >= 3:
            rows.append(y)
        n += c
    return (min(rows) if rows else 999, max(rows) if rows else -1, n)


def changed(a, b, tol=8):
    if a is None or b is None:
        return -1
    w, h, da = a
    db = b[2]
    n = 0
    for o in range(0, len(da), 3):
        if (abs(da[o] - db[o]) > tol or abs(da[o + 1] - db[o + 1]) > tol or
                abs(da[o + 2] - db[o + 2]) > tol):
            n += 1
    return n


for v in ("cartridges", "list", "shelf"):
    e = err("fa_anim_%s" % v)
    ck("%s: the moves are the Console -> Cartridge transitions (states %s)"
       % (v, re.findall(r"state 2 -> (10|11)|state (10|11) -> 2", e)),
       "state 2 -> 10" in e and "state 10 -> 2" in e and
       "state 2 -> 11" in e and "state 11 -> 2" in e)
    o0 = re.search(r"t=(\d+) ms: state 2 -> 10", e)
    o1 = re.search(r"t=(\d+) ms: state 10 -> 2", e)
    c0 = re.search(r"t=(\d+) ms: state 2 -> 11", e)
    c1 = re.search(r"t=(\d+) ms: state 11 -> 2", e)
    od = int(o1.group(1)) - int(o0.group(1)) if o0 and o1 else -1
    cd = int(c1.group(1)) - int(c0.group(1)) if c0 and c1 else -1
    ck("%s: opening takes 0.75 s and closing 0.65 s (%s, %s ms)" %
       (v, od, cd), 620 <= od <= 850 and 540 <= cd <= 760 and
       40 <= od - cd <= 160)
    ck("%s: the list switches at the move's half way" % v,
       e.find("folder move in") < e.find('view folder psx "Cat"') <
       e.find("state 10 -> 2") and
       e.find("folder move out") < e.find('view folder psx ""') <
       e.find("state 11 -> 2"))
    # The frame that crosses the half way (TO_GAME_IN 0.35 opening,
    # TO_HOME_IN 0.30 closing) must draw the NEW list: full=1 on that
    # frame's trace means fold_apply ran after the clock advanced but
    # before the render. With the fold left in tick_state the crossing
    # frame renders the old list and reports full=0, so this fails.
    for direction, mid in (("in", 0.35), ("out", 0.30)):
        frames = [(float(t), int(f)) for t, f in
                  re.findall(r"folder frame %s t=\d+ trans=([\d.]+) full=(\d)"
                             % direction, e)]
        cross = [f for t, f in frames if t >= mid]
        ck("%s: the %.2f crossing frame draws the new list (full=%s)" %
           (v, mid, cross[0] if cross else -1),
           bool(cross) and cross[0] == 1)
    names = ["rest", "in1", "in2", "in3", "in4", "in5", "in6", "opened",
             "out1", "out2", "out3", "out4", "out5", "out6", "closed"]
    imgs = {n: ppm("FA-anim-%s-%s" % (v, n)) for n in names}
    ck("%s: every frame of the move was captured" % v,
       all(imgs[n] is not None for n in names))
    if any(imgs[n] is None for n in names):
        continue
    rest, opened, closed = imgs["rest"], imgs["opened"], imgs["closed"]
    bg = mode_bg(rest)
    rr = diff_from(rest, bg)
    ro = diff_from(opened, bg)
    rin = [diff_from(imgs["in%d" % k], bg) for k in range(1, 7)]
    rout = [diff_from(imgs["out%d" % k], bg) for k in range(1, 7)]
    # the old page goes down on opening, the new one comes from above;
    # on closing the old page goes up and its parent comes from below
    ck("%s: opening moves the page down, then the folder's in from above"
       % v,
       rin[0][0] > rr[0] + 8 and rin[1][0] > rin[0][0] + 8 and
       rin[3][0] < ro[0] and rin[4][0] < ro[0])
    ck("%s: closing moves the page up, then the parent's up from below"
       % v,
       rout[0][0] < ro[0] and rout[2][0] > ro[0] + 20 and
       rout[3][0] > ro[0] + 10 and abs(rout[5][0] - rr[0]) <= 8)
    ck("%s: the frames of the move change at every step" % v,
       changed(rest, imgs["in1"]) > 1500 and
       changed(imgs["in1"], imgs["in2"]) > 1500 and
       changed(imgs["in2"], imgs["in3"]) > 1500 and
       changed(imgs["in4"], imgs["in5"]) > 1500 and
       changed(imgs["in5"], imgs["in6"]) > 1500 and
       changed(opened, closed) > 1500 and
       changed(opened, imgs["out1"]) > 1000 and
       changed(closed, imgs["out6"]) > 1000)

print("-- FA2: a button mash during the move is ignored")
for v in ("cartridges", "list", "shelf"):
    e = err("fa_mash_%s" % v)
    st = re.findall(r"state (-?\d+) -> (\d+)", e)
    ck("%s: only the folder's own states changed under the mashed buttons "
       "(%s)" % (v, st),
       ("2", "10") in st and ("10", "2") in st and
       ("2", "11") in st and ("11", "2") in st and
       not any(s in ("3", "4", "5", "6", "7", "8", "9") for _, s in st)
       and "options:" not in e and "launching" not in e and
       "toast" not in e and e.count("state 2 -> 10") == 1 and
       e.count("state 2 -> 11") == 1)
    o0 = re.search(r"t=(\d+) ms: state 2 -> 10", e)
    o1 = re.search(r"t=(\d+) ms: state 10 -> 2", e)
    c0 = re.search(r"t=(\d+) ms: state 2 -> 11", e)
    c1 = re.search(r"t=(\d+) ms: state 11 -> 2", e)
    od = int(o1.group(1)) - int(o0.group(1)) if o0 and o1 else -1
    cd = int(c1.group(1)) - int(c0.group(1)) if c0 and c1 else -1
    ck("%s: the mashed moves kept their times (%s, %s ms)" % (v, od, cd),
       620 <= od <= 850 and 540 <= cd <= 760)
    rest = ppm("FA-mash-%s-rest" % v)
    mid = ppm("FA-mash-%s-inmid" % v)
    op = ppm("FA-mash-%s-in" % v)
    omid = ppm("FA-mash-%s-outmid" % v)
    out = ppm("FA-mash-%s-out" % v)
    ck("%s: the mash frames are the moves, not dialogs or a launch" % v,
       all(x is not None for x in (rest, mid, op, omid, out)) and
       changed(rest, mid) > 1500 and changed(rest, op) > 1500 and
       changed(op, omid) > 1000 and changed(omid, out) > 1000)

for rm in (1, 2):
    for v in ("cartridges", "list", "shelf"):
        tag = "fa_rm%d_%s" % (rm, v)
        e = err(tag)
        ck("Reduce motion %s %s: the folder opens and closes at once "
           "(no folder move state)" %
           ("Mild" if rm == 1 else "Max", v),
           "folder move" not in e and "state 2 -> 10" not in e and
           "state 2 -> 11" not in e and
           'view folder psx "Cat"' in e and
           'view folder psx ""' in e)
        ck("Reduce motion %s %s: the frames are there and differ" %
           ("Mild" if rm == 1 else "Max", v),
           ppm("FA-rm%d-%s-open" % (rm, v)) is not None and
           ppm("FA-rm%d-%s-closed" % (rm, v)) is not None and
           changed(ppm("FA-rm%d-%s-open" % (rm, v)),
                   ppm("FA-rm%d-%s-closed" % (rm, v))) > 1500)

print("folderanim_check: %d ok, %d failed" % (oks, fails))
sys.exit(1 if fails else 0)
