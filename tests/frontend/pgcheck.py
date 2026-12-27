#!/usr/bin/env python3
"""
pgcheck - the checks of the page scenarios (scenarios.sh): the snapshots
(PPM P6, 640x480) by their pixels, the traces the test build prints, and
the files the runs wrote.

    pgcheck.py <snapshot dir> <log dir> <last tree root>

Prints one ok/FAIL line per check; exit 1 when any failed.
"""
import os
import re
import sys

OUT, LOG, ROOT = sys.argv[1:4]
fails = 0

ACCENT = (74, 65, 173)
TRIG = (181, 182, 231)
MGREY = (112, 112, 112)
LGREY = (154, 154, 154)
GREY = (217, 217, 217)

_cache = {}


def load(name):
    if name not in _cache:
        with open(os.path.join(OUT, name + ".ppm"), "rb") as f:
            data = f.read()
        parts = data.split(b"\n", 3)
        assert parts[0] == b"P6" and parts[1] == b"640 480", name
        _cache[name] = parts[3]
    return _cache[name]


def ck(what, cond):
    global fails
    if cond:
        print("ok: %s" % what)
    else:
        print("FAIL: %s" % what)
        fails += 1


def near(px, rgb, tol=8):
    r0, g0, b0 = rgb
    n = 0
    for i in range(0, len(px), 3):
        if (abs(px[i] - r0) <= tol and abs(px[i + 1] - g0) <= tol
                and abs(px[i + 2] - b0) <= tol):
            n += 1
    return n


def dark(px, t=100):
    return sum(1 for i in range(0, len(px), 3)
               if px[i] < t and px[i + 1] < t and px[i + 2] < t)


def nonwhite(px):
    return sum(1 for i in range(0, len(px), 3)
               if px[i] != 255 or px[i + 1] != 255 or px[i + 2] != 255)


def region(px, x0, y0, x1, y1):
    return b"".join(px[(y * 640 + x0) * 3:(y * 640 + x1) * 3]
                    for y in range(y0, y1))


def diff(a, b):
    return sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3])


def px_at(img, x, y):
    i = (y * 640 + x) * 3
    return img[i], img[i + 1], img[i + 2]


def is_near(p, rgb, tol=8):
    return all(abs(p[i] - rgb[i]) <= tol for i in range(3))


def read(path):
    try:
        with open(path, encoding="utf8", errors="replace") as f:
            return f.read()
    except OSError:
        return None


# ------------------------------------------------------------ helpers

def header_tab(img):
    """which tab the header shows in the accent colour (0, 1, 2) or -1"""
    spans = [(48, 116), (118, 174), (176, 256)]
    counts = [near(region(img, a, 12, b, 38), ACCENT) for a, b in spans]
    best = max(range(3), key=lambda i: counts[i])
    others = [c for i, c in enumerate(counts) if i != best]
    return best if counts[best] > 60 and max(others) < 20 else -1


def band_edge(img, y, rgb, tol=8):
    """the first and the last x of a colour in the row y, or None"""
    xs = [x for x in range(640) if is_near(px_at(img, x, y), rgb, tol)]
    return (xs[0], xs[-1]) if xs else None


def fit_shift(S, B, rect, smin, smax, thresh=80, maxpts=500):
    """Where does the picture B lie in S? B's dark pixels are looked for
    in S shifted sideways by s, faded by a factor a. Returns (s, a, score)
    of the best fit, score 0 = perfect."""
    x0, y0, x1, y1 = rect
    pts = []
    for y in range(y0, y1):
        for x in range(x0, x1):
            g = B[(y * 640 + x) * 3 + 1]
            if 255 - g >= thresh:
                pts.append((x, y, 255 - g))
    if len(pts) > maxpts:
        k = len(pts) // maxpts + 1
        pts = pts[::k]
    best = None
    for s in range(smin, smax + 1):
        pairs = []
        for x, y, b in pts:
            xx = x + s
            if 0 <= xx < 640:
                pairs.append((255 - S[(y * 640 + xx) * 3 + 1], b))
        if len(pairs) < 0.5 * len(pts):	# the rest may be off screen
            continue
        sb = sum(b for _, b in pairs)
        ss = sum(v for v, _ in pairs)
        a = ss / sb
        err = sum((v - a * b) ** 2 for v, b in pairs)
        score = err / (sum(v * v for v, _ in pairs) + 1.0)
        if best is None or score < best[2]:
            best = (s, a, score)
    return best


