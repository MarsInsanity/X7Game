# SPDX-License-Identifier: GPL-3.0-or-later
"""The Storage settings page, 640x480, as the frontend would draw it: the
header and hints exactly as ui.c draws them (Roboto from font_roboto.h,
the C_* colours of app.h), the shelf scene rendered at 640 wide, and the
page's own text on the shelf's front panel. Mock data: a 64 GB card.

The large number is Roboto Regular 48, which the frontend doesn't have yet
(font_roboto.h has 12, 15, 16 and 20): it comes from hero_37_8.png, drawn
from a Roboto TTF by bigtext.ps1."""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ledgerender as L  # noqa: E402
import shelftext as T  # noqa: E402
R = L.R

W, H = 640, 480
PAGE = (0xE6, 0xE8, 0xEE)          # a cool light grey, so the white shelf stands out
C_BLACK, C_WHITE = (0, 0, 0), (255, 255, 255)
C_ACCENT, C_TRIG = (0x4F, 0x43, 0xAE), (0xB5, 0xB6, 0xE4)
C_GREY, C_LGREY, C_MGREY = (0xD9, 0xD9, 0xD9), (0x9A, 0x9A, 0x9A), (0x70, 0x70, 0x70)
C_PANEL_2ND = (0x5C, 0x5E, 0x66)   # secondary text on the grey panel (C_MGREY is too light there)

SCENE_Y = 74                        # where the shelf scene starts on the screen
CAPACITY = 64.0
FOCUS = 'games'
FOCUS_COUNT = '412 games'

FONTS = T.load_fonts()
scr = [[list(PAGE) for _ in range(W)] for _ in range(H)]


# ---------------------------------------------------------------- gfx.c, in Python
def cover(x, y, c, a):
    if 0 <= x < W and 0 <= y < H and a > 0:
        a = min(1.0, a)
        p = scr[y][x]
        for k in range(3):
            p[k] = c[k] * a + p[k] * (1 - a)


def text_width(size, s):
    f = FONTS[size]
    return (sum(f.glyphs[ord(ch) - 32][5] for ch in s) + 32) >> 6


def text(x, top, size, c, s):
    f = FONTS[size]
    pen = x << 6
    for ch in s:
        off, w, h, xo, yo, adv = f.glyphs[ord(ch) - 32]
        gx = (pen + 32) >> 6
        gy = top + f.ascent + yo
        pen += adv
        for j in range(h):
            for i in range(w):
                a = f.alpha[off + j * w + i]
                if a:
                    cover(gx + xo + i, gy + j, c, a / 255.0)


