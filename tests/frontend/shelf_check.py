#!/usr/bin/env python3
"""shelf_check - the checks of shelf.sh: <log dir> <snapshot dir>.

The snapshots are the frontend's own frames (P6 PPM, 640x480). The pages
are looked at where shelfview.c draws them: the display on the upper shelf
(x 40..288 in the left-to-right design, rows 88..262), the spines on the
lower one (rows 280..404), the header above row 74."""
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
    # P6\n640 480\n255\n
    parts = d.split(b"\n", 3)
    w, h = (int(v) for v in parts[1].split())
    return w, h, parts[3]


def px(img, x, y):
    w, _, d = img
    i = 3 * (y * w + x)
    return d[i], d[i + 1], d[i + 2]


def count(img, box, pred):
    x0, y0, x1, y1 = box
    n = 0
    for y in range(y0, y1):
        for x in range(x0, x1, 2):
            if pred(px(img, x, y)):
                n += 1
    return n


def near(c, ref, tol=14):
    return all(abs(a - b) <= tol for a, b in zip(c, ref))


def not_bg(img):
    bg = px(img, 630, 270)	# the page between the shelves, at the edge
    return lambda c: not near(c, bg, 6)


def shelf_top(img, x=630, y0=190):
    """the shelf's top row at its side away from the model (None: off
    the bottom); the page above the rows looked at is px(630, 70)"""
    if img is None:
        return None
    b = px(img, 630, 70)
    for y in range(y0, 442):
        if not near(px(img, x, y), b, 12):
            return y
    return None


def shelf_swaps(e, what):
    """(t, sys, game, key) of every swap of the shelf view's model"""
    return [(int(t), int(s), int(gm), int(k)) for t, s, gm, k in
            re.findall(r't=(\d+) ms: shelfview swap %s sys=(\d+) '
                       r'game=(-?\d+) key=(-?\d+)' % what, e)]


def spine_top(img):
    """the top of the picked spine's accent outline (None: off the bottom)"""
    if img is None:
        return None
    for y in range(250, 480):
        for x in range(0, 640):
            if near(px(img, x, y), (74, 65, 173), 14):
                return y
    return None


def wood_top(img):
    """the top row of the wooden shelf (None: off the bottom)"""
    if img is None:
        return None
    for y in range(250, 480):
        n = 0
        for x in range(20, 620, 4):
            r, g, b = px(img, x, y)
            if r > 100 and r > g + 15 and g > b + 10 and b < 150 and \
               r < 240:
                n += 1
        if n > 30:
            return y
    return None


def region(img, box):
    if img is None:
        return None
    x0, y0, x1, y1 = box
    w = img[0]
    return b"".join(img[2][3 * (y * w + x0):3 * (y * w + x1)]
                    for y in range(y0, y1))


DISP_L = (40, 88, 288, 262)	# the display, left to right
DISP_R = (352, 88, 600, 262)	# right to left
SPINES = (20, 280, 620, 404)
MODEL_BAND = (40, 148, 288, 199)	# the model on the white page, above the
					# shelf's top edge


def silhouette(img):
    """the model's pixels in MODEL_BAND (None when the capture is missing)"""
    if img is None:
        return None
    x0, y0, x1, y1 = MODEL_BAND
    return {(x, y) for y in range(y0, y1) for x in range(x0, x1)
            if not near(px(img, x, y), (255, 255, 255), 6)}


def sil_xor(a, b):
    """pixels of one model silhouette not in the other (None if missing)"""
    sa, sb = silhouette(a), silhouette(b)
    if sa is None or sb is None:
        return None
    return len(sa ^ sb)


def warm(c):
    """the yellow or orange of shelf.sh's box art (its disc, Chrono's
    sky), as the lit label shows it: nothing else on the page is"""
    r, g, b = c
    return r > 140 and g > 90 and b < 110 and r - b > 80


def media(name, box=DISP_L, labels=100):
    """a model stands in the box with box art on its label"""
    img = ppm(name)
    return img is not None and count(img, box, not_bg(img)) > 1500 and \
        count(img, box, warm) > labels

