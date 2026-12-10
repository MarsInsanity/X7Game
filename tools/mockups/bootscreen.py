# SPDX-License-Identifier: GPL-3.0-or-later
"""The boot screen mockups (docs/BOOT-SCREEN-HANDOFF.md).

  python3 tools/mockups/bootscreen.py [picture] [post]

Writes into tools/mockups/out/ (not in git):
  boot_picture.png   the bootloader's power-on picture (xgame-logo.bmp)
  boot_post.png      what Linux shows once it has the screen: a POST-style
                     text page on the framebuffer console (tty1)

The picture: "X7" on the left on black, and on the right a lineup of the
R36S in four of the frontend's colourways (handheld.c), each standing in a
slanted band of its own colour. The model is the project's own
(assets/models/settings/r36s.obj), rendered with the models' renderer; its
screen shows one of the Easter egg's emoticons (egg.c's faces).

The POST page: the console's own 8x16 font, 80 x 30 cells, an ASCII
handheld beside "X7" in ASCII letters, then lines of real system facts as
the start scripts reach them (here mock values)."""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, 'tools', 'models'))
import storagepage as P    # noqa: E402
import ledgerender as L    # noqa: E402
import x7model as X        # noqa: E402
R = L.R

W, H = 640, 480
OUT = L.OUT

# ---------------------------------------------------------------- the X7 mark
# Units: 100 high, y up, origin bottom left. An X of two crossing bars and a
# 7 whose stem runs parallel to the X's rising bar (0.52 across per 1 up).
# Polygons only, so anything that can fill a polygon can draw it.
X_BARS = [[(0, 0), (24, 0), (76, 100), (52, 100)],
          [(52, 0), (76, 0), (24, 100), (0, 100)]]
SEVEN = [(90, 100), (166, 100), (114, 0), (90, 0), (131.6, 80), (90, 80)]
MARK_W = 166.0


def page(bg):
    P.W, P.H = W, H
    P.scr = [[list(bg) for _ in range(W)] for _ in range(H)]


def mark(cx, top, height, col_x, col_7):
    """the mark, centred on cx, its top at `top`, `height` pixels high"""
    s = height / 100.0
    x0 = cx - MARK_W * s / 2

    def tr(pts):
        return [(x0 + u * s, top + (100 - v) * s) for u, v in pts]
    for bar in X_BARS:
        P.polygon(tr(bar), col_x)
    P.polygon(tr(SEVEN), col_7)


def save(name):
    path = os.path.join(OUT, name)
    L.png(path, [[tuple(int(round(v)) for v in q) for q in row] for row in P.scr], False)
    return path

# ---------------------------------------------------------------- the handheld
# The project's R36S (assets/models/settings/r36s.obj, made by
# settings_r36s.py) in the frontend's colourways: handheld.c's shell colour
# and opacity in eighths. The shell is the model's one glass material
# (g_7359DE_4, r36s.json "shell"); r3d swaps it the same way.
R36S_OBJ = os.path.join(REPO, 'assets', 'models', 'settings', 'r36s.obj')

# four of handheld.c's colourways (its colour and opacity), left to right,
# and the band each stands in (a deeper tone of the shell)
COLOURWAYS = [
    dict(name='Transparent purple', shell=(0x8C, 0x7B, 0xD6), op=4, band=(0x44, 0x3A, 0x94), face=0),
    dict(name='Transparent orange', shell=(0xF0, 0x8A, 0x4B), op=4, band=(0xE0, 0x82, 0x46), face=2),
    dict(name='Transparent green', shell=(0x26, 0x90, 0x7E), op=4, band=(0x15, 0x84, 0x74), face=1),
    dict(name='Transparent blue', shell=(0x2F, 0x4F, 0xC0), op=4, band=(0x2A, 0x4C, 0xC4), face=0),
]
DEVICE_LEAN = 20        # degrees; a little more than the bands, as in the reference
# The renderer lights a face turned to the viewer at 0.72 of its colour; the
# picture is made offline, so the device is brought back up to its colours.
LIFT = 1 / 0.718