def text_center(cx, top, size, c, s):
    text(cx - text_width(size, s) // 2, top, size, c, s)


def text_right(right, top, size, c, s):
    text(right - text_width(size, s), top, size, c, s)


def fill(x, y, w, h, c):
    for j in range(y, y + h):
        for i in range(x, x + w):
            cover(i, j, c, 1.0)


def round_rect(x, y, w, h, r, c):
    r = min(r, w // 2, h // 2)
    fill(x + r, y, w - 2 * r, h, c)
    fill(x, y + r, r, h - 2 * r, c)
    fill(x + w - r, y + r, r, h - 2 * r, c)
    for k in range(4):
        qx = x + w - r if k & 1 else x
        qy = y + h - r if k >> 1 else y
        ccx = x + w - r if k & 1 else x + r
        ccy = y + h - r if k >> 1 else y + r
        for i in range(r):
            for j in range(r):
                px, py = qx + j, qy + i
                cov = r + 0.5 - math.hypot(px + 0.5 - ccx, py + 0.5 - ccy)
                if cov > 0:
                    cover(px, py, c, min(1.0, cov))


def circle(cx, cy, r, c):
    for y in range(int(cy - r - 1), int(cy + r + 2)):
        for x in range(int(cx - r - 1), int(cx + r + 2)):
            cov = r + 0.5 - math.hypot(x + 0.5 - cx, y + 0.5 - cy)
            if cov > 0:
                cover(x, y, c, min(1.0, cov))


def polygon(pts, c, n=4):
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    for y in range(int(min(ys)), int(math.ceil(max(ys))) + 1):
        for x in range(int(min(xs)), int(math.ceil(max(xs))) + 1):
            hit = 0
            for j in range(n):
                for i in range(n):
                    px, py = x + (i + 0.5) / n, y + (j + 0.5) / n
                    inside = False
                    for k in range(len(pts)):
                        (ax, ay), (bx, by) = pts[k], pts[k - 1]
                        if (ay > py) != (by > py) and px < ax + (py - ay) * (bx - ax) / (by - ay):
                            inside = not inside
                    hit += inside
            cover(x, y, c, hit / (n * n))


# ---------------------------------------------------------------- ui.c's header and hints
def header(selected='Settings'):
    round_rect(10, 10, 30, 30, 10, C_TRIG)
    text_center(25, 13, 20, C_ACCENT, 'L')
    x = 50
    for i, tab in enumerate(('Games', 'Apps', 'Settings')):
        label = ('  ' if i else '') + tab
        if i:
            text(x, 14, 20, C_BLACK, '  ')
            x += text_width(20, '  ')
        text(x, 14, 20, C_ACCENT if tab == selected else C_BLACK, tab)
        x += text_width(20, tab)
    round_rect(262, 10, 30, 30, 10, C_TRIG)
    text_center(277, 13, 20, C_ACCENT, 'R')
    text_right(590, 16, 16, C_BLACK, '100%')
    bx, by, bw, bh = 602, 16, 28, 18          # draw_battery(), full
    fill(bx, by, bw, bh, C_LGREY)
    fill(bx + 2, by + 2, bw - 4, bh - 4, C_WHITE)
    fill(bx - 2, by + 5, 2, bh - 10, C_LGREY)
    fill(bx + 3, by + 3, bw - 6, bh - 6, C_BLACK)


def dpad_pill(gx):
    """a word-sized pill holding the D-pad's left and right"""
    bw = 34
    round_rect(gx, 450, bw, 20, 10, C_GREY)
    cx = gx + bw / 2
    polygon([(cx - 4, 455.5), (cx - 4, 464.5), (cx - 10, 460)], C_BLACK)
    polygon([(cx + 4, 455.5), (cx + 4, 464.5), (cx + 10, 460)], C_BLACK)
    return bw


def hints(groups):
    """draw_hints(): right-aligned ending at 630, groups 10 px apart"""
    cursor = 630
    for letter, label in reversed(groups):
        lw = text_width(12, label)
        if letter == 'DPAD':
            bw = 34
            gw = bw + 5 + lw
            gx = cursor - gw
            dpad_pill(gx)
        elif len(letter) > 1:
            tw = text_width(12, letter)
            bw = tw + 16
            gw = bw + 5 + lw
            gx = cursor - gw
            round_rect(gx, 450, bw, 20, 10, C_GREY)
            text_center(gx + bw // 2, 453, 12, C_BLACK, letter)
        else:
            bw = 20
            gw = 25 + lw
            gx = cursor - gw
            circle(gx + 10, 460, 10, C_GREY)
            text_center(gx + 10, 452, 12, C_BLACK, letter)
        text(gx + bw + 5, 453, 12, C_BLACK, label)
        cursor = gx - 10


# ---------------------------------------------------------------- the page
def amount(gb):
    return T.amount(gb)


def chevron(x, top, h, c):
    t, w = 2.0, h * 0.42
    y0, y1, ym = top, top + h, top + h / 2
    polygon([(x, y0), (x + t, y0), (x + t + w, ym), (x + t, y1), (x, y1), (x + w, ym)], c)


def big_number(x, baseline, c):
    img = R.read_png(os.path.join(HERE, 'hero_37_8.png'))
    w, h, bl, left = open(os.path.join(HERE, 'hero_37_8.txt')).read().split()[:4]
    bl, left = float(bl), int(left)
    oy = int(round(baseline - bl))
    for j, row in enumerate(img):
        for i, p in enumerate(row):
            a = 1 - sum(p) / (3 * 255.0)
            if a > 0.004:
                cover(x - left + i, oy + j, c, a)
    # the pen's advance, from bigtext.ps1's last number
    return float(open(os.path.join(HERE, 'hero_37_8.txt')).read().split()[4])


def main():
    header()

    # the breadcrumb, and what the page is about on the right
    text(10, 50, 16, C_MGREY, 'Settings')
    x = 10 + text_width(16, 'Settings') + 8
    chevron(x, 55, 10, C_LGREY)
    text(x + 14, 50, 16, C_BLACK, 'Storage')
    text_right(630, 50, 16, C_MGREY, 'SD card \xb7 64 GB')

    # the shelf scene, 640 wide, its panel reaching the bottom of the screen
    L.FW, L.FILL, L.TEXT_PAD = 320, 0.56, 46
    meta = T.json.load(open(os.path.join(T.SET, 'storage.json'), encoding='utf-8'))
    cat = {c['id']: c for c in meta['categories']}
    hx = cat[FOCUS]['color'].lstrip('#')
    fcol = tuple(int(hx[i:i + 2], 16) for i in (0, 2, 4))
    res = L.shoot('storage.json', None, 'storage_scene_640', L.LEDGE,
                  legend=lambda w: T.storage_legend(width=w, capacity_gb=CAPACITY, name_size=20,
                                                    size_size=15, focus=FOCUS),
                  total=H - SCENE_Y, focus=(fcol, 1.1, 0.3))
    for j, row in enumerate(res['img']):
        for i, p in enumerate(row):
            if p[3]:
                cover(i, SCENE_Y + j, p[:3], p[3] / 255.0)
    P = SCENE_Y + int(math.ceil(res['edge_y']))      # the top of the front panel
    print('panel top', P)

    # left: how much is used
    used = sum(meta['preview'].values()) * CAPACITY
    free = CAPACITY - used
    base = P + 54
    adv = big_number(10, base, C_BLACK)
    gx = 10 + int(round(adv)) + 8
    f20 = FONTS[20]
    text(gx, base - f20.ascent, 20, C_BLACK, 'GB used')
    text(10, base + 12, 16, C_PANEL_2ND, 'of %d GB  \xb7  %s free' % (CAPACITY, amount(free)))

    # right: the category picked with the D-pad
    share = meta['preview'][FOCUS]
    name = T.SHORT[FOCUS]
    l1 = name
    l2 = '%s  \xb7  %d%% of the card' % (amount(share * CAPACITY), round(share * 100))
    l3 = FOCUS_COUNT
    bw = max(text_width(20, l1), text_width(16, l2), text_width(16, l3))
    x0 = 630 - bw
    top1 = P + 18
    round_rect(x0 - 22, top1 + 5, 14, 14, 4, fcol)
    text(x0, top1, 20, C_BLACK, l1)
    text(x0, top1 + 28, 16, C_PANEL_2ND, l2)
    text(x0, top1 + 48, 16, C_PANEL_2ND, l3)

    hints([('DPAD', 'CATEGORY'), ('X', 'OPTIONS'), ('B', 'BACK'), ('A', 'OPEN')])

    # the screen is RGB565
    out = [[tuple(R.rgb565(*p)) for p in row] for row in scr]
    os.makedirs(L.OUT, exist_ok=True)
    L.png(os.path.join(L.OUT, 'storage_page.png'), out, False)
    print(os.path.join(L.OUT, 'storage_page.png'))


if __name__ == '__main__':
    main()
