#!/usr/bin/env python3
"""
pgcheck2 - the checks of the phase 2 scenarios (scenarios2.sh): both
themes on every main page, the Dark mode cards, the brightness and the
request file, Reduce motion, the clock, the Developer options, the reset
and the in-game menu.

    pgcheck2.py <snapshot dir> <log dir> <last tree root>
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fillcheck  # noqa: E402

OUT, LOG, ROOT = sys.argv[1:4]
fails = 0
_cache = {}


def q565(r, g, b):
    """what a colour comes back as through the 565 screen"""
    r5, g6, b5 = r >> 3, g >> 2, b >> 3
    return ((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4),
            (b5 << 3) | (b5 >> 2))


LIGHT = dict(bg=q565(255, 255, 255), ink=q565(0, 0, 0),
             sel=q565(0xB5, 0xB6, 0xE4), fill=q565(0x4F, 0x43, 0xAE),
             accent=q565(0x4F, 0x43, 0xAE), surface=q565(0xD9, 0xD9, 0xD9),
             ink3=q565(0x9A, 0x9A, 0x9A), ink2=q565(0x70, 0x70, 0x70))
DARK = dict(bg=q565(0x12, 0x12, 0x14), ink=q565(0xF0, 0xF0, 0xF4),
            sel=q565(0x2D, 0x2A, 0x5A), fill=q565(0x6A, 0x5E, 0xE0),
            accent=q565(0xB3, 0xAC, 0xFF), surface=q565(0x2C, 0x2C, 0x33),
            ink3=q565(0x6C, 0x6C, 0x78), ink2=q565(0xA6, 0xA6, 0xB2))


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


def region(px, x0, y0, x1, y1):
    return b"".join(px[(y * 640 + x0) * 3:(y * 640 + x1) * 3]
                    for y in range(y0, y1))


def diff(a, b):
    return sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3])


def px_at(img, x, y):
    i = (y * 640 + x) * 3
    return (img[i], img[i + 1], img[i + 2])


def read(path):
    try:
        with open(path, encoding="utf8", errors="replace") as f:
            return f.read()
    except OSError:
        return None


def log(name):
    return read(os.path.join(LOG, name))


def frac(img, rgb, tol=3):
    return near(img, rgb, tol) / (len(img) / 3.0)


def white_frac(img):
    n = 0
    for i in range(0, len(img), 3):
        if img[i] >= 250 and img[i + 1] >= 250 and img[i + 2] >= 250:
            n += 1
    return n / (len(img) / 3.0)


def left_ink(img, theme, x0=440, x1=598, y0=12, y1=38):
    """the leftmost x of text in the header's status area"""
    bg = theme["bg"]
    for x in range(x0, x1):
        for y in range(y0, y1):
            p = px_at(img, x, y)
            if all(abs(p[i] - bg[i]) > 60 for i in range(3)):
                return x
    return None


def states(tag):
    out = []
    for l in (log(tag + ".err") or "").splitlines():
        m = re.match(r"x7fe: t=(\d+) ms: state (-?\d+) -> (\d+)", l)
        if m:
            out.append((int(m.group(1)), int(m.group(2)), int(m.group(3))))
    return out


def durations(tag, state):
    st = states(tag)
    d = []
    for i, (t, _, to) in enumerate(st):
        if to == state and i + 1 < len(st):
            d.append(st[i + 1][0] - t)
    return d


def launch_time(tag):
    m = re.search(r"x7fe: t=(\d+) ms: launching", log(tag + ".err") or "")
    return int(m.group(1)) if m else None


