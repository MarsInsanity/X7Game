#!/usr/bin/env python3
"""
remote_check - pixel checks on the RDOT snapshots (PPM P6, 640x480): the
corner dot is in its own 8x8 box (x 15..22, y 40..47; frame.c's
DOT_X0/Y0/W/H), in the accent colour while /run/x7-remote.state says
connected, the page colour otherwise. The box stops at row 47: the
breadcrumb below it starts at 48 (nav.c's CRUMB_TOP), so the two never
touch. The screen is otherwise the same between the shots: the dot's first
and last frames are whole ones (ui_seq), so everything outside the box must
be identical.

    remote_check.py <shots dir>   (the PPMs of the run)
"""
import os
import sys

OUT = None
fails = 0
# the box, and one row/col of margin the dot's circle stays inside
BOX = (15, 40, 23, 48)			# x0, y0, x1, y1 (right, bottom excluded)
# the default accent (purple) through the 565 round trip
ACCENT = (74, 65, 173)


def load(name):
    with open(os.path.join(OUT, name + ".ppm"), "rb") as f:
        data = f.read()
    parts = data.split(b"\n", 3)
    if parts[0] != b"P6" or parts[1] != b"640 480" or parts[2] != b"255":
        raise ValueError("not a P6 640x480: " + name)
    return parts[3]


def px(img, x, y):
    i = (y * 640 + x) * 3
    return img[i], img[i + 1], img[i + 2]


def in_box(x, y):
    return BOX[0] <= x < BOX[2] and BOX[1] <= y < BOX[3]


def near(p, rgb, tol=12):
    return all(abs(p[i] - rgb[i]) <= tol for i in range(3))


def count_accent(img):
    n = 0
    for y in range(BOX[1], BOX[3]):
        for x in range(BOX[0], BOX[2]):
            if near(px(img, x, y), ACCENT):
                n += 1
    return n


def diff_outside(a, b):
    """the pixels that differ outside the dot's box"""
    n = 0
    first = None
    for y in range(480):
        for x in range(640):
            if in_box(x, y):
                continue
            pa, pb = px(a, x, y), px(b, x, y)
            if pa != pb:
                n += 1
                if first is None:
                    first = (x, y, pa, pb)
    return n, first


def check(name, cond, msg):
    global fails
    if cond:
        print("ok: %s" % name)
    else:
        print("FAIL: %s: %s" % (name, msg))
        fails += 1


def main():
    global OUT
    OUT = sys.argv[1]
    none = load("RDOT-none")
    on = load("RDOT-on")
    listening = load("RDOT-listening")
    dark = load("RDOT-dark")

    n = count_accent(none)
    check("RDOT none: no dot in the box", n == 0,
          "the box holds %d accent pixels" % n)
    n = count_accent(listening)
    check("RDOT listening: no dot in the box", n == 0,
          "the box holds %d accent pixels" % n)
    n = count_accent(on)
    # a 6 px dot in its 8 px box: 16 of its pixels are the accent to the
    # last bit (the rim is blended), so the floor is the dot, not a speck
    check("RDOT connected: the dot is up", n >= 12,
          "only %d accent pixels in the box" % n)
    check("RDOT connected: the dot is round",
          near(px(on, 19, 44), ACCENT), "the centre is not the accent")

    # a dot coming or going is a whole frame and nothing else: the screens
    # with and without it are the same outside the box
    d, first = diff_outside(none, on)
    check("RDOT on vs none: only the box changed", d == 0,
          "%d pixels differ outside the box, first at %s" % (d, first))
    d, first = diff_outside(none, listening)
    check("RDOT listening vs none: identical", d == 0,
          "%d pixels differ outside the box, first at %s" % (d, first))
    dark_none = load("RDOT-dark-none")
    d, first = diff_outside(dark_none, dark)
    check("RDOT dark on vs none: only the box changed", d == 0,
          "%d pixels differ outside the box, first at %s" % (d, first))
    n = 0
    for y in range(BOX[1], BOX[3]):
        for x in range(BOX[0], BOX[2]):
            if px(dark_none, x, y) != px(dark, x, y):
                n += 1
    check("RDOT dark: the dot is up there too", n >= 20,
          "only %d pixels of the box changed in the dark theme" % n)

    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
