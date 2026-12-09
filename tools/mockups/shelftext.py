# SPDX-License-Identifier: GPL-3.0-or-later
"""Text lying on the shelf: a flat canvas drawn with the frontend's own Roboto
(the glyph bitmaps in font_roboto.h), laid on the shelf top in perspective
and drawn at the PNG's full resolution, the way the page's text would be
(the 3D is the doubled low-res frame; text isn't)."""
import json
import math
import os
import re

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
HDR = os.path.join(REPO, 'br2-external', 'package', 'x7-frontend', 'src', 'font_roboto.h')
SET = os.path.join(REPO, 'assets', 'models', 'settings')

STRETCH = 1.4          # drawn longer front-to-back, like road markings, so it reads at an angle


class Font:
    def __init__(self, size, ascent, descent, glyphs, alpha):
        self.size, self.ascent, self.descent = size, ascent, descent
        self.glyphs, self.alpha = glyphs, alpha

    def width(self, s):
        return sum(self.glyphs[ord(c) - 32][5] for c in s) / 64.0


def load_fonts():
    src = open(HDR, encoding='utf-8').read()
    alpha, glyphs, fonts = {}, {}, {}
    for m in re.finditer(r'x7_roboto(\d+)_alpha\[\] = \{(.*?)\};', src, re.S):
        alpha[int(m.group(1))] = bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})', m.group(2)))
    for m in re.finditer(r'x7_roboto(\d+)_glyphs\[224\] = \{(.*?)\n\};', src, re.S):
        glyphs[int(m.group(1))] = [tuple(int(v) for v in g.split(','))
                                   for g in re.findall(r'\{([^{}]*)\}', m.group(2))]
    for m in re.finditer(r'x7_font x7_roboto(\d+) = \{ (\d+), (\d+), (\d+),', src):
        size = int(m.group(1))
        fonts[size] = Font(size, int(m.group(3)), int(m.group(4)), glyphs[size], alpha[size])
    return fonts


class Canvas:
    """premultiplied RGBA, 1 unit = 1 PNG pixel across"""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = [[0.0, 0.0, 0.0, 0.0] for _ in range(w * h)]

    def over(self, x, y, col, a):
        if a <= 0 or not (0 <= x < self.w and 0 <= y < self.h):
            return
        p = self.px[y * self.w + x]
        for k in range(3):
            p[k] = col[k] * a + p[k] * (1 - a)
        p[3] = a + p[3] * (1 - a)

    def text(self, font, s, x, baseline, col):
        pen = x
        for c in s:
            off, w, h, xo, yo, adv = font.glyphs[ord(c) - 32]
            gx, gy = int(round(pen)) + xo, baseline + yo
            for j in range(h):
                for i in range(w):
                    self.over(gx + i, gy + j, col, font.alpha[off + j * w + i] / 255.0)
            pen += adv / 64.0

    def rrect(self, x0, y0, w, h, r, col, n=4):
        for y in range(int(y0), int(math.ceil(y0 + h))):
            for x in range(int(x0), int(math.ceil(x0 + w))):
                hit = 0
                for j in range(n):
                    for i in range(n):
                        px, py = x + (i + 0.5) / n, y + (j + 0.5) / n
                        dx = max(x0 + r - px, 0, px - (x0 + w - r))
                        dy = max(y0 + r - py, 0, py - (y0 + h - r))
                        hit += dx * dx + dy * dy <= r * r
                self.over(x, y, col, hit / (n * n))

    def at(self, tx, ty):
        """bilinear, pixel centres at i + .5; outside is clear"""
        gx, gy = tx - 0.5, ty - 0.5
        i, j = math.floor(gx), math.floor(gy)
        fx, fy = gx - i, gy - j
        out = [0.0, 0.0, 0.0, 0.0]
        for (ii, jj, wt) in ((i, j, (1 - fx) * (1 - fy)), (i + 1, j, fx * (1 - fy)),
                             (i, j + 1, (1 - fx) * fy), (i + 1, j + 1, fx * fy)):
            if wt and 0 <= ii < self.w and 0 <= jj < self.h:
                p = self.px[jj * self.w + ii]
                for k in range(4):
                    out[k] += p[k] * wt
        return out


# ---------------------------------------------------------------- the storage legend
SHORT = {'games': 'Games', 'saves': 'Saves', 'music': 'Music', 'video': 'Video',
         'photos': 'Photos', 'ebooks': 'Books', 'bios': 'BIOS', 'other': 'Other',
         'system': 'System', 'free': 'Free'}
FREE_SWATCH = (64, 68, 80)
NAME_INK = (40, 44, 56)
ACCENT = (0x4F, 0x43, 0xAE)      # the frontend's C_ACCENT and C_TRIG
TRIG = (0xB5, 0xB6, 0xE4)
SIZE_INK = (108, 114, 130)


def amount(gb):
    return '%.0f MB' % (gb * 1024) if gb < 1 else '%.1f GB' % gb


