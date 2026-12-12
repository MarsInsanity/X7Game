# SPDX-License-Identifier: GPL-3.0-or-later
"""Low-poly Nintendo Pokemon mini (MIN-001, 2001) in Wooper Blue, standing
upright, screen facing +Z.

Real size 5.8 x 7.4 x 2.3 cm: "74 mm (H) x 58 mm (W) x 23 mm (D)", the
specifications page of the US instruction booklet (pokemon-mini.net) and
Nintendo UK's technical details page.

Wooper Blue: the front half of the shell is clear plastic with a faint blue
tint, the back half (about the back third of the depth) is solid azure
blue, and the buttons (+ pad, A, B and the C button) are the same blue.
Proportions from photos (Commons: PokemonMini.JPG, Pokemon_mini.png,
Pokemon_mini_system.jpg; Nintendo Life's "Hardware Classics" photo set of a
Wooper Blue unit), Nintendo's own Wooper Blue picture and the booklet's
front and back drawings:

front   a rounded slab; the top edge straight, the left side straight down
        to a rounded bottom-left corner, the bottom edge falling away to
        the right into the low lobe at the bottom right (about 0.75 cm
        lower than the bottom-left corner); the black oval screen surround
        (4.45 x 3.25) with the grey-green LCD (96 x 64 dots, 3.0 x 2.0) in
        its upper part; the + pad on a light blue disc lower left; the
        small grey power button in its clear well and the reset hole under
        it in the middle; B (lower) and A (upper right) on a slant.
right   the C button near the top corner, in the blue back half.
top     the black infrared window in the clear half, in front of the slot.
back    the Game Pak slot at the top centre: the back shell is cut away in
        a 3.46 x 1.05 rectangle at the top, with a round finger notch below
        it; the lock lever (UNLOCK) beside the notch, on the player's left
        (seen from behind: right); the dark grey rating sticker with three
        speaker holes under it; the battery cover with its coin screw
        across the lower back; four screws.

The game: the Game Pak goes straight DOWN into the slot at the top of the
back, label facing the back (-Z): "Insert a Game Pak into the Game Pak
slot on the back of the unit ... until you hear a click" (booklet p. 15,
with a drawing; Nintendo Life's photo of a Game Pak half in shows the same).
Seated, its top is flush with the top edge, its thicker top band fills the
rectangular cut in the back, and the label shows through the finger notch.
Pocket: x +-1.73, z -0.99 .. -0.31, floor y 4.15 (the Game Pak is 3.4 x
3.2 x 0.56, its top band 0.76 thick). No moving parts: the lock catches
the Game Pak by itself.
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

CLEAR = (196, 210, 224)       # the clear front half, a faint blue tint
CLEAR_EDGE = (164, 186, 210)  # its rounded edge (thicker plastic, bluer)
BLUE = (20, 128, 204)         # the solid azure back half
BLUE_DARK = (12, 72, 124)     # the slot's walls
BUTTON = (40, 156, 222)       # + pad, A, B, C
PAD_DISC = (126, 172, 222)    # the light blue disc under the + pad
STICKER = (70, 74, 80)        # the dark grey rating sticker on the back
COVER = (14, 110, 184)        # the battery cover, a shade darker than the shell
BEZEL = (22, 22, 26)          # black screen surround
LCD = (176, 196, 176)         # grey-green LCD
GREY = (150, 152, 158)        # power button, coin screw, lock lever
DARK = (28, 32, 44)           # holes, IR window, the slot floor

H = 7.4
X1 = 2.9
ZF, ZB = 1.15, -1.15          # front / back faces
ZC = 0.93                     # the rounded edges start here (front) / at -ZC (back)
CH = 0.22                     # how far the rounded edge runs in

# the Game Pak slot
SX = 1.73                     # half width (the Game Pak is 3.4 wide)
SZ0, SZ1 = -0.99, -0.31       # pocket: back shell inside / front wall
ZP = SZ1                      # where the clear front half meets the blue back half
SY = 4.15                     # pocket floor
OY = 6.35                     # bottom of the rectangular cut in the back
NR = 0.95                     # round finger notch below it, centre (0, OY)

m = Model('pokemini', 'console')


def arc(cx, cy, r, a0, a1, seg):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / seg)),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / seg))) for i in range(seg + 1)]


def outline():
    """The silhouette seen from the front, counter-clockwise from the
    slot's right edge on the top edge."""
    pts = [(SX, H), (-SX, H)]
    pts += arc(-2.0, 6.5, 0.9, 90, 180, 2)                 # top left
    pts += arc(-2.2, 1.45, 0.7, 180, 270, 2)               # bottom left
    pts += [(-1.2, 0.72), (-0.15, 0.6), (0.85, 0.42), (1.6, 0.18)]   # the bottom edge falls away
    pts += arc(2.4, 0.5, 0.5, 270, 360, 3)                 # the low lobe, bottom right
    pts += arc(1.9, 6.4, 1.0, 0, 90, 3)                    # top right
    out = []
    for p in pts:
        if not out or math.hypot(p[0] - out[-1][0], p[1] - out[-1][1]) > 1e-6:
            out.append(p)
    return out