print("-- the pages, light and dark")
for th in ("L", "D"):
    e = err("sh" + th)
    home = ppm("SH-%s-home" % th)
    ck("%s: Home is drawn" % th, home is not None)
    if home is None:
        continue
    ck("%s: Home's console stands on the upper shelf" % th,
       count(home, DISP_L, not_bg(home)) > 1500)
    ck("%s: Home's systems stand on the lower shelf" % th,
       count(home, SPINES, not_bg(home)) > 3000)
    ck("%s: Right picks the next system" % th,
       "shelfview pick sys=1" in e)
    snes = ppm("SH-%s-home-snes" % th)
    ck("%s: another console for another system" % th,
       snes is not None and region(home, DISP_L) != region(snes, DISP_L))
    ck("%s: the folder's model, its games' box art in its pocket" % th,
       media("SH-%s-folder" % th, labels=20))
    ck("%s: Aladdin's cartridge with its box art" % th,
       media("SH-%s-aladdin" % th))
    ck("%s: EarthBound's cartridge with its box art" % th,
       media("SH-%s-earthbound" % th))
    # the model stands on a ledge across the screen (shelf.c's): its top
    # under the text, its face under the spines' shelf down to 442, the
    # page above it and under the face (the hint row)
    for n in ("SH-%s-aladdin" % th, "SH-%s-home-snes" % th):
        img = ppm(n)
        page = img and sum(px(img, 630, 80))
        ck("%s: the ledge across the screen, its face down to the hints"
           % n, img is not None and
           all(abs(sum(px(img, x, 240)) - page) > 60 for x in (400, 630)) and
           all(abs(sum(px(img, x, 300)) - page) > 15 for x in (400, 630)) and
           sum(px(img, 400, 240)) != sum(px(img, 400, 300)) and
           near(px(img, 630, 460), px(img, 630, 80), 2))
    # the cartridge's shadow on the ledge's top, beside its foot
    img = ppm("SH-%s-aladdin" % th)
    ck("SH-%s-aladdin: its shadow on the ledge" % th,
       img is not None and
       sum(px(img, 280, 224)) < 0.6 * sum(px(img, 600, 224)))
    # the text stays above the ledge: its top (the back edge down) has
    # nothing of the text on it, right of the shadow
    ck("SH-%s-aladdin: the text above the ledge, not on it" % th,
       img is not None and
       all(abs(sum(px(img, x, y)) - sum(px(img, 600, y))) < 100
           for x in range(360, 620, 3) for y in range(222, 256, 2)))
    al = ppm("SH-%s-aladdin" % th)
    eb = ppm("SH-%s-earthbound" % th)
    ck("%s: another game, another label" % th,
       al is not None and eb is not None and
       region(al, DISP_L) != region(eb, DISP_L))
    rows = re.findall(r"shelfview row games sel=(\d+) off=(\d+) n=(\d+)", e)
    ck("%s: the row scrolls to keep the last game in view" % th,
       any(s == "19" and int(o) > 0 and n == "20" for s, o, n in rows))
    ck("%s: the row does not scroll with the pick in view" % th,
       any(s == "2" and o == "0" for s, o, n in rows))

dark = ppm("SH-D-home")
light = ppm("SH-L-home")
ck("the dark page is dark", dark is not None and light is not None and
   sum(px(dark, 630, 80)) < 150 and sum(px(light, 630, 80)) > 600)

print("-- a folder, the jumps, the ends")
e = err("shnav")
rows = re.findall(r"shelfview row games sel=(-?\d+) off=(\d+) n=(\d+)", e)
ns = [n for _, _, n in rows]
ck("A on a folder opens it: its three games", "3" in ns)
ck("B leaves it, on the folder", "3" in ns and any(
    s == "0" and n == "20" for s, _, n in rows[ns.index("3"):]))
# the picks: Right in the folder, R2 three times, Down, Up twice, Left
picks = [int(g) for g in re.findall(r"shelfview pick game=(\d+)", e)]
ck("R2 jumps by letter: 1942, Aladdin, bomberman (%s)" % picks,
   picks[1:4] == [1, 2, 4])
ck("Down goes a shelf on, Up back, Left stops at the first (%s)" % picks,
   len(picks) == 8 and picks[4] - picks[3] >= 10 and picks[6:] == [0, 0])
ck("inside the folder: its first game's cartridge", media("SH-in-folder"))

print("-- right to left")
ar = ppm("SH-ar-aladdin")
ck("Arabic: the cartridge stands at the right",
   ar is not None and media("SH-ar-aladdin", DISP_R) and
   count(ar, DISP_L, warm) == 0)
ck("Arabic: Left goes on along the row", "shelfview pick sys=1" in err("shar"))
ck("Japanese: the cartridge", media("SH-ja-earthbound"))