def handheld(cw):
    mdl = X.load_model(R36S_OBJ)
    shell = cw['shell'] + (('g', cw['op']) if cw['op'] < 8 else ())
    tris = [t[:3] + (shell if len(t[3]) > 3 and t[3][3] == 'g' else t[3],) + t[4:] for t in mdl['tris']]
    out = dict(mdl)
    out['tris'] = tris
    return out


# ---------------------------------------------------------------- the faces
# egg.c's faces, ported: emoticons drawn as strokes in one ink on the
# R36S's pale LCD, 128 x 96 (FACE_W x FACE_H), as About's Easter egg shows
# them on the same model's screen.
F_SMILE, F_NEUTRAL, F_WORRIED, F_SAD, F_CRY = range(5)   # (^‿^) (-_-) (>_<) (ᵕ︵ᵕ) (T_T)
FACE_W, FACE_H = 128, 96
LCD, INK, TEAR = (0xE4, 0xF3, 0xEE), (0x2A, 0x2F, 0x3A), (0x6E, 0xC6, 0xF0)


def stroke(pts, width, c):
    """gfx_stroke(): each pixel once, by its distance to the nearest segment"""
    h = width / 2
    xs, ys = [q[0] for q in pts], [q[1] for q in pts]
    segs = list(zip(pts, pts[1:])) if len(pts) > 1 else [(pts[0], pts[0])]
    for y in range(int(math.floor(min(ys) - h)) - 1, int(math.ceil(max(ys) + h)) + 2):
        for x in range(int(math.floor(min(xs) - h)) - 1, int(math.ceil(max(xs) + h)) + 2):
            px, py = x + 0.5, y + 0.5
            best = 1e30
            for (ax, ay), (bx, by) in segs:
                vx, vy, wx, wy = bx - ax, by - ay, px - ax, py - ay
                l2 = vx * vx + vy * vy
                t = 0.0 if l2 <= 0 else max(0.0, min(1.0, (wx * vx + wy * vy) / l2))
                dx, dy = wx - t * vx, wy - t * vy
                best = min(best, dx * dx + dy * dy)
            cov = h + 0.5 - math.sqrt(best)
            if cov > 0:
                P.cover(x, y, c, min(1.0, cov))


def arc(n, cx, cy, r, a0, a1, wob=0.0):
    """egg.c arc(): degrees, y down (90 is straight below)"""
    out = []
    for i in range(n):
        a = math.radians(a0 + (a1 - a0) * i / (n - 1))
        rr = r + wob * math.sin(6 * a)
        out.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    return out


def face_picture(k, tear=3):
    """egg.c face_paint() at full size (s = 1)"""
    keep = (P.scr, P.W, P.H)
    P.W, P.H = FACE_W, FACE_H
    P.scr = [[list(LCD) for _ in range(FACE_W)] for _ in range(FACE_H)]
    w = 4.5
    cx, ey, my, e9 = FACE_W / 2, 38.0, 66.0, 9.0
    for d in (-1, 1):
        e = cx + d * 27
        if k == F_SMILE:
            stroke(arc(9, e, ey + 5, e9, 205, 335), w, INK)
        elif k == F_NEUTRAL:
            stroke([(e - e9, ey), (e + e9, ey)], w, INK)
        elif k == F_WORRIED:
            stroke([(e + d * 7, ey - 7), (e - d * 6, ey), (e + d * 7, ey + 7)], w, INK)
        elif k == F_SAD:
            stroke(arc(9, e, ey - 5, e9, 25, 155), w, INK)
        else:
            stroke([(e - 10, ey - 6), (e + 10, ey - 6)], w, INK)
            stroke([(e, ey - 6), (e, ey + 6)], w, INK)
            run = [(e + d * 7, ey + 10), (e + d * 7, ey + 16 + 4 * tear)]
            stroke(run, w * 0.8, TEAR)
            stroke(run[1:], w * 1.5, TEAR)
    if k == F_SMILE:
        mouth = arc(9, cx, my - 10, 10, 30, 150)
    elif k == F_NEUTRAL:
        mouth = [(cx - 10, my), (cx + 10, my)]
    elif k == F_WORRIED:
        mouth = [(cx - 12 + 2 * n, my + 2.5 * math.sin(n * 0.8)) for n in range(13)]
    elif k == F_SAD:
        mouth = arc(9, cx, my + 8, 10, 210, 330)
    else:
        mouth = arc(15, cx, my + 9, 11, 200, 340, 1.2)
    stroke(mouth, w, INK)
    img = [[tuple(int(round(v)) for v in q) for q in row] for row in P.scr]
    P.scr, P.W, P.H = keep
    return img