def inset(poly, d):
    """Inset a counter-clockwise polygon by d (corners on the bisectors)."""
    n = len(poly)
    out = []
    for i in range(n):
        p0, p1, p2 = poly[i - 1], poly[i], poly[(i + 1) % n]

        def nrm(a, b):
            ex, ey = b[0] - a[0], b[1] - a[1]
            l = math.hypot(ex, ey)
            return (-ey / l, ex / l)
        n0, n1 = nrm(p0, p1), nrm(p1, p2)
        bx, by = n0[0] + n1[0], n0[1] + n1[1]
        bl = math.hypot(bx, by)
        bx, by = bx / bl, by / bl
        k = d / max(0.3, bx * n1[0] + by * n1[1])
        out.append((p1[0] + bx * k, p1[1] + by * k))
    return out


def ngon(cx, cy, r, n, rot=0.0, sx=1.0):
    return [(cx + sx * r * math.cos(math.radians(rot + 360 * i / n)),
             cy + r * math.sin(math.radians(rot + 360 * i / n))) for i in range(n)]


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def back_decal(pts, color, lift=0.02, z=ZB):
    m.polygon([(x, y, z - lift) for x, y in pts], color, normal=(0, 0, -1))


OUT = outline()
INN = inset(OUT, CH)
N = len(OUT)
assert OUT[0] == (SX, H) and OUT[1] == (-SX, H)
# the inset top edge, cut at the slot as well
INN[0] = (SX, H - CH)
INN[1] = (-SX, H - CH)

# ---------------------------------------------------------------- shell
# front face and its rounded edge (clear)
m.polygon([(x, y, ZF) for x, y in INN], CLEAR, normal=(0, 0, 1))
for i in range(N):
    j = (i + 1) % N
    a, b, ai, bi = OUT[i], OUT[j], INN[i], INN[j]
    m.quad((a[0], a[1], ZC), (b[0], b[1], ZC), (bi[0], bi[1], ZF), (ai[0], ai[1], ZF), CLEAR_EDGE)
# side walls: the clear front half, the blue back half (not across the
# slot: segment 0 -> 1 along the top edge, where the pocket's front wall
# is the parting line)
for i in range(N):
    j = (i + 1) % N
    a, b = OUT[i], OUT[j]
    m.quad((a[0], a[1], ZP), (b[0], b[1], ZP), (b[0], b[1], ZC), (a[0], a[1], ZC), CLEAR)
    if i:
        m.quad((a[0], a[1], -ZC), (b[0], b[1], -ZC), (b[0], b[1], ZP), (a[0], a[1], ZP), BLUE)
# the back's rounded edge (not across the slot)
for i in range(1, N):
    j = (i + 1) % N
    a, b, ai, bi = OUT[i], OUT[j], INN[i], INN[j]
    m.quad((b[0], b[1], -ZC), (a[0], a[1], -ZC), (ai[0], ai[1], ZB), (bi[0], bi[1], ZB), BLUE)

# back face, with the rectangular cut and the finger notch below it
notch = arc(0, OY, NR, 0, -180, 6)           # right -> bottom -> left
back = [(SX, H - CH), (SX, OY)] + notch + [(-SX, OY), (-SX, H - CH)] + INN[2:]
m.polygon([(x, y, ZB) for x, y in back], BLUE, normal=(0, 0, -1))

# ---------------------------------------------------------------- the slot
# its side walls, through the back shell at the top and down the pocket
for s in (-1, 1):
    x = s * SX
    prof = [(SZ1, SY), (SZ1, H), (-ZC, H), (ZB, H - CH), (ZB, OY), (SZ0, OY), (SZ0, SY)]
    m.polygon([(x, y, z) for z, y in prof], BLUE_DARK, normal=(-s, 0, 0))
# the pocket's front wall, floor; the ledges and the notch wall in the back shell
m.polygon([(-SX, SY, SZ1), (SX, SY, SZ1), (SX, H, SZ1), (-SX, H, SZ1)], BLUE_DARK, normal=(0, 0, -1))
m.polygon([(-SX, SY, SZ0), (SX, SY, SZ0), (SX, SY, SZ1), (-SX, SY, SZ1)], DARK, normal=(0, 1, 0))
for s in (-1, 1):
    xa, xb = sorted((s * NR, s * SX))
    m.polygon([(xa, OY, ZB), (xb, OY, ZB), (xb, OY, SZ0), (xa, OY, SZ0)], BLUE_DARK, normal=(0, 1, 0))
