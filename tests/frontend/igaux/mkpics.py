#!/usr/bin/env python3
"""mkpics - the fake framebuffers of the in-game menu tests, without
Pillow: the same shapes the PIL version drew (a sky gradient, the
ground, the boxes, the sun, a white border), so the scaler and the
in-game menu have something to look at. The label is a row of white
blocks standing in for the font: the F/OVG checks are relative
comparisons and do not read the label's pixels.

    mkpics.py <dir>   (writes dir/fb-plain, dir/fb-320, dir/fb-256)
"""
import os
import struct
import sys


def game(w, h, hue, label):
    """one page of the fake game: RGB bytes, w x h"""
    px = bytearray(w * h * 3)

    def fill(x0, y0, x1, y1, rgb):
        x0, y0 = max(0, x0), max(0, y0)
        x1, y1 = min(w, x1), min(h, y1)
        if x1 <= x0 or y1 <= y0:
            return
        line = bytes(rgb) * (x1 - x0)
        for y in range(y0, y1):
            px[(y * w + x0) * 3:(y * w + x1) * 3] = line

    def put(x, y, rgb):
        if 0 <= x < w and 0 <= y < h:
            i = (y * w + x) * 3
            px[i] = rgb[0]
            px[i + 1] = rgb[1]
            px[i + 2] = rgb[2]

    def outline(x0, y0, x1, y1, rgb):
        fill(x0, y0, x1, y0 + 1, rgb)
        fill(x0, y1 - 1, x1, y1, rgb)
        for y in range(max(0, y0), min(h, y1)):
            put(x0, y, rgb)
            put(x1 - 1, y, rgb)

    # the sky: a vertical gradient
    for y in range(h):
        t = y / h
        fill(0, y, w, y + 1,
             (int(90 + 130 * t) if hue else 40,
              int(170 - 60 * t),
              int(240 - 150 * t) if not hue else 90))
    s = w / 640
    # the ground
    fill(0, h - int(90 * s), w, h, (70, 150, 60))
    # the boxes
    for i in range(6):
        x0, x1 = int((40 + i * 105) * s), int((90 + i * 105) * s)
        y0, y1 = h - int(170 * s), h - int(90 * s)
        fill(x0, y0, x1, y1, (200, 110, 50))
        outline(x0, y0, x1, y1, (0, 0, 0))
    # the sun: a filled ellipse
    ex0, ey0, ex1, ey1 = int(470 * s), int(40 * s), int(580 * s), int(150 * s)
    cx, cy = (ex0 + ex1) / 2.0, (ey0 + ey1) / 2.0
    rx, ry = max((ex1 - ex0) / 2.0, 1), max((ey1 - ey0) / 2.0, 1)
    for y in range(ey0, ey1):
        for x in range(ex0, ex1):
            if ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1:
                put(x, y, (255, 220, 60))
    # the label: a row of white blocks standing in for the font
    x = int(60 * s)
    for ch in label:
        if ch != ' ':
            fill(x, int(60 * s), x + max(int(18 * s), 2),
                 int(60 * s) + max(int(30 * s), 4), (255, 255, 255))
        x += max(int(24 * s), 3)
    # the border
    outline(0, 0, w, h, (255, 255, 255))
    return px


def page(top_left, w, h):
    """what the scaler hides: the game at the top left, magenta around"""
    im = bytearray(b'\xff\x00\xff' * (640 * 480))
    for y in range(h):
        i = y * w * 3
        j = y * 640 * 3
        im[j:j + w * 3] = top_left[i:i + w * 3]
    return im


def raw(*pages):
    """the pages as the framebuffer sees them: 565, little endian"""
    out = bytearray()
    for im in pages:
        for i in range(0, len(im), 3):
            r, g, b = im[i], im[i + 1], im[i + 2]
            out += struct.pack('<H', ((r >> 3) << 11) | ((g >> 2) << 5)
                               | (b >> 3))
    return bytes(out)


d = sys.argv[1]
os.makedirs(d, exist_ok=True)
open(d + '/fb-plain', 'wb').write(
    raw(game(640, 480, 0, 'GAME 640x480'),
        game(640, 480, 1, 'OTHER PAGE')))
open(d + '/fb-320', 'wb').write(
    raw(page(game(320, 240, 1, 'HIDDEN PAGE'), 320, 240),
        page(game(320, 240, 0, 'GAME 320x240'), 320, 240)))
open(d + '/fb-256', 'wb').write(
    raw(page(game(256, 224, 0, 'GAME 256x224'), 256, 224),
        page(game(256, 224, 1, 'other'), 256, 224)))
