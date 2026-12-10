#!/usr/bin/env python3
"""
pxcheck - pixel checks on the scenario snapshots (PPM P6, 640x480).
The snapshots cannot be viewed, so the screens are verified by their
pixels: the drawn content (dark text pixels), the colours the screens
use (the C_ACCENT caret and selected rows, the C_TRIG field and rows,
the C_MGREY placeholder) and the differences between related screens.
Prints one ok/FAIL line per check; exit 1 when any failed.

    pxcheck.py <shots dir> <name> [<name> ...]   (the PPMs of the run)
"""
import os
import sys

OUT = None	# the shots directory, argv[1]
fails = 0

# the 8-bit values the 565 colours come back as through fb_snapshot
ACCENT = (74, 65, 173)		# RGB(0x4F, 0x43, 0xAE)
TRIG = (181, 182, 231)		# RGB(0xB5, 0xB6, 0xE4)
MGREY = (112, 112, 112)		# RGB(0x70,0x70,0x70); through 565 it
				# comes back as (115,113,115), within tol 8
GREY = (217, 217, 217)		# the keyboard keys (0xD9D9D9)
WHITE = (255, 255, 255)


def load(name):
    with open(os.path.join(OUT, name + ".ppm"), "rb") as f:
        data = f.read()
    parts = data.split(b"\n", 3)
    if parts[0] != b"P6" or parts[1] != b"640 480" or parts[2] != b"255":
        raise ValueError("not a P6 640x480: " + name)
    return parts[3]


def near(px, rgb, tol=8):
    n = 0
    r0, g0, b0 = rgb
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


def diff(a, b):
    return sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3])


def region(px, x0, y0, x1, y1):
    """the rectangle [x0, x1) x [y0, y1) of a 640x480 frame"""
    w = 640
    return b"".join(px[(y * w + x0) * 3:(y * w + x1) * 3]
                    for y in range(y0, y1))


def ck(what, cond):
    global fails
    if cond:
        print("ok: %s" % what)
    else:
        print("FAIL: %s" % what)
        fails += 1