print("-- the moves, the launch, the return")
e = err("shmv")
hdr = (300, 0, 540, 70)	# between the tabs and the battery
whole = (0, 0, 640, 70)		# the tabs too: the model goes over them
for n in ("SH-mv-1", "SH-mv-2", "SH-mv-3", "SH-ln-1", "SH-mvb-1",
          "SH-mvb-2"):
    img = ppm(n)
    # only the launch lifts the model off the top, over the tabs
    box = hdr if n == "SH-ln-1" else whole
    ck("%s: drawn, nothing of the page over the header" % n,
       img is not None and region(img, box) == region(light, box))
states = re.findall(r"state (-?\d+) -> (\d+)", e)
ck("the launch ran and came back to the Game page",
   ("2", "4") in states and ("4", "5") in states and ("5", "2") in states)
ck("back from the game: the cartridge again", media("SH-ln-back"))
ck("the shelf moves with the page (a list page's moves)",
   "list page 1 moves in state 1" in e and "list page 0 moves in state 3" in e)
end = ppm("SH-mvb-end")
ck("back on Home: the console again", end is not None and
   count(end, DISP_L, not_bg(end)) > 1500)

print("-- Reduce motion Max")
img = ppm("SH-max-open")
ck("Max: the Game page's shelf at once", img is not None and
   count(img, SPINES, not_bg(img)) > 3000)
e = err("shmax")
picks = [int(t) for t in re.findall(r"t=(\d+) ms: shelfview pick sys=1\b", e)]
sw = [s for s in shelf_swaps(e, "console") if s[1] == 1]
ck("Max: a pick swaps the model at once, no spin (%s ms)" %
   (sw[0][0] - picks[0] if picks and sw else None),
   bool(picks and sw) and sw[0][1:] == (1, 0, 1) and
   sw[0][0] - picks[0] <= 48 and "shelfview spin" not in e)

print("-- the pick's turn, and Reduce motion Mild")
e = err("shturn")
sp = [int(t) for t in
      re.findall(r"t=(\d+) ms: shelfview spin console$", e, re.M)]
sw = [s for s in shelf_swaps(e, "console") if s[1] == 1]
en = [int(t) for t in
      re.findall(r"t=(\d+) ms: shelfview spin end console$", e, re.M)]
ck("a system pick turns the console (spin, swap, end: %s %s %s)" %
   (sp, [s[0] for s in sw], en),
   len(sp) == 1 and len(sw) == 1 and len(en) == 1 and
   sw[0][1:] == (1, 0, 1))
ck("the turn is the List view's 0.4 s, swapped edge-on half way "
   "(half %s, whole %s)" %
   ((sw[0][0] - sp[0], en[0] - sp[0]) if sp and sw and en else (None, None)),
   bool(sp and sw and en) and 120 <= sw[0][0] - sp[0] <= 280 and
   120 <= en[0] - sw[0][0] <= 280 and 280 <= en[0] - sp[0] <= 520)
turn = [ppm("SH-turn-%s" % n) for n in ("rest", "1", "2", "3", "4",
                                        "end")]
ck("the console's turn: frames differ mid-turn and at rest (%d)" %
   len({region(m, DISP_L) for m in turn}),
   all(m is not None for m in turn) and
   len({region(m, DISP_L) for m in turn}) >= 4)
moved = sil_xor(turn[0], turn[1])
ck("the console's turn: the first frame's silhouette turns with the spin "
   "(%s px)" % moved, moved is not None and moved > 500)
e = err("shturng")
sp = [int(t) for t in
      re.findall(r"t=(\d+) ms: shelfview spin media$", e, re.M)]
sw = [s for s in shelf_swaps(e, "media") if s[3] == 1]
en = [int(t) for t in
      re.findall(r"t=(\d+) ms: shelfview spin end media$", e, re.M)]
ck("a game pick turns the cartridge (three picks, the last Axelay: %s)" %
   [s[1:] for s in sw],
   len(sp) == 3 and len(en) == 3 and len(sw) == 3 and
   sw[-1][1:] == (1, 3, 1))
ck("its turn lasts the same 0.4 s (half %s, whole %s)" %
   ((sw[-1][0] - sp[-1], en[-1] - sp[-1]) if sp and sw and en else (None, None)),
   bool(sp and sw and en) and 120 <= sw[-1][0] - sp[-1] <= 280 and
   280 <= en[-1] - sp[-1] <= 520)