def rolled(model, deg):
    """lean the model: its top towards +X by `deg`"""
    a = math.radians(deg)
    ca, sa = math.cos(a), math.sin(a)
    ys = [v[1] for v in model['verts']]
    cy = (min(ys) + max(ys)) / 2
    out = dict(model)
    out['verts'] = [(x * ca + (y - cy) * sa, -x * sa + (y - cy) * ca + cy, z) for x, y, z in model['verts']]
    return out


# ---------------------------------------------------------------- the picture
LEAN = 120              # how far a band's edge moves right from the bottom to the top
BAND_W = 136            # a band's width along a row
BAND_X0 = 196           # the first band's left edge at the bottom row


def band_edge(k, y):
    """x of band k's left edge on row y"""
    return BAND_X0 + k * BAND_W + LEAN * (1 - y / (H - 1))


def picture():
    page((0, 0, 0))
    # the black field: a slight lift towards the first band, like a lit edge
    for y in range(H):
        e0 = band_edge(0, y)
        row = P.scr[y]
        for x in range(int(e0) + 1):
            t = max(0.0, 1 - (e0 - x) / 260.0)
            v = 30 * t ** 2.2
            row[x] = [v, v, v * 1.08]
    # the bands, each a soft vertical gradient of its colour
    for k, cw in enumerate(COLOURWAYS):
        c = cw['band']
        for y in range(H):
            x0, x1 = band_edge(k, y), band_edge(k + 1, y)
            g = 1.06 - 0.12 * y / H
            col = [min(255, c[q] * g) for q in range(3)]
            for x in range(max(0, int(x0)), min(W, int(math.ceil(x1)))):
                cov = min(1.0, x + 1 - x0) if x < x0 + 1 else 1.0
                P.cover(x, y, col, cov)
    # the X7 mark on the left
    mark(118, 196, 92, (0xF0, 0xF0, 0xF4), (0xB3, 0xAC, 0xFF))
    # the lineup
    for k, cw in enumerate(COLOURWAYS):
        mdl = rolled(handheld(cw), DEVICE_LEAN)
        shot = R.image_sampler(face_picture(cw['face']))
        cam = R.Camera(-16, 6, [mdl['verts']], w=214, h=262)
        black = R.render(mdl, cam, sampler=shot, bg=(0, 0, 0), glow=0)
        white = R.render(mdl, cam, sampler=shot, bg=(255, 255, 255), glow=0)
        img = [[tuple(min(255, int(c[q] * LIFT)) for q in range(3)) + (c[3],) for c in row]
               for row in L.matte(black, white)]
        ys = [y for y, row in enumerate(img) if any(c[3] for c in row)]
        xs = [x for row in img for x, c in enumerate(row) if c[3]]
        img = [row[min(xs):max(xs) + 1] for row in img[min(ys):max(ys) + 1]]
        ih, iw = len(img), len(img[0])
        cyy = 246
        cxx = (band_edge(k, cyy) + band_edge(k + 1, cyy)) / 2
        x0, y0 = int(cxx - iw / 2), int(cyy - ih / 2)
        shadow(img, x0 + 9, y0 + 12, k)
        for j, row in enumerate(img):
            y = y0 + j
            if not 0 <= y < H:
                continue
            lo, hi = band_edge(k, y), band_edge(k + 1, y)
            for i, c in enumerate(row):
                x = x0 + i
                if c[3] and lo <= x < hi:
                    P.cover(x, y, c[:3], c[3] / 255.0)
    return save('boot_picture.png')