for k in range(len(notch) - 1):
    (xa, ya), (xb, yb) = notch[k], notch[k + 1]
    m.quad((xa, ya, ZB), (xb, yb, ZB), (xb, yb, SZ0), (xa, ya, SZ0), BLUE_DARK)
# the inside of the back shell, seen from above through the slot
inner = [(-SX, SY), (SX, SY), (SX, OY)] + notch + [(-SX, OY)]
m.polygon([(x, y, SZ0) for x, y in inner], BLUE_DARK, normal=(0, 0, 1))

# ---------------------------------------------------------------- top edge
# the infrared port: a black window in the clear half's top, its front
# end rounded, between the front edge and the slot
ir = [(0.7, -0.25), (0.7, 0.5)] + arc(0.3, 0.5, 0.4, 0, 90, 2)[1:] + arc(-0.3, 0.5, 0.4, 90, 180, 2) + [(-0.7, -0.25)]
m.decal_xz([(x, z) for x, z in ir], H, DARK)

# ---------------------------------------------------------------- front
# screen surround and LCD
m.decal_xy(ngon(-0.07, 4.88, 1.62, 16, sx=2.22 / 1.62), ZF, BEZEL, lift=0.02)
m.decal_xy(rect(-1.56, 3.94, 1.46, 5.96), ZF, LCD, lift=0.04)

# + pad on its light blue disc
PX, PY = -1.46, 2.12
m.decal_xy(ngon(PX, PY, 0.92, 12), ZF, PAD_DISC, lift=0.02)
a, b = 0.8, 0.27
cross = [(b, -a), (b, -b), (a, -b), (a, b), (b, b), (b, a), (-b, a), (-b, b), (-a, b), (-a, -b), (-b, -b), (-b, -a)]
m.extrude_xy([(PX + x, PY + y) for x, y in cross], ZF, ZF + 0.26, BUTTON, back=False)

# A and B
for bx, by in ((1.0, 1.88), (2.02, 2.64)):
    m.cylinder_z(bx, by, 0.38, ZF, ZF + 0.22, BUTTON, segments=8, back=False)

# power button in its clear well, the reset hole under it
m.decal_xy(ngon(0.0, 2.22, 0.4, 8), ZF, CLEAR_EDGE, lift=0.02)
m.cylinder_z(0.0, 2.22, 0.2, ZF, ZF + 0.1, GREY, segments=6, back=False)
m.decal_xy(ngon(0.0, 1.38, 0.08, 6), ZF, DARK, lift=0.02)

# ---------------------------------------------------------------- right side: C button
m.box(X1, 5.25, -0.85, X1 + 0.14, 6.35, -0.15, BUTTON, faces={'left': None})

# ---------------------------------------------------------------- back
# the lock lever beside the notch (seen from behind: right of it)
back_decal(rect(-2.15, 5.82, -1.08, 6.28), DARK)
m.box(-1.62, 5.87, ZB - 0.1, -1.3, 6.23, ZB, GREY, faces={'front': None})
# panel, speaker holes, battery cover with its coin screw, screws
back_decal(rect(-1.81, 3.62, 1.92, 5.13), STICKER)
for sx in (-0.44, 0.05, 0.54):
    back_decal(ngon(sx, 3.36, 0.08, 6), DARK)
cover = [(-2.44, 1.63), (-0.5, 1.63), (-0.45, 0.98), (0.45, 0.98), (0.5, 1.63), (1.92, 1.63), (1.92, 2.92), (-2.44, 2.92)]
back_decal(cover, COVER)
back_decal(ngon(0.0, 1.4, 0.36, 8), GREY, lift=0.04)
back_decal(rect(-0.25, 1.33, 0.25, 1.47), DARK, lift=0.06)
for sx, sy in ((2.12, 6.57), (-1.92, 6.57), (1.97, 1.05), (-1.97, 1.3)):
    back_decal(ngon(sx, sy, 0.13, 6), DARK)


def drop_undersides(model):
    """Leave out the faces that point straight down (every frontend camera
    looks from above)."""
    keep = []
    for t, (ia, ib, ic, _) in enumerate(model.tris):
        a, b, c = model.verts[ia], model.verts[ib], model.verts[ic]
        u = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
        v = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        if n[1] > -0.98 * math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2):
            keep.append(t)
    model.tris = [model.tris[t] for t in keep]
    model.parts = {i: model.parts[t] for i, t in enumerate(keep) if t in model.parts}
    model.uvs = {i: model.uvs[t] for i, t in enumerate(keep) if t in model.uvs}


drop_undersides(m)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