turn = [ppm("SH-gturn-%s" % n) for n in ("rest", "1", "2", "3", "end")]
ck("the cartridge's turn: frames differ mid-turn and at rest (%d)" %
   len({region(m, DISP_L) for m in turn}),
   all(m is not None for m in turn) and
   len({region(m, DISP_L) for m in turn}) >= 4)
moved = sil_xor(turn[0], turn[1])
ck("the cartridge's turn: the first frame's silhouette turns with the spin "
   "(%s px)" % moved, moved is not None and moved > 500)
e = err("shmild")
picks = [int(t) for t in re.findall(r"t=(\d+) ms: shelfview pick sys=1\b", e)]
sw = [s for s in shelf_swaps(e, "console") if s[1] == 1]
ck("Mild: a pick swaps the shelf's model at once, no spin (%s ms)" %
   (sw[0][0] - picks[0] if picks and sw else None),
   bool(picks and sw) and sw[0][1:] == (1, 0, 1) and
   sw[0][0] - picks[0] <= 48 and "shelfview spin" not in e)

print("-- the launch takes the ledge and the spines' shelf down, the return "
      "brings them up")
e = err("shslide")
sl = [ppm("SH-sl-%s" % n) for n in ("rest", "1", "2", "3")]
rt_img = [ppm("SH-ret-%d" % i) for i in range(1, 5)]
missing = ([n for n, m in zip(("sl-rest", "sl-1", "sl-2", "sl-3"), sl)
            if m is None] +
           [n for n, m in zip(("ret-1", "ret-2", "ret-3", "ret-4"), rt_img)
            if m is None])
ck("the launch and return captures are all there (%s)" %
   (missing or "all"), not missing)
sl_ok = not any(m is None for m in sl)
rt_ok = not any(m is None for m in rt_img)
st = [shelf_top(m) for m in sl]
ck("the launch slides the ledge down off the bottom (its top rows %s)" %
   st, sl_ok and st[0] is not None and st[1] is not None and
   st[2] is not None and
   st[1] - st[0] >= 20 and st[2] - st[1] >= 20 and
   (st[3] is None or st[3] > st[2] + 20))
rt = [shelf_top(m) for m in rt_img]
ck("the return slides it back up to its place (%s)" % rt,
   sl_ok and rt_ok and all(y is not None for y in rt[1:]) and
   st[0] is not None and
   (rt[0] is None or rt[0] > rt[1] + 20) and
   rt[1] > rt[2] + 5 and rt[2] >= rt[3] and abs(rt[3] - st[0]) <= 24)
sp = [spine_top(m) for m in sl]
wt = [wood_top(m) for m in sl]
ck("the spines' shelf drops with the ledge (spines %s, wood %s)" %
   (sp, wt),
   sl_ok and
   all(y is not None for y in (st[0], st[1], st[2], sp[0], sp[1], sp[2],
                               wt[0], wt[1])) and
   st[1] - st[0] >= 20 and st[2] - st[0] >= 50 and
   abs((st[1] - st[0]) - (sp[1] - sp[0])) <= 2 and
   abs((st[1] - st[0]) - (wt[1] - wt[0])) <= 2 and
   abs((st[2] - st[0]) - (sp[2] - sp[0])) <= 2 and
   (wt[2] is None or abs((st[2] - st[0]) - (wt[2] - wt[0])) <= 2) and
   (st[3] is None or st[3] > st[2] + 20) and
   (sp[3] is None or sp[3] > sp[2] + 20) and
   (wt[3] is None or wt[3] > wt[1]))
rsp = [spine_top(m) for m in rt_img]
rwt = [wood_top(m) for m in rt_img]
ck("the return brings the spines' shelf up with the ledge "
   "(spines %s, wood %s)" % (rsp, rwt),
   sl_ok and rt_ok and
   all(y is not None for y in (rt[1], rsp[1], rt[2], rsp[2], rwt[2],
                               rt[3], rsp[3], rwt[3], sp[0], wt[0])) and
   rt[1] - rt[3] >= 20 and rt[2] - rt[3] >= 5 and
   abs((rt[1] - rt[3]) - (rsp[1] - rsp[3])) <= 2 and
   abs((rt[2] - rt[3]) - (rsp[2] - rsp[3])) <= 2 and
   abs((rt[2] - rt[3]) - (rwt[2] - rwt[3])) <= 2 and
   abs(rsp[3] - sp[0]) <= 24 and abs(rwt[3] - wt[0]) <= 24 and
   (rsp[0] is None or rsp[1] is None or rsp[0] > rsp[1]) and
   (rwt[0] is None or rwt[1] is None or rwt[0] > rwt[1]))