def shadow(img, x0, y0, k):
    """a soft shadow of the device on its own band"""
    ih, iw = len(img), len(img[0])
    r = 7
    a = [[c[3] / 255.0 for c in row] for row in img]
    for _ in range(2):              # two box blurs
        b = [[sum(row[max(0, i - r):i + r + 1]) / (2 * r + 1) for i in range(iw)] for row in a]
        a = [[sum(b[jj][i] for jj in range(max(0, j - r), min(ih, j + r + 1))) / (2 * r + 1)
              for i in range(iw)] for j in range(ih)]
    for j in range(ih):
        y = y0 + j
        if not 0 <= y < H:
            continue
        lo, hi = band_edge(k, y), band_edge(k + 1, y)
        for i in range(iw):
            x = x0 + i
            if a[j][i] > 0.01 and lo <= x < hi:
                P.cover(x, y, (0, 0, 0), 0.30 * a[j][i])


# ---------------------------------------------------------------- the POST page
# The kernel's console font is font_8x16 (linux-x7.fragment: CONFIG_FONT_8x16),
# the IBM VGA 8x16 design. The mockup reads the same design from a PSF1 file
# (console-setup's Lat15-VGA16, not in git): put it at out/vga16.psf.
FONT_PSF = os.path.join(OUT, 'vga16.psf')
COLS, ROWS = 80, 30

# the Linux console's palette can be set (ESC ] P n rrggbb); these would be it
BG = (0x0B, 0x0E, 0x1E)
GREY = (0xB8, 0xBD, 0xCC)
WHITE = (0xFF, 0xFF, 0xFF)
LAV = (0xB3, 0xAC, 0xFF)
EMBLEM = [(0xD6, 0xD2, 0xFF), (0xC2, 0xBC, 0xFF), (0xAA, 0xA2, 0xFA),
          (0x93, 0x89, 0xF2), (0x7D, 0x72, 0xE8), (0x6A, 0x5E, 0xE0)]

# the R36S in ASCII (23 columns, 15 rows), laid out as settings_r36s.py
# places it: a screen almost as wide as the shell over the top half; below
# it the D-pad left, the speaker's slots (2, 3, 2) in the middle and X/Y/A/B
# right; FN, then SELECT and START, under the speaker; the two sticks under
# the D-pad and the buttons
HANDHELD = [
    r".---------------------.",
    r"|.-------------------.|",
    r"||                   ||",
    r"||        ^_^        ||",
    r"||                   ||",
    r"||                   ||",
    r"|'-------------------'|",
    r"|    _    = =    o    |",
    r"|  _| |_ = = = o   o  |",
    r"| |_   _| = =    o    |",
    r"|   |_|    o          |",
    r"|   .-.  o   o  .-.   |",
    r"|  ( @ )       ( @ )  |",
    r"|   '-'         '-'   |",
    r"'---------------------'",
]
# X, Y, A, B carry their letter colours, as on the model (row, column)
ABXY = [(7, 17, (0x46, 0x82, 0xF0)), (8, 15, (0x50, 0xC8, 0x5A)),
        (8, 19, (0xEB, 0x46, 0x46)), (9, 17, (0xF5, 0xD2, 0x3C))]
LETTERS_COL = 27        # "X7" in letters, right of the handheld

# "X7" in ASCII letters: the X's rising stroke and the 7's stem lean alike
LETTERS = [
    r" ____      ____    ______________ ",
    r" \   \    /   /   |_________    / ",
    r"  \   \  /   /             /   /  ",
    r"   \   \/   /             /   /   ",
    r"    >      <             /   /    ",
    r"   /   /\   \           /   /     ",
    r"  /   /  \   \         /   /      ",
    r" /___/    \___\       /___/       ",
]