def main():
    # ============================================================ P1
    t00 = load("tab00-home-psx")
    t01, t02 = load("tab01-mid-a"), load("tab02-mid-b")
    t03, t04 = load("tab03-apps"), load("tab04-mid-c")
    t05, t06 = load("tab05-settings"), load("tab06-wrap-games")
    t07, t08 = load("tab07-mid-d"), load("tab08-apps2")
    t09, t10 = load("tab09-games-back"), load("tab10-wrap-settings")
    t11, t12 = load("tab11-game"), load("tab12-apps-from-game")
    t13, t14 = load("tab13-game-back"), load("tab14-home-again")

    ck("header: Games is the current tab on Home", header_tab(t00) == 0)
    ck("header: Apps is the current tab after R1", header_tab(t03) == 1)
    ck("header: Settings is the current tab after R1, R1",
       header_tab(t05) == 2)
    ck("header: L1 brings Apps, then Games back",
       header_tab(t08) == 1 and header_tab(t09) == 0)
    ck("header: the tab is the new one already mid-move",
       header_tab(t01) == 1 and header_tab(t04) == 2)

    # Apps: "No apps yet" centred
    txt = region(t03, 280, 232, 360, 268)
    ck("Apps: 'No apps yet' is drawn", dark(txt) > 120)
    ck("Apps: the text is centred (balanced left and right of x 320)",
       abs(dark(region(t03, 200, 232, 320, 268)) -
           dark(region(t03, 320, 232, 440, 268))) <
       0.25 * dark(region(t03, 200, 232, 440, 268)))
    ck("Apps: nothing else on the page but the hint (B BACK)",
       nonwhite(region(t03, 0, 60, 640, 225)) == 0 and
       nonwhite(region(t03, 0, 275, 640, 440)) == 0)
    ck("Apps: hints are B BACK only (no A)",
       near(region(t03, 470, 448, 640, 480), GREY) > 60 and
       near(region(t03, 0, 448, 520, 480), GREY) < 5)

    # the move: a page edge crosses the screen, both ways
    def right_edge(img):
        cols = [x for x in range(640)
                for y in list(range(120, 230, 4)) + list(range(270, 330, 4))
                if px_at(img, x, y) != (255, 255, 255)]
        return max(cols) + 1 if cols else 0

    def first_trig(img):
        e = band_edge(img, 60, TRIG)
        return e[0] if e else None

    def trig_width(img):
        e = band_edge(img, 60, TRIG)
        return (e[1] - e[0] + 1) if e else 0

    e1, e2 = right_edge(t01), right_edge(t02)
    ck("Games -> Apps: mid-move the Games page's edge is on screen (%d)"
       % e1, 0 < e1 < 640)
    ck("Games -> Apps: the edge moves left over time (%d, then %d)"
       % (e1, e2), 0 < e2 < e1)
    # FastOutSlowIn: at 40 % of the time the Games page is 70 % gone
    ck("Games -> Apps: the move differs from both pages (%d, %d px)" %
       (diff(t01, t00), diff(t01, t03)),
       diff(t01, t00) > 20000 and diff(t01, t03) > 3000)
    ck("Apps -> Settings: the Settings page comes in from the right "
       "(its band is %d px wide mid-move)" % trig_width(t04),
       0 < trig_width(t04) < 640 and band_edge(t04, 60, TRIG)[1] >= 636)
    ck("Settings -> Apps: the Settings page leaves to the right "
       "(band starts at %s)" % first_trig(t07),
       first_trig(t07) is not None and 0 < first_trig(t07) < 640)
    ck("the header does not move: same pixels above row 50 mid-move "
       "(besides the clock)",
       region(t04, 0, 0, 480, 50) == region(t05, 0, 0, 480, 50))

    # settled pages
    ck("Settings: the first entry is selected (C_TRIG band)",
       near(region(t05, 0, 50, 640, 150), TRIG) > 40000)
    # the tabs go round: R1 on Settings slides to Games (content moves
    # left), L1 on Games slides to Settings (content moves right)
    ck("R1 on Settings wraps to Games: the Home page, the same system",
       header_tab(t06) == 0 and
       region(t06, 100, 355, 540, 410) == region(t00, 100, 355, 540, 410))
    a1, a2 = load("tab06a-wrap-mid1"), load("tab06b-wrap-mid2")
    x1, x2 = band_edge(a1, 60, TRIG), band_edge(a2, 60, TRIG)
    ck("R1 on Settings: the Settings page leaves to the LEFT (its band "
       "ends at %s, then %s)" % (x1 and x1[1], x2 and x2[1]),
       x1 is not None and x2 is not None and x1[0] == 0 and
       0 < x2[1] < x1[1] < 636 and header_tab(a1) == 0)
    ck("L1 on Games wraps to Settings: the list, Battery selected",
       header_tab(t10) == 2 and
       region(t10, 0, 50, 640, 450) == region(t05, 0, 50, 640, 450))
    b1, b2 = load("tab10a-wrap-mid1"), load("tab10b-wrap-mid2")
    y1, y2 = band_edge(b1, 60, TRIG), band_edge(b2, 60, TRIG)
    ck("L1 on Games: the Settings page comes in from the LEFT (its band "
       "ends at %s, then %s)" % (y1 and y1[1], y2 and y2[1]),
       y1 is not None and y2 is not None and y1[0] == 0 and
       0 < y1[1] < y2[1] < 636 and header_tab(b1) == 2)
    ck("Games -> Apps -> Settings -> Apps -> Games: back on Home, "
       "the same system selected (the name and count line)",
       region(t09, 100, 355, 540, 410) == region(t00, 100, 355, 540, 410))
    ck("... and the counter shows the same system",
       nonwhite(region(t00, 0, 452, 60, 472)) > 20 and
       region(t09, 0, 452, 60, 472) == region(t00, 0, 452, 60, 472))
    ck("the Game page keeps its state through another tab "
       "(the game's name line)",
       region(t13, 100, 355, 540, 410) == region(t11, 100, 355, 540, 410))
    ck("... and it is not the Home line",
       region(t13, 100, 355, 540, 410) != region(t14, 100, 355, 540, 410))

    # the letter badge: with the page, not in the move
    g1, g2 = load("bdg01-badge-up"), load("bdg02-badge-mid")
    ck("the letter badge is up on the Game page after R2",
       near(region(g1, 288, 208, 352, 272), TRIG) > 2500)
    ck("the badge is not carried along when the page slides away "
       "(no C_TRIG in the content mid-move)",
       near(region(g2, 0, 60, 640, 440), TRIG) < 100)

    # L1/R1 are not page switches inside a panel or the Search page
    p15, p16 = load("tab15-panel"), load("tab16-panel-after-r1")
    s17, s18 = load("tab17-search"), load("tab18-search-after-r1")
    ck("the options panel is up (a panel in the middle)",
       near(region(p15, 90, 145, 550, 355), TRIG) > 1000)
    ck("R1 inside the options panel does not change the page",
       region(p16, 90, 145, 550, 322) == region(p15, 90, 145, 550, 322) and
       # (the header is dimmed under the dialog's scrim: the same header,
       # not another tab lit)
       region(p16, 0, 0, 640, 50) == region(p15, 0, 0, 640, 50))
    ck("the Search page is up (the keyboard panel)",
       near(region(s17, 20, 298, 620, 442), GREY) > 30000)
    ck("R1 inside the Search page does not change the page",
       region(s18, 0, 50, 640, 448) == region(s17, 0, 50, 640, 448) and
       header_tab(s18) == 0)
    ck("the Search page closed again (Home)",
       header_tab(load("tab19-home-end")) == 0)

    # a toast up during the slides is there once, in place
    x0 = load("xt00-toast")
    tcount = near(region(x0, 0, 391, 640, 434), GREY, 8)
    ck("toast: up on the Settings page (%d px)" % tcount, tcount > 1500)
    for name in ("xt01-mid-s2a", "xt02-games-with-toast",
                 "xt03-mid-g2s", "xt04-mid-g2s-later"):
        img = load(name)
        c = near(region(img, 0, 391, 640, 434), GREY, 8)
        ck("toast: once, in place, during/after the move %s (%d of %d px)"
           % (name, c, tcount), 0.7 * tcount <= c <= 1.3 * tcount and
           region(img, 245, 395, 395, 430) == region(x0, 245, 395, 395,
                                                     430))
    ck("toast: the moves happened (mid shots differ from settled)",
       diff(load("xt03-mid-g2s"), load("xt02-games-with-toast")) > 20000 and
       header_tab(load("xt03-mid-g2s")) == 2)

    # ============================================================ P2
    s01, s02 = load("set01-list"), load("set02-down-mid")
    s03, s04 = load("set03-storage"), load("set04-system")
    s05, s06 = load("set05-scroll-mid"), load("set06-about")
    s07 = load("set07-top")

    def trig_top(img):
        for y in range(50, 450):
            if near(region(img, 0, y, 640, y + 1), TRIG) > 300:
                return y
        return None

    # the entries are 92 px (wlist.c ENTRY_H): rows at y 50, 142, 234,
    # 326 and 418, the rows end at 450 (nothing of them along the hint
    # row); a row scrolled to the bottom rests at 358..450
    ck("list: Battery selected, band at y 50..142",
       near(region(s01, 0, 50, 640, 142), TRIG) > 40000 and
       near(region(s01, 0, 142, 640, 450), TRIG) < 100)
    ck("list: the selected entry's title is C_ACCENT, the icon too",
       near(region(s01, 86, 71, 300, 99), ACCENT) > 100 and
       near(region(s01, 20, 72, 66, 118), ACCENT) > 100)
    ck("list: the others are black on white",
       dark(region(s01, 86, 163, 300, 211)) > 150 and
       dark(region(s01, 20, 164, 70, 210)) > 100)
    # the fifth entry barely peeks: a sliver of its title's and its
    # icon's tops just above the hints, a few rows of ink, no more (with
    # 92 px rows: 60 dark px of title, 9 of icon; 100 px rows show none,
    # 88 px rows show ~380 of each)
    pt = dark(region(s01, 86, 418, 300, 450))
    pi = dark(region(s01, 20, 418, 66, 450))
    ck("list: the fifth entry barely peeks above the hints: a sliver of "
       "its title (%d dark px, 20..150) and of its icon (%d, 2..40), "
       "nothing along the hint row" % (pt, pi),
       20 <= pt <= 150 and 2 <= pi <= 40 and
       dark(region(s01, 0, 450, 480, 480)) == 0)
    # (the hint row from y 450, where the list's rows end)
    ck("list: hints are B BACK and A OPEN only (no START, no X)",
       near(region(s01, 0, 450, 480, 480), GREY) == 0 and
       near(region(s01, 480, 448, 640, 480), GREY) > 300)
    ck("list: D moves the selection to Storage (band at y 142..234)",
       near(region(s03, 0, 142, 640, 234), TRIG) > 40000 and
       near(region(s03, 0, 50, 640, 142), TRIG) < 100)
    ck("list: System is selected further down, the list scrolled to it "
       "(band at y 358..450)",
       near(region(s04, 0, 358, 640, 450), TRIG) > 40000 and
       near(region(s04, 0, 50, 640, 358), TRIG) < 100)
    ty = trig_top(s05)
    rests = [50 + 92 * k for k in range(5)] + [358]
    ck("list: scrolling is smooth (band top at y %s is between the places "
       "a band rests)" % ty,
       ty is not None and all(abs(ty - r) > 1 for r in rests))
    ck("list: About is selected last, scrolled to the end (band 358..450)",
       near(region(s06, 0, 358, 640, 450), TRIG) > 40000)
    ck("list: Up from About to the first entry is back at the top, as at "
       "the start",
       region(s07, 0, 50, 640, 450) == region(s01, 0, 50, 640, 450))

    # a page opening and closing (Android 5 to 11): the new page comes in
    # from the right over the old one, fading in (LinearOutSlowIn), while
    # the old one moves a little to the left; closing, the page goes out
    # to the right, fading (FastOutLinearIn), the one under it coming back
    d08, d09b = load("set08-open-mid"), load("set09b-open-mid3")
    d10, d11 = load("set10-display"), load("set11-close-mid")
    d11c, d12 = load("set11c-close-mid3"), load("set12-list-back")
    d13, d14 = load("set13-b-ignored"), load("set14-closed")
    r = fit_shift(d08, d10, (0, 56, 640, 440), 0, 140, thresh=80)
    print("   fit open early: %r" % (r,))
    ck("open, early: the new page comes from the RIGHT, part of the way "
       "in, fading in (shift %s, fade %.2f)"
       % (r[0] if r else None, r[1] if r else 0),
       r is not None and 20 <= r[0] <= 96 and 0.1 < r[1] < 0.95)
    r2 = fit_shift(d09b, d10, (0, 56, 640, 440), 0, 140, thresh=80)
    ck("open, later: nearly in place and whole (shift %s, fade %.2f): it "
       "enters fast and settles" % (r2[0] if r2 else None,
                                    r2[1] if r2 else 0),
       r2 is not None and r and 0 <= r2[0] < r[0] and r2[0] <= 12 and
       r2[1] > 0.85 and r2[2] < 0.2)
    r = fit_shift(d11, d10, (0, 56, 640, 440), 0, 140, thresh=80)
    print("   fit close early: %r" % (r,))
    ck("close, early: the page moves RIGHT (shift %s, fade %.2f)"
       % (r[0] if r else None, r[1] if r else 0),
       r is not None and 0 < r[0] <= 96 and 0.02 < r[1] < 1.0 and
       r[2] < 0.2)
    r2 = fit_shift(d11c, d10, (0, 56, 640, 440), 0, 140, thresh=80)
    ck("close, later: further and fainter, faster and faster (shift %s, "
       "fade %.2f)" % (r2[0] if r2 else None, r2[1] if r2 else 0),
       r2 is not None and r and r2[0] > r[0] and r2[1] < r[1])
    ck("the move is whole-screen-width-free: header the same mid-move",
       region(d09b, 0, 0, 480, 50) == region(d12, 0, 0, 480, 50))
    ck("Display: the breadcrumb 'Settings > Display' (grey, then accent)",
       near(region(d10, 8, 50, 60, 66), MGREY, 24) > 20 and
       near(region(d10, 70, 50, 140, 66), ACCENT) > 30)
    # the Display page is not a list of "Coming soon" rows any more: its
    # first row is the two preview cards (phase 2)
    ck("Display: the first row is the Light/Dark preview cards (the "
       "chosen card outlined in the accent colour)",
       near(region(d10, 150, 84, 470, 262), ACCENT) > 200)
    ck("Display: A has something to do on the cards: the hint is "
       "B BACK, A SELECT",
       near(region(d10, 470, 448, 640, 480), GREY) > 300)
    ck("a key during a move is ignored (B mid-slide: still Display)",
       region(d13, 0, 50, 640, 450) == region(d10, 0, 50, 640, 450))
    # (Display is the 4th entry, under Battery, Storage and Memory)
    ck("B closes the page: the list with Display selected (band 326..418)",
       near(region(d14, 0, 326, 640, 418), TRIG) > 40000 and
       region(d14, 0, 50, 640, 450) == region(d12, 0, 50, 640, 450))
    ck("B on the list goes to the Games page: Games tab, Home",
       header_tab(load("set16-games")) == 0 and
       dark(region(load("set16-games"), 100, 355, 540, 410)) > 100)
    ck("B on the list slides (mid-move differs from both)",
       diff(load("set15-to-games-mid"), d14) > 20000 and
       diff(load("set15-to-games-mid"), load("set16-games")) > 20000)

    # every page the list opens
    for name, what in (("battery", "Battery"), ("storage", "Storage"),
                       ("display", "Display"), ("security", "Security"),
                       ("system", "System"), ("about", "About handheld")):
        pg = load("pg-" + name)
        ck("%s page: the breadcrumb is there, the page in the accent "
           "colour" % what,
           near(region(pg, 70, 50, 240, 66), ACCENT, 40) > 15 and
           near(region(pg, 8, 50, 60, 66), MGREY, 40) > 15)
    # Battery is still the one-line placeholder; Storage is a real page
    # now (storage.c), so it must differ from the placeholder layout
    pg = load("pg-battery")
    # the real page (batpage.c) once setpages.c pushes it, with its
    # battery and number from y 80 (tests/frontend/battery.sh checks it);
    # until then the placeholder's one grey line
    ck("battery page: the real page, or the line saying it is coming",
       nonwhite(region(pg, 0, 80, 640, 190)) > 2000 or
       (near(region(pg, 140, 200, 500, 300), MGREY, 12) > 80 and
        nonwhite(region(pg, 0, 80, 640, 190)) == 0))
    ck("storage page: the real page, not the coming-soon line",
       diff(load("pg-storage"), pg) > 2000)
    # Security is a real page now (secpage.c): Set PIN focused on its
    # selection band at the top of the list, and the greyed placeholder
    # rows are gone (the greyed "Lock at start-up" below it starts at
    # y 122)
    pg = load("pg-security")
    ck("Security page: the real page - the focused row on its selection "
       "band, no greyed placeholder",
       near(region(pg, 0, 70, 640, 122), TRIG, 12) > 30000 and
       near(region(pg, 20, 70, 300, 122), LGREY, 12) < 80 and
       near(region(pg, 20, 70, 300, 122), MGREY, 12) < 80)
    ck("the list is back after B (About selected, band 358..450)",
       near(region(load("pg-back-at-about"), 0, 358, 640, 450),
            TRIG) > 40000)

    # ============================================================ P3
    a01, a02 = load("abt01-top"), load("abt02-uptime-later")
    a03, a04 = load("abt03-build-focus"), load("abt04-bottom")
    a05, a07 = load("abt05-legal-focus"), load("abt07-licenses")
    a08, a09 = load("abt08-licenses-scrolled"), load("abt09-licenses-page")
    a10, a11 = load("abt10-about-again"), load("abt11-attribution")

    about = read(os.path.join(LOG, "p3.about")) or ""
    rows = [l[len("x7fe: about "):].split("=", 1)
            for l in about.splitlines() if l.startswith("x7fe: about ")]
    got = dict((k, v) for k, v in rows)
    order = [k for k, _ in rows]
    want_order = ["Device name", "Model", "X7 Game version",
                  "Kernel version", "Up time", "Build number", "Battery",
                  "Charger", "X7DATA used",
                  "X7DATA free", "X7DATA total", "SD card size",
                  "SD card name", "SD card maker", "Free memory",
                  "Third party licenses", "Attribution"]
    ck("About: the rows are in the owner's order %s" % order,
       order == want_order)
    ck("About: Device name is R36SX by default",
       got.get("Device name") == "R36SX")
    ck("About: Model is R36SX and the boot files' variant (plain)",
       got.get("Model") == "R36SX (plain boot files)")
    for v, want in (("prot", "R36SX (V2.7 protected boot)"),
                    ("none", "R36SX")):
        m = read(os.path.join(LOG, "p3m_%s.model" % v)) or ""
        ck("About: Model with %s boot files is '%s'" % (v, want),
           m.strip() == "x7fe: about Model=" + want)
    ck("About: the version comes from /etc/x7game-release (1.2.3)",
       got.get("X7 Game version") == "1.2.3")
    ck("About: the build number is the commit (abc1234)",
       got.get("Build number") == "abc1234")
    ck("About: the kernel is uname's release (%s)"
       % got.get("Kernel version"),
       bool(got.get("Kernel version")) and
       re.match(r"^\d+\.\d+", got["Kernel version"]) is not None)
    ck("About: up time h:mm:ss from /proc/uptime (5025 s = 1:23:4x)",
       re.match(r"^1:23:\d\d$", got.get("Up time", "")) is not None)
    ck("About: battery 86 % (sysfs capacity)",
       got.get("Battery") == "86%")
    ck("About: the charger is plugged in (sysfs online=1)",
       got.get("Charger") == "Plugged in")
    ck("About: no battery voltage row (the kernel shows none, even "
       "with a voltage_now file in the tree)",
       "Battery voltage" not in got)
    # (the card is frozen: scenarios.sh's SZCARD, 64 GB with 26.2 GB free)
    ck("About: X7DATA used, free and total are the card's (37.8, 26.2, 64 "
       "GB: %s, %s, %s)" % (got.get("X7DATA used"), got.get("X7DATA free"),
                            got.get("X7DATA total")),
       (got.get("X7DATA used"), got.get("X7DATA free"),
        got.get("X7DATA total")) == ("37.8 GB", "26.2 GB", "64 GB"))
    ck("About: the SD card is 63.9 GB (size in sectors x 512)",
       got.get("SD card size") == "63.9 GB")
    ck("About: the SD card's name from sysfs (SD64G)",
       got.get("SD card name") == "SD64G")
    ck("About: the SD card's maker from manfid 3 (SanDisk)",
       got.get("SD card maker") == "SanDisk")
    ck("About: free memory from /proc/meminfo (MemAvailable of MemTotal)",
       got.get("Free memory") == "73 MB of 114 MB")

    ck("About: opens on the Device facts cards: the banner (black), the "
       "heading in the accent colour, the first card on its selection pill",
       near(region(a01, 22, 76, 50, 220), (0, 0, 0), 4) > 3500 and
       near(region(a01, 20, 252, 110, 268), ACCENT) > 20 and
       near(region(a01, 20, 276, 170, 402), TRIG) > 9000)
    b1, b2 = load("abt03-build-focus"), load("abt03b-build-later")
    ck("About: a second later nothing at the top has changed, and with "
       "the list scrolled the up time changes every second, nothing else "
       "does (the up time row at y 346..398)",
       diff(region(a01, 0, 70, 640, 450), region(a02, 0, 70, 640, 450)) == 0
       and diff(region(b1, 0, 70, 640, 346), region(b2, 0, 70, 640, 346)) == 0
       and diff(region(b1, 0, 398, 640, 450),
                region(b2, 0, 398, 640, 450)) == 0 and
       diff(region(b1, 400, 346, 640, 398),
            region(b2, 400, 346, 640, 398)) > 20)
    ck("About: Build number focused (band at y 398..450), A does something "
       "there (A SELECT hint)",
       near(region(a03, 0, 398, 640, 450), TRIG) > 30000 and
       near(region(a03, 480, 448, 640, 480), GREY) > 300)
    ck("About: scrolled to the end: the scroll bar's thumb is low",
       near(region(a04, 632, 300, 640, 450), LGREY, 12) > 20 and
       near(region(a04, 632, 70, 640, 160), LGREY, 12) == 0)
    ck("About: the last row (Attribution) selected at the bottom",
       near(region(a04, 0, 380, 640, 450), TRIG) > 20000)
    ck("About: Third party licenses focused after Up",
       near(region(a05, 0, 330, 640, 450), TRIG) > 20000)
    ck("Licenses: the breadcrumb has three levels with chevrons",
       near(region(a07, 8, 50, 400, 66), MGREY, 24) > 60 and
       near(region(a07, 8, 50, 400, 66), ACCENT) > 30)
    ck("Licenses: text, wrapped, with headings in the accent colour",
       dark(region(a07, 0, 70, 640, 440)) > 1500 and
       near(region(a07, 0, 70, 640, 440), ACCENT) > 60)
    ck("Licenses: the text starts at the top (the GPL line)",
       dark(region(a07, 20, 74, 400, 130)) > 300)
    ck("Licenses: three D scroll it (smoothly, by 120 px)",
       diff(a08, a07) > 10000)
    ck("Licenses: R2 scrolls a page further",
       diff(a09, a08) > 10000)
    ck("Licenses: the scroll bar is there",
       near(region(a07, 632, 70, 640, 450), LGREY, 12) > 20)
    ck("Licenses: hint is B BACK only",
       near(region(a07, 0, 451, 520, 480), GREY) == 0 and
       near(region(a07, 520, 451, 640, 480), GREY) > 60)
    ck("About is back after B, the Third party row selected",
       near(region(a10, 0, 330, 640, 450), TRIG) > 20000)
    ck("Attribution: a different text from the licenses",
       diff(a11, a07) > 3000)

    # the rows a page opens with, from the test build's trace
    def page_rows(tag, name):
        for l in (read(os.path.join(LOG, tag + ".err")) or "").splitlines():
            if l.startswith("x7fe: page %s:" % name):
                return re.findall(r"\[([^\]]*)\]", l)
        return None

    print("   Display rows: %r" % (page_rows("p2b", "Display"),))
    ck("Display lists its entries in the owner's order",
       page_rows("p2b", "Display") ==
       ["Dark mode", "Screen brightness", "Auto-dim", "Auto-sleep",
        "Reduce motion"])   # (the three "Coming soon" rows: X7_SOON)
    print("   Security rows: %r" % (page_rows("p2b", "Security"),))
    ck("Security lists Set PIN (no PIN yet), the start-up lock, child "
       "mode, the rule, the three lists and the play time, paragraphs "
       "included",
       page_rows("p2b", "Security") ==
       ["Set PIN", "Lock at start-up", "Child mode", "Rule", "Systems",
        "Apps", "Games",
        "Play time", "Only time in games and apps counts",
        "Forgot the PIN?",
        "Delete the security files in X7GAME/x7game on a PC."])
    ck("System lists its entries, no Developer options at first",
       page_rows("p2b", "System") ==
       ["Languages", "Time & date", "Game Switcher", "Hold FN for",
        "Games in the switcher", "Resume after power off",
        "When connected to a computer", "Transfer files",
        "Reset all settings", "BIOS Checklist"])
    ck("System lists Developer options once they are on, before Reset",
       page_rows("p3b", "System") ==
       ["Languages", "Time & date", "Game Switcher", "Hold FN for",
        "Games in the switcher", "Resume after power off",
        "When connected to a computer", "Transfer files", "Developer options",
        "Reset all settings", "BIOS Checklist"])

    ofl = read(os.path.join(LOG, "p3.err")) or ""
    got = dict(re.findall(r"x7fe: licenses ofl (OFL-\w+\.txt) (\d+) bytes",
                          ofl))
    ck("Licenses: the fonts' licence files (Roboto, Noto Sans SC, JP, "
       "Arabic and Thai) are read at run time (%s)" % (got,),
       sorted(got) == ["OFL-NotoSansArabic.txt", "OFL-NotoSansJP.txt",
                       "OFL-NotoSansSC.txt", "OFL-NotoSansThai.txt",
                       "OFL-Roboto.txt"] and
       all(3000 < int(v) < 16384 for v in got.values()))
    a12 = load("abt09b-licenses-end")
    ck("Licenses: the end of the page is the licence text (bottom of the "
       "scroll, text drawn, bar low)",
       dark(region(a12, 0, 70, 640, 440)) > 1500 and
       near(region(a12, 632, 300, 640, 450), LGREY, 12) > 20)
    ck("Licenses: scrolling to the end shows something else than the top",
       diff(a12, a07) > 10000)
    ofl = read(os.path.join(LOG, "p3o.err")) or ""
    ck("Licenses: with the files missing the page says so, for each",
       len(re.findall(r"x7fe: licenses ofl OFL-\w+\.txt missing", ofl)) == 5
       and not re.search(r"x7fe: licenses ofl \S+ \d+ bytes", ofl))
    ck("Licenses: with the file missing the end of the page is still drawn",
       dark(region(load("abt21-no-ofl-end"), 0, 70, 640, 440)) > 500)
    dat = (read(os.path.join(LOG, "p3n.data")) or "").strip()
    ck("About: X7DATA not a partition of its own: 'not available' (%s)"
       % dat, dat == "x7fe: about X7DATA=Not available")
    stn = read(os.path.join(LOG, "p3n.settings")) or ""
    ck("Settings list: Storage says it is not available then",
       "Storage=Not available" in stn)

    # ============================================================ P3b
    d01, d02 = load("dev01-two-taps"), load("dev02-three-taps")
    d03, d04 = load("dev03-already"), load("dev04-system-with-dev")
    cfg = read(os.path.join(LOG, "p3b.cfg")) or ""
    ck("two presses of A on Build number: no toast",
       near(region(d01, 100, 391, 540, 434), GREY) == 0)
    d01b = load("dev01b-countdown")
    ck("the third press: the countdown toast",
       near(region(d01b, 100, 391, 540, 434), GREY) > 1500)
    ck("the seventh press: the 'now a developer' toast, a different text",
       near(region(d02, 100, 391, 540, 434), GREY) > 1500 and
       region(d02, 100, 391, 540, 434) != region(d01b, 100, 391, 540, 434))
    ck("then: the 'already on' toast, a different text",
       near(region(d03, 100, 391, 540, 434), GREY) > 1500 and
       region(d03, 100, 391, 540, 434) != region(d02, 100, 391, 540, 434))
    ck("the toast goes away by itself after its time (redrawn without a key)",
       near(region(load("dev02b-toast-gone"), 100, 391, 540, 434), GREY) == 0)
    ck("dev_options=1 is in the settings file, once",
       cfg.count("dev_options=1\n") == 1 and cfg.count("dev_options") == 1)
    ck("... and the user's own lines are kept",
       cfg.startswith("# my settings\nfoo=bar\n"))
    ck("... no temporary file is left next to it",
       [f for f in (read(os.path.join(LOG, "p3b.ls")) or "").split()
        if f != "logs"] == ["x7-settings.cfg"])  # (logs: fe_log's folder)
    pgs = load("pg-system")
    ck("System with developer options: one more row (Developer options)",
       diff(region(d04, 0, 70, 640, 450), region(pgs, 0, 70, 640, 450)) >
       500 and
       near(region(d04, 20, 70, 300, 450), LGREY, 12) >
       near(region(pgs, 20, 70, 300, 450), LGREY, 12))

    # ============================================================ P4
    n01, n02 = load("ren01-keyboard"), load("ren02-empty")
    n03, n04 = load("ren03-typed"), load("ren04-r1-ignored")
    n05, n06 = load("ren05-saved"), load("ren06-list-name")
    cfg = read(os.path.join(LOG, "p4.cfg")) or ""
    ck("rename: the keyboard page, the field and the name R36SX",
       near(region(n01, 20, 298, 620, 442), GREY) > 20000 and
       near(region(n01, 40, 96, 600, 136), TRIG) > 1500 and
       dark(region(n01, 50, 102, 200, 130)) > 60)
    ck("rename: the breadcrumb 'Settings > About handheld > Device name'",
       near(region(n01, 70, 50, 400, 66), ACCENT) > 30)
    ck("rename: B deletes the name, the placeholder shows",
       near(region(n02, 40, 96, 600, 136), MGREY, 12) > 50 and
       dark(region(n02, 50, 102, 200, 130)) == 0)
    ck("rename: typed text in the field",
       dark(region(n03, 50, 102, 200, 130)) > 60)
    # the typed key's ripple is still fading in the first picture, and
    # the key still rising (its shadow round it)
    rb = re.findall(r"x7fe: ripple at (\d+),(\d+) (\d+)x(\d+)",
                    read(os.path.join(LOG, "p4.err")) or "")
    rb = [int(v) for v in rb[-1]] if rb else [0, 0, 0, 0]

    def unpressed(img):
        out = bytearray(region(img, 0, 50, 640, 448))
        x0, x1 = max(rb[0] - 8, 0), min(rb[0] + rb[2] + 8, 640)
        for y in range(max(rb[1] - 4, 50), min(rb[1] + rb[3] + 12, 448)):
            i = ((y - 50) * 640 + x0) * 3
            out[i:i + (x1 - x0) * 3] = bytes((x1 - x0) * 3)
        return bytes(out)
    ck("rename: R1 inside the keyboard page is no page switch",
       unpressed(n04) == unpressed(n03) and header_tab(n04) == 2)
    ck("rename: START saves and goes back to About (breadcrumb of two "
       "levels, Device name row selected: the list as it was before)",
       region(n05, 0, 398, 300, 450) ==
       region(load("ren00-name-row"), 0, 398, 300, 450) and
       diff(region(n05, 400, 398, 640, 450),
            region(load("ren00-name-row"), 400, 398, 640, 450)) > 20 and
       near(region(n05, 0, 398, 640, 450), TRIG) > 25000 and
       near(region(n05, 70, 50, 240, 66), ACCENT) > 30)
    ck("rename: device_name=Q1 written, the user's lines kept in order",
       cfg == "# my settings\nfoo=bar\ndevice_name=Q1\n")
    ck("rename: no temporary file left",
       [f for f in (read(os.path.join(LOG, "p4.ls")) or "").split()
        if f != "logs"] == ["x7-settings.cfg"])
    # the summary lines only (Storage=... About=...): the per-row
    # "settings row ..." lines (the Apps entry among them) follow each
    st = [l for l in (read(os.path.join(LOG, "p4.settings")) or "").splitlines()
          if "Storage=" in l]
    ck("the Settings list's About line follows the name "
       "(R36SX first, Q1 after)",
       len(st) >= 2 and "About=R36SX, X7 Game 1.2.3" in st[0] and
       "About=Q1, X7 Game 1.2.3" in st[-1])
    ck("the Settings list's Storage line is '<N>% used - <X> free' (the "
       "frozen card: 59% used - 26.2 GB free)",
       re.search(r"Storage=59% used - 26\.2 GB free",
                 st[0] if st else "") is not None)

    c09, c10, c11 = (load("ren09-about-start"), load("ren10-cancelled"),
                     load("ren11-default"))
    cfg = read(os.path.join(LOG, "p4b.cfg")) or ""
    ck("rename: SELECT cancels; the name is as before",
       region(c10, 0, 70, 640, 450) ==
       region(load("ren09b-name-row"), 0, 70, 640, 450))
    ck("rename: an empty name removes the line (the default name "
       "comes back)",
       cfg == "# my settings\nfoo=bar\n")
    ck("rename: ... and About shows R36SX again",
       region(c11, 0, 398, 640, 450) ==
       region(load("ren00-name-row"), 0, 398, 640, 450))

    # ============================================================ P5
    home = (read(os.path.join(LOG, "p5.home")) or "").splitlines()
    # five steps are more than a turn of three: they are cut to less than
    # a turn from the scroll (-5 -> -2, +5 -> +2 from 1: 3), the system it
    # lands on is the one five steps round
    want = ["x7fe: home -1: target -1, system 2 of 3",
            "x7fe: home +1: target 3, system 0 of 3",
            "x7fe: home +1: target 1, system 1 of 3",
            "x7fe: home +1: target 2, system 2 of 3",
            "x7fe: home +1: target 3, system 0 of 3",
            "x7fe: home -5: target -2, system 1 of 3",
            "x7fe: home +5: target 3, system 0 of 3"]
    ck("Home: L on the first goes to the last, R on the last to the "
       "first, L2/R2 go five round (the trace)", home == want)
    if home != want:
        print("   got: %r" % home)
    h01, h02 = load("hom01-start"), load("hom02-wrap-mid")
    h03, h05 = load("hom03-left-wrap"), load("hom05-last")
    h07, h08, h09 = (load("hom07-right-wrap"), load("hom08-l2"),
                     load("hom09-r2"))

    g10, g11 = load("hom10-game-first"), load("hom11-game-third")
    g12, g13 = load("hom12-game-no-wrap"), load("hom13-game-second")

    # the counter at the bottom left: three systems and three games, so
    # the Game page's "1/3", "2/3" and "3/3" are the Home counter's
    # pictures too (the same text, place, size and colour)
    def counter(img):
        return region(img, 0, 452, 60, 472)

    ck("Home: the first system shows the counter 1/3 (the Game page's "
       "1/3, not its 2/3 or 3/3)",
       nonwhite(counter(h01)) > 20 and
       counter(h01) == counter(g10) and counter(h01) != counter(g13) and
       counter(h01) != counter(g11))
    ck("Home: wrapped left: the counter says 3/3",
       counter(h03) == counter(g11) and counter(h03) != counter(h01))
    ck("Home: the first system is seen beside the last (both neighbours)",
       nonwhite(region(h03, 0, 150, 60, 330)) > 500 and
       nonwhite(region(h03, 580, 150, 640, 330)) > 500)
    ck("Home: at the first, the last one shows on the left already",
       nonwhite(region(h01, 0, 150, 40, 330)) > 300)
    ck("Home: wrapped right: the counter says 1/3 again",
       counter(h07) == counter(h01) and
       region(h07, 100, 355, 540, 410) == region(h01, 100, 355, 540, 410))
    ck("Home: L2 from the first goes to the second (five back, round): "
       "2/3",
       counter(h08) == counter(g13) and counter(h08) != counter(h01))
    ck("Home: R2 comes back to the first: 1/3",
       counter(h09) == counter(g10))
    ck("Home: mid-wrap is a move between the two (differs from both)",
       diff(h02, h01) > 5000 and diff(h02, h03) > 1000)
    ck("Game page: the third game is the last (the count '3/3')",
       region(g11, 0, 452, 60, 472) == region(g12, 0, 452, 60, 472))
    ck("Game page does NOT wrap: more R stay on the last game",
       region(g11, 100, 355, 540, 410) == region(g12, 100, 355, 540, 410))
    ck("Game page: the first game's name differs from the last",
       region(g10, 100, 355, 540, 410) != region(g12, 100, 355, 540, 410))
    ck("Game page: L goes back one",
       region(g13, 100, 355, 540, 410) != region(g12, 100, 355, 540, 410))

    # ============================================================ P6
    err = read(os.path.join(LOG, "p6.err")) or ""
    demo = [l for l in err.splitlines() if l.startswith("x7fe: demo ")]
    ck("widgets: a toggle switches with A (toggle=1)",
       any("toggle=1 choice=0 slider=60" in l for l in demo))
    ck("widgets: a choice cycles with Right (Off, Mild, Max)",
       any("choice=1" in l for l in demo) and
       any("choice=2" in l for l in demo))
    ck("widgets: the choice opens a radio list; A on Mild chose it",
       "x7fe: demo picked 1" in demo)
    ck("widgets: the slider moves with Right/Left (65, 70, 75, then 70)",
       [l.split("slider=")[1] for l in demo
        if "slider=" in l and "choice=1" in l][-4:] ==
       ["65", "70", "75", "70"])
    w01, w02 = load("dem01-top"), load("dem02-toggle-on")
    w03, w05 = load("dem03-choice-mild"), load("dem05-radio")
    w06, w07 = load("dem06-back-mild"), load("dem07-slider")
    w09 = load("dem09-bottom")
    # the press's ripple (12 % ink) is still over the switch
    ck("widgets: the toggle is off (grey track), then on (accent track)",
       near(region(w01, 570, 132, 625, 166), ACCENT, 40) < 30 and
       near(region(w02, 570, 132, 625, 166), ACCENT, 40) > 300)
    ck("widgets: the choice row shows its value (Mild) between its arrows",
       near(region(w03, 540, 196, 625, 222), ACCENT, 40) > 40)
    ck("widgets: the radio list: the chosen entry has the tick "
       "(Max, third row)",
       near(region(w05, 590, 174, 625, 226), ACCENT, 40) > 10 and
       near(region(w05, 590, 70, 625, 122), ACCENT, 40) == 0)
    ck("widgets: the radio list's breadcrumb has four levels",
       near(region(w05, 8, 50, 480, 66), ACCENT) > 30)
    ck("widgets: back on the demo page the choice reads Mild",
       near(region(w06, 540, 196, 625, 222), ACCENT, 40) > 40)
    ck("widgets: the slider row selected (band) with its knob",
       near(region(w07, 0, 240, 640, 300), TRIG) > 20000 and
       near(region(w07, 20, 270, 620, 300), ACCENT) > 400)
    ck("widgets: the page scrolls: the scroll bar sits low at the end",
       near(region(w09, 632, 300, 640, 450), LGREY, 12) > 20)
    ck("widgets: the last row is selected at the end",
       near(region(w09, 0, 380, 640, 450), TRIG) > 20000)

    # ============================================================ P7
    def redraws(tag, first):
        out = []
        for l in (read(os.path.join(LOG, tag + ".err")) or "").splitlines():
            m = re.match(r"x7fe: t=(\d+) s: (\d+) frames, (\d+) redrawn", l)
            if m and int(m.group(1)) >= first:
                out.append(int(m.group(3)))
        return out

    r7 = redraws("p7", 3)
    ck("static: the Settings list is idle: no redraws %s" % r7,
       len(r7) >= 3 and sum(r7) <= 1)
    r7b = redraws("p7b", 4)
    ck("About: redrawn once a second (the up time) %s" % r7b,
       len(r7b) >= 3 and all(1 <= v <= 2 for v in r7b))
    r7c = redraws("p7c", 4)
    ck("a page under another is not redrawn (About below a text page) "
       "%s" % r7c, len(r7c) >= 3 and sum(r7c) <= 1)
    r7d = redraws("p7d", 4)
    ck("About on another tab is not redrawn %s" % r7d,
       len(r7d) >= 3 and sum(r7d) <= 1)

    # ============================================================ P8
    m01, m02 = load("nm01-apps"), load("nm02-settings")
    m03, m04, m05 = load("nm03-display"), load("nm04-list"), load("nm05-games")
    ck("no pictures: R1 changes the page at once (Apps)",
       header_tab(m01) == 1 and dark(region(m01, 280, 232, 360, 268)) > 120)
    ck("no pictures: R1 again: the Settings list, as with the move",
       region(m02, 0, 50, 640, 450) == region(t05, 0, 50, 640, 450))
    ck("no pictures: A opens Display with its breadcrumb, as with the move",
       region(m03, 0, 50, 640, 450) == region(d10, 0, 50, 640, 450))
    ck("no pictures: B closes it, the list as with the move",
       region(m04, 0, 50, 640, 450) == region(d12, 0, 50, 640, 450))
    ck("no pictures: L1, L1 back to the Games page (Home)",
       header_tab(m05) == 0 and
       dark(region(m05, 100, 355, 540, 410)) > 100)

    # ============================================================ P9
    for tag, what in (("p9a", "more than 512 tokens"),
                      ("p9b", "more than 8191 bytes")):
        rc = (read(os.path.join(LOG, tag + ".rc")) or "0").strip()
        er = read(os.path.join(LOG, tag + ".err")) or ""
        ck("a test script with %s: error message and exit %s" % (what, rc),
           rc not in ("0", "") and "x7fe: test script" in er)

    return 1 if fails else 0


if __name__ == "__main__":
    try:
        rc = main()
    except (OSError, AssertionError, KeyError, IndexError) as e:
        print("FAIL: pgcheck stopped: %r" % (e,))
        rc = 1
    sys.exit(rc)