ck("the launch ran and the game came back to its page",
   "state 2 -> 4" in e and "state 4 -> 5" in e and "state 5 -> 2" in e)

print("-- full-frame reference equality")

for n in ("home0", "home1", "glide1", "glide2", "glide3", "glide4",
          "toast", "toast2", "turn0", "turn1", "turn2", "turn3", "turn4",
          "turn5", "turn6", "turn7"):
    a, b = ppm("SH-eq-" + n), ppm("SH-fd-eq-" + n)
    ck("the shelf's %s frame is the one drawn whole (and cleared) %s" %
       (n, "drawn" if a is not None else "missing"),
       a is not None and b is not None and a[2] == b[2])
for tag in ("empty", "del", "oom"):
    ns = {"empty": ("empty0", "empty1", "empty2"),
          "del": ("del0", "del1", "del2", "del3"),
          "oom": ("oom0", "oom1")}[tag]
    for n in ns:
        a, b = ppm("SH-eq-" + n), ppm("SH-fd-eq-" + n)
        ck("full-frame reference: %s (%s)" % (n, "drawn" if a else "missing"),
           a is not None and b is not None and a[2] == b[2])
e = err("sheq-del")
ck("the open folder's games were deleted, the system's empty page up",
   "toast Deleted a" in e and "toast Deleted Cat" in e and
   "state 2 -> 0" in e and "emptyhome folders" in e)
e = err("sheq-oom")
ck("the Game page's empty list was said and drawn",
   "out of memory, its list is empty" in e and
   ppm("SH-eq-oom0") is not None)

print("-- Customization")
cfg = open(os.path.join(LOG, "shcust.cfg")).read() \
    if os.path.exists(os.path.join(LOG, "shcust.cfg")) else ""
ck("the choices are saved: systems_view=shelf, games_view=shelf",
   "systems_view=shelf" in cfg and "games_view=shelf" in cfg)
img = ppm("SH-cust-home")
ck("used at once: Home is a shelf", img is not None and
   count(img, SPINES, not_bg(img)) > 3000)
for n in ("SH-cust-sys", "SH-cust-games"):
    ck("%s: three cards" % n, ppm(n) is not None)

print("-- the per-frame work (counts, not the wall clock)")


def sec_work(tag, secs):
    """per-frame averages of the work counters and the frame counts over
    the report seconds secs of a run"""
    e = err(tag)
    frames = full = redrawn = 0
    tot = {}
    got = set()
    for m in re.finditer(r"t=(\d+) s: (\d+) frames, (\d+) redrawn, "
                         r"[\d.]+ ms CPU per frame, (\d+) full", e):
        if int(m.group(1)) in secs:
            frames += int(m.group(2))
            redrawn += int(m.group(3))
            full += int(m.group(4))
            got.add(int(m.group(1)))
    for m in re.finditer(r"t=(\d+) s: work (.*)", e):
        sec = int(m.group(1))
        if sec not in secs:
            continue
        got.add(sec)
        for kv in m.group(2).split():
            k, v = kv.split("=")
            tot[k] = tot.get(k, 0) + int(v)
    if got != set(secs) or frames <= 0:
        return None
    avg = {k: v / float(frames) for k, v in tot.items()}
    avg["frames"] = frames
    avg["redrawn"] = redrawn
    avg["full"] = full
    return avg


def zero_work(w, keys):
    return w is not None and all(w.get(k, 0) == 0 for k in keys)


def avg(w, *keys):
    if w is None:
        return "no report"
    return " ".join("%s=%.0f" % (k, w.get(k, 0)) for k in keys)


# Home at rest, shelves' systems view: the console floats; only its own
# rectangle is redrawn (no page clear, shelf copy, text or spines there)
w = sec_work("shperfhome", (2, 3, 4))
ck("Home at rest: no full frame, only the model's rectangle redrawn (%s)"
   % avg(w, "frames", "full", "redrawn", "rhit", "shelf"),
   w is not None and w["full"] == 0 and w["redrawn"] >= 18 * 3)