POST_LINES = [   # (row, column, [(text, colour), ...]); mock values
    (16, 1, [('X7 Game 1.0  (C) 2026, GPL-3.0', WHITE)]),
    (18, 1, [('R36SX Handheld  HiChip E3100  Board HC16E3100V20', WHITE)]),
    (19, 1, [('CPU: ', GREY), ('MIPS 74Kc @ 900MHz', WHITE)]),
    (20, 1, [(' Speed: ', GREY), ('900MHz', WHITE)]),
    (21, 1, [('Total Memory: ', GREY), ('117MB (DDR3)', WHITE)]),
    (23, 1, [('Devices total: ', GREY), ('1 Card, 1 Gamepad, 2 Sticks, 1 Battery', WHITE)]),
    (24, 1, [('Card TF1: ', GREY), ('SD64G  59.5GB', WHITE)]),
    (25, 1, [(' BOOT:   ', GREY), ('FAT32   1.0GB', WHITE)]),
    (26, 1, [(' X7DATA: ', GREY), ('exFAT  58.5GB  1,284 games', WHITE)]),
    (27, 1, [('Battery: ', GREY), ('87% (on battery)', WHITE)]),
    (29, 1, [('Starting X7 Game...', WHITE), ('_', WHITE)]),
]


def load_psf1(path):
    """PSF1 -> {character: 16 row bytes}"""
    d = open(path, 'rb').read()
    assert d[:2] == b'\x36\x04', 'not a PSF1 font'
    mode, size = d[2], d[3]
    n = 512 if mode & 1 else 256
    glyphs = [d[4 + i * size:4 + (i + 1) * size] for i in range(n)]
    out = {}
    if mode & 2:                        # the Unicode table: codepoints per glyph
        pos, g = 4 + n * size, 0
        while g < n and pos + 1 < len(d):
            u = d[pos] | d[pos + 1] << 8
            pos += 2
            if u == 0xFFFF:
                g += 1
            elif u != 0xFFFE:
                out.setdefault(chr(u), glyphs[g])
    else:
        out = {chr(i): glyphs[i] for i in range(n)}
    return out


def post():
    if not os.path.exists(FONT_PSF):
        sys.exit('bootscreen.py: put an 8x16 VGA PSF1 font at %s' % FONT_PSF)
    font = load_psf1(FONT_PSF)
    cells = [[(' ', GREY)] * COLS for _ in range(ROWS)]

    def put_text(row, col, s, c):
        for i, ch in enumerate(s):
            if 0 <= col + i < COLS:
                cells[row][col + i] = (ch, c)
    for r, line in enumerate(HANDHELD):
        put_text(r, 1, line, EMBLEM[min(len(EMBLEM) - 1, r * len(EMBLEM) // len(HANDHELD))])
    put_text(3, 1 + HANDHELD[3].index('^_^'), '^_^', WHITE)    # the screen: the egg's smile
    for r, col, c in ABXY:
        put_text(r, 1 + col, HANDHELD[r][col], c)
    for r, line in enumerate(LETTERS):
        put_text(3 + r, LETTERS_COL, line, WHITE)
    game = 'G     A     M     E'
    put_text(12, LETTERS_COL + (len(LETTERS[0].rstrip()) - len(game)) // 2, game, LAV)
    for row, col, parts in POST_LINES:
        for s, c in parts:
            put_text(row, col, s, c)
            col += len(s)
    page(BG)
    for r in range(ROWS):
        for col in range(COLS):
            ch, c = cells[r][col]
            g = font.get(ch)
            if ch == ' ' or g is None:
                continue
            for j in range(16):
                bits = g[j]
                row = P.scr[r * 16 + j]
                for i in range(8):
                    if bits & (0x80 >> i):
                        row[col * 8 + i] = list(c)
    return save('boot_post.png')


def main(args):
    os.makedirs(OUT, exist_ok=True)
    todo = args or ['picture', 'post']
    if 'picture' in todo:
        print(picture())
    if 'post' in todo:
        print(post())


if __name__ == '__main__':
    main(sys.argv[1:])