def storage_legend(capacity_gb=64, width=460, cols=5, name_size=15, size_size=12, focus=None):
    """`focus`: the id of the category picked with the D-pad: it sits on a
    lavender pill with its name in the accent colour, like the header's L/R"""
    fonts = load_fonts()
    fn, fs = fonts[name_size], fonts[size_size]
    meta = json.load(open(os.path.join(SET, 'storage.json'), encoding='utf-8'))
    items = []
    used = 0.0
    for c in meta['categories']:
        share = meta['preview'].get(c['id'], 0.0)
        used += share
        h = c['color'].lstrip('#')
        items.append((SHORT[c['id']], tuple(int(h[i:i + 2], 16) for i in (0, 2, 4)), share * capacity_gb, c['id']))
    items.append((SHORT['free'], FREE_SWATCH, (1 - used) * capacity_gb, 'free'))

    line1 = fn.ascent                         # name baseline in the row
    line2 = line1 + 3 + fs.ascent             # size baseline
    row_h = line2 + fs.descent
    gap = 8
    sw = 11                                   # swatch size
    rows = int(math.ceil(len(items) / cols))
    # columns as wide as their widest item, the spare room shared out between
    # them: the first item starts at the left edge, the last column ends at the right
    iw = [sw + 6 + max(fn.width(n), fs.width(amount(g))) for n, _, g, _ in items]
    colw = [max(iw[k::cols]) for k in range(cols)]
    mx, my = (10, 5) if focus else (1, 0)       # room for the focus pill
    space = (width - 2 * mx - sum(colw)) / (cols - 1)
    cv = Canvas(width, rows * row_h + (rows - 1) * gap + 2 * my)
    cv.front_mid = my + (rows - 1) * (row_h + gap) + row_h / 2   # middle of the nearest row
    for n, (name, col, gb, cid) in enumerate(items):
        r, k = divmod(n, cols)
        x = int(round(mx + sum(colw[:k]) + k * space))
        y = my + r * (row_h + gap)
        ink = NAME_INK
        if cid == focus:
            cv.rrect(x - 8, y - 4, iw[n] + 16, row_h + 6, 9, TRIG)
            ink = ACCENT
        cv.rrect(x, y + line1 - fn.ascent + 3, sw, sw, 3, col)
        tx = x + sw + 6
        cv.text(fn, name, tx, y + line1, ink)
        cv.text(fs, amount(gb), tx, y + line2, SIZE_INK)
    return cv


# ---------------------------------------------------------------- onto the picture
def unproject(cam, sx, sy, y0):
    """the shelf-top point (x, z) under low-res screen position (sx, sy)"""
    a = (sx - cam.ox) / (cam.s * cam.f)
    b = (cam.oy - sy) / (cam.s * cam.f)
    den = b * cam.cp - cam.sp
    if abs(den) < 1e-12:
        return None
    d = (y0 - cam.c[1] - cam.dist * cam.sp) / den
    if d <= 0:
        return None
    X, Y, Z = a * d, b * d, cam.dist - d
    zy = -Y * cam.sp + Z * cam.cp
    return (cam.c[0] + X * cam.cyw + zy * cam.syw, cam.c[2] - X * cam.syw + zy * cam.cyw)


def overlay(img, cam, y0, cv, cx, zl, ppc, light, rgb565, n=4):
    """lay the canvas on the shelf: its top-left corner at (cx - w/2, zl),
    `ppc` canvas units per cm across, STRETCH times longer front to back;
    printed ink takes the shelf's light and shadow (`light(x, z)`)"""
    def to_canvas(x, z):
        return ((x - cx) * ppc + cv.w / 2, (z - zl) * ppc / STRETCH)

    corners = [(cx - cv.w / 2 / ppc, zl), (cx + cv.w / 2 / ppc, zl),
               (cx - cv.w / 2 / ppc, zl + cv.h * STRETCH / ppc), (cx + cv.w / 2 / ppc, zl + cv.h * STRETCH / ppc)]
    ys = [cam.screen((x, y0, z))[1] * 2 for x, z in corners]
    xs = [cam.screen((x, y0, z))[0] * 2 for x, z in corners]
    H, W = len(img), len(img[0])
    for Y in range(max(0, int(min(ys)) - 1), min(H, int(max(ys)) + 2)):
        for X in range(max(0, int(min(xs)) - 1), min(W, int(max(xs)) + 2)):
            acc = [0.0, 0.0, 0.0, 0.0]
            for j in range(n):
                for i in range(n):
                    p = unproject(cam, (X + (i + 0.5) / n) / 2, (Y + (j + 0.5) / n) / 2, y0)
                    if p is None:
                        continue
                    s = cv.at(*to_canvas(*p))
                    for k in range(4):
                        acc[k] += s[k]
            a = acc[3] / (n * n)
            if a < 1 / 512:
                continue
            p = unproject(cam, (X + 0.5) / 2, (Y + 0.5) / 2, y0)
            f = light(*p)
            base = img[Y][X]
            out = [acc[k] / (n * n) * f + base[k] * (1 - a) for k in range(3)]
            img[Y][X] = tuple(rgb565(*out)) + (base[3],)