ck("Home at rest: no clear, fill, text, spine or ledge redrawn (%s)" %
   avg(w, "clear", "cover", "glyph", "spine", "row"),
   zero_work(w, ("clear", "fill", "cover", "glyph", "text", "fit",
                 "turned", "tpx", "spine", "row", "ledge", "dim")))
ck("Home at rest: the model and its patch stay within their work caps "
   "(%s)" % avg(w, "rpx", "rhit", "shelf", "dbl", "present", "verts"),
   w is not None and w["rpx"] <= 8000 and w["rhit"] <= 6500 and
   w["shelf"] <= 8500 and w["dbl"] <= 8500 and w["present"] <= 130 and
   w["verts"] <= 300)

# a Game page with many games (snes, Aladdin's box art on the cartridge):
# the same at rest, with the label's textured pixels shaded
w = sec_work("shperfgame", (4, 5, 6))
ck("Game at rest: no full frame, no page text, clear or spines redrawn "
   "(%s)" % avg(w, "frames", "full", "cover", "clear", "spine"),
   w is not None and w["full"] == 0 and w["frames"] >= 18 * 3 and
   zero_work(w, ("clear", "fill", "cover", "glyph", "text", "fit",
                 "turned", "tpx", "spine", "row", "ledge", "dim",
                 "label", "x7l", "art", "pask", "pread")))
ck("Game at rest: the cartridge and its patch stay within their caps "
   "(%s)" % avg(w, "rpx", "rhit", "rtex", "shelf", "present", "verts"),
   w is not None and w["rpx"] <= 17500 and w["rhit"] <= 14500 and
   w["rtex"] <= 2000 and w["shelf"] <= 12500 and w["dbl"] <= 12500 and
   w["present"] <= 200 and w["verts"] <= 200)

# moving along the row, the pick turning: 60 fps, the rows' band and the
# model's rectangle only (most frames are not whole)
w = sec_work("shperfmove", (4,))
ck("moving and turning: 60 fps, few whole frames (%s)" %
   avg(w, "frames", "full", "redrawn"),
   w is not None and w["frames"] >= 55 and w["frames"] <= 70 and
   w["full"] <= 12 and w["redrawn"] >= w["frames"] - 1)
ck("moving and turning: no full-screen clear per frame and the turned "
   "text draws straight (%s)" %
   avg(w, "clear", "cover", "turned", "shelf", "present", "dim", "tpx"),
   w is not None and w["clear"] <= 3000 and w["cover"] <= 8000 and
   w["turned"] > 0 and w["turned"] <= 20 and w["spine"] <= 20 and
   w["shelf"] <= 50000 and w["dbl"] <= 50000 and w["fill"] <= 60000 and
   w["present"] <= 380 and w["tpx"] > 0 and w["dim"] <= 2500)
ck("moving and turning: the model stays within its caps (%s)" %
   avg(w, "rpx", "rhit", "rtex", "sbuild"),
   w is not None and w["rpx"] <= 15000 and w["rhit"] <= 13000 and
   w["rtex"] <= 1800 and w["sbuild"] <= 2)


def reads(tag, after):
    """(virtual ms, the frame was whole) of each card read from after ms"""
    return [(int(t), int(f)) for t, f in
            re.findall(r"t=(\d+) ms: card read full=(\d)", err(tag))
            if int(t) >= after]


def presses(tag):
    return [int(t) for t in re.findall(r"t=(\d+) ms: shelfview pick game=",
                                       err(tag))]


print("-- the work of one move")
p = presses("shone")
if len(p) == 3:
    last = p[-1]
    r = reads("shone", last)
    ck("one move: one picture read, not in a whole frame %s" % r,
       len(r) == 1 and r[0][1] == 0)
    w = sec_work("shone", (last // 1000 + 1, last // 1000 + 2))
    ck("one move: one whole frame, the press's (%s)" %
       avg(w, "frames", "full", "x7l", "label"),
       w is not None and w["full"] == 1)
else:
    ck("one move: three picks in the log %s" % p, False)
for tag in ("shheld", "shheldm"):
    p = presses(tag)
    r = reads(tag, p[2]) if len(p) > 5 else []
    # the first press's and the one it rests on (a first repeat, 300 ms
    # after the press, is a new press to the ledge)
    ck("%s: held along %d games, at most three pictures read %s" %
       (tag, len(p) - 2, r), len(p) - 2 >= 8 and 1 <= len(r) <= 3)

print("shelf_check: %d ok, %d failed" % (oks, fails))
sys.exit(1 if fails else 0)