def main():
    # ============================================================ tours
    names = ["home", "opt-home", "search", "game", "badge", "opt-game",
             "colour", "delete", "home2", "apps", "list", "display",
             "display-end", "system", "time", "pick-date", "pick-date2",
             "toast", "dev", "reset", "reset-sel", "about", "rename",
             "licenses", "games-back"]
    # the dialogs (Android style, dialog.c): the page under them is dimmed
    # by a scrim, the card in the middle is the theme's panel
    dialogs = ("opt-home", "opt-game", "delete", "reset", "reset-sel")
    for n in names:
        L, D = load("L-" + n), load("D-" + n)
        if n in dialogs:
            ck("tour %s: light: the scrim dims the page, the card is the "
               "white panel" % n,
               sum(px_at(L, 5, 5)) < 3 * 230 and
               px_at(L, 84, 240) == LIGHT["bg"])
            ck("tour %s: dark: the scrim darkens the page, the card is the "
               "dark panel" % n,
               sum(px_at(D, 5, 5)) < sum(DARK["bg"]) and
               px_at(D, 84, 240) == q565(0x1C, 0x1C, 0x22))
            ck("tour %s: the two themes differ" % n, diff(L, D) > 30000)
            continue
        ck("tour %s: light has the light page (white background)" % n,
           frac(L, LIGHT["bg"]) > 0.15 or n in ("display",))
        ck("tour %s: dark has the dark page (near black, no white page)"
           % n, frac(D, DARK["bg"]) > 0.1 and white_frac(D) < 0.08)
        ck("tour %s: the two themes differ" % n, diff(L, D) > 30000)
    L, D = load("L-list"), load("D-list")
    ck("the list's selection: C_SEL in light, a dark tint of the accent "
       "in dark", px_at(L, 600, 100) == LIGHT["sel"] and
       px_at(D, 600, 100) == DARK["sel"])
    ck("the header buttons L and R keep to the theme",
       px_at(L, 12, 25) == LIGHT["sel"] and px_at(D, 12, 25) == DARK["sel"])
    ck("the dark theme's text is near white",
       near(region(D, 80, 190, 300, 215), DARK["ink"], 24) > 100)
    ck("dark: the accent is a lighter violet (selected title)",
       near(region(D, 86, 76, 300, 104), DARK["accent"], 24) > 100)
    ck("dark: a panel is a slightly lighter surface with a violet edge",
       near(load("D-opt-home"), DARK["bg"], 3) > 0 and
       px_at(load("D-opt-home"), 300, 200) == q565(0x1C, 0x1C, 0x22))
    ck("dark: the keyboard has its own dark panel and keys",
       px_at(load("D-search"), 320, 439) == q565(0x1E, 0x1E, 0x24) and
       near(region(load("D-search"), 28, 330, 600, 440),
            q565(0x3A, 0x3A, 0x42), 3) > 5000)
    ck("dark: the letter badge is a dark accent tile",
       px_at(load("D-badge"), 292, 212) == DARK["sel"] and
       px_at(load("L-badge"), 292, 212) == LIGHT["sel"])
    ck("dark: the toast is a dark pill",
       near(region(load("D-toast"), 128, 391, 512, 434), DARK["surface"],
            3) > 1500 and
       near(region(load("L-toast"), 128, 391, 512, 434), LIGHT["surface"],
            8) > 1500)
    for t in ("tourL", "tourD"):
        th = re.findall(r"x7fe: hints (.*)", log(t + ".err") or "")
        ck("%s: Home says A OPEN (a system opens), the Game page A PLAY "
           "(the game starts); no page that opens says CONFIRM (%s)"
           % (t, sorted(set(h for h in th if "SEARCH" in h))),
           "[START SEARCH] [X OPTIONS] [A OPEN]" in th and
           "[START SEARCH] [X OPTIONS] [B BACK] [A PLAY]" in th and
           not any("SEARCH" in h and "CONFIRM" in h for h in th))
        ck("%s: Settings rows that open a page say A OPEN; none says A "
           "CONFIRM (rows that act at once say A SELECT)" % t,
           "[B BACK] [A OPEN]" in th and "[B BACK] [A CONFIRM]" not in th)
    ck("dark: the 3D pages' clear colour is the theme's (Home, the Game "
       "page, with the models on it)",
       px_at(load("D-home"), 200, 440) == DARK["bg"] and
       px_at(load("D-game"), 20, 120) == DARK["bg"])

    # ============================================================ K
    k = [load("K-0-light"), load("K-1-dark-now"), load("K-1b-dark"),
         load("K-2-light"), load("K-3-dark"), load("K-4-still-dark"),
         load("K-5-light"), load("K-6-slide-mid"), load("K-7-close-mid")]
    cfg = log("k1.cfg") or ""
    ck("cards: Light mode is chosen first (the left card has the accent "
       "outline and a tick)",
       near(region(k[0], 88, 96, 304, 300), LIGHT["accent"], 8) > 200)
    ck("cards: A picks the other card and the whole frontend is dark "
       "at once (100 ms later)", frac(k[1], DARK["bg"]) > 0.1 and
       white_frac(k[1]) < 0.08)
    ck("cards: dark: the outline moved to the Dark mode card",
       near(region(k[1], 332, 96, 556, 300), DARK["accent"], 8) > 200)
    def card_box(img, col, x0, x1):
        """the outline: its width along the top edge, its height down the
        middle column (clear of the mock's accent bars)"""
        ys = [y for y in range(60, 252) if px_at(img, x0 + 104, y) == col]
        if not ys:
            return None
        xs = [x for x in range(x0 - 20, x1) if px_at(img, x, ys[0]) == col]
        if not xs:
            return None
        return (min(xs) - 10, ys[0], max(xs) + 11, ys[-1] + 1)

    for name, img, th, side in (("light chosen", k[0], LIGHT, 0),
                                ("dark chosen", k[2], DARK, 1)):
        bx = card_box(img, th["accent"], 92 + side * 248, 320 + side * 248)
        ck("cards (%s): a landscape 4:3 screen, %s" % (name, bx),
           bx is not None and
           abs((bx[2] - bx[0]) * 3 - (bx[3] - bx[1]) * 4) <= 12 and
           bx[2] - bx[0] > bx[3] - bx[1])
    ck("cards: the two side by side in the row, the labels under them "
       "(the row is as tall as before: the brightness bar has not moved)",
       near(region(k[0], 88, 254, 304, 278), LIGHT["accent"], 40) > 30 and
       near(region(k[0], 332, 254, 556, 278), LIGHT["ink"], 40) > 30)
    ck("cards: A again: light", frac(k[3], LIGHT["bg"]) > 0.1 and
       k[3] != k[1])
    ck("cards: Right picks Dark, a second Right stays Dark",
       frac(k[4], DARK["bg"]) > 0.1 and
       region(k[5], 0, 50, 640, 450) == region(k[4], 0, 50, 640, 450))
    ck("cards: Left picks Light", frac(k[6], LIGHT["bg"]) > 0.1)
    ck("cards: saved (theme=dark after the last Right), the user's own "
       "lines kept", cfg.count("theme=dark\n") == 1 and
       cfg.startswith("# my settings\nfoo=bar\n"))
    ck("dark: the shared-axis move fades through the dark background "
       "(no white in the move)", white_frac(k[8]) < 0.08 and
       frac(k[8], DARK["bg"]) > 0.3)
    s0 = load("K-start-dark")
    s1 = load("K-slide-mid-dark")
    ck("the saved theme is used from the first page",
       frac(s0, DARK["bg"]) > 0.1 and white_frac(s0) < 0.02)
    ck("dark: a slide between tabs has the dark background",
       white_frac(s1) < 0.02 and frac(s1, DARK["bg"]) > 0.3)

    # ============================================================ B
    def fill_w(img):
        return near(region(img, 0, 348, 640, 349), LIGHT["fill"], 8)

    b0, b1 = load("B-0-start"), load("B-1-up")
    ck("brightness: the bar fills for the state's value (100/255 = 37 %%): "
       "%d px" % fill_w(b0), 200 < fill_w(b0) < 260)
    ck("brightness: three Right = +15 %% = %d px more" %
       (fill_w(b1) - fill_w(b0)), 65 < fill_w(b1) - fill_w(b0) < 100)
    ck("brightness: a request for 52 % of 10..255 = 137",
       log("b1.req") == "brightness=137\n")
    ck("brightness: no knob; the icon is inside the bar, at the left",
       near(region(b0, 20, 350, 64, 384), (255, 255, 255), 4) > 20)
    ck("brightness and auto-dim asked together are in one request",
       log("b2.req") == "brightness=137\ndim_after_s=120\n")
    ck("a request that x7-hwmon took is not repeated: only the new key",
       log("b3.req") == "dim_after_s=120\n")
    b3, b4 = load("B-3-before"), load("B-4-after-fn-vol")
    ck("FN+VOL (the state file changes): the slider follows (%d -> %d px)"
       % (fill_w(b3), fill_w(b4)), fill_w(b4) > 560 and fill_w(b3) < 260)
    ck("... and the Auto-dim and Auto-sleep rows follow the state "
       "(5 min, 10 min)",
       diff(region(load("B-3-before"), 400, 400, 640, 448),
            region(load("B-5-dim-from-state"), 400, 400, 640, 448)) > 20)
    b7, b8 = load("B-7-zero"), load("B-8-full")
    ck("brightness: Left at 0 %% stays (only the round end, %d px)" %
       fill_w(b7), fill_w(b7) < 60)
    ck("brightness: Right at 100 %% stays full (%d px)" % fill_w(b8),
       fill_w(b8) > 560)
    ck("auto-dim: Left from 1 min is 30 s, then Never, then round to "
       "5 min; the last request wins, merged with the brightness",
       log("b5.req") == "brightness=255\ndim_after_s=300\n")
    ck("auto-sleep: the choice, then the list: 30 min = 1800 s",
       log("b6.req") == "off_after_s=1800\n")
    ck("auto-sleep: the row says what it does (subtitle)",
       diff(region(load("B-11-sleep-1min"), 0, 300, 640, 450),
            region(load("B-13-sleep-30"), 0, 300, 640, 450)) > 20)
    ck("no state file: the brightness shown is the default (153 = 58 %%): "
       "%d px" % fill_w(load("B-14-no-state")),
       330 < fill_w(load("B-14-no-state")) < 375)
    ck("no state file: auto-dim 1 min -> 2 min asked alone",
       log("b7.req") == "dim_after_s=120\n")
    ck("the frontend never writes the saved brightness itself",
       not os.path.exists(os.path.join(ROOT, "boot", "x7game",
                                       "brightness")))

    # ============================================================ M
    def right_edge(img):
        cols = [x for x in range(640)
                for y in list(range(120, 230, 4)) + list(range(270, 330, 4))
                if px_at(img, x, y) != LIGHT["bg"]]
        return max(cols) + 1 if cols else 0

    m0, m1, m2 = ("M0-mid", "M1-mid", "M2-mid")
    e0, e1 = right_edge(load(m0)), right_edge(load(m1))
    ck("reduce motion Off: the tab move is half way at 48 ms (edge %d)"
       % e0, 0 < e0 < 640)
    ck("Mild: the tab slide is the same as Off (edge %d, %d)" % (e1, e0),
       abs(e1 - e0) <= 2)
    ck("Max: the move is done in the first frame: Apps already there",
       region(load("M2-mid"), 0, 50, 640, 450) ==
       region(load("M2-end"), 0, 50, 640, 450) and
       diff(load("M2-mid"), load("M2-end")) < 300)
    ck("Off and Mild: the move was still going at 48 ms",
       diff(load("M0-mid"), load("M0-end")) > 20000 and
       diff(load("M1-mid"), load("M1-end")) > 20000)
    sl0, sl1 = durations("m0", 8), durations("m1", 8)
    ck("a tab slide lasts about 0.3 s, as long with Mild, there is none "
       "with Max (%s, %s, %s)" % (sl0, sl1, durations("m2", 8)),
       sl0 and 250 <= sl0[0] <= 400 and sl1 and 250 <= sl1[0] <= 400 and
       not durations("m2", 8))
    g0, g1, g2 = durations("m0", 1), durations("m1", 1), durations("m2", 1)
    ck("opening a system: 0.75 s, at once with Mild and Max "
       "(%s, %s, %s)" % (g0, g1, g2),
       g0 and 650 <= g0[0] <= 900 and g1 and g1[0] <= 60 and
       g2 and g2[0] <= 60)
    h0, h1, h2 = durations("m0", 3), durations("m1", 3), durations("m2", 3)
    ck("going back to Home: 0.65 s, at once, at once (%s, %s, %s)" %
       (h0, h1, h2), h0 and 550 <= h0[0] <= 800 and h1 and
       h1[0] <= 60 and h2 and h2[0] <= 60)
    c10, c20 = load("M0-car-1"), load("M0-car-2")
    c11, c21 = load("M1-car-1"), load("M1-car-2")
    c12, c22 = load("M2-car-1"), load("M2-car-2")
    ck("the carousel eases with Off and Mild alike, snaps with Max (the "
       "picture 32 ms after Right is the settled one)",
       diff(c10, c20) > 5000 and diff(c11, c21) > 5000 and
       region(c12, 0, 50, 640, 450) == region(c22, 0, 50, 640, 450))
    f0 = diff(region(load("M0-f1"), 0, 60, 640, 400),
              region(load("M0-f2"), 0, 60, 640, 400))
    f1 = diff(region(load("M1-f1"), 0, 60, 640, 400),
              region(load("M1-f2"), 0, 60, 640, 400))
    f2 = diff(region(load("M2-f1"), 0, 60, 640, 400),
              region(load("M2-f2"), 0, 60, 640, 400))
    ck("floating: Off and Mild move the console alike, Max not at all "
       "(%d, %d, %d changed px)" % (f0, f1, f2),
       f0 > 0 and f1 > 0.7 * f0 and f2 == 0)
    ll = [launch_time("ml%d" % i) for i in range(3)]
    st4 = [[t for t, _, to in states("ml%d" % i) if to == 4]
           for i in range(3)]
    d = [(ll[i] - st4[i][0]) if ll[i] and st4[i] else None
         for i in range(3)]
    crts = [len(re.findall(r"ms: crt", log("ml%d.err" % i) or ""))
            for i in range(3)]
    ck("the launch lasts %s ms (Off, Mild, Max): with Mild only the "
       "cartridge going in (about 0.6 s), skipped with Max" % (d,),
       all(x is not None for x in d) and d[0] > 1500 and
       550 <= d[1] <= 680 and d[2] <= 16)
    ck("CRT frames (launch and return): %s; none with Mild or Max" %
       (crts,), crts[0] > 10 and crts[1] == 0 and crts[2] == 0)
    r = [durations("ml%d" % i, 5) for i in range(3)]
    s2 = [(a, b) for _, a, b in states("ml2")]
    ck("the return lasts %s ms: with Mild only the cartridge coming out "
       "(about 0.6 s); with Max not one frame of it (the launch goes "
       "straight to the Game page: %s)"
       % (r[:2], s2), r[0] and r[1] and r[0][0] > 1200 and
       550 <= r[1][0] <= 680 and not r[2] and
       (4, 2) in s2 and all(b != 5 for _, b in s2))
    cfg = log("m9.cfg") or ""
    ck("the Reduce motion row: Right, Right, then the list chose Mild: "
       "reduce_motion=1 saved once",
       cfg.count("reduce_motion=1\n") == 1 and
       cfg.count("reduce_motion") == 1)
    ml = load("M-row-list")
    ck("with Max on, the list opened at once (the radio page is up)",
       near(region(ml, 8, 50, 480, 66), LIGHT["accent"], 40) > 15)

    # ============================================================ C
    c0, c1_ = load("C-0-time"), load("C-1-24h")
    cfg = log("c1.cfg") or ""
    ck("header clock: AM/PM at first, 24-hour after the toggle",
       left_ink(c0, LIGHT) is not None and
       left_ink(c1_, LIGHT) is not None and
       left_ink(c1_, LIGHT) - left_ink(c0, LIGHT) > 12)
    ck("the Time row follows the toggle (no AM/PM)",
       diff(region(c0, 400, 122, 640, 174),
            region(c1_, 400, 122, 640, 174)) > 40)
    # the 24-hour row's ripple (A on it) is still up in the first
    # picture: its band (the focused row) is left aside
    band = [y for y in range(174, 450) if px_at(c1_, 3, y) == LIGHT["sel"]]
    r0, r1 = (band[0], band[-1] + 1) if band else (0, 0)
    c2_ = load("C-2-24h-later")
    rest = [y for y in range(174, 450) if not r0 <= y < r1]
    ck("the Time row is live: it changes every second (the rest the "
       "same, the pressed row %d..%d aside)" % (r0, r1),
       diff(region(c1_, 400, 122, 640, 174),
            region(c2_, 400, 122, 640, 174)) > 20 and
       all(region(c2_, 0, y, 640, y + 1) == region(c1_, 0, y, 640, y + 1)
           for y in rest))
    ck("toggled back: the AM/PM clock again", left_ink(load("C-3-12h"),
       LIGHT) == left_ink(c0, LIGHT))
    ck("clock_24h saved (the four presses end with 0)",
       cfg.count("clock_24h=0\n") == 1)
    e = log("c2.err") or ""
    sets = re.findall(r"x7fe: clock set (.*)", e)
    ck("the date picker: 2027-05-31 with the time of day kept (%s)" %
       (sets[:1],), len(sets) == 2 and
       re.match(r"^2027-05-31 10:11:\d\d$", sets[0]) is not None)
    ck("the time picker: 15:00:00 on the same date (%s)" % (sets[1:],),
       len(sets) == 2 and sets[1] == "2027-05-31 15:00:00")
    ck("the clock file holds the last one, one line, YYYY-MM-DD HH:MM:SS",
       log("c2.clock") == "2027-05-31 15:00:00\n")
    ck("... no temporary file next to it",
       (log("c2.ls") or "").split() == ["clock"])
    ck("a toast says the time is set", near(region(load("C-9-time-set"),
       128, 391, 512, 434), LIGHT["surface"], 8) > 1500)
    ck("the Date row shows the new date",
       diff(region(load("C-6-date-set"), 400, 70, 640, 122),
            region(load("C-0-time"), 400, 70, 640, 122)) > 20)
    pk = re.findall(r"x7fe: pick (.*)", log("c3.err") or "")
    ck("picker: the date starts at the clock, Month wraps 1 -> 12, Day "
       "wraps 1 -> 31, a shorter month cuts the day (%s)" % (pk,),
       pk[:1] == ["date 2026-03-04"] and "date 2026-12-04" in pk and
       "date 2026-12-31" in pk and pk[-1] == "date 2026-11-30")
    ck("a cancelled picker sets nothing (no clock set line)",
       "clock set" not in (log("c3.err") or ""))
    pk4 = re.findall(r"x7fe: pick (.*)", log("c4.err") or "")
    n4 = load("C-14-not-set")
    ck("the clock was never set (before 2025): 'Not set' on both rows, "
       "no time in the header",
       left_ink(n4, LIGHT) is not None and left_ink(n4, LIGHT) > 520 and
       near(region(n4, 480, 70, 640, 174), LIGHT["ink2"], 24) > 20)
    ck("... the picker then starts at 2025-01-01 (%s)" % (pk4,),
       pk4[:1] == ["date 2025-01-01"])
    e5 = log("c5.err") or ""
    ck("no /boot/x7game: the clock is set, the toast says it is not saved",
       "x7fe: clock set" in e5 and
       not os.path.exists(os.path.join(ROOT, "boot", "x7game", "clock")) and
       diff(region(load("C-16-not-saved"), 128, 391, 512, 434),
            region(load("C-9-time-set"), 128, 391, 512, 434)) > 40)

    # ======================================================= developer
    v0, v1, v2 = (load("V-0-dev"), load("V-1-frametime"), load("V-2-back"))
    cfg = log("d1.cfg") or ""
    box = (540, 36, 636, 50)
    ck("frame time: nothing in the corner before it is switched on",
       near(region(v0, *box), LIGHT["bg"], 2) == 96 * 14)
    ck("frame time: a readout in the corner a second after (on the "
       "Developer options page)",
       near(region(v1, *box), LIGHT["bg"], 2) < 96 * 14 - 30)
    ck("frame time: also on the page below, after B",
       near(region(v2, *box), LIGHT["bg"], 2) < 96 * 14 - 30)
    ck("dev_frametime=1 saved, dev_options kept on",
       cfg.count("dev_frametime=1\n") == 1 and "dev_options=1" in cfg)
    cfg = log("d2.cfg") or ""
    ck("Turn off developer options: dev_options=0 saved, the readout "
       "goes (it was on)", "dev_options=0\n" in cfg and
       near(region(load("V-3-off"), *box), LIGHT["bg"], 2) == 96 * 14)

    # ============================================================ R
    before = log("r.cfg.before") or ""
    gb = log("r.games.before") or ""
    dlg1 = re.findall(r"x7fe: dialog (.*)", log("r1.err") or "")
    ck("reset: the confirmation asks first, Cancel is picked (an Android "
       "dialog on its negative button: %s)" % (dlg1[:1],),
       len(dlg1) > 0 and dlg1[0].startswith("title=[Reset all settings?] "
                                            "rows=0 buttons=[CANCEL]") and
       " focus=0 " in dlg1[0])
    ck("reset: the dark theme is on while asking (the seed said so): the "
       "card is the dark panel",
       px_at(load("R-0-confirm"), 90, 240) == q565(0x1C, 0x1C, 0x22))
    ck("reset, cancelled: nothing changed in either settings file, no "
       "request", log("r1.cfg") == before and log("r1.games") == gb)
    dlg2 = re.findall(r"x7fe: dialog (.*)", log("r2.err") or "")
    ck("reset: Right picks the Reset button (focus 1: %s)" % (dlg2[-2:],),
       any(" focus=1 " in d for d in dlg2[1:]) or
       (dlg2 and " focus=1 " in dlg2[-1]))
    cfg = log("r2.cfg") or ""
    ck("reset: every setting of x7-settings.cfg is gone (theme, motion, "
       "clock format, device name, developer options, the unknown "
       "one too); the comment stays", cfg == "# my settings\n")
    ck("reset: the per-game choices are gone, the unknown line and the "
       "comment stay",
       log("r2.games") == "# frontend choices\nfuture\t*\tfuturekey\t1\n")
    ck("reset: the display and power settings go back by request: 153, "
       "1 min, never; standby off, off 2 h after standby, warning at 15 %",
       log("r2.req") == "brightness=153\ndim_after_s=60\noff_after_s=0\n"
       "use_standby=0\noff_after_standby_s=7200\nlow_warn_pct=15\n")
    ck("reset: games and saves are still there",
       "mario.smc" in (log("r2.roms") or "") and
       "sonic.smc" in (log("r2.roms") or ""))
    a = load("R-3-after")
    ck("reset: everything is live at once: light theme again, toast "
       "'Settings reset'", frac(a, LIGHT["bg"]) > 0.3 and
       near(region(a, 128, 391, 512, 434), LIGHT["surface"], 8) > 1500)
    ck("reset: Developer options gone from System (no row)",
       diff(region(a, 0, 70, 640, 400),
            region(load("L-system"), 0, 70, 640, 400)) > 100)

    # ============================================================ F
    for T, th in (("L", LIGHT), ("D", DARK)):
        top = load("F-%s-top" % T)
        sl = load("F-%s-slots" % T)
        ck("in-game menu (%s): a menu over the dimmed game, the selected "
           "row in the theme's accent fill" % T,
           near(region(top, 0, 40, 300, 300), th["fill"], 3) > 3000)
        ck("in-game menu (%s): the slots page is drawn" % T,
           diff(top, sl) > 3000)
    lt, dt = load("F-L-top"), load("F-D-top")
    ck("in-game menu: the dark theme's panel is darker than the light "
       "one's", sum(region(dt, 10, 300, 290, 440)) <
       sum(region(lt, 10, 300, 290, 440)) - 100000)
    ck("in-game menu: the dark theme's selected row is the lighter "
       "violet fill", near(region(dt, 0, 40, 300, 300), DARK["fill"], 3)
       > 3000 and near(region(dt, 0, 40, 300, 300), LIGHT["fill"], 3) < 50)
    ck("with the raw pad grabbed: active=1 and the pending brightness in "
       "one request", log("fn_raw.req") in ("active=1\nbrightness=164\n",))
    ck("with x7-padd (no raw grab): no active line, the brightness as "
       "asked", log("fn_pad.req") == "brightness=164\n")
    ck("active=1 again once a second has passed (the first was taken)",
       log("fn_raw2.req") == "active=1\n")
    ck("active=1 at most once a second (taken, then keys within the "
       "second: no new request)", (log("fn_raw3.req") or "").strip() ==
       "none")

    # ============================================== round 3: the mirror
    def dark_page(img):
        return frac(img, DARK["bg"]) > 0.1 and white_frac(img) < 0.08

    def light_page(img):
        return frac(img, LIGHT["bg"]) > 0.3

    def dark_dialog(img):
        # an Android dialog (dialog.c) over the dark page: the scrim, and
        # the dark panel for the card
        return (px_at(img, 90, 240) == q565(0x1C, 0x1C, 0x22) and
                white_frac(img) < 0.08)

    h0 = load("H-0-loading-dark")
    ck("theme copy dark: the loading screen is dark (with its line)",
       frac(h0, DARK["bg"]) > 0.95 and white_frac(h0) < 0.01 and
       near(region(h0, 200, 225, 440, 255), DARK["ink2"], 24) > 50)
    ck("theme copy dark: the X7DATA question is dark",
       dark_dialog(load("H-1-repair-dark")) and
       diff(load("H-1-repair-dark"), h0) > 5000)
    ck("... X7DATA says light (no theme line): light once it is read",
       light_page(load("H-2-x7data-light")))
    ck("... and the copy is rewritten: 'light' (%r)" % log("h1.theme"),
       log("h1.theme") == "light\n")
    ck("... no temporary file left beside it (%r)" % log("h1.ls"),
       (log("h1.ls") or "").split() == ["theme"])
    ck("copy and X7DATA both dark: dark from the first frame to the end",
       dark_page(load("H-3-loading-dark2")) and
       dark_dialog(load("H-4-repair-dark2")) and
       dark_page(load("H-5-x7data-dark")))
    ck("... the copy is not written again (mtime still 2001: %s)" %
       (log("h2.mtime") or "").strip(),
       int((log("h2.mtime") or "0").strip() or 0) < 1000000000)
    ck("garbage in the copy ('Dark mode'): light, the file left alone",
       light_page(load("H-6-loading-garbage-light")) and
       frac(load("H-6-loading-garbage-light"), LIGHT["bg"]) > 0.95 and
       log("h3.theme") == "Dark mode\n")
    ck("no copy, X7DATA dark: light loading screen, then dark, and the "
       "copy is made (%r)" % log("h4.theme"),
       light_page(load("H-7-loading-nocopy-light")) and
       dark_page(load("H-8-x7data-dark")) and
       log("h4.theme") == "dark\n")
    ck("the Display page's choice goes to the copy (k1 ends dark: %r)"
       % log("k1.theme"), log("k1.theme") == "dark\n")
    ck("the theme of X7DATA goes to the copy at the start (k2: %r)"
       % log("k2.theme"), log("k2.theme") == "dark\n")
    ck("the reset puts the copy back to light (%r)" % log("r2.theme"),
       log("r2.theme") == "light\n")

    # ===================================== round 3: the slider follows
    def fw(name):
        return fill_w(load(name))

    ck("asked 80 %% from the page: the slider at 80 %% (%d px)" %
       fw("B-15-asked-80"), 455 < fw("B-15-asked-80") < 495)
    ck("taken by x7-hwmon, then FN+VOL to 40 %%: the slider follows "
       "(%d px)" % fw("B-16-fn-vol-40-after-own-ask"),
       235 < fw("B-16-fn-vol-40-after-own-ask") < 270)
    ck("... and Right from there is 45 %% (%d px), asked as 120 (%r)" %
       (fw("B-17-right-45"), log("b8.req")),
       263 < fw("B-17-right-45") < 298 and log("b8.req") ==
       "brightness=120\n")
    ck("the same after Reset all settings: FN+VOL to 40 %% shows (%d px)"
       % fw("B-18-fn-vol-40-after-reset"),
       235 < fw("B-18-fn-vol-40-after-reset") < 270)

    # ======================================== round 3: the time pickers
    def sets_of(tag):
        return re.findall(r"x7fe: clock set (.*)", log(tag + ".err") or "")

    def picks_of(tag):
        return re.findall(r"x7fe: pick (.*)", log(tag + ".err") or "")

    p2 = picks_of("c2")
    ck("12-hour clock: the time picker has hour, minute and AM/PM, from "
       "10:11 AM to 03:00 PM (%s ... %s)" %
       ([x for x in p2 if x.startswith("time")][:1], p2[-1:]),
       "time 10:11 AM" in p2 and p2[-1] == "time 03:00 PM")
    a12, a24 = load("C-7-time-picker-12h"), load("C-17-time-picker-24h")
    ck("12-hour: three fields (the third, AM/PM, at the right); 24-hour: "
       "two", near(region(a12, 470, 140, 524, 310), LIGHT["bg"], 2) <
       54 * 170 - 500 and
       near(region(a24, 470, 140, 524, 310), LIGHT["bg"], 2) == 54 * 170)
    p6, s6 = picks_of("c6"), sets_of("c6")
    ck("24-hour clock: hour and minute, 10:11 -> 15:00 (%s, %s)" %
       (p6[:1], s6), p6[:1] == ["time 10:11"] and
       s6 == ["2026-03-04 15:00:00"])
    p7, s7 = picks_of("c7"), sets_of("c7")
    ck("12-hour: 12 AM is 00:11, 12 PM is 12:11 (%s)" % (s7,),
       "time 12:11 AM" in p7 and "time 12:11 PM" in p7 and
       s7 == ["2026-03-04 00:11:00", "2026-03-04 12:11:00"])
    p8, s8 = picks_of("c8"), sets_of("c8")
    ck("clock never set: A on Time opens the date (2025-01-01) first, "
       "then the time on the same page (%s, %s)" % (p8, s8),
       p8[:1] == ["date 2025-01-01"] and "time 12:00 AM" in p8 and
       p8[-1] == "time 01:00 AM" and len(s8) == 2 and
       re.match(r"^2025-01-01 00:00:\d\d$", s8[0]) is not None and
       s8[1] == "2025-01-01 01:00:00")
    ck("... the breadcrumb says Time in both steps (unchanged)",
       diff(region(load("C-20-unset-time-opens-date"), 0, 44, 640, 70),
            region(load("C-21-then-the-time"), 0, 44, 640, 70)) == 0)
    ck("... the title and the step counter change from step 1 to step 2",
       diff(region(load("C-20-unset-time-opens-date"), 0, 76, 640, 110),
            region(load("C-21-then-the-time"), 0, 76, 640, 110)) > 20)
    p9 = picks_of("c9")
    ck("years 2025 to 2037, wrapping both ways (%s)" % (p9,),
       p9 == ["date 2026-03-04", "date 2025-03-04", "date 2037-03-04",
              "date 2025-03-04"] and not sets_of("c9"))

    # ==================================== round 3: the frame time corner
    def reports(tag):
        out = {}
        for l in (log(tag + ".err") or "").splitlines():
            m = re.match(r"x7fe: t=(\d+) s: (\d+) frames, (\d+) redrawn,"
                         r".* (\d+) full$", l)
            if m:
                out[int(m.group(1))] = (int(m.group(2)), int(m.group(3)),
                                        int(m.group(4)))
        return out

    rp = reports("d3")
    home = [rp.get(t) for t in (2, 3, 4)]
    page = [rp.get(t) for t in (7, 8)]
    ck("frame time on Home: no whole frame in the seconds it updates "
       "(frames, redrawn, full: %s)" % (home,),
       all(x and x[2] == 0 for x in home))
    ck("frame time on the Settings list: one small redraw a second, no "
       "whole frame (%s)" % (page,),
       all(x and x[2] == 0 and 1 <= x[1] <= 3 for x in page))
    BOX = (570, 36, 640, 50)

    def masked(img):
        b = bytearray(img)
        for y in range(BOX[1], BOX[3]):
            i = (y * 640 + BOX[0]) * 3
            b[i:i + (BOX[2] - BOX[0]) * 3] = bytes((BOX[2] - BOX[0]) * 3)
        return bytes(b)

    for n in ("V-4-home-readout", "V-5-page-readout"):
        a, f = load(n), load(n + "-full")
        ck("%s: the readout is up" % n,
           near(region(a, *BOX), LIGHT["bg"], 2) < 70 * 14 - 30)
        ck("%s: the same picture as with every frame drawn whole (the "
           "digits aside: %d px differ)" % (n, diff(masked(a), masked(f))),
           masked(a) == masked(f))

    # =========================================================== CU
    def hue_count(img, kind, box=(200, 60, 440, 350)):
        """the centred cartridge's red (automatic, from the red label)
        or blue (Mario's own choice) pixels"""
        n = 0
        for y in range(box[1], box[3], 2):
            for x in range(box[0], box[2], 2):
                r, g, b = px_at(img, x, y)
                if kind == "red" and r > g + 60 and r > b + 60:
                    n += 1
                elif kind == "blue" and b > r + 50 and b > g + 20:
                    n += 1
        return n

    # the red label shows on every cartridge (about 2900 px); a red shell
    # (the automatic colour) makes it over 8000
    RED_SHELL, RED_LABEL = 8000, 5000

    def has(text, line):
        return line in (text or "").splitlines()

    for m in ("all", "off", "peron", "peroff"):
        ma, so = load("CU-mode-%s-mario" % m), load("CU-mode-%s-sonic" % m)
        on = m in ("all", "peron")
        ck("mode %s: Mario keeps his own colour, blue (%d blue, %d red px)"
           % (m, hue_count(ma, "blue"), hue_count(ma, "red")),
           hue_count(ma, "blue") > 3000 and
           hue_count(ma, "red") < RED_LABEL)
        ck("mode %s: Sonic (no colour of his own) is %s (%d red px)" %
           (m, "red, from his picture" if on else "the original",
            hue_count(so, "red")),
           hue_count(so, "red") > RED_SHELL if on else
           hue_count(so, "red") < RED_LABEL)
    ck("the old file (auto_colors=on, no mode) reads as All systems: the "
       "same pictures as Per system with SNES on",
       hue_count(load("CU-mode-all-sonic"), "red") > RED_SHELL)
    g = log("cu_live.games") or ""
    ck("the mode chosen on the page (All systems) is saved (%r)" % g,
       has(g, "*\t*\tauto_colors\ton") and g.count("auto_colors") == 1)
    ck("... and the carousel follows at once: Sonic red (%d -> %d px), "
       "Mario still blue (%d)" % (hue_count(load("CU-live-sonic-before"),
                                            "red"),
                                  hue_count(load("CU-live-sonic-after"),
                                            "red"),
                                  hue_count(load("CU-live-mario-after"),
                                            "blue")),
       hue_count(load("CU-live-sonic-before"), "red") < RED_LABEL and
       hue_count(load("CU-live-sonic-after"), "red") > RED_SHELL and
       hue_count(load("CU-live-mario-after"), "blue") > 3000)
    ck("the page: the choice says Per system (the default), then All "
       "systems",
       diff(load("CU-L-page-off"), load("CU-L-page-all")) > 100)
    for T, th in (("L", LIGHT), ("D", DARK)):
        pg = load("CU-%s-page" % T)
        ck("Customization %s: the page in its theme, with the Systems row "
           "(Per system)" % T, (frac(pg, th["bg"]) > 0.3) and
           diff(pg, load("CU-%s-systems" % T)) > 3000)
        ck("Customization %s: the systems list switches one on" % T,
           diff(load("CU-%s-systems" % T),
                load("CU-%s-systems-first-on" % T)) > 100 and
           has(log("cu_sys%s.games" % T), "snes\t*\tauto_colors\ton"))
        rc = load("CU-%s-reset-confirm" % T)
        dl = re.findall(r"x7fe: dialog (.*)", log("cu_sys%s.err" % T) or "")
        ck("Customization %s: the reset asks first, Cancel picked (a "
           "dialog on its negative button: %s)" % (T, dl[:1]),
           len(dl) > 0 and dl[0].startswith("title=[Reset cartridge "
                                            "colors?] rows=0 buttons=[CANCEL]")
           and " focus=0 " in dl[0] and
           px_at(rc, 90, 240) == (th["bg"] if T == "L" else
                                  q565(0x1C, 0x1C, 0x22)))
        sl = load("CU-%s-settings-list" % T)
        ck("Settings list %s: Customization with its icon between Display "
           "and Security" % T,
           near(region(sl, 0, 50, 640, 450), th["accent"], 40) > 50)
    # the categories: each a row that opens its page (nav.c's trace lists
    # a page's rows as it opens), the breadcrumb one step longer
    for v in ("L", "D", "de"):
        e = log("cux_%s.err" % v) or ""
        pages = re.findall(r"x7fe: page ([^:]+):(.*)", e)
        rows = dict((n, r.strip()) for n, r in pages)
        cats = load("CU-%s-cats" % v)
        ck("Customization %s: four categories (%s)" % (v, rows.get("Customization")),
           len(re.findall(r"\[[^]]+\]", rows.get("Customization", ""))) == 4)
        ck("Customization %s: Games View has the two views (%s)"
           % (v, rows.get("Games View")),
           len(re.findall(r"\[[^]]+\]", rows.get("Games View", ""))) == 2)
        ck("Customization %s: Cartridge Colors has the mode, Systems "
           "(Per system) and the reset (%s)" % (v, rows.get("Cartridge Colors")),
           len(re.findall(r"\[[^]]+\]", rows.get("Cartridge Colors", ""))) == 3)
        ck("Customization %s: Hide Games has the two switches (%s)"
           % (v, rows.get("Hide Games")),
           len(re.findall(r"\[[^]]+\]", rows.get("Hide Games", ""))) == 2)
        ck("Customization %s: each page's breadcrumb its own" % v,
           all(cats is not None and load("CU-%s-cat-%s" % (v, c)) is not None
               and diff(region(cats, 0, 44, 640, 68),
                        region(load("CU-%s-cat-%s" % (v, c)), 0, 44, 640, 68)) > 20
               for c in ("view", "colors", "hide")))
        ck("Customization %s: back from a category, the focus stays on it" % v,
           load("CU-%s-cats-back" % v) is not None and
           diff(cats, load("CU-%s-cats-back" % v)) > 1000)
        ck("Customization %s: every glyph found" % v,
           not re.search(r"x7fe: snapshot CU-\S+ missing=[1-9]", e))
        # Games View and Cartridge Colors: the preview fills the room
        # under the rows, margin to margin, down to the hints (a view
        # card's name ends a little above the room's foot)
        rm = fillcheck.rooms(e)
        bg = (DARK if v == "D" else LIGHT)["bg"]
        for c, page, foot in (("view", "Games View", 12),
                              ("colors", "Cartridge Colors", 1)):
            name = "CU-%s-cat-%s" % (v, c)
            good, what = (fillcheck.check(load(name), bg, rm[name], foot=foot)
                          if name in rm else (False, "no room traced"))
            ck("Customization %s: %s's preview fills the free area (%s)"
               % (v, page, what), good)
    before = log("cu.games.before") or ""
    ck("reset cartridge colors, Cancel: the file is as it was",
       log("cu_cancel.games") == before)
    after = log("cu_reset.games") or ""
    ck("reset cartridge colors: only the games' color lines are gone "
       "(%r)" % after,
       after == "".join(l for l in before.splitlines(True)
                        if "\tcolor\t" not in l))
    ck("... the toast says so, and Mario follows the setting at once (blue "
       "%d -> red %d px)" % (hue_count(load("CU-reset-mario-before"),
                                       "blue"),
                              hue_count(load("CU-reset-mario-after"),
                                        "red")),
       hue_count(load("CU-reset-mario-before"), "blue") > 3000 and
       hue_count(load("CU-reset-mario-after"), "red") > RED_SHELL and
       near(region(load("CU-L-reset-toast"), 128, 391, 512, 434),
            LIGHT["surface"], 8) > 1500)
    ga, go, gp = (log("cut_%s.games" % m) or "" for m in
                  ("all", "off", "peron"))
    ck("Home's switch, All -> SNES off: Per system, every other system on "
       "(%r)" % ga, has(ga, "*\t*\tauto_colors\tsystem") and
       "snes\t*\tauto_colors" not in ga and
       has(ga, "psx\t*\tauto_colors\ton") and
       has(ga, "fbneo\t*\tauto_colors\ton"))
    ck("Home's switch, Off -> SNES on: Per system, only SNES (%r)" % go,
       has(go, "*\t*\tauto_colors\tsystem") and
       has(go, "snes\t*\tauto_colors\ton") and
       go.count("auto_colors") == 2)
    ck("Home's switch, Per system: SNES's own switch only (%r)" % gp,
       has(gp, "*\t*\tauto_colors\tsystem") and
       "snes\t*\tauto_colors" not in gp and
       has(gp, "psx\t*\tauto_colors\ton"))
    ck("Home's switch: its row names the system and changes On/Off",
       diff(load("CU-auto-row-all"), load("CU-auto-row-all-after")) > 30)
    gd = log("cut_def.games") or ""
    ck("Home's switch from the default: the default written out, SNES on "
       "too (%r)" % gd, has(gd, "*\t*\tauto_colors\tsystem") and
       all(has(gd, "%s\t*\tauto_colors\ton" % f)
           for f in ("gb", "gbc", "gba", "snes")))

    # =========================================================== CO
    def auto_of(tag):
        return dict((f, (int(on), int(mode), int(df))) for f, on, mode, df in
                    re.findall(r"colors auto (\S+)=(\d) mode=(\d) "
                               r"default=(\d)", log(tag + ".err") or ""))

    a = auto_of("co_def")
    ck("CO: nothing stored: Per system, gb, gbc and gba coloured, SNES not "
       "(%s)" % a, all(a.get(f) == (1, 2, 1) for f in ("gb", "gbc", "gba"))
       and a.get("snes") == (0, 2, 1))
    ck("CO: the page shows Per system with the Systems row",
       diff(load("CO-page"), load("CO-systems")) > 3000)
    a = auto_of("co_per")
    ck("CO: an explicit Per system keeps its own switches: SNES on, the "
       "Game Boys off (%s)" % a, a.get("snes") == (1, 2, 0) and
       all(a.get(f) == (0, 2, 0) for f in ("gb", "gbc", "gba")))
    ck("CO: an old auto_colors=on still reads as All systems; an explicit "
       "Off stays Off",
       "colors mode=1 stored=on" in (log("co_all.err") or "") and
       "colors mode=0 stored=off" in (log("co_off.err") or ""))
    ck("CO: Per system is the mode when nothing is stored",
       "colors mode=2 stored=-" in (log("co_def.err") or ""))
    a = auto_of("co_reset2")
    ck("CO: Reset all settings: the keys gone, the default again (%s; %r)"
       % (a, log("co_reset.games")),
       "auto_colors" not in (log("co_reset.games") or "x") and
       a.get("gba") == (1, 2, 1) and a.get("snes") == (0, 2, 1))
    ck("Reset all settings clears the per-system switches too",
       "auto_colors" not in (log("r2.games") or "x"))

    # =========================================================== MM
    ck("Mild: the consoles still float (%d px change on idle Home)" %
       diff(region(load("MM-float-1"), 0, 60, 640, 400),
            region(load("MM-float-2"), 0, 60, 640, 400)),
       diff(region(load("MM-float-1"), 0, 60, 640, 400),
            region(load("MM-float-2"), 0, 60, 640, 400)) > 500)
    slides = [len([1 for _, a, b in states("mm_moves%d" % lv) if b == 8])
              for lv in (0, 1)]
    ck("moves (Off, Mild): %s; with Mild the two tab slides only, no "
       "page push or pop" % (slides,), slides == [6, 4])
    for n in ("push", "pop"):
        a1, a2 = load("MM-1-%s-first" % n), load("MM-1-%s-rest" % n)
        o1, o2 = load("MM-0-%s-first" % n), load("MM-0-%s-rest" % n)
        ck("Mild: the page %s is there in its first frame (Off: still "
           "moving, %d px)" % (n, diff(region(o1, 0, 50, 640, 480),
                                       region(o2, 0, 50, 640, 480))),
           region(a1, 0, 50, 640, 480) == region(a2, 0, 50, 640, 480) and
           diff(region(o1, 0, 50, 640, 480),
                region(o2, 0, 50, 640, 480)) > 3000)
    ck("Mild: the tab slide has its middle frame",
       diff(load("MM-1-tab-mid"), load("MM-0-tab-mid")) < 2000 and
       right_edge(load("MM-1-tab-mid")) < 640)
    go1 = durations("mm_moves1", 1)
    ck("Mild: a system opens at once (%s)" % (go1,), go1 and go1[0] <= 60)
    rows = [region(load("MM-row-%s" % n), 0, 50, 380, 450)
            for n in ("off", "mild", "max")]
    ck("the Reduce motion row says what each level does (three different "
       "subtitles)", rows[0] != rows[1] and rows[1] != rows[2] and
       rows[0] != rows[2])

    # =========================================================== GI
    def stars_of(img, th):
        """the five stars under the name: 'F' full, 'H' half, 'E' empty"""
        acc, ink3 = th["accent"], th["ink3"]
        xs = [x for y in range(397, 412) for x in range(60, 580)
              if px_at(img, x, y) in (acc, ink3)]
        if not xs:
            return ""
        # the leftmost exact pixel is two in from the star's box (its tip
        # is anti-aliased); the half star splits at 6 of its 13 px
        x0, out = min(xs) - 2, ""
        for i in range(5):
            bx, cy = x0 + i * 16, 405
            l, r = px_at(img, bx + 4, cy), px_at(img, bx + 7, cy)
            out += ("F" if l == acc and r == acc else
                    "H" if l == acc and r == ink3 else
                    "E" if l == ink3 and r == ink3 else "?")
        return out

    def ink_rows(img, col, y0, y1, tol=40):
        return [y for y in range(y0, y1)
                if near(region(img, 60, y, 580, y + 1), col, tol) > 0]

    for T, th in (("L", LIGHT), ("D", DARK)):
        mario, sonic = load("GI-%s-mario-line" % T), load("GI-%s-sonic-line" % T)
        zelda = load("GI-%s-zelda-noline" % T)
        ck("GI %s: Mario 0.55 = 3 stars (%s), then the year and the genre"
           % (T, stars_of(mario, th)), stars_of(mario, th) == "FFFEE" and
           near(region(mario, 60, 395, 580, 413), th["ink2"], 30) > 100)
        ck("GI %s: Sonic 0.65 = 3.5 stars (%s)" % (T, stars_of(sonic, th)),
           stars_of(sonic, th) == "FFFHE")
        ck("GI %s: Zelda has no metadata: no line at all" % T,
           near(region(zelda, 0, 395, 640, 415), th["bg"], 2) == 640 * 20)
        nm, nz = (ink_rows(mario, th["ink"], 360, 394),
                  ink_rows(zelda, th["ink"], 360, 394))
        ck("GI %s: the name stays where it is with or without the line "
           "(rows %s..%s and %s..%s)" % (T, nm[:1], nm[-1:], nz[:1],
                                         nz[-1:]),
           nm and nz and nm[0] == nz[0])
        ck("GI %s: the line stays clear of the hints (nothing of it below "
           "y 415)" % T, region(mario, 0, 415, 640, 448) ==
           region(zelda, 0, 415, 640, 448))
        op = load("GI-%s-options" % T)
        ck("GI %s: Options: 'Game info' is the first row, picked" % T,
           near(region(op, 100, 0, 540, 480), th["sel"], 3) > 5000)
        top, scr = load("GI-%s-info-top" % T), load("GI-%s-info-scrolled" % T)
        end = load("GI-%s-info-end" % T)
        ck("GI %s: the info page in its theme, the title and the "
           "description up" % T,
           (frac(top, th["bg"]) > 0.6) and
           near(region(top, 30, 88, 610, 446), th["ink"], 40) > 2000 and
           near(region(top, 30, 52, 200, 80), th["accent"], 40) > 30)
        ck("GI %s: Down scrolls the description, R2 to the rows at the "
           "end (Rating with its stars)" % T,
           diff(top, scr) > 2000 and diff(scr, end) > 2000 and
           near(region(end, 300, 88, 610, 446), th["accent"], 3) > 40)
        ck("GI %s: B goes back to the Options panel" % T,
           diff(load("GI-%s-back-options" % T), op) < 300)
        so = load("GI-%s-info-sonic" % T)
        ck("GI %s: no description: 'No description' (greyed), the rows "
           "that exist (Rating, Released)" % T,
           near(region(so, 30, 110, 610, 150), th["ink3"], 30) > 50 and
           near(region(so, 300, 140, 610, 446), th["accent"], 3) > 40)
        zi = load("GI-%s-info-zelda" % T)
        ck("GI %s: nothing known: the title and 'No description' only" % T,
           near(region(zi, 300, 150, 610, 446), th["accent"], 3) == 0)

    # =========================================================== OV
    def fill_top(img, th):
        for y in range(150, 330):
            if px_at(img, 586, y) == th["fill"]:
                return y
        return None

    def pill_px(img, th):
        return sum(1 for y in range(150, 330) for x in range(580, 624)
                   if px_at(img, x, y) in (th["surface"], th["fill"]))

    for T, th in (("L", LIGHT), ("D", DARK)):
        for pg in ("home", "page"):
            n = "OV-%s-%s-" % (T, pg)
            ld = lambda s: load(n + s)
            ck("%s: no pill before a step (the file left from before is "
               "not a step)" % n[:-1], pill_px(ld("none"), th) < 60)
            t40, t80 = fill_top(ld("vol-40"), th), fill_top(ld("vol-80-update"),
                                                            th)
            ck("%s: the pill at the right edge, the level from the bottom "
               "(40 %%: top %s, expected 258)" % (n[:-1], t40),
               t40 is not None and abs(t40 - 258) <= 3 and
               pill_px(ld("vol-40"), th) > 5000)
            ck("%s: a step while it is up: the new level at once, no fade "
               "(80 %%: top %s, expected 186)" % (n[:-1], t80),
               t80 is not None and abs(t80 - 186) <= 3 and
               px_at(ld("vol-80-update"), 586, 175) == th["surface"])
            p = px_at(ld("fadein-mid"), 586, 220)
            ck("%s: fades in (%s between %s and %s)" % (n[:-1], p,
                                                         px_at(ld("none"),
                                                               586, 220),
                                                         th["surface"]),
               p != px_at(ld("none"), 586, 220) and p != th["surface"])
            p = px_at(ld("fadeout-mid"), 586, 220)
            ck("%s: fades out after 1.5 s (%s)" % (n[:-1], p),
               p != px_at(ld("gone"), 586, 220) and p != th["fill"])
            ck("%s: gone, nothing left of it" % n[:-1],
               pill_px(ld("gone"), th) < 60 and pill_px(ld("after"), th) < 60)
            t60 = fill_top(ld("bright-60"), th)
            ck("%s: brightness 60 %% (top %s, expected 222) with the sun; "
               "the speaker crossed out at 0 %%, three waves at 100 %%"
               % (n[:-1], t60),
               t60 is not None and abs(t60 - 222) <= 3 and
               region(ld("bright-60"), 590, 294, 614, 318) !=
               region(ld("vol-40"), 590, 294, 614, 318) and
               region(ld("mute"), 590, 294, 614, 318) !=
               region(ld("vol-100"), 590, 294, 614, 318))
            ck("%s: the same seq written again shows nothing" % n[:-1],
               pill_px(ld("same-seq"), th) < 60)
            for s in ("none", "fadein-mid", "vol-40", "vol-80-update",
                      "fadeout-mid", "gone", "bright-60", "mute", "vol-100",
                      "after"):
                a, f = ld(s), load("OV-%s-%s-fd-%s" % (T, pg, s))
                ck("%s%s: the same as with every frame drawn whole (%d px)"
                   % (n, s, diff(a, f)), a == f)
    ck("no file at the start: the first step shows",
       pill_px(load("OV-first-file"), LIGHT) > 5000)

    # =========================================================== BT
    def head(img):
        return region(img, 440, 8, 640, 38)

    green = q565(0x3A, 0xA6, 0x52)
    s86 = load("BT-sysfs-86-charging")
    ck("battery: x7-hwmon's percent (63) in the header, not the kernel's "
       "(86)", head(load("BT-state-63")) != head(s86))
    ck("battery: the same percent and charging from the file look the "
       "same as from sysfs", head(load("BT-state-86-charging")) == head(s86))
    ck("battery: percent=-1 (just after boot): the kernel's capacity",
       head(load("BT-state-none-yet")) == head(s86))
    ck("battery: a file that comes later is used (55)",
       head(load("BT-state-55-later")) != head(s86) and
       head(load("BT-state-55-later")) != head(load("BT-state-63")))
    ck("battery: charging=0 from the file: the icon is not green (the "
       "charger is in by sysfs)",
       near(region(s86, 596, 14, 634, 36), green, 8) > 10 and
       near(region(load("BT-state-63"), 596, 14, 634, 36), green, 8) == 0)
    ck("battery: About shows the file's percent too",
       diff(region(load("BT-about-sysfs"), 0, 88, 640, 446),
            region(load("BT-about-state-63"), 0, 88, 640, 446)) > 20)

    # =========================================================== AP
    def order_of(tag):
        return re.findall(r"x7fe: apps \((\w+)\): (.*)", log(tag + ".err")
                          or "")

    ords = order_of("apL")
    ck("apps: the .app files read: Order first, then the name; a file "
       "with no Exec is left out; Order=abc counts as none (%s)" %
       (ords[:1],), ords[:1] and ords[0] == (
           "order", "RetroArch|PCSX4All|Music|Calculator|Clock|Files|"
           "Weather|Alpha Notes|Into The Breach Extended Edition Deluxe"))
    ck("apps: Y sorts by name, and the choice is saved (%s)" % (ords[-1:],),
       ords and ords[-1] == (
           "alpha", "Alpha Notes|Calculator|Clock|Files|Into The Breach "
           "Extended Edition Deluxe|Music|PCSX4All|RetroArch|Weather") and
       "apps_sort=alpha" in (log("apL.cfg") or ""))
    for T, th in (("L", LIGHT), ("D", DARK)):
        g = load("AP-%s-grid" % T)
        ck("apps %s: the title row: the drawer mark and the sort in the "
           "accent, 'Applications', a divider under it" % T,
           near(region(g, 20, 64, 46, 90), th["accent"], 8) > 100 and
           near(region(g, 470, 60, 622, 92), th["accent"], 30) > 60 and
           near(region(g, 52, 60, 200, 92), th["ink"], 40) > 60 and
           near(region(g, 30, 96, 610, 97), th["surface"], 2) > 500)
        ck("apps %s: four tiles to a row, each a rounded square" % T,
           all(px_at(g, cx, 146) == th["surface"] for cx in
               (95 - 28, 245 - 28, 395 - 28, 545 - 28)))
        ck("apps %s: the focused tile on the selection colour, its name "
           "in the accent" % T,
           px_at(g, 95 - 64, 200) == th["sel"] and
           px_at(g, 245 - 64, 200) == th["bg"] and
           near(region(g, 30, 188, 160, 212), th["accent"], 40) > 30)
        ck("apps %s: RetroArch's and PCSX4All's own icons, a letter for "
           "an app without one (Music)" % T,
           near(region(g, 70, 120, 120, 172), th["accent"], 8) > 150 and
           near(region(g, 220, 120, 270, 172), th["accent"], 8) > 150 and
           diff(region(g, 370, 120, 420, 172),
                region(g, 70, 120, 120, 172)) > 300)
        ck("apps %s: Down scrolls the grid to the last row, Up back" % T,
           diff(load("AP-%s-scrolled" % T), g) > 3000 and
           region(load("AP-%s-top-again" % T), 0, 100, 640, 446) ==
           region(g, 0, 100, 640, 446))
        op = load("AP-%s-options" % T)
        ck("apps %s: X: the options, Open, App Info and Reset RetroArch "
           "settings" % T,
           near(region(op, 90, 150, 550, 330), th["sel"], 3) > 3000 and
           diff(op, load("AP-%s-options-pcsx4all" % T)) > 500)
        cf = load("AP-%s-confirm" % T)
        ck("apps %s: the reset asks first, Cancel picked" % T,
           diff(cf, op) > 3000)
    args = (log("aplaunch.args") or "").strip()
    ck("apps: A starts it through x7-launch with the .app's arguments "
       "(%r), X7_EXTERNAL_MENU=1 (%r)" % (args, (log("aplaunch.env") or
                                               "").strip()),
       args == "/usr/bin/x7-launch --app pcsx4all" and
       (log("aplaunch.env") or "").strip() == "1")
    ck("apps: back on the Apps tab with the focus where it was, and "
       "/run/x7-emu.app is gone (%s)" % (log("aplaunch.appfile") or
                                         "").strip(),
       region(load("AP-after-launch"), 0, 100, 640, 446) ==
       region(load("AP-before-launch"), 0, 100, 640, 446) and
       (log("aplaunch.appfile") or "").strip() == "gone")
    ra = (log("apreset.args") or "").strip()
    ck("apps: Reset RetroArch settings runs x7-launch --reset-config "
       "retroarch (%r), the toast says it" % ra,
       ra == "x7-launch --reset-config retroarch" and
       near(region(load("AP-L-reset-toast"), 128, 391, 512, 434),
            LIGHT["surface"], 8) > 1500)
    ck("apps: x7-launch says an emulator runs (4): another message",
       diff(region(load("AP-L-reset-refused"), 60, 380, 580, 440),
            region(load("AP-L-reset-toast"), 60, 380, 580, 440)) > 100)
    ck("apps: Cancel runs nothing",
       (log("apcancel.ran") or "").strip() == "not")
    def app_options(tag):
        for l in (log(tag + ".err") or "").splitlines():
            if l.startswith("x7fe: app options "):
                return l
        return None
    ao_u, ao_b = app_options("apuninst"), app_options("apbuiltin")
    uapps = re.findall(r"x7fe: apps \(order\):(.*)",
                       log("apuninst.err") or "")
    ck("apps: the options Uninstall removes a card app, its data "
       "and its perms in the same run; a built-in has no row (%s/%s)"
       % (ao_u, ao_b),
       bool(ao_u) and ao_u.endswith("[Open] [App Info] [Uninstall]") and
       bool(ao_b) and
       ao_b.endswith("[Open] [App Info] [Reset RetroArch settings]") and
       "[Uninstall]" not in ao_b and
       "x7fe: apps uninstall hello data=1 ok=1" in
       (log("apuninst.err") or "") and
       all((log("apuninst." + n) or "").strip() == "gone"
           for n in ("app", "perms", "data")) and
       bool(uapps) and "Hello" not in uapps[-1])
    fm, ft = load("AP-fn-app-menu"), load("F-L-top")
    ck("apps: the in-game menu while an app runs: Continue and Exit App "
       "only (the rows below the second are empty)",
       diff(region(fm, 0, 24 + 2 * 48, 300, 400),
            region(ft, 0, 24 + 2 * 48, 300, 400)) > 1000 and
       diff(load("AP-fn-app-exit"), fm) > 500)

    # =========================================================== AP2
    ap2_ords = order_of("ap2order")
    ck("apps: card apps appear after the built-ins, sorted Order then name "
       "(%s)" % (ap2_ords[:1],),
       ap2_ords[:1] and ap2_ords[0] == (
           "order", "RetroArch|PCSX4All|Music|Calculator|Clock|Files|"
           "Weather|Alpha Notes|Bad Icon|Color App|Game Night|Hello|"
           "Into The Breach Extended Edition Deluxe"))
    ap2_err = log("ap2order.err") or ""
    refused = [i for i in ("badid", "bighuge", "linkconf", "trav", "ctlkey")
               if "x7-frontend: %s: " % i not in ap2_err]
    ck("apps: each malicious folder is skipped with its own stderr line "
       "(%s)" % (refused,), not refused)
    ck("apps: Y sorts by name across the card apps too (%s)" %
       (ap2_ords[-1:],),
       ap2_ords[-1:] and ap2_ords[-1] == (
           "alpha", "Alpha Notes|Bad Icon|Calculator|Clock|Color App|"
           "Files|Game Night|Hello|Into The Breach Extended Edition "
           "Deluxe|Music|PCSX4All|RetroArch|Weather"))
    # the grid: built-ins 0/1, then Alpha Notes, then the card apps at
    # visible positions 8..11 (Bad Icon, Color App, Game Night, Hello)
    g2 = load("AP2-order-grid")
    def tile(cx):
        return region(g2, cx - 24, 378, cx + 24, 424)
    ck("apps: a good .x7i draws its mask, a damaged one falls back to the "
       "first letter, a .x7c draws its own colour",
       near(tile(545), LIGHT["accent"], 8) > 1000 and
       near(tile(245), q565(255, 0, 0), 8) > 1000 and
       20 < near(tile(95), LIGHT["accent"], 8) < 400 and
       diff(tile(95), tile(545)) > 1000)
    ck("apps: the ROOT chip stands in for the mask on a Root=ask app",
       near(region(g2, 361, 351, 403, 369), LIGHT["fill"], 8) > 50)
    ap2_lang = order_of("ap2lang")
    ck("apps: Name.<lang> is what the scan and the tile use (%s)" %
       (ap2_lang[:1],),
       ap2_lang[:1] and "Olá" in ap2_lang[0][1] and
       "Hello" not in ap2_lang[0][1] and
       diff(region(g2, 490, 448, 600, 472),
            region(load("AP2-lang"), 490, 448, 600, 472)) > 200)
    args2 = (log("ap2launch.args") or "").strip()
    ck("apps: A on a card app runs exactly x7-launch --userapp <id> "
       "(%r)" % args2,
       args2 == "/usr/bin/x7-launch --userapp hello" and
       (log("ap2launch.env") or "").strip() == "1")
    kept = re.findall(r"x7fe: apps focus after sort: (.*)",
                      log("ap2focus.err") or "")
    ck("apps: Y keeps the focus on the same card app (%s)" % (kept,),
       len(kept) == 2 and kept[1] == "Game Night")
    ck("apps: a folder copied onto the card appears on a tab entry, "
       "without a restart",
       region(load("AP2-rescan-apps"), 0, 100, 640, 446) ==
       region(load("AP2-rescan-ref"), 0, 100, 640, 446))
    ck("apps: a box started from the USB shell blocks the start",
       (log("ap2box.ran") or "").strip() == "not" and
       diff(region(load("AP2-box-blocked"), 60, 380, 580, 440),
            region(load("AP2-after-launch"), 60, 380, 580, 440)) > 5000)
    ck("apps: exit 125 is reported to the user (the exact string is "
       "phase E)",
       "status 32000" in (log("ap2e125.err") or "") and
       diff(region(load("AP2-exit125"), 60, 380, 580, 440),
            region(load("AP2-after-launch"), 60, 380, 580, 440)) > 5000)

    # =========================================================== AP3
    def perm(name):
        return log(name) or ""

    def author(name):
        m = re.search(r"^root_author=([0-9a-f]{64})$", perm(name), re.M)
        return m.group(1) if m else None

    b9 = perm("b9.perms")
    b9args = perm("b9.args")
    b9err = perm("b9.err")
    ck("perm: the first start writes display only, atomically (%r)" % b9,
       "display=1" in b9 and "input" not in b9 and "asked" not in b9 and
       ".tmp" not in perm("b9.files") and
       b9args.count("--userapp hello") == 1 and
       "x7fe: perm write hello" in b9err and
       diff(load("PB9-prompt"), load("PB9-launched")) > 5000)
    b10 = perm("b10.perms")
    b10err = perm("b10.err")
    ck("perm: Cancel writes asked=1, grants nothing and does not launch "
       "(%r)" % b10,
       re.fullmatch(r"app=[0-9a-f]{64}\nasked=1\n", b10) and
       perm("b10.args").count("--userapp") == 1 and
       b10err.count("x7fe: perm gate hello prompt") == 1 and
       "x7fe: perm cancel hello" in b10err and
       "x7fe: perm gate hello answered" in b10err and
       diff(load("PB10-prompt"), load("PB10-cancelled")) > 5000)
    b11 = perm("b11.perms")
    b11err = perm("b11.err")
    ck("perm: storage is RO by default and the choice is what is written "
       "(%r)" % b11,
       "storage.games=rw" in b11 and
       "stor 200 choice" in b11err and
       "Read only" in b11err and "Read and write" in b11err and
       diff(region(load("PB11-ro"), 20, 200, 620, 300),
            region(load("PB11-rw"), 20, 200, 620, 300)) > 100)
    b12err = perm("b12.err")
    ck("perm: only requested keys are listed, network is a note",
       "netapp 107 toggle | Draw on the screen" in b12err and
       "No network: this console has none." in b12err and
       "netapp 108 toggle" not in b12err and
       "Use the buttons" not in b12err)
    b13 = perm("b13.perms")
    fp = perm("b13.expected").strip()
    ck("perm: the written root_author is x7-launch's fingerprint",
       fp and len(fp) == 64 and author("b13.perms") == fp and
       fp != perm("b13.changed").strip() and
       "--root" in perm("b13.launchargs").splitlines() and
       "--root" not in perm("b13.changedargs").splitlines())
    b14 = perm("b14.perms")
    ck("perm: root asks twice, then the PIN wheel; a correct PIN grants "
       "(%r)" % b14[:40],
       "root=1" in b14 and author("b14.perms") is not None and
       "x7fe: pinpick lock confirm" in perm("b14.err") and
       "x7fe: perm root rooter ok=1" in perm("b14.err") and
       diff(load("PB14-confirm"), load("PB14-wheel")) > 5000)
    b14b = perm("b14b.perms")
    ck("perm: B on the PIN wheel remembers the refusal (%r)" % b14b,
       "root=refused" in b14b and "root_author" not in b14b and
       "x7fe: perm root rooter ok=0" in perm("b14b.err"))
    ck("perm: a revoked storage grant reaches the launcher",
       "storage.games" not in perm("b15.perms") and
       "--area games:rw" not in perm("b15.launchargs").splitlines())
    ck("perm: a link at <id>.perms and a forged id refuse to write",
       perm("b16.outside").strip() == "keep" and
       "outside" in perm("b16.link") and
       "evil" not in perm("b16.tree"))
    b17 = perm("b17.perms")
    ck("perm: child mode never prompts and never grants root",
       b17.strip() == "none" and
       perm("b17.args").count("--userapp") == 1 and
       "x7fe: perm gate rooter child" in perm("b17.err") and
       "x7fe: perm gate rooter prompt" not in perm("b17.err") and
       "x7fe: pinpick lock" not in perm("b17.err"))

    # =========================================================== SE (Settings > Apps)
    def se_rows(tag):
        return re.findall(
            r"x7fe: settings row (\d+): (\d+)\|([^|\n]*)\|([^|\n]*)",
            log(tag + ".err") or "")

    s18 = se_rows("se18")
    ck("set: the Apps entry is after Customization, before Security, "
       "with its subtitle (%s)" % (s18[5:8],),
       len(s18) >= 8 and s18[5][2] == "Customization" and
       s18[6][2] == "Apps" and s18[6][3] == "Built-in and card apps" and
       s18[7][2] == "Security")

    def ap_rows(tag):
        return re.findall(
            r"x7fe: apps-page: (\d+)\|([^|]*)\|([^|]*)\|([^|]*)\|"
            r"([^|]*)\|(\d)\|(\d)", log(tag + ".err") or "")

    r19 = ap_rows("se19")
    ck("setapps: the list shows built-ins first, then card apps, each "
       "with its name, Version · Author and size (%s)" %
       ([r[1] for r in r19],),
       [r[1] for r in r19] == ["retroarch", "pcsx4all", "game-night",
                               "hello"] and
       r19[0][4] == "Calculating…" and r19[3][3] == "1.0 · Ann" and
       r19[3][5] == "1" and r19[2][6] == "1")
    ck("setapps: a row's icon sits on the accent-tinted square",
       near(region(load("SE19-list"), 20, 76, 52, 108), LIGHT["fill"], 8)
       > 200)

    def se_page_rows(tag, name):
        for l in (log(tag + ".err") or "").splitlines():
            if l.startswith("x7fe: page %s:" % name):
                return re.findall(r"\[([^\]]*)\]", l)
        return None

    ck("setapps: A opens the app page with a centred icon, Version, "
       "Author and Description, then one action band and the rows (%s)" %
       (se_page_rows("se20", "Hello"),),
       se_page_rows("se20", "Hello") ==
       ["Open", "Permissions", "Storage & cache", "Show in child mode",
        "Uninstall"] and
       "x7fe: app-head: name=Hello sub=1.0 · Ann desc=A tiny app." in
       (log("se20.err") or "") and
       near(region(load("SE20-app"), 288, 78, 352, 142), LIGHT["fill"], 8)
       > 2000)

    def stop_row(tag):
        m = re.findall(r"x7fe: app-page: 2\|([^|]*)\|([^|]*)\|(\d)",
                       log(tag + ".err") or "")
        return m

    stop_off, stop_on = stop_row("se21off"), stop_row("se21on")
    running = re.findall(r"x7fe: app-running: hello (\d)",
                         log("se21on.err") or "")
    ck("setapps: Force stop is greyed until a box runs, then enabled "
       "and A stops the group (%s / %s)" %
       (stop_off[:1], stop_on[:2]),
       stop_off[:1] == [("Force stop", "", "1")] and
       stop_on[:1] == [("Force stop", "", "0")] and
       running[:1] == ["1"] and
       (log("se21.pidfile") or "").strip() == "gone" and
       stop_on[-1:] == [("Force stop", "", "1")])

    ck("setapps: a built-in shows 'Part of X7 Game' and no Uninstall "
       "row (%s)" % (se_page_rows("se22", "RetroArch"),),
       se_page_rows("se22", "RetroArch") ==
       ["Open", "Permissions", "Show in child mode",
        "Part of X7 Game"] and
       "x7fe: app-page: 0|Part of X7 Game||0" in
       (log("se22.err") or "") and
       "x7fe: app-page: 6|Show in child mode|Not available in child mode|1" in
       (log("se22.err") or "") and
       "|Uninstall|" not in (log("se22.err") or ""))

    child = re.findall(r"x7fe: app child rule hello (\d+)",
                       log("se23.err") or "")
    ck("setapps: Show in child mode is a settings toggle that saves "
       "the rule with the Security helper (%s)" % (child,),
       child[-1:] == ["0"] and
       se_page_rows("se23", "Hello") ==
       ["Open", "Permissions", "Storage & cache", "Show in child mode",
        "Uninstall"])

    def perm_rows(tag):
        return re.findall(r"x7fe: perm row hello (\d+) (\w+) \| ([^|]*)",
                          log(tag + ".err") or "")

    p24, p24p = perm_rows("se24"), perm_rows("se24prompt")
    ck("setapps: the Permissions row opens the App permissions page and "
       "the Apps-tab prompt agrees on the rows (%s)" % (p24,),
       p24 == p24p and
       ("107", "toggle", "Draw on the screen ") in p24 and
       ("108", "toggle", "Use the buttons ") in p24 and
       se_page_rows("se24", "App permissions") ==
       ["Draw on the screen", "Use the buttons"] and
       "Choose what this app may do." not in
       se_page_rows("se24", "App permissions"))

    def perm_icons(tag):
        return re.findall(r"x7fe: perm icon (\w+) (\d+) (\w+)",
                          log(tag + ".err") or "")

    pi = perm_icons("se24")
    ck("setapps: App permissions rows have the app's baked icons and "
       "dividers, the sheet keeps its plain rows (%s)" % (pi,),
       ("hello", "107", "display") in pi and
       ("hello", "108", "security") in pi and
       not perm_icons("se24prompt") and
       near(region(load("SE24-perms"), 20, 76, 60, 116),
            LIGHT["fill"], 8) > 1000 and
       near(region(load("SE24-perms"), 76, 82, 240, 110),
            LIGHT["ink"], 40) > 20 and
       any(near(region(load("SE24-perms"), 20, y, 620, y + 1),
                LIGHT["surface"], 4) > 550 for y in range(160, 220)))

    # ============================================ API (Apps tab X > App Info)
    def app_options_line(tag):
        for l in (log(tag + ".err") or "").splitlines():
            if l.startswith("x7fe: app options "):
                return l
        return None

    api_opt = app_options_line("apinfo")
    api_err = log("apinfo.err") or ""
    ck("api: X > App Info on a card app lists App Info between Open and "
       "Uninstall and opens Settings > Apps > the app with the Apps list "
       "below it (%s)" % (api_opt,),
       api_opt == "x7fe: app options hello: "
                  "[Open] [App Info] [Uninstall]" and
       "x7fe: open app info hello" in api_err and
       "x7fe: page Apps:" in api_err and
       se_page_rows("apinfo", "Hello") ==
       ["Open", "Permissions", "Storage & cache", "Show in child mode",
        "Uninstall"] and
       "x7fe: app-head: name=Hello sub=1.0 · Ann desc=A tiny app." in
       api_err and
       "x7fe: page App permissions:" in api_err and
       se_page_rows("apinfo", "App permissions") ==
       ["Draw on the screen", "Use the buttons"] and
       near(region(load("API-app"), 288, 78, 352, 142),
            LIGHT["fill"], 8) > 2000 and
       near(region(load("API-list"), 20, 76, 52, 108),
            LIGHT["fill"], 8) > 200 and
       near(region(load("API-list"), 288, 78, 352, 142),
            LIGHT["fill"], 8) < 500)

    api_ra_opt = app_options_line("apinfora")
    api_ra_err = log("apinfora.err") or ""
    ck("api: X > App Info on a built-in (RetroArch) opens its own page in "
       "Settings > Apps, and B goes back to the Apps list (%s)" %
       (api_ra_opt,),
       api_ra_opt == "x7fe: app options retroarch: "
                     "[Open] [App Info] [Reset RetroArch settings]" and
       "x7fe: open app info retroarch" in api_ra_err and
       "x7fe: page Apps:" in api_ra_err and
       se_page_rows("apinfora", "RetroArch") ==
       ["Open", "Permissions", "Show in child mode",
        "Part of X7 Game"] and
       "x7fe: app-head: name=RetroArch " in api_ra_err and
       near(region(load("API-ra-app"), 288, 78, 352, 142),
            LIGHT["fill"], 8) > 2000 and
       near(region(load("API-ra-list"), 20, 76, 52, 108),
            LIGHT["fill"], 8) > 200 and
       near(region(load("API-ra-list"), 288, 78, 352, 142),
            LIGHT["fill"], 8) < 500)

    api_ch_opt = app_options_line("apinfoch")
    api_ch_err = log("apinfoch.err") or ""
    # (the child gets Open alone: App Info is the Settings tab's, and
    # Uninstall is the parent's - review round 4, F1)
    ck("api: in child mode (no Settings tab) the options have no App Info "
       "row and no Uninstall (%s)" % (api_ch_opt,),
       api_ch_opt == "x7fe: app options hello: [Open]" and
       "x7fe: open app info" not in api_ch_err and
       "x7fe: page Settings:" not in api_ch_err)

    # ===================================================== ST (phase D)
    def appsize(tag):
        m = re.findall(
            r"x7fe: appsize: (\w+) app=(.*?) data=(.*?) "
            r"appb=(\d+) datab=(\d+)", log(tag + ".err") or "")
        return m[-1] if m else None

    def cleared(tag):
        m = re.findall(r"x7fe: clear (\w+) freed=(\d+)",
                       log(tag + ".err") or "")
        return m[-1] if m else None

    def uninstalled(tag):
        return re.findall(r"x7fe: uninstall (\w+) data=(\d) ok=(\d)",
                          log(tag + ".err") or "")

    exp = (log("st25.expected") or "").split()
    z25 = appsize("st25")
    ck("storage: the app page shows apps/<id> and appdata/<id>, both "
       "allocated sizes (%s)" % (z25,),
       z25 is not None and z25[0] == "hello" and len(exp) == 2 and
       z25[3] == exp[0] and z25[4] == exp[1] and
       int(z25[3]) > 0 and int(z25[4]) > 0)
    ck("storage: both values are formatted, not the 'Calculating…' "
       "placeholder (%s)" % (z25[1:3] if z25 else None,),
       z25 is not None and z25[1] != "Calculating…" and
       z25[2] != "Calculating…" and
       all(re.fullmatch(r"\d+ (?:KB|MB|GB|TB)", v) for v in z25[1:3]))

    c26 = cleared("st26")
    ck("clear: Clear data removes appdata/<id> only, remakes the folder, "
       "and leaves a link into /boot and /boot itself untouched (%s)" %
       (c26,),
       c26 is not None and c26[0] == "hello" and int(c26[1]) > 0 and
       (log("st26.dir") or "").strip() == "kept" and
       (log("st26.link") or "").strip() == "kept" and
       (log("st26.save") or "").strip() == "gone" and
       (log("st26.nested") or "").strip() == "gone" and
       (log("st26.boot") or "").strip() == "kept" and
       (log("st26.app") or "").strip() == "kept")

    def dlg_line(tag):
        lines = re.findall(r"x7fe: dialog (.*)", log(tag + ".err") or "")
        return lines[-1] if lines else None

    u27 = uninstalled("st27")
    apps_after = re.findall(r"x7fe: apps \(order\):(.*)",
                            log("st27.err") or "")
    u27dlg = dlg_line("st27")
    u27lines = re.findall(r"x7fe: dialog (.*)", log("st27.err") or "")
    ck("uninstall: an unchecked 'Keep <size> of app data.' checkbox means "
       "delete: apps/<id>, <id>.perms and appdata/<id> go, then the tab "
       "rescans (%s / %s)" % (u27, u27dlg),
       u27[-1:] == [("hello", "1", "1")] and
       u27dlg is not None and
       u27dlg.startswith("title=[Uninstall Hello?] rows=1 "
                         "buttons=[CANCEL][UNINSTALL]") and
       any(" focus=0 " in l and " check=0" in l for l in u27lines) and
       all((log("st27." + n) or "").strip() == "gone"
           for n in ("app", "perms", "data")) and
       bool(apps_after) and "Hello" not in apps_after[-1])
    uk = uninstalled("st27keep")
    ukdlg = dlg_line("st27keep")
    ck("uninstall: A ticks the checkbox (check=1) and the data is kept "
       "(%s / %s)" % (uk, ukdlg),
       uk[-1:] == [("hello", "0", "1")] and
       ukdlg is not None and " check=1" in ukdlg and
       (log("st27keep.app") or "").strip() == "gone" and
       (log("st27keep.perms") or "").strip() == "gone" and
       (log("st27keep.data") or "").strip() == "kept" and
       diff(region(load("ST27-confirm"), 90, 150, 200, 230),
            region(load("ST27keep-checked"), 90, 150, 200, 230)) > 20)
    ck("uninstall: Cancel leaves the app folder alone (%s)" %
       (log("st27cancel.app") or "",),
       (log("st27cancel.app") or "").strip() == "kept" and
       not uninstalled("st27cancel"))

    ck("clear/uninstall: the safe walker refuses a link at the folder and "
       "a folder on another device; both targets survive (%s / %s)" %
       (cleared("st28link"), cleared("st28dev")),
       (log("st28link.link") or "").strip() == "kept" and
       (log("st28link.target") or "").strip() == "kept" and
       (log("st28dev.target") or "").strip() == "kept" and
       (cleared("st28link") or ("", "1"))[1] == "0" and
       (cleared("st28dev") or ("", "1"))[1] == "0")

    ck("force stop: a TERM-ignoring box gets SIGKILL, SIGTERM reaches its "
       "group and the pid file goes (%s / %s / %s)" %
       (log("st29.pidfile") or "", log("st29.sigterm") or "",
        log("st29.killing") or ""),
       (log("st29.pidfile") or "").strip() == "gone" and
       (log("st29.sigterm") or "").strip() == "sent" and
       (log("st29.killing") or "").strip() == "killed" and
       "x7fe: app-running: hello 1" in (log("st29.err") or ""))

    # =========================================================== MD
    def bez(p1, p2, s):
        u = 1 - s
        return 3 * u * u * s * p1 + 3 * u * s * s * p2 + s ** 3

    def curve(c, x):
        lo, hi = 0.0, 1.0
        for _ in range(60):
            s = (lo + hi) / 2
            if bez(c[0], c[2], s) < x:
                lo = s
            else:
                hi = s
        return bez(c[1], c[3], (lo + hi) / 2)

    CURVES = {"fosi": (0.4, 0, 0.2, 1), "losi": (0, 0, 0.2, 1),
              "foli": (0.4, 0, 1, 1)}
    got = re.findall(r"x7fe: ease (\w+) ([\d.]+) ([\d.]+)",
                     log("mdease.err") or "")
    worst = max([abs(float(v) - curve(CURVES[n], float(t)))
                 for n, t, v in got] or [1])
    ck("the curves FastOutSlowIn, LinearOutSlowIn, FastOutLinearIn match "
       "the cubic beziers (%d points, worst %.4f)" % (len(got), worst),
       len(got) == 63 and worst < 0.003)
    mid = {n: float(v) for n, t, v in got if t == "0.50"}
    ck("their shape: at half time FastOutSlowIn %.3f, LinearOutSlowIn %.3f "
       "(both past the middle), FastOutLinearIn %.3f (not yet)" %
       (mid.get("fosi", 0), mid.get("losi", 0), mid.get("foli", 1)),
       mid.get("fosi", 0) > 0.7 and mid.get("losi", 0) > 0.8 and
       mid.get("foli", 1) < 0.35)

    def dpts(a, b, box=None):
        x0, y0, x1, y1 = box or (0, 0, 640, 480)
        return [(x, y) for y in range(y0, y1) for x in range(x0, x1)
                if px_at(a, x, y) != px_at(b, x, y)]

    def rbox(tag, rid):
        m = re.findall(r"x7fe: ripple at (-?\d+),(-?\d+) (\d+)x(\d+)",
                       log(tag + ".err") or "")
        if not m:
            return None
        x, y, w, h = (int(v) for v in m[-1])
        return (x, y, x + w, y + h)

    def lum(p):
        return p[0] + p[1] + p[2]

    for th, P, name in (("L", LIGHT, "light"), ("D", DARK, "dark")):
        # the row
        b = rbox("mdrow%s0" % th, 0)
        ck("%s: A on a Settings row starts a ripple on it (%s)" % (name, b),
           b is not None and b[2] - b[0] == 640)
        if b:
            m, a = load("MD-%s-row-mid" % th), load("MD-%s-row-after" % th)
            pts = dpts(m, a)
            inside = all(b[0] <= x < b[2] and b[1] <= y < b[3]
                         for x, y in pts)
            cx, cy = (b[0] + b[2]) // 2, (b[1] + b[3]) // 2
            ck("%s, row: mid-ripple frame differs from the rest (%d px), "
               "only inside the row" % (name, len(pts)),
               len(pts) > 2000 and inside)
            ck("%s, row: the box taken at the press is the focused band "
               "as drawn (%s at its top, %s above it)" %
               (name, px_at(a, 3, b[1]), px_at(a, 3, b[1] - 1)),
               px_at(a, 3, b[1]) == P["sel"] and
               px_at(a, 3, b[3] - 1) == P["sel"] and
               px_at(a, 3, b[1] - 1) != P["sel"] and
               px_at(a, 3, b[3]) != P["sel"])
            ck("%s, row: the ink %s the band at its middle (%s -> %s), "
               "%s; the corners not reached yet" %
               (name, "darkens" if th == "L" else "lightens",
                px_at(a, cx, cy), px_at(m, cx, cy),
                "12 %" if th == "L" else "16 %"),
               (lum(px_at(m, cx, cy)) < lum(px_at(a, cx, cy))) ==
               (th == "L") and px_at(m, cx, cy) != px_at(a, cx, cy) and
               px_at(m, b[0] + 2, b[1] + 2) == px_at(a, b[0] + 2, b[1] + 2))
        for s in ("before", "mid", "after"):
            x, y = (load("MD-%s-row-%s" % (th, s)),
                    load("MD-%s-row-%s-fd" % (th, s)))
            ck("%s, row %s: as with every frame drawn whole (%d px)" %
               (name, s, diff(x, y)), x == y)
        fr = re.findall(r"x7fe: ripple frame full=(\d) box=(\d)",
                        log("mdrow%s0.err" % th) or "")
        nf = sum(1 for f, _ in fr if f == "1")
        nb = sum(1 for _, x in fr if x == "1")
        ck("%s, row: the ripple redraws its rows only (%d frames: %d whole, "
           "%d laid over the kept page)" % (name, len(fr), nf, nb),
           len(fr) >= 15 and nf <= 3 and nb >= len(fr) - 4)
        # the key
        b = rbox("mdkey%s0" % th, 2)
        ck("%s: A on a key starts a ripple on it (%s)" % (name, b),
           b is not None)
        if b:
            m, a = load("MD-%s-key-mid" % th), load("MD-%s-key-after" % th)
            ck("%s, key: the ripple shows on the key (%d px)" %
               (name, len(dpts(m, a, b))), len(dpts(m, a, b)) > 200)
            kx = (b[0] + b[2]) // 2
            ck("%s, key: the box taken at the press is the risen key as "
               "drawn (face %s at its top row, %s above)" %
               (name, px_at(a, kx, b[1] + 1), px_at(a, kx, b[1] - 1)),
               px_at(a, kx, b[1] + 1) == P["fill"] and
               px_at(a, kx, b[1] - 1) != P["fill"])
        for s in ("before", "mid", "after"):
            x, y = (load("MD-%s-key-%s" % (th, s)),
                    load("MD-%s-key-%s-fd" % (th, s)))
            ck("%s, key %s: as with every frame drawn whole (%d px)" %
               (name, s, diff(x, y)), x == y)
        fr = re.findall(r"x7fe: ripple frame full=(\d) box=(\d)",
                        log("mdkey%s0.err" % th) or "")
        nf = sum(1 for f, _ in fr if f == "1")
        ck("%s, key: the ripple redraws its rows only (%d frames, %d "
           "whole)" % (name, len(fr), nf), len(fr) >= 15 and nf <= 3)
        # the lift of the second tile: shadow under its band
        def shade(img):
            return sum(max(0, lum(P["bg"]) - lum(px_at(img, x, y)))
                       for y in range(227, 238) for x in range(190, 300))
        s0, sm, su = (shade(load("MD-%s-lift-%s" % (th, s)))
                      for s in ("0", "mid", "up"))
        ck("%s: the focused Apps tile rises over a shadow (none %d, rising "
           "%d, risen %d)" % (name, s0, sm, su), s0 == 0 and 0 < sm < su)
        up = load("MD-%s-lift-up" % th)
        ck("%s: risen 2 px: the band starts at row 102 (%s), not 104" %
           (name, px_at(up, 245, 102)), px_at(up, 245, 102) == P["sel"])
        # the toast: rounded corners, 14 px, not round ends
        t = load("MD-%s-toast" % th)
        row = [x for x in range(100, 320)
               if all(px_at(t, x + i, 412) == P["surface"]
                      for i in range(10))]
        x0 = row[0] if row else 0
        ck("%s: the toast has corners of about 14 px (inside at +8,+3: %s; "
           "outside at +1,+1: %s)" % (name, px_at(t, x0 + 8, 394),
                                      px_at(t, x0 + 1, 392)),
           row and px_at(t, x0 + 8, 394) == P["surface"] and
           px_at(t, x0 + 1, 392) != P["surface"])
    lv = {n: [load("MD-lv%d-%s" % (n, s)) for s in ("mid", "late", "after")]
          for n in (0, 1, 2)}
    ck("Off: the ripple up at 96 ms and at 226 ms",
       lv[0][0] != lv[0][2] and lv[0][1] != lv[0][2])
    ck("Mild: up at 96 ms, over by 226 ms (half as long)",
       lv[1][0] != lv[1][2] and lv[1][1] == lv[1][2])
    ck("Max: no ripple, the highlight alone (%d, %d px)" %
       (diff(lv[2][0], lv[2][2]), diff(lv[2][1], lv[2][2])),
       lv[2][0] == lv[2][2] and lv[2][1] == lv[2][2] and
       "x7fe: ripple" not in (log("mdlv2.err") or "x7fe: ripple"))
    ck("Max: the tile is risen at once",
       load("MD-max-lift-now") == load("MD-max-lift-up"))

    def outline_top(img, x, col):
        for y in range(60, 470):
            if near(bytes(px_at(img, x, y)), col, 6):
                return y
        return -1

    cf, cu = load("MD-L-cards-focused"), load("MD-L-cards-unfocused")
    lf, rf = outline_top(cf, 196, LIGHT["accent"]), \
        outline_top(cf, 444, LIGHT["ink3"])
    lu, ru = outline_top(cu, 196, LIGHT["accent"]), \
        outline_top(cu, 444, LIGHT["ink3"])
    ck("theme cards: the chosen card 2 px higher while the row has the "
       "focus (%d vs %d), level when not (%d vs %d)" % (lf, rf, lu, ru),
       lf > 0 and lf == rf - 2 and lu > 0 and lu == ru)
    rep = [(int(t), int(f)) for t, f in
           re.findall(r"x7fe: t=(\d+) s: \d+ frames, \d+ redrawn, "
                      r"[\d.]+ ms CPU per frame, (\d+) full",
                      log("mdhome.err") or "")]
    ck("Home after a lift cut short: no whole frames for it (%s)" % rep,
       len([1 for t, f in rep if t >= 3]) >= 2 and
       all(f == 0 for t, f in rep if t >= 3))
    pu, po = load("MD-page-under"), load("MD-page-over")
    om, cm = load("MD-page-open-mid"), load("MD-page-close-mid")
    ck("a page opening and closing: frames in between (%d, %d px from "
       "the ends)" % (min(diff(om, pu), diff(om, po)),
                      min(diff(cm, pu), diff(cm, po))),
       min(diff(om, pu), diff(om, po)) > 5000 and
       min(diff(cm, pu), diff(cm, po)) > 5000)

    # =========================================================== LG
    dump = {}
    for lid, n, text in re.findall(r"x7fe: i18n (\S+) (\d+) (.*)",
                                   log("lgdump.err") or ""):
        dump[(lid, int(n))] = text
    want = {
        ("en", 1): "1 game", ("en", 2): "2 games", ("en", 0): "0 games",
        ("ru", 1): "1 игра", ("ru", 3): "3 игры", ("ru", 5): "5 игр",
        ("ru", 11): "11 игр", ("ru", 12): "12 игр", ("ru", 21): "21 игра",
        ("ru", 22): "22 игры", ("ru", 25): "25 игр", ("ru", 101): "101 игра",
        ("ru", 111): "111 игр",
        ("fr", 0): "0 jeu", ("fr", 1): "1 jeu", ("fr", 2): "2 jeux",
        ("pt-BR", 0): "0 jogo", ("pt-BR", 2): "2 jogos",
        ("de", 1): "1 Spiel", ("de", 2): "2 Spiele",
        ("ja", 1): "1 個のゲーム", ("ja", 5): "5 個のゲーム",
        ("zh-CN", 1): "1 个游戏", ("zh-CN", 5): "5 个游戏",
        ("ar", 0): "لا ألعاب", ("ar", 1): "لعبة واحدة", ("ar", 2): "لعبتان",
        ("ar", 3): "3 ألعاب", ("ar", 11): "11 لعبة", ("ar", 101): "101 لعبة",
    }
    bad = {k: (dump.get(k), v) for k, v in want.items() if dump.get(k) != v}
    ck("plurals: en 1/2, ru 1/3/5 and 11/12/21/22/25/101/111, fr and "
       "pt-BR 0, de, ja, zh, ar 0/1/2/3/11/101 (%d checked; wrong: %s)"
       % (len(want), bad), not bad)
    tset = dict(re.findall(r"x7fe: i18n (\S+) T Settings=(.*)",
                           log("lgdump.err") or ""))
    ck("T(): every language has its own word for Settings, Arabic's "
       "among them (%s)" % tset,
       len(tset) == 16 and tset.get("en") == "Settings" and
       tset.get("ar") == "الإعدادات" and len(set(tset.values())) == 16)
    # the six newest languages, by their plural forms alone (the words are
    # the drafts'): the number is taken out of the dump's line first
    def form(lid, n):
        s = dump.get((lid, n))
        return None if s is None else re.sub(r"\d+", "#", s)
    for lid in ("tl",):
        ck("plurals: %s: 1 and 5 differ" % lid,
           form(lid, 1) is not None and form(lid, 1) != form(lid, 5))
    for lid in ("id", "vi", "th"):
        ck("plurals: %s: one form, 1, 5 and 25 alike" % lid,
           form(lid, 1) is not None and
           form(lid, 1) == form(lid, 5) == form(lid, 25))
    for lid in ("cnr", "uk"):
        ck("plurals: %s: 1, 3 and 5 all differ" % lid,
           all(form(lid, n) is not None for n in (1, 3, 5)) and
           len({form(lid, n) for n in (1, 3, 5)}) == 3)

    LG = ("de", "ru", "ja", "zh-CN", "ar")
    lg_logs = ["lgtour-%s.err" % l for l in LG] + \
              ["lgmore-%s.err" % l for l in LG] + \
              ["lgswitch.err", "lgboot.err", "lgreset.err",
               "lgnames-en.err", "lgnames-ja.err"] + \
              ["lgdesc-%s.err" % t for t in ("zh-CN-zh", "zh-CN-ja",
                                             "ja-ja", "en-ja")]
    shots = []
    for name in lg_logs:
        shots += re.findall(r"x7fe: snapshot (LG-\S+) missing=(\d+)",
                            log(name) or "")
    miss = [(s, m) for s, m in shots if m != "0"]
    ck("LG: %d pictures, none with a character drawn as '?' (%s)" %
       (len(shots), miss[:6]), len(shots) >= 160 and not miss)
    desc = [(s, m) for s, m in shots if s.startswith("LG-desc-")]
    ck("Game info: Chinese and Japanese descriptions, rows and the line "
       "under the name at 15 px, every character found (%s)" % (desc,),
       len(desc) == 12 and all(m == "0" for _, m in desc))
    for t in ("zh-CN-zh", "zh-CN-ja", "ja-ja", "en-ja"):
        info = load("LG-desc-%s-info" % t)
        bgc = px_at(info, 2, 300)
        ink = sum(1 for y in range(110, 300) for x in range(30, 610)
                  if px_at(info, x, y) != bgc)
        ck("Game info %s: the description is drawn (%d px of ink)"
           % (t, ink), ink > 3000)

    def bg_cols(img, x0, x1, y0, y1, col):
        return all(px_at(img, x, y) == col for y in range(y0, y1)
                   for x in range(x0, x1))

    over = []
    for s, _ in shots:
        img = load(s)
        page = px_at(img, 2, 470)
        # the hint line keeps inside the screen (a list's row peeking
        # under it reaches the edge too: there the English page's strip
        # is the measure); the R button keeps clear of the clock
        m = re.match(r"LG-(?:de|ru|ja|zh-CN|ar)-(.*)", s)
        en = "L-" + m.group(1) if m else None
        strip = region(img, 0, 452, 4, 470)
        if en and os.path.exists(os.path.join(OUT, en + ".ppm")):
            ref = region(load(en), 0, 452, 4, 470)
            if s.startswith("LG-ar-"):
                # mirrored: what the English page has at its right edge
                # (a row peeking under the hints) is at the left here;
                # the hint line ends at the left (it may not run off it)
                e = load(en)
                ref = b"".join(bytes(px_at(e, 639 - x, y))
                               for y in range(452, 470) for x in range(4))
            hints_ok = strip == ref
        else:
            hints_ok = bg_cols(img, 0, 4, 452, 470, page) or \
                s.endswith("-settings")
        if not hints_ok:
            over.append(s + " (hints)")
        # (right to left the header is mirrored: the gap between the
        # tabs and the clock too)
        gx = (170, 200) if s.startswith("LG-ar-") else (440, 470)
        # (the game's options are a tall Android dialog: its card covers
        # the header's gap; the page under it is dimmed)
        if not bg_cols(img, gx[0], gx[1], 12, 38,
                       px_at(img, gx[0] + 15, 5)) and "boot" not in s and \
                not s.endswith(("opt-game", "options")):
            over.append(s + " (header)")
    ck("LG: nothing runs off the left edge at the hints, the tabs keep "
       "clear of the clock (%s)" % over[:6], not over)
    for lang in LG:
        d = [n for n in ("home", "list", "system", "search", "opt-game",
                         "reset", "about")
             if load("LG-%s-%s" % (lang, n)) == load("L-%s" % n)]
        ck("%s: the pages are translated (none like English: %s)" %
           (lang, d), not d)
    cfg = log("lgswitch.cfg") or ""
    ck("switch: language=de saved once, the copy on the boot partition "
       "says de (%r)" % (log("lgswitch.mirror"),),
       cfg.count("language=de\n") == 1 and cfg.count("language=") == 1 and
       log("lgswitch.mirror") == "de\n")
    for a, b in (("switch-system", "de-start-system"),
                 ("switch-settings", "de-start-settings")):
        x, y = load("LG-" + a), load("LG-" + b)
        ck("switch: %s is German at once, as a German start shows it (%d "
           "px)" % (a, diff(x, y)), x == y)
    ck("boot: the copy (ja) gives the loading line its language",
       load("LG-boot-ja") != load("LG-boot-en"))
    ck("boot: a copy that is no language is English",
       load("LG-boot-garbage") == load("LG-boot-en"))
    ck("boot: the repair question in Japanese before X7DATA is read",
       diff(load("LG-boot-repair"), load("LG-boot-repair-en")) > 2000)
    ck("boot: X7DATA (no language= line) then says English, and the copy "
       "follows (%r)" % (log("lgboot.mirror"),),
       log("lgboot.mirror") == "en\n" and
       region(load("LG-boot-after"), 0, 0, 300, 45) ==
       region(load("L-home"), 0, 0, 300, 45))
    ck("reset: Reset all settings is English again (the setting gone, the "
       "copy en: %r)" % (log("lgreset.mirror"),),
       "language=" not in (log("lgreset.cfg") or "language=") and
       log("lgreset.mirror") == "en\n" and
       region(load("LG-reset-after"), 0, 0, 300, 45) ==
       region(load("L-system"), 0, 0, 300, 45))
    for lang in ("en", "ja"):
        for i in (1, 2, 3):
            img = load("LG-names-%s-%d" % (lang, i))
            ink = sum(1 for y in range(360, 400) for x in range(60, 580)
                      if px_at(img, x, y) != px_at(img, 5, 380))
            ck("%s UI: game name %d (Japanese, Chinese, Russian) drawn "
               "(%d px of ink)" % (lang, i, ink), ink > 300)

    # =========================================================== RV
    def surf_in(img, box):
        return near(region(img, *box), LIGHT["surface"], 0)

    TOASTBOX = (150, 391, 490, 434)
    PILLBOX = (580, 150, 624, 330)
    def surf_new(img, ref, box):
        """surface pixels the reference does not have there (the text of
        Home has a few anti-aliased ones of that grey)"""
        return sum(1 for y in range(box[1], box[3])
                   for x in range(box[0], box[2])
                   if px_at(img, x, y) == LIGHT["surface"] and
                   px_at(ref, x, y) != LIGHT["surface"])

    for lv, name in ((2, "Max"), (0, "Off")):
        up = load("RV-skew%d-up" % lv)
        after = load("RV-skew%d-after" % lv)
        bef = load("RV-skew%d-before" % lv)
        ck("%s, the clock moving inside the frames: the toast and the pill "
           "come (%d, %d px)" % (name, surf_in(up, TOASTBOX),
                                 surf_in(up, PILLBOX)),
           surf_in(up, TOASTBOX) > 1500 and surf_in(up, PILLBOX) > 1500)
        ck("%s, the same: both gone when they end, nothing stuck (%d, %d "
           "px)" % (name, surf_new(after, bef, TOASTBOX),
                    surf_new(after, bef, PILLBOX)),
           surf_new(after, bef, TOASTBOX) == 0 and
           surf_new(after, bef, PILLBOX) == 0)
        for s in ("before", "up", "after"):
            a = load("RV-skew%d-%s" % (lv, s))
            f = load("RV-skew%d-%s-fd" % (lv, s))
            ck("%s %s: as with every frame drawn whole (%d px)" %
               (name, s, diff(a, f)), a == f)
    ck("a volume step made during the game is not shown on the way back",
       surf_in(load("RV-after-game"), PILLBOX) == 0 and
       near(region(load("RV-after-game"), *PILLBOX), LIGHT["fill"], 0) == 0)
    ct = load("RV-colour-toast")
    ck("the toast over the colour page's panel (%s at 300,400)" %
       (px_at(ct, 300, 400),), px_at(ct, 300, 400) == LIGHT["surface"])
    for s in ("colour-fadein", "colour-toast", "search-fadein",
              "search-toast", "search-after"):
        a, f = load("RV-%s" % s), load("RV-%s-fd" % s)
        ck("%s: as with every frame drawn whole (the query not drawn "
           "over itself; %d px)" % (s, diff(a, f)), a == f)
    descs = re.findall(r"x7fe: ginfo desc=(.*)", log("rvgl.err") or "")
    ck("gamelist: the named element of a doubled path, the marks the "
       "font lacks made plain (%r)" % (descs[:1],),
       descs[:1] == ["Mario \"quoted\" 'single' ... end - dash "
                     "<![CDATA[ kept"])
    ck("gamelist: a name that decodes to markup makes no element: "
       "Sonic's own description (%r)" % (descs[1:2],),
       descs[1:2] == ["The real Sonic <b>description</b>"])
    lines = re.findall(r"x7fe: line rating=(-?\d+) text=(.*)",
                       log("rvgl.err") or "")
    rated = [r for r, t in lines]
    ck("ratings 'inf', 'nan', '0x1p-1' are none (%s)" % (lines,),
       len(lines) >= 5 and all(r == "-1" for r in rated[2:5]) and
       lines[2][1] == "1999")
    ck("apps: Cancel in the reset confirmation goes back to the options",
       diff(load("AP-L-reset-cancelled"), load("AP-L-confirm-reset-picked"))
       > diff(load("AP-L-reset-cancelled"), load("AP-L-options")))

    # ============================================================ T
    def exact(img, col, y0=360, y1=450, x0=0, x1=640):
        return [(x, y) for y in range(y0, y1) for x in range(x0, x1)
                if px_at(img, x, y) == col]

    def exact_new(img, ref, col, *a):
        """the pixels of that colour that the picture without the toast
        does not have"""
        return [p for p in exact(img, col, *a) if px_at(ref, *p) != col]

    def bbox(pts):
        if not pts:
            return None
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        return (min(xs), min(ys), max(xs) + 1, max(ys) + 1)

    def ink_box(img, b, dark):
        pts = []
        for y in range(b[1], b[3]):
            for x in range(b[0], b[2]):
                p = px_at(img, x, y)
                if (min(p) > 170) if dark else (max(p) < 110):
                    pts.append((x, y))
        return bbox(pts), sorted(set(p[1] for p in pts))

    def straight_rows(pts, b):
        """rows whose leftmost box pixel is at the box's left edge"""
        left = {}
        for x, y in pts:
            left[y] = min(left.get(y, 640), x)
        return sum(1 for y in left if left[y] <= b[0] + 1), left

    def clusters(rows):
        n, last = 0, -9
        for y in rows:
            if y > last + 2:
                n += 1
            last = y
        return n

    for T, th in (("L", LIGHT), ("D", DARK)):
        dark = T == "D"
        sh = load("T-%s-short" % T)
        none = load("T-%s-none" % T)
        pts = exact_new(sh, none, th["surface"])
        b = bbox(pts)
        ck("toast %s: a box in the theme's surface colour (%s)" % (T, b),
           b is not None and len(pts) > 2000)
        if not b:
            continue
        w, h = b[2] - b[0], b[3] - b[1]
        ck("toast %s: one line is %d px tall (16 px text, 12 px above and "
           "below), its bottom at %d: a clear gap above the hints (450)"
           % (T, h, b[3]), 40 <= h <= 43 and 431 <= b[3] <= 434)
        ck("toast %s: centred (%d..%d)" % (T, b[0], b[2]),
           abs((b[0] + b[2]) / 2.0 - 320) <= 2)
        n, left = straight_rows(pts, b)
        ck("toast %s: rounded corners of about 14 px, not round ends (%d "
           "rows touch the side, the top row starts %d px in)" %
           (T, n, left[b[1]] - b[0]),
           n >= 20 and 12 <= left[b[1]] - b[0] <= 16)
        tb, rows = ink_box(sh, b, dark)
        ck("toast %s: the text's padding: %d left, %d right, %d above the "
           "capitals, %d below the line (16 and 12 + the font's own room)"
           % (T, tb[0] - b[0], b[2] - tb[2], tb[1] - b[1], b[3] - tb[3]),
           tb and 13 <= tb[0] - b[0] <= 20 and 13 <= b[2] - tb[2] <= 20
           and 13 <= tb[1] - b[1] <= 20 and 13 <= b[3] - tb[3] <= 20)
        ck("toast %s: the text is 16 px (capitals %d px tall)" %
           (T, tb[3] - tb[1]), 10 <= tb[3] - tb[1] <= 13)
        lg = load("T-%s-long" % T)
        lb = bbox(exact_new(lg, none, th["surface"]))
        ck("toast %s: 'You are now 4 steps away...' on one line, %s" %
           (T, lb), lb and lb[3] - lb[1] == h and
           lb[2] - lb[0] <= 512 and lb[2] - lb[0] > w + 150)
        for name in ("wrap", "ellipsis"):
            im = load("T-%s-%s" % (T, name))
            p2 = exact_new(im, none, th["surface"])
            b2 = bbox(p2)
            if not b2:
                ck("toast %s %s: a box" % (T, name), False)
                continue
            n2, left2 = straight_rows(p2, b2)
            t2, rows2 = ink_box(im, b2, dark)
            ck("toast %s %s: two lines (%d), %d px tall, %d wide (80 %% of "
               "the screen at most), corners of about 14 px (%d px in at "
               "the top, %d straight rows), bottom at %d" %
               (T, name, clusters(rows2), b2[3] - b2[1], b2[2] - b2[0],
                left2[b2[1]] - b2[0], n2, b2[3]),
               clusters(rows2) == 2 and 61 <= b2[3] - b2[1] <= 64 and
               b2[2] - b2[0] <= 512 and 12 <= left2[b2[1]] - b2[0] <= 16
               and n2 >= 40 and 431 <= b2[3] <= 434 and
               13 <= t2[0] - b2[0] and 13 <= b2[2] - t2[2])
        hb = bbox(exact_new(load("T-%s-home" % T),
                            load("T-%s-home-none" % T), th["surface"]))
        ck("toast %s on Home: the same box (%s, %s)" % (T, hb, b),
           hb is not None and abs(hb[1] - b[1]) <= 1 and
           abs(hb[3] - b[3]) <= 1 and abs(hb[0] - b[0]) <= 1)
    ck("the classic look for comparison: dark grey with white text",
       len(exact_new(load("T-alt-classic-settings"), load("T-L-none"),
                     q565(0x32, 0x32, 0x32))) > 2000)

    def partial(img, under, full, pts):
        n = 0
        for x, y in pts:
            p = px_at(img, x, y)
            if p != px_at(under, x, y) and p != px_at(full, x, y):
                n += 1
        return n

    for pg in ("settings", "home"):
        bef, ful = load("T-%s-before" % pg), load("T-%s-full" % pg)
        S = exact_new(ful, bef, LIGHT["surface"])
        for mid in ("fadein-mid", "fadeout-mid"):
            im = load("T-%s-%s" % (pg, mid))
            n = partial(im, bef, ful, S)
            ck("%s: the %s frame is part toast, part page (%d of %d box "
               "pixels in between)" % (pg, mid, n, len(S)),
               len(S) > 1000 and n >= 0.9 * len(S))
        for n in ("before", "fadein-mid", "full", "fadeout-mid", "after"):
            a, f = load("T-%s-%s" % (pg, n)), load("T-%s-fd-%s" % (pg, n))
            ck("%s %s: the same as with every frame drawn whole (%d px "
               "differ)" % (pg, n, diff(a, f)), a == f)
    ck("the Settings page after the toast: as before it, not a stale "
       "pixel", load("T-settings-after") == load("T-settings-before"))

    def reports3(tag):
        out = {}
        for l in (log(tag + ".err") or "").splitlines():
            m = re.match(r"x7fe: t=(\d+) s: (\d+) frames, (\d+) redrawn,"
                         r".* (\d+) full$", l)
            if m:
                out[int(m.group(1))] = (int(m.group(2)), int(m.group(3)),
                                        int(m.group(4)))
        return out

    ri = reports3("ovidle")
    idle = [ri.get(t) for t in (3, 4)]
    ck("the pill's file there and still: the Settings page draws nothing "
       "(frames, redrawn, full: %s)" % (idle,),
       all(x and x[1] == 0 for x in idle))
    rh = reports3("tfh0")
    hs = [rh.get(t) for t in (2, 3, 4)]
    ck("Home: no whole frame while the toast comes, stays and goes "
       "(frames, redrawn, full per second: %s)" % (hs,),
       all(x and x[2] == 0 for x in hs))
    rs = reports3("tfs0")
    ss = [rs.get(t) for t in (3, 4, 5)]
    ck("Settings page: the toast's frames only, never the page (%s)" %
       (ss,), all(x and x[2] == 0 for x in ss))
    rb, ra = load("T-repl-before"), load("T-repl-after")
    full_long = len(exact_new(load("T-L-long"), load("T-L-none"),
                              LIGHT["surface"]))
    na = len(exact_new(ra, load("T-L-none"), LIGHT["surface"]))
    ck("a new message while one is up: in place at once, no fade (%d of "
       "%d box pixels already at full colour)" % (na, full_long),
       ra != rb and na >= 0.97 * full_long)
    mb, mm = load("T-mild-before"), load("T-mild-fadein-mid")
    S = exact_new(load("T-mild-full"), mb, LIGHT["surface"])
    so = exact_new(load("T-settings-full"), load("T-settings-before"),
                   LIGHT["surface"])

    def depth(img, under, pts):
        return sum(abs(px_at(img, x, y)[0] - px_at(under, x, y)[0])
                   for x, y in pts) / float(len(pts) or 1)

    dm = depth(mm, mb, S)
    do = depth(load("T-settings-fadein-mid"), load("T-settings-before"), so)
    ck("Reduce motion Mild: the fade-in is quicker (%.1f against %.1f at "
       "the same moment)" % (dm, do), dm > do + 3)
    mx = [load("T-max-%s" % n) for n in ("1", "2", "3", "4", "5", "6")]
    bef = load("T-max-before")
    S = exact_new(mx[2], bef, LIGHT["surface"])
    parts = [partial(im, bef, mx[2], S) for im in mx]
    ck("Reduce motion Max: no frame in between, the toast is there or not "
       "(%s partial pixels)" % (parts,),
       len(S) > 1000 and all(p == 0 for p in parts) and
       load("T-max-after") == bef)
    for T, pill in (("L", q565(0xD9, 0xD9, 0xD9)),
                    ("D", q565(0x34, 0x34, 0x3C))):
        f = load("T-ingame-%s" % T)
        mid = load("T-ingame-%s-fadein-mid" % T)
        # the toast's pixels: the pill colour now, not yet in the fade
        S = [p for p in exact(f, pill, 370, 445, 80, 560)
             if px_at(mid, *p) != pill]
        b = bbox(S)
        n = len(S)
        whole = len(exact(f, pill, b[1], b[3], b[0], b[2])) if b else 1
        ck("in-game menu %s: the same toast (%s), and it fades in (%d of "
           "%d not yet at full colour)" % (T, b, n, whole),
           b is not None and n > 1000 and 40 <= b[3] - b[1] <= 43 and
           431 <= b[3] <= 434 and n >= 0.9 * whole)

    # =========================================================== CK
    def time_rows(tag):
        return re.findall(r"x7fe: time row (.*) 24h=(\d)",
                          log(tag + ".err") or "")

    def ampm(rows):
        return any(re.search(r"[AP]M|午|ДП|ПП", r[0]) for r in rows)

    r = time_rows("ck_en")
    ck("clock: English with no choice made: 12 hours (%r)" % (r,),
       r and all(x[1] == "0" for x in r) and ampm(r))
    for lang in ("de", "ja"):
        r = time_rows("ck_" + lang)
        ck("clock: %s with no choice made: 24 hours (%r)" % (lang, r),
           r and all(x[1] == "1" for x in r) and not ampm(r))
    r = time_rows("ck_de12")
    ck("clock: German, the user chose 12 hours: kept (%r)" % (r,),
       r and all(x[1] == "0" for x in r))
    cfg = log("ck_detog.cfg") or ""
    ck("clock: German, the switch turned off: the choice is stored "
       "(clock_24h=0)", "clock_24h=0" in cfg.split("\n"))
    r = time_rows("ck_switch")
    ck("clock: English switched to German with no choice made: 24 hours "
       "(%r)" % (r,), r and r[-1][1] == "1")
    cfg = log("ck_reset.cfg")
    ck("clock: Reset all settings forgets the choice (no clock_24h=)",
       "clock_24h=" not in (cfg or ""))

    # =========================================================== OVG
    # the pill over the in-game menu: the emulators' dark colours in
    # either theme
    GAMEPILL = {"surface": q565(0x2C, 0x2C, 0x33),
                "fill": q565(0x6A, 0x5E, 0xE0)}
    for T in ("L", "D"):
        ld = lambda s: load("OVG-%s-%s" % (T, s))
        n = "in-game menu %s: the pill" % T
        ck("%s: a step made in the game is not shown again (%d px)"
           % (n, pill_px(ld("none"), GAMEPILL)),
           pill_px(ld("none"), GAMEPILL) < 60)
        t40 = fill_top(ld("vol-40"), GAMEPILL)
        ck("%s: a step while the menu is up: 40 %% (top %s, expected 258)"
           % (n, t40), t40 is not None and abs(t40 - 258) <= 3 and
           pill_px(ld("vol-40"), GAMEPILL) > 5000)
        p = px_at(ld("fadein-mid"), 586, 220)
        ck("%s: fades in (%s)" % (n, p),
           p != px_at(ld("none"), 586, 220) and p != GAMEPILL["surface"])
        t60 = fill_top(ld("bright-60"), GAMEPILL)
        ck("%s: brightness 60 %% with the sun (top %s, expected 222)"
           % (n, t60), t60 is not None and abs(t60 - 222) <= 3 and
           region(ld("bright-60"), 590, 294, 614, 318) !=
           region(ld("vol-40"), 590, 294, 614, 318))
        p = px_at(ld("fadeout-mid"), 586, 220)
        ck("%s: fades out after 1.5 s (%s)" % (n, p),
           p != px_at(ld("gone"), 586, 220) and p != GAMEPILL["fill"])
        ck("%s: gone, the menu as it was (%d px differ)"
           % (n, diff(ld("gone"), ld("none"))), ld("gone") == ld("none"))
        ck("%s: the menu still answers (Down moves the selection)" % n,
           diff(ld("down"), ld("gone")) > 200 and
           pill_px(ld("down"), GAMEPILL) < 60)
    ck("in-game menu: the pill is the same in both themes",
       region(load("OVG-L-vol-40"), 586, 160, 618, 320) ==
       region(load("OVG-D-vol-40"), 586, 160, 618, 320))
    # =========================================================== SH
    def hint_lines(tag):
        return re.findall(r"x7fe: hints (.*)", log(tag + ".err") or "")

    for T in ("L", "D"):
        h = hint_lines("sh" + T.lower())
        want = ["[DPAD CHANGE] [B BACK] [A CHANGE]",   # the cards
                "[DPAD CHANGE] [B BACK]",              # the brightness bar
                "[DPAD CHANGE] [B BACK] [A CHANGE]",   # Auto-dim, Auto-sleep,
                                                       # Reduce motion (the
                                                       # same line: not said
                                                       # again)
                "[B BACK] [A CHANGE]"]                 # its radio list
        i = h.index(want[0]) if want[0] in h else -1
        ck("SH %s: the hints follow the focused row (%s)" % (T, h[-8:]),
           i >= 0 and h[i:i + 4] == want)
        dim, sleep = load("SH-%s-dim" % T), load("SH-%s-sleep" % T)
        ck("SH %s: the focus moves from one choice row to the next (%d px)"
           % (T, diff(region(dim, 380, 170, 640, 260),
                      region(sleep, 380, 170, 640, 260))),
           diff(region(dim, 380, 170, 640, 260),
                region(sleep, 380, 170, 640, 260)) > 200)
        # Auto-dim (centre y 424): unfocused while the cards have the
        # focus, focused next; "< value >" either way, in the same place
        pal = LIGHT if T == "L" else DARK
        cards = load("SH-%s-cards" % T)

        def choice_cols(im, cy=424):
            bg = px_at(im, 5, cy)
            xs = [x for x in range(380, 630)
                  if any(px_at(im, x, y) != bg for y in range(cy - 12,
                                                              cy + 13))]
            return (min(xs), max(xs)) if xs else None
        cu, cf = choice_cols(cards), choice_cols(dim)
        ck("SH %s: a choice row shows < value > focused or not, in the "
           "same columns (nothing moves with the focus: %s, %s)"
           % (T, cu, cf), cu is not None and cu == cf and cu[0] < 560)
        ck("SH %s: its arrows: the secondary grey unfocused, the accent "
           "focused (%s, %s)" % (T, px_at(cards, 616, 424),
                                 px_at(dim, 616, 424)),
           cu is not None and
           px_at(cards, 616, 424) == pal["ink2"] and
           px_at(dim, 616, 424) == pal["accent"] and
           px_at(cards, cu[0] + 4, 424) == pal["ink2"] and
           px_at(dim, cu[0] + 4, 424) == pal["accent"])
        ck("SH %s: the D-pad's round icon is drawn in the hint line" % T,
           region(load("SH-%s-cards" % T), 300, 448, 640, 472) !=
           region(load("SH-%s-sleep" % T), 300, 448, 640, 472))
    ck("Right on the last choice (5 min) goes round to the first: Never, "
       "asked of x7-hwmon (%r)" % (log("sh_wrap_r.req"),),
       "dim_after_s=0" in (log("sh_wrap_r.req") or "") and
       load("SH-dim-wrapped") != load("SH-dim-last"))
    ck("Left on 5 min: 2 min, asked at once (%r)" % (log("sh_left.req"),),
       "dim_after_s=120" in (log("sh_left.req") or ""))
    ck("Left on the first choice (Reduce motion Off) goes round to Max, "
       "saved", "reduce_motion=2" in (log("sh_motion.cfg") or ""))
    ho = hint_lines("sh_other")
    ck("a switch still says TOGGLE, a row that opens a page OPEN, the "
       "Cartridge colors choice the D-pad CHANGE and A CHANGE (%s)" % ho,
       "[B BACK] [A TOGGLE]" in ho and "[B BACK] [A OPEN]" in ho and
       "[DPAD CHANGE] [B BACK] [A CHANGE]" in ho and
       load("SH-custom") != load("SH-custom-r"))
    ck("no choice row says A OPEN (Display and Customization, both "
       "themes: the choices say A CHANGE)",
       not any("[DPAD CHANGE] [B BACK] [A OPEN]" in h
               for t in ("shl", "shd", "sh_other") for h in hint_lines(t)))
    ck("a row that opens a page says A OPEN, never A CONFIRM (CONFIRM is "
       "for real confirmations; %s)" % ho,
       "[B BACK] [A CONFIRM]" not in ho)

    # =========================================================== EG
    def eg_err(tag):
        return log(tag + ".err") or ""

    def model(im):
        return region(im, 200, 74, 440, 330)

    for T in ("L", "D"):
        e = eg_err("eg" + T.lower())
        h = re.findall(r"x7fe: hints (.*)", e)
        i = h.index("[B BACK] [A PUNCH]") if "[B BACK] [A PUNCH]" in h \
            else -1
        ck("EG %s: five presses on X7 Game version open it; the row says "
           "nothing about A (%s)" % (T, h[max(0, i - 2):i + 1]),
           "x7fe: egg open" in e and i >= 2 and
           h[i - 2:i] == ["[DPAD MOVE] [B BACK] [A OPEN]", "[B BACK]"])
        says = re.findall(r"egg say (\d)", e)
        ck("EG %s: it speaks: Ow, the player, Not right now, then Ok! "
           "Fine! (%s)" % (T, says), says == ["1", "2", "3", "4"])
        moods = re.findall(r"egg punch n=(\d+) mood=(\d)", e)
        # the first punch, its bubbles (it calms down meanwhile), then
        # four in a row: a sadder face each, crying at the fourth
        ck("EG %s: every punch a sadder face, crying after four in a row; "
           "after Ok! Fine! no more punches (%s)" % (T, moods),
           moods[:5] == [("1", "1"), ("2", "1"), ("3", "2"), ("4", "3"),
                         ("5", "4")] and moods[-1][0] == "10" and
           len(moods) == 10)
        op, rk, ow = (load("EG-%s-%s" % (T, s)) for s in ("open", "rock",
                                                           "ow"))
        ck("EG %s: a punch rocks it (a frame between) and changes its "
           "face" % T, model(rk) != model(ow) and model(ow) != model(op))
        ck("EG %s: crying after five punches, smiling again when left "
           "alone (%d px from the start)"
           % (T, diff(model(load("EG-%s-calm" % T)), model(op))),
           model(load("EG-%s-cry" % T)) != model(ow) and
           model(load("EG-%s-calm" % T)) == model(op))
        bubbles = [region(load("EG-%s-%s" % (T, s)), 0, 74, 640, 450)
                   for s in ("ow", "player", "notnow", "okfine")]
        ck("EG %s: each line in its own bubble" % T, len(set(bubbles)) == 4)
        ck("EG %s: the game: its title, a start, bolts caught, a crash "
           "with a score" % T, "egg game start" in e and "egg bolt" in e
           and re.search(r"egg crash score=([1-9]\d*)", e) is not None)
        best = re.search(r"egg crash score=(\d+) best=(\d+)", e)
        ck("EG %s: the best score kept in x7-settings.cfg (%s)"
           % (T, best and best.group(2)),
           best is not None and ("egg_best=%s" % best.group(2)) in
           (log("eg%s.cfg" % T.lower()) or ""))
        ck("EG %s: the game moves (two moments differ), its game-over "
           "panel" % T, load("EG-%s-play" % T) != load("EG-%s-play2" % T)
           and load("EG-%s-over" % T) != load("EG-%s-play2" % T))
    # the faces: lines, one after the other, and the game's three
    def sprite_face(im):
        # the player in the handheld colour set: the default shell
        # (handheld.c's transparent purple)
        body = q565(0x8C, 0x7B, 0xD6)
        ys = [y for y in range(70, 440) if px_at(im, 170, y) == body]
        y0 = min(ys) if ys else 70
        return region(im, 155, y0 + 5, 186, y0 + 28)

    for T in ("L", "D"):
        e = eg_err("egf" + T.lower())
        seen = []
        for k in re.findall(r"egg face model=(\d)", e):
            if k not in seen:
                seen.append(k)
        fs = [model(load("EG-%s-f%d" % (T, i))) for i in range(5)]
        ck("EG %s: smile, neutral, worried, sad, crying: a face a punch, "
           "each its own (%s)" % (T, seen),
           seen == ["0", "1", "2", "3", "4"] and len(set(fs)) == 5)
        ck("EG %s: the tears run (two moments of crying differ by %d px)"
           % (T, diff(fs[4], model(load("EG-%s-f4b" % T)))),
           0 < diff(fs[4], model(load("EG-%s-f4b" % T))) < 3000)
        gf = re.findall(r"egg face game=(\d)", e)
        sp = [sprite_face(load("EG-%s-%s" % (T, s)))
              for s in ("gsmile", "gworried", "gcry")]
        ck("EG %s: the game's sprite: ^‿^ flying, >_< by a stack, T_T on "
           "the crash, its own each (%s)" % (T, gf),
           gf[:1] == ["0"] and "2" in gf and gf[-1] == "4" and
           len(set(sp)) == 3)
        cry, over = load("EG-%s-gcry" % T), load("EG-%s-gover" % T)
        ck("EG %s: the crash's face first, the panel after it" % T,
           diff(region(cry, 90, 150, 550, 330),
                region(over, 90, 150, 550, 330)) > 5000 and
           "egg crash" in e)
    ck("EG: no game on the card: Play a random game says so",
       "x7fe: toast There are no games in your library yet." in
       eg_err("eg_empty") and "open game" not in eg_err("eg_empty"))
    # Reduce motion Max: the rock is the answer to the press, it plays
    def rock_ms(tag):
        t = eg_err(tag)
        p = re.search(r"egg punch n=1 mood=\d t=(\d+)", t)
        s = re.search(r"egg rock still t=(\d+)", t)
        return int(s.group(1)) - int(p.group(1)) if p and s else None
    def body(im):
        # the model alone: left of the R36S's bubbles, above the player's
        return region(im, 210, 74, 396, 300)

    r0, r1, r2 = (body(load("EG-rm-%s" % s)) for s in ("0", "1", "2"))
    rest, rest2 = body(load("EG-rm-rest")), body(load("EG-rm-rest2"))
    ck("EG: Reduce motion Max: a punch rocks it (two moments of the rock "
       "differ, and differ from the rest after it)",
       r1 != r2 and r1 != rest and r2 != rest and r0 != r1)
    ck("EG: Reduce motion Max: the rock lasts as long as without Reduce "
       "motion (%s ms, %s ms)" % (rock_ms("eg_rm"), rock_ms("egl")),
       rock_ms("eg_rm") is not None and rock_ms("egl") is not None and
       rock_ms("eg_rm") >= 300 and
       abs(rock_ms("eg_rm") - rock_ms("egl")) <= 70)
    ck("EG: Reduce motion Max: at rest it stands still (the face changed "
       "by the punch, nothing moving)", rest == rest2 and rest != r0)
    g1, g2 = load("EG-rm-g1"), load("EG-rm-g2")
    ck("EG: Reduce motion Max: the game after it moves as always",
       "egg game start" in eg_err("eg_rm") and g1 != g2 and
       region(g1, 150, 70, 190, 440) != region(g2, 150, 70, 190, 440))
    er = eg_err("eg_rand")
    m = re.search(r"egg random (\S+)", er)
    ck("EG: Play a random game: a game of the library opens and starts the "
       "normal way, the egg's memory given back first (%s)"
       % (m and m.group(1)),
       m is not None and "open game" in er and "launching" in er and
       er.find("egg released") < er.find("launching"))
    shots = []
    for lang in ("de", "ja"):
        shots += re.findall(r"x7fe: snapshot (EG-\S+) missing=(\d+)",
                            eg_err("eg_" + lang))
    ck("EG in German and Japanese: %d pictures, every character found (%s)"
       % (len(shots), [s for s in shots if s[1] != "0"]),
       len(shots) == 14 and all(x == "0" for _, x in shots))

    # =========================================================== ST
    def st_err(tag):
        return log(tag + ".err") or ""

    def st_files(tag):
        return set((log(tag + ".files") or "").split("\n"))

    STBG = {"L": q565(0xE6, 0xE8, 0xEE), "D": q565(0x12, 0x12, 0x14)}
    # the Storage page itself is the owner's frame: the theme's page
    MAINBG = {"L": q565(255, 255, 255), "D": q565(0x12, 0x12, 0x14)}

    def lum(c):
        return c[0] * 3 + c[1] * 6 + c[2]

    def bar(im):
        return region(im, 100, 74, 540, 200)

    def legend(im):
        return region(im, 40, 196, 600, 290)

    for T, th in (("L", LIGHT), ("D", DARK)):
        n = "Storage %s" % T
        m = load("ST-%s-main" % T)
        ck("%s: the page white as in the owner's frame (dark: the "
           "theme's), the header's too (%s, %s)"
           % (n, px_at(m, 400, 4), px_at(m, 400, 66)),
           px_at(m, 400, 4) == MAINBG[T] and px_at(m, 400, 66) == MAINBG[T])
        g = load("ST-%s-games" % T)
        ck("%s: its sub-pages keep their own colour (%s)"
           % (n, px_at(g, 400, 4)),
           px_at(g, 400, 4) == STBG[T] and px_at(g, 400, 66) == STBG[T])
        e = st_err("st" + T.lower())
        h = re.findall(r"x7fe: hints (.*)", e)
        ck("%s: the hints: the D-pad's ◄► CATEGORY, B BACK, A OPEN (and "
           "X OPTIONS, the clean-ups) (%s)" % (n, h[:3]),
           "[DPAD-H CATEGORY] [X OPTIONS] [B BACK] [A OPEN]" in h)
        # the ◄► pill as in the mock-up: 34 x 20 in the hint-button grey,
        # two triangles in the ink 8 px apart (the cross's circle is 20)
        pal = LIGHT if T == "L" else DARK
        xs = [x for x in range(200, 640) if px_at(m, x, 460) == pal["surface"]]
        x0 = xs[0] - 1 if xs else -100
        ck("%s: the CATEGORY hint is the ◄► pill (34 x 20, at x %d)"
           % (n, x0), xs != [] and
           px_at(m, x0 + 11, 460) == pal["ink"] and
           px_at(m, x0 + 22, 460) == pal["ink"] and
           px_at(m, x0 + 17, 460) == pal["surface"] and
           px_at(m, x0 + 5, 460) == pal["surface"] and
           px_at(m, x0 + 28, 460) == pal["surface"] and
           px_at(m, x0 + 32, 460) == pal["surface"] and
           px_at(m, x0 + 17, 451) == pal["surface"] and
           px_at(m, x0 + 17, 468) == pal["surface"] and
           px_at(m, x0 + 34, 460) != pal["surface"] and
           px_at(m, x0 + 17, 449) != pal["surface"])
        ck("%s: the picked category's 16 px swatch at (10, 346) (%s)"
           % (n, px_at(m, 18, 354)),
           px_at(m, 18, 354) == q565(0xF7, 0xCB, 0x31) and
           px_at(m, 18, 344) != px_at(m, 18, 354))
        # the shelf's front edge as in the owner's render: the top till
        # y 325, the darker face from 326
        ck("%s: the shelf's front as deep as in the owner's render "
           "(%s at y 318, %s at y 334)" % (n, px_at(m, 600, 318),
                                          px_at(m, 600, 334)),
           lum(px_at(m, 600, 318)) > lum(px_at(m, 600, 334)) + 150 and
           lum(px_at(m, 600, 300)) > lum(px_at(m, 600, 334)) + 150)
        fronts = re.findall(r"storage front (.*)", e)
        ck("%s: the figure: 37.8 GB used, of 64 GB, 26.2 GB free (%s)"
           % (n, fronts[:1]),
           "37.8GB used | of 64 GB · 26.2 GB free" in fronts)
        sv0 = load("ST-%s-saves" % T)
        ck("%s: a pick changes the left (the category), not the figure"
           % n, region(m, 10, 340, 340, 400) != region(sv0, 10, 340, 340,
                                                        400) and
           region(m, 380, 330, 640, 425) == region(sv0, 380, 330, 640, 425))
        sv, mid = load("ST-%s-saves" % T), load("ST-%s-slide-mid" % T)
        ck("%s: Right picks Saves: the drawers move, the pill moves "
           "(%d, %d px)" % (n, diff(bar(m), bar(sv)), diff(legend(m),
                                                          legend(sv))),
           diff(bar(m), bar(sv)) > 300 and diff(legend(m), legend(sv)) > 300)
        ck("%s: the drawer slides: a frame between the two" % n,
           bar(mid) != bar(m) and bar(mid) != bar(sv))
        ck("%s: Left again: the page as it was, the shelf rebuilt in part "
           "only (%d px differ)" % (n, diff(load("ST-%s-games-back" % T), m)),
           load("ST-%s-games-back" % T) == m)
        fr, fa = load("ST-%s-free" % T), load("ST-%s-free-a" % T)
        ck("%s: Free picked: no A in the hints, A does nothing" % n,
           region(fr, 560, 448, 640, 472) != region(m, 560, 448, 640, 472)
           and fr == fa)
        g = load("ST-%s-games" % T)
        ck("%s: Storage > Games: the biggest game picked, its media on the "
           "shelf" % n, px_at(g, 200, 86) == th["sel"] and
           diff(region(g, 404, 74, 640, 260),
                region(load("ST-%s-games-mario" % T), 404, 74, 640, 260))
           > 2000)
        acts = re.findall(r"storage confirm action=(\d)", st_err("st" +
                                                                T.lower()))
        ck("%s: each choice has its own confirmation (game, states, all; "
           "cache, old states): %s" % (n, acts),
           acts == ["2", "3", "4", "0", "1"])
        texts = [region(load("ST-%s-%s" % (T, s)), 90, 150, 550, 330)
                 for s in ("gconfirm", "sconfirm", "aconfirm", "cconfirm",
                           "oconfirm")]
        ck("%s: and every confirmation says something else" % n,
           len(set(texts)) == 5)
        fl = st_files("st" + T.lower())
        ck("%s: nothing deleted while every choice was cancelled" % n,
           "./roms/snes/mario.smc" in fl and "./saves/snes/mario.state" in fl
           and "./system/retroarch/cache/core.tmp" in fl)
        for s in ("saves-list", "music", "photos", "bios", "system"):
            im = load("ST-%s-%s" % (T, s))
            ck("%s: %s opens (%d px differ from the Storage page)"
               % (n, s, diff(im, m)), diff(im, m) > 20000)
    # the deletes do what their confirmation says
    f1, f2, f3 = st_files("st_del1"), st_files("st_del2"), st_files("st_del3")
    ck("Delete the game, keep its saves: zelda.smc gone, zelda.srm kept",
       "./roms/snes/zelda.smc" not in f1 and "./saves/snes/zelda.srm" in f1)
    mstates = {"./saves/snes/mario." + s for s in
              ("state", "state1", "state1.png", "state2", "state3", "state4",
               "state.auto")}
    ck("Delete its save states: mario's states (and the picture) gone, the "
       "game and mario.srm kept", not (mstates & f2) and
       "./saves/snes/mario.srm" in f2 and "./roms/snes/mario.smc" in f2)
    ck("Delete the game, saves and states: all of mario gone, zelda's "
       "kept", not (mstates & f3) and "./saves/snes/mario.srm" not in f3 and
       "./roms/snes/mario.smc" not in f3 and "./saves/snes/zelda.srm" in f3)
    fc = st_files("st_clean")
    ck("Clear the cache: RetroArch's cache and logs gone, its thumbnails "
       "and the storage cache kept",
       not {"./system/retroarch/cache/core.tmp",
            "./system/retroarch/logs/retroarch.log"} & fc and
       "./system/retroarch/thumbnails/snes/a.png" in fc and
       "./system/x7-storage.cache" in fc)
    # the strict state names; child mode's saves never touched
    ck("Delete its save states: mario.state.auto goes, "
       "mario.statement.srm (a save, not a state) stays",
       "./saves/snes/mario.state.auto" not in f2 and
       "./saves/snes/mario.statement.srm" in f2 and
       "./saves/snes/mario.statement.srm" in f3)
    child = {"./saves-child/snes/mario.srm", "./saves-child/snes/mario.state1"}
    ck("child mode's saves stay through every delete and clean-up",
       child <= f1 and child <= f2 and child <= f3 and child <= fc)
    ck("child mode's saves counted within Saves (%s)"
       % re.findall(r"scan done changed=\d+ (child=\S+)", st_err("st_del2")),
       "child=2/2105344" in st_err("st_del2"))
    # Saves > Child mode: mario's child copies by game, its files (the
    # save, then the state), the state deleted from there alone
    ce = st_err("st_child")
    fch = st_files("st_child")
    ck("Saves > Child mode lists mario with its child save and state (%s)"
       % re.findall(r"storage child (.*)", ce)[:1],
       re.search(r"storage child games=1 none=0 all=2/2105344: "
                 r"mario\.smc=1/1", ce) is not None)
    ck("mario's child files: the save, then the state",
       "storage cgame roms/snes/mario.smc rows=2: mario.srm S:mario.state1"
       in ce)
    ck("the child state deleted from there; the child save, the parent's "
       "state and the game stay",
       "./saves-child/snes/mario.state1" not in fch and
       "./saves-child/snes/mario.srm" in fch and
       "./saves/snes/mario.state1" in fch and "./roms/snes/mario.smc" in fch)
    d2 = st_err("st_del2")
    dry = re.search(r"storage dry action=3 files=(\d+) bytes=(\d+)", d2)
    done = re.search(r"storage freed action=3 bytes=(\d+) files=(\d+)", d2)
    ck("Delete its save states: the confirmation's numbers are a dry run, "
       "the delete frees exactly that (%s, %s)"
       % (dry and dry.groups(), done and done.groups()),
       dry is not None and done is not None and dry.group(1) == "7" and
       dry.group(1) == done.group(2) and dry.group(2) == done.group(1))
    ck("a \"Deleting...\" frame before the work, a \"Counting...\" one "
       "before the dry run",
       d2.find("storage busy 3") >= 0 and
       d2.find("storage busy 3") < d2.find("storage freed") and
       d2.find("storage busy 2") < d2.find("storage dry"))
    d3 = st_err("st_del3")
    ck("Delete the game, saves and states: the game first, one toast for "
       "both (%s)" % re.findall(r"x7fe: toast (.*)", d3)[-1:],
       re.search(r"x7fe: toast Deleted .+, its saves and states: .+ freed",
                 d3) is not None)
    fo = st_err("st_folder")
    ck("a game in a folder: its confirmations say so (%s)"
       % re.findall(r"storage confirm action=\d folder=\d", fo),
       "storage confirm action=2 folder=1" in fo and
       "storage confirm action=4 folder=1" in fo and
       load("ST-folder-confirm") != load("ST-folder-all"))
    frf = re.findall(r"storage front (.*)", st_err("st_fr"))
    ck("in French: the units and the decimal comma (%s)" % frf[:1],
       "37,8Go utilisés | sur 64 Go · 26,2 Go libres" in frf)
    ck("Delete old save states: the newest 3 stay, the 3 older go, one "
       "with its picture", {"./saves/snes/mario.state2",
                         "./saves/snes/mario.state3",
                         "./saves/snes/mario.state4"} <= fc and
       not {"./saves/snes/mario.state", "./saves/snes/mario.state1",
            "./saves/snes/mario.state1.png",
            "./saves/snes/mario.state.auto"} & fc)
    ck("the clean-ups' toasts: 3 old save states (not 4 files)",
       re.search(r"freed action=1 bytes=\d+ files=3\b", st_err("st_clean"))
       is not None)
    fl = st_files("st_leave")
    ck("a delete confirmed, the tab left at once: done all the same (%s)"
       % ("finished on leaving" if "storage delete finished on leaving"
          in st_err("st_leave") else "before leaving"),
       not (mstates & fl) and "./saves/snes/mario.srm" in fl and
       "storage freed action=3" in st_err("st_leave"))
    # a scan running while the pages are used
    sl = st_err("st_slow")
    rel = re.findall(r"storage released held=(-?\d+) shelf=(-?\d+)", sl)
    ck("a slow scan: the pages while it runs, closed and opened again, the "
       "tab left and back (%d releases %s), then it ends" % (len(rel), rel),
       "cache=0 scanning=1" in sl and len(rel) >= 2 and
       all(r == ("0", "0") for r in rel) and "storage scan done" in sl and
       diff(load("ST-scan-main"), load("ST-scan-done")) > 0)
    # the cache
    ck("the cache is written (%s)" % (log("st_cache1.cache") or "").strip(),
       "x7-storage.cache" in (log("st_cache1.cache") or "") and
       "No such" not in (log("st_cache1.cache") or ""))
    c2 = st_err("st_cache2")
    ck("the next start shows the cached result at once, its own scan still "
       "running behind it (%d px differ under the breadcrumb)"
       % diff(region(load("ST-cache2"), 0, 70, 640, 480),
              region(load("ST-cache1"), 0, 70, 640, 480)),
       "cache=1" in c2 and "storage scan done" not in c2 and
       region(load("ST-cache2"), 0, 70, 640, 480) ==
       region(load("ST-cache1"), 0, 70, 640, 480))
    # memory
    mm = st_err("st_mem")
    rel = re.findall(r"storage released held=(-?\d+) shelf=(-?\d+)", mm)
    ck("everything the Storage pages hold goes: the tab left, the page "
       "closed, a game opened (%s)" % (rel,),
       len(rel) >= 3 and all(r == ("0", "0") for r in rel))
    ck("A on a game in Storage > Games opens it on the Games page",
       "open game psx / Chrono Cross" in mm)
    ck("Reduce motion Max: the drawer is out at once",
       load("ST-rm-1") == load("ST-rm-2"))
    shots = []
    for lang in ("de", "ja"):
        shots += re.findall(r"x7fe: snapshot (ST-\S+) missing=(\d+)",
                            st_err("st_" + lang))
    ck("Storage in German and Japanese: %d pictures, every character "
       "found (%s)" % (len(shots), [s for s in shots if s[1] != "0"]),
       len(shots) == 12 and all(m == "0" for _, m in shots))

    # ======================================================== EMPTY
    def diag(im):
        return region(im, 0, 180, 640, 440)

    # as many folders as systems.txt has systems
    systxt = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                          "..", "br2-external", "board", "r36sx", "overlay",
                          "usr", "share", "x7game", "systems.txt")
    nsys = sum(1 for l in open(systxt) if l.strip() and not l.startswith("#"))
    for T in ("L", "D"):
        e = log("empty%s.err" % T) or ""
        ck("EMPTY %s: systems.txt's folders, sorted, as many rows as fit, "
           "gba the drop target fourth from the top: %s"
           % (T, re.findall(r"emptyhome folders (.*)", e)[:1]),
           "emptyhome folders %d, rows 8 from fds, into gba (row 3)" % nsys
           in e)
        ck("EMPTY %s: A SCAN AGAIN is the hint" % T,
           "x7fe: hints [A SCAN AGAIN]" in e)
        pics = [load("EMPTY-%s-%d" % (T, i)) for i in range(3)]
        ck("EMPTY %s: the file moves into its folder (three moments)" % T,
           len(set(diag(p) for p in pics)) == 3 and
           region(pics[0], 0, 74, 640, 170) == region(pics[1], 0, 74, 640, 170))
        stats = [(int(a), int(b), int(c)) for a, b, c in re.findall(
            r"t=(\d+) s: \d+ frames, (\d+) redrawn, [\d.]+ ms CPU per frame, "
            r"(\d+) full", e)]
        late = [s for s in stats if s[0] >= 2]
        ck("EMPTY %s: animated, its rows only: no full frame once up (%s)"
           % (T, late[:3]), late and all(f == 0 and r > 10 for _, r, f in late))
    ck("EMPTY: the rows-only frames are the whole frames",
       all(load("EMPTY-L-%d" % i) == load("EMPTYF-L-%d" % i) for i in range(3)))
    ck("EMPTY: Reduce motion Max: still",
       load("EMPTY-max-0") == load("EMPTY-max-1"))
    ck("EMPTY: Reduce motion Mild: it moves, the way shorter than Off's",
       diag(load("EMPTY-mild-0")) != diag(load("EMPTY-mild-1")))
    LANGS9 = ("de", "ja", "zh-CN", "ru", "fr", "es", "it", "pt-BR", "ar",
              "id", "tl", "vi", "th", "cnr", "uk")
    shots = []
    for lang in LANGS9:
        shots += re.findall(r"x7fe: snapshot (EMPTY-\S+) missing=(\d+)",
                            log("empty_%s.err" % lang) or "")
    ck("EMPTY in every language: every character found (%s)"
       % [s for s in shots if s[1] != "0"],
       len(shots) == 15 and all(m == "0" for _, m in shots))

    def ink_span(im, y0, y1):
        """the leftmost and rightmost pixel unlike the page in rows
        y0..y1, (0, 0) when there is none"""
        bg = px_at(im, 5, y0)
        xs = [x for y in range(y0, y1) for x in range(0, 640)
              if px_at(im, x, y) != bg]
        return (min(xs), max(xs)) if xs else (0, 0)

    spans = {}
    for lang in LANGS9:
        im = load("EMPTY-%s" % lang)
        l1, l2 = ink_span(im, 88, 104), ink_span(im, 110, 124)
        spans[lang] = (l1[1] - l1[0], l2[1] - l2[0])
    ck("EMPTY: the subtitle on two lines splits them evenly, one line "
       "otherwise (widths %s)" % spans,
       all(b == 0 or min(a, b) >= 0.6 * max(a, b)
           for a, b in spans.values()))
    if log("empty_found.err") is not None:
        st, fo = log("empty_still.err") or "", log("empty_found.err") or ""
        ck("EMPTY: SCAN AGAIN: a \"Scanning for games...\" frame, then the "
           "card read again: still none says so",
           0 <= st.find("emptyhome scanning frame") <
           st.find("emptyhome rescan found=0") and
           "x7fe: toast Still no games on the card" in st)
        low = [int(v) for v in re.findall(r"emptyhome moving rows to (\d+)",
                                          log("emptyL.err") or "")]
        ck("EMPTY: the moving file stays clear of the toast's place (its "
           "rows end at %s, the toast starts at about 396)"
           % (max(low) if low else None), low and max(low) <= 380)
        ck("EMPTY: games copied meanwhile: SCAN AGAIN finds them, Home "
           "shows them (%s)" % re.findall(r"rescan found=\d systems=\d+", fo),
           "emptyhome rescan found=1 systems=1" in fo and
           diag(load("EMPTY-found")) != diag(load("EMPTY-L-0")) and
           "x7fe: hints [START SEARCH] [X OPTIONS] [A OPEN]" in fo)
    else:
        ck("EMPTY: the SCAN AGAIN runs happened (empty_found)", False)
    nd = {n: load("NODATA-%s" % n) for n in ("none", "mounted", "lost", "long")}
    ck("NODATA: X7DATA not there: the start script's reason under the "
       "subtitle, none without one or for a card that is mounted",
       nd["none"] == nd["mounted"] and
       ink_span(nd["none"], 140, 400) == (0, 0) and
       ink_span(nd["lost"], 144, 160) != (0, 0))
    ends = {n: max([y for y in range(140, 400)
                    if ink_span(nd[n], y, y + 1) != (0, 0)] or [0])
            for n in ("lost", "long")}
    ck("NODATA: the reasons are whole, above the \"Scanning\" panel or a few "
       "lines more (last rows %s), every character found" % ends,
       160 < ends["lost"] < 250 and 160 < ends["long"] < 250 and
       all(re.findall(r"x7fe: snapshot NODATA-\S+ missing=0",
                      log("nodata_%s.err" % n) or "") for n in nd))

    # =========================================================== DV
    for T in ("L", "D"):
        f = log("dv%s.devopts" % T) or ""
        ck("DV %s: the switches read the file as the system does (blanks, "
           "CR) and rewrite it whole: USB shell off, boot text on (%r)"
           % (T, f), f == "usb_shell=off\nboot_console=on\n")
        ck("DV %s: the rows drawn, the two switches flipped" % T,
           load("DV-%s-page" % T) != load("DV-%s-toggled" % T))
    ck("DV: no file: the defaults (the USB shell OFF); one switch writes "
       "both (%r)" % log("dvnone.devopts"),
       log("dvnone.devopts") == "usb_shell=off\nboot_console=on\n")
    ck("DV: no file: the USB debug shell row is drawn off, and flipped "
       "when it is switched on",
       load("DV-defaults") is not None and
       load("DV-defaults") != load("DV-on"))
    ck("DV: switching it on from the default writes usb_shell=on (%r)"
       % log("dvon.devopts"),
       log("dvon.devopts") == "usb_shell=on\nboot_console=off\n")
    e = log("dvrep.err") or ""
    ck("DV: Create bug report: x7-bugreport run once, with no arguments "
       "(%r)" % (log("dvrep.args") or "").strip(),
       (log("dvrep.args") or "").strip() == "0" and
       e.count("bugreport rc=") == 1)
    sn, rc = e.find("snapshot DV-creating "), e.find("bugreport rc=")
    ck("DV: the row says Creating the report... on the screen before the "
       "report is made (a picture between A and the run)",
       0 <= e.rfind("[A SELECT]", 0, sn) and 0 <= sn < rc and
       region(load("DV-creating"), 0, 285, 640, 340) !=
       region(load("DV-saved"), 0, 285, 640, 340))
    ck("DV: saved: the toast names the file as the card shows it (%s)"
       % re.findall(r"x7fe: toast (.*)", e)[-1:],
       "x7fe: toast Bug report saved: x7game/logs/"
       "bugreport-20261209-120000.txt" in e)
    ck("DV: a report that failed (1) or could not run says so",
       "x7fe: toast Could not create the bug report" in
       (log("dvfail.err") or "") and "bugreport rc=1" in
       (log("dvfail.err") or "") and
       "x7fe: toast Could not create the bug report" in
       (log("dvnorun.err") or ""))
    ck("DV: Reset all settings: the file is gone, so the USB shell is off "
       "and the boot text at its default (%r)" % log("dvreset.devopts"),
       not log("dvreset.devopts") and
       "devopts reset" in (log("dvreset.err") or ""))
    ck("DV: Reset all settings with the USB shell ON: it is off after "
       "(the file is gone)",
       not log("dvreset2.devopts") and
       "devopts reset" in (log("dvreset2.err") or ""))

    return 1 if fails else 0


if __name__ == "__main__":
    try:
        rc = main()
    except (OSError, AssertionError, KeyError, IndexError, ValueError,
            TypeError) as e:
        print("FAIL: pgcheck2 stopped: %r" % (e,))
        rc = 1
    sys.exit(rc)