def main():
    global OUT
    args = sys.argv[1:]
    if not args:
        print("usage: pxcheck.py <shots dir> <name> [<name> ...]")
        return 1
    OUT = args[0]
    names = args[1:]
    imgs = {}
    for n in names:
        try:
            imgs[n] = load(n)
            if n.startswith(("sf", "h0", "i0")) or n == "boot":
                # the run F shots and the boot frame are mostly light
                # (keys, field, placeholder, white); the dark-pixel
                # count says nothing about them, the checks below do
                print("ok: snapshot %s is a P6 frame" % n)
            else:
                ck("snapshot %s is a drawn P6 frame" % n,
                   dark(imgs[n]) > 2000)
        except (OSError, ValueError, IndexError) as e:
            ck("snapshot %s is a P6 frame (%s)" % (n, e), False)
    if len(imgs) < len(names):
        return 1

    a01 = imgs["a01-home"]
    a02 = imgs["a02-search-kbd"]
    a03 = imgs["a03-results"]
    b02 = imgs["b02-psx-page"]
    b03 = imgs["b03-search-empty"]
    b04 = imgs["b04-panel"]
    c03 = imgs["c03-home"]
    d06 = imgs["d06-deleted"]
    d08 = imgs["d08-home"]
    e01 = imgs["e01-panel-home"]
    e02 = imgs["e02-emu-cycled"]
    e03 = imgs["e03-panel-game"]
    e04 = imgs["e04-emu-own"]
    f01 = imgs["f01-open"]
    f02 = imgs["f02-space"]
    f03 = imgs["f03-after-b"]
    f04 = imgs["f04-after-bb"]
    boot = imgs["boot"]

    # Home is mostly white background; the grey tiles never count as
    # "dark" (their channels sit above 100), so the tiles are counted
    # as non-white pixels and the text with the dark threshold.
    ck("Home has drawn text", dark(a01) > 3000)
    ck("Home has drawn tiles", nonwhite(a01) > 10000)
    ck("the search field shows the C_ACCENT caret",
       near(a02, ACCENT) > 20)
    ck("the results: the selected row has the C_TRIG background",
       near(a03, TRIG) > 1000)
    ck("the results: the selected row has C_ACCENT text",
       near(a03, ACCENT) > 100)
    ck("the empty search shows the C_MGREY placeholder",
       near(b03, MGREY) > 50)
    ck("the options panel covers the Game page",
       diff(b02, b04) > 20000)
    ck("Home after the delete differs from Home before it",
       diff(a01, c03) > 500)
    ck("Home after the snes delete differs from Home at the start",
       diff(a01, d08) > 500)
    ck("the delete confirmation page is drawn", dark(d06) > 3000)
    ck("the Home emulator row changed with Left",
       diff(e01, e02) > 100)
    ck("the Game emulator row changed with Right",
       diff(e03, e04) > 100)

    # the search page geometry: the field is the C_TRIG round-rect at
    # (40, 96, 560, 40), the result rows sit at y 148 and below; the
    # region counts pin the colours to those places, not to the whole
    # image (the header is C_TRIG too, and would pass a whole-image
    # count on its own)
    ck("the search field shows the C_ACCENT caret (field region)",
       near(region(a02, 40, 96, 600, 136), ACCENT) > 20)
    ck("the results: the selected row background (rows region)",
       near(region(a03, 40, 148, 600, 310), TRIG) > 1000)
    ck("the results: the selected row C_ACCENT text (rows region)",
       near(region(a03, 40, 148, 600, 310), ACCENT) > 50)

    # run F: the search page opens from Home, Y types a space, the
    # first B must delete the space and keep the page (a whitespace-only
    # query means B deletes), the second B closes it back to Home
    ck("the open search page shows the C_TRIG field",
       near(region(f01, 40, 96, 600, 136), TRIG) > 1500)
    ck("the open search page shows the C_MGREY placeholder",
       near(region(f01, 40, 96, 600, 136), MGREY) > 50)
    ck("the typed space keeps the C_TRIG field",
       near(region(f02, 40, 96, 600, 136), TRIG) > 1500)
    ck("the typed space took the placeholder away",
       near(region(f02, 40, 96, 600, 136), MGREY) < 50)
    ck("B on the space kept the search page (C_TRIG field)",
       near(region(f03, 40, 96, 600, 136), TRIG) > 1500)
    ck("B on the space brought the placeholder back",
       near(region(f03, 40, 96, 600, 136), MGREY) > 50)
    ck("the keyboard is still up after the delete (panel y 298..442)",
       near(region(f03, 20, 298, 620, 442), GREY) > 35000)
    ck("the second B closed the search: Home has no C_TRIG field",
       near(region(f04, 40, 96, 600, 136), TRIG) < 100)

    # the redesigned keyboard (runs H and I): the panel (#F0F0F4), the
    # focused key, Shift lit for one key and as Caps Lock (a bar), the
    # shifted number row, the focused Done key, the hint line
    PANEL = (239, 243, 247)
    SHIFTK = (28, 385, 108, 407)		# the Shift key's face
    DONEK = (518, 412, 612, 436)		# the Done key
    h01 = imgs["h01-search-empty"]
    h02 = imgs["h02-search-results"]
    h03 = imgs["h03-shift-one"]
    h04 = imgs["h04-caps-lock"]
    h05 = imgs["h05-shifted-numbers"]
    h06 = imgs["h06-done-focus"]
    h07 = imgs["h07-results-focus"]
    i01 = imgs["i01-rename-open"]
    i02 = imgs["i02-rename-auto"]
    ck("the keyboard sits on its soft panel",
       near(region(h01, 20, 298, 620, 442), PANEL, 3) > 10000)
    ck("nothing of the keyboard above its panel",
       near(region(h01, 0, 280, 640, 298), GREY) < 50)
    ck("the keys are C_GREY (Search, empty)",
       near(region(h01, 20, 298, 620, 442), GREY) > 35000)
    ck("the focused key (1) is C_ACCENT",
       near(region(h01, 28, 304, 80, 326), ACCENT) > 800)
    # the press's ripple (a light ink at 12 %) is still on it
    ck("the typed letter's key (e) is the focus: C_ACCENT",
       near(region(h02, 154, 331, 206, 353), ACCENT, 40) > 800)
    ck("the results show up above the panel",
       nonwhite(region(h02, 40, 148, 600, 274)) > 3000)
    ck("Shift is a grey special key when off",
       near(region(h02, *SHIFTK), TRIG) < 50)
    ck("one-shot Shift is lit in C_TRIG",
       near(region(h03, *SHIFTK), TRIG) > 1000)
    ck("one-shot Shift: no Caps Lock bar",
       near(region(h03, 60, 403, 76, 405), ACCENT) < 5)
    ck("Shift changed the key caps (E, not e)",
       diff(region(h02, 154, 331, 206, 353),
            region(h03, 154, 331, 206, 353)) > 20)
    ck("Caps Lock: Shift lit and the bar under its word",
       near(region(h04, *SHIFTK), TRIG) > 1000 and
       near(region(h04, 60, 403, 76, 405), ACCENT) >= 28)
    ck("shifted number row differs from the digits",
       diff(region(h05, 28, 304, 612, 326),
            region(h02, 28, 304, 612, 326)) > 300)
    # focused, it rises 2 px (the lift)
    ck("the focused Done is an outline on a light face",
       near(region(h06, 518, 410, 612, 436), TRIG) > 800 and
       near(region(h06, 518, 410, 612, 436), ACCENT) > 300)
    ck("Done is the accent colour when not focused",
       near(region(h02, *DONEK), ACCENT) > 1500 and
       near(region(h02, *DONEK), TRIG) < 50)
    ck("the results have the focus: no focused key, rows highlighted",
       near(region(h07, 28, 304, 516, 440), ACCENT) < 300 and
       near(region(h07, 40, 148, 600, 274), TRIG) > 1000)
    ck("Search hints are drawn (pills and circles)",
       near(region(h02, 300, 448, 640, 480), GREY) > 800)
    ck("Rename: Shift is off for a name ending in a letter",
       near(region(i01, *SHIFTK), TRIG) < 50)
    ck("Rename: the space lit Shift by itself",
       near(region(i02, *SHIFTK), TRIG) > 1000)
    ck("Rename hints are drawn",
       near(region(i02, 150, 448, 640, 480), GREY) > 800)

    # the boot frame: white with the loading line in C_MGREY at
    # y 232 (size 16), captured before the card is read
    ck("the boot frame shows the loading line in C_MGREY",
       near(region(boot, 0, 224, 640, 256), MGREY) > 50)
    ck("the boot frame is white around the line",
       nonwhite(boot) < 5000)

    # the launch build captures the black frame itself (main.c); run E
    # produces it, the check only runs when the file is there
    if os.path.exists(os.path.join(OUT, "black.ppm")):
        black = load("black")
        ck("the launch black frame is all black", dark(black) > 300000)
    else:
        print("note: no black.ppm (the launch run did not capture it)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
