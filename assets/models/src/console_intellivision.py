# SPDX-License-Identifier: GPL-3.0-or-later
"""Mattel Intellivision Master Component (1979/80), low-poly.

Size 38.0 x 23.0 x 6.5 cm (W x D x H): Science Museum Group, object
2007-5023 ("overall: 230 mm x 380 mm x 65 mm"); vectronicscollections.org
gives 15 x 9 x 2.75 in, the same within a few mm.

Built after Evan Amos' Commons photos (Mattel-Intellivision-Console-FL /
-FR / -BL / -BR, Intellivision-Console-Set) and the Master Component
owner's manual (Mattel 1978/79, the cover photo and "Insertion de la
cartouche"):
  * a long, low brown case, the same front and back: a woodgrain face,
    leaning out a little towards the top, on a dark inset base, a rounded
    brown rim, then a gold panel that rises
    gently (about 8 degrees) towards the middle and ends at a brown lip
  * between the two lips, along the whole length, a trough in which the two
    hardwired hand controllers lie, keypad towards the middle, disc towards
    the ends; between them a raised block with two black vent grilles
  * the front panel carries the RESET button and the OFF-ON slide switch at
    its right end (the logo strip is left plain)
  * the cartridge slot is in the RIGHT end, low down and in the front half:
    a plain dark opening, no door

The cartridge (media/intellivision.obj) goes in from the right, lying flat,
the end with the grip ribs and the end label out, connector first, and
slides in up to its "INSERT TO THIS LINE" line (5.0 of its 9.0 cm), so the
ribbed end and the label stick out of the right end (French-Canadian
owner's manual, mocagh.org/intvother/intv-manual.pdf: the cartridge goes
"dans le logement special a la droite de l'appareil principal", held so
that the game's name is on top; its cover photo shows it in).
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

BROWN = (84, 68, 56)          # case
BASE = (34, 30, 28)           # inset base
DARKB = (52, 43, 37)          # trough floor and walls, controller sides
GOLD = (214, 188, 140)        # gold panels
WOOD = (122, 62, 34)          # woodgrain
GRAIN = (80, 40, 22)
GRAIN2 = (156, 88, 50)
KEY = (216, 210, 186)         # keys
BEZEL = (150, 146, 134)       # keypad frame
DISC = (200, 172, 124)        # controller disc
DARK = (14, 12, 11)           # vents, slot, switch track

HX, HZ = 19.0, 11.5           # half length, half depth
YB = 0.7                      # base top
YW = 3.9                      # woodgrain top
YG0, YG1 = 4.55, 5.35         # gold panel: outer and inner edge
YL = 5.65                     # lip top
YF = 4.0                      # trough floor
ZW = 11.5                     # woodgrain faces: top edge
ZWB = 10.9                    # woodgrain faces: bottom edge (they lean out)
ZR = 10.35                    # rim / gold panel outer edge
ZG = 4.75                     # gold panel inner edge
ZT = 3.55                     # trough walls
TX = 18.45                    # trough ends
VX = 3.7                      # vent block half length

# the cartridge and its slot (shared with media_intellivision.py)
CART_W, CART_L, CART_T = 6.6, 9.0, 1.6
LINE = 5.0                    # "INSERT TO THIS LINE", from the connector end
SLOT_Z = 4.6                  # slot centre (z)
SLOT_Y0 = 1.15                # slot floor
CART_Y = SLOT_Y0 + 0.1        # the cartridge's underside
SZ0, SZ1 = SLOT_Z - CART_W / 2 - 0.2, SLOT_Z + CART_W / 2 + 0.2
SY0, SY1 = SLOT_Y0, CART_Y + CART_T + 0.25
SLOT_END = HX - LINE - 0.1    # the connector inside

m = Model('intellivision', 'console')

# half profile, front side (z >= 0), from the base up to the trough wall
FRONT = [(ZWB, YB), (ZW, YW), (ZW - 0.35, YW + 0.45), (ZR, YG0), (ZG, YG1), (ZG - 0.15, YL), (ZT, YL)]


def strip(a, b, x0, x1, color, sign=1):
    """the quad swept along x by the profile segment a -> b (z, y), on the
    front (sign 1) or back (sign -1) side, facing out"""
    (za, ya), (zb, yb) = a, b
    m.polygon([(x0, ya, za * sign), (x1, ya, za * sign), (x1, yb, zb * sign), (x0, yb, zb * sign)], color,
              normal=seg_normal(a, b, sign))


def seg_normal(a, b, sign):
    """outward normal of the long face swept by profile segment a -> b"""
    (za, ya), (zb, yb) = a, b
    return (0, za - zb, sign * (yb - ya))


# ---------------------------------------------------------------- base
m.box(-HX + 0.6, 0, -ZWB + 0.5, HX - 0.6, YB, ZWB - 0.5, BASE, faces={'bottom': None, 'top': None})

# ---------------------------------------------------------------- long faces
for sign in (1, -1):
    pts = FRONT
    for i in range(len(pts) - 1):
        seg = (pts[i], pts[i + 1])
        if i == 0:
            col = WOOD
        elif i == 3:
            col = GOLD
        else:
            col = BROWN
        strip(seg[0], seg[1], -HX, HX, col, sign)
    # gold panel frame: brown margins at the ends of the panel
    for x0, x1 in ((-HX, -HX + 0.8), (HX - 0.8, HX)):
        a, b = pts[3], pts[4]
        m.polygon([(x0, a[1] + 0.015, a[0] * sign), (x1, a[1] + 0.015, a[0] * sign),
                   (x1, b[1] + 0.015, b[0] * sign), (x0, b[1] + 0.015, b[0] * sign)], BROWN,
                  normal=seg_normal(a, b, sign))
    # the trough wall below the lip
    m.polygon([(-TX, YF, ZT * sign), (TX, YF, ZT * sign), (TX, YL, ZT * sign), (-TX, YL, ZT * sign)],
              DARKB, normal=(0, 0, -sign))
    # the lip's top at the ends of the trough
    for x0, x1 in ((-HX, -TX), (TX, HX)):
        m.polygon([(x0, YL, ZT), (x1, YL, ZT), (x1, YL, -ZT), (x0, YL, -ZT)], BROWN, normal=(0, 1, 0))

# trough floor and end walls
m.polygon([(-TX, YF, ZT), (TX, YF, ZT), (TX, YF, -ZT), (-TX, YF, -ZT)], DARKB, normal=(0, 1, 0))
for s in (1, -1):
    m.polygon([(s * TX, YF, -ZT), (s * TX, YF, ZT), (s * TX, YL, ZT), (s * TX, YL, -ZT)], DARKB,
              normal=(-s, 0, 0))

# ---------------------------------------------------------------- ends
OUT = [(ZWB, YB), (ZW, YW), (ZW - 0.35, YW + 0.45), (ZR, YG0), (ZG, YG1), (ZG - 0.15, YL)]
outline = OUT + [(-z, y) for z, y in reversed(OUT)]          # front to back over the top


def clip(poly, k, v, keep_above):
    """clip a convex (z, y) polygon to coordinate k (0 = z, 1 = y) >= v
    (keep_above) or <= v"""
    out = []
    n = len(poly)
    for i in range(n):
        a, b = poly[i], poly[(i + 1) % n]
        da = (a[k] - v) if keep_above else (v - a[k])
        db = (b[k] - v) if keep_above else (v - b[k])
        if da >= 0:
            out.append(a)
        if (da < 0) != (db < 0):
            t = da / (da - db)
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    return out


def end_cap(x, s):
    """the end at x (s = +1 right, -1 left): the profile, with the slot's
    opening cut out of the right end"""
    if s < 0:
        m.polygon([(x, y, z) for z, y in outline], BROWN, normal=(-1, 0, 0))
        return
    mid = clip(clip(outline, 1, SY0, True), 1, SY1, False)
    for piece in (clip(outline, 1, SY1, True), clip(outline, 1, SY0, False),
                  clip(mid, 0, SZ0, False), clip(mid, 0, SZ1, True)):
        m.polygon([(x, y, z) for z, y in piece], BROWN, normal=(1, 0, 0))


end_cap(HX, 1)
end_cap(-HX, -1)

# the slot: a dark tunnel into the right end, closed by the connector
m.polygon([(HX, SY0, SZ0), (SLOT_END, SY0, SZ0), (SLOT_END, SY0, SZ1), (HX, SY0, SZ1)], DARK, normal=(0, 1, 0))
m.polygon([(HX, SY1, SZ0), (HX, SY1, SZ1), (SLOT_END, SY1, SZ1), (SLOT_END, SY1, SZ0)], DARK, normal=(0, -1, 0))
m.polygon([(HX, SY0, SZ0), (HX, SY1, SZ0), (SLOT_END, SY1, SZ0), (SLOT_END, SY0, SZ0)], DARK, normal=(0, 0, 1))
m.polygon([(HX, SY0, SZ1), (SLOT_END, SY0, SZ1), (SLOT_END, SY1, SZ1), (HX, SY1, SZ1)], DARK, normal=(0, 0, -1))
m.polygon([(SLOT_END, SY0, SZ0), (SLOT_END, SY1, SZ0), (SLOT_END, SY1, SZ1), (SLOT_END, SY0, SZ1)], DARK,
          normal=(1, 0, 0))

# ---------------------------------------------------------------- woodgrain


def wood_z(y):
    """the woodgrain face's z (front) at height y"""
    return ZWB + (y - YB) / (YW - YB) * (ZW - ZWB)


for sign, lines in ((1, [(-18.9, -4.0, 1.15, 0.09, GRAIN), (2.5, 18.9, 1.35, 0.12, GRAIN),
                         (-12.0, 6.0, 1.75, 0.07, GRAIN2), (-18.9, -8.0, 2.1, 0.12, GRAIN),
                         (-3.0, 14.0, 2.3, 0.09, GRAIN), (9.0, 18.9, 2.75, 0.08, GRAIN2),
                         (-15.0, 1.0, 2.85, 0.1, GRAIN), (-18.9, -11.0, 3.3, 0.08, GRAIN2),
                         (3.0, 17.0, 3.35, 0.11, GRAIN), (-8.0, 5.0, 3.6, 0.08, GRAIN)]),
                    (-1, [(-18.9, 2.0, 1.5, 0.1, GRAIN), (-6.0, 18.9, 2.4, 0.12, GRAIN),
                          (-18.9, -2.0, 3.2, 0.1, GRAIN)])):
    for x0, x1, y, h, c in lines:
        za, zb = (wood_z(y) + 0.02) * sign, (wood_z(y + h) + 0.02) * sign
        m.polygon([(x0, y, za), (x1, y, za), (x1, y + h, zb), (x0, y + h, zb)], c,
                  normal=seg_normal(FRONT[0], FRONT[1], sign))

# ---------------------------------------------------------------- front panel: RESET and OFF-ON


def gold_pt(x, z, lift=0.0):
    """a point on the front gold panel at (x, z), `lift` cm off it"""
    t = (ZR - z) / (ZR - ZG)
    y = YG0 + t * (YG1 - YG0)
    nl = math.hypot(ZR - ZG, YG1 - YG0)
    return (x, y + lift * (ZR - ZG) / nl, z + lift * (YG1 - YG0) / nl)


GN = (0, ZR - ZG, YG1 - YG0)


def gold_rect(x0, x1, z0, z1, color, lift=0.02):
    m.polygon([gold_pt(x0, z0, lift), gold_pt(x1, z0, lift), gold_pt(x1, z1, lift), gold_pt(x0, z1, lift)],
              color, normal=GN)


def gold_box(x0, x1, z0, z1, h, color):
    """a small raised block on the gold panel"""
    b = [gold_pt(x0, z1), gold_pt(x1, z1), gold_pt(x1, z0), gold_pt(x0, z0)]
    t = [gold_pt(x0, z1, h), gold_pt(x1, z1, h), gold_pt(x1, z0, h), gold_pt(x0, z0, h)]
    m.polygon(t, color, normal=GN)
    c = gold_pt((x0 + x1) / 2, (z0 + z1) / 2)
    for i in range(4):
        j = (i + 1) % 4
        mid = [(b[i][k] + b[j][k]) / 2 - c[k] for k in range(3)]
        m.polygon([b[i], b[j], t[j], t[i]], color, normal=mid)


gold_rect(-18.6, 18.6, ZR - 0.3, ZR - 0.12, DARKB)          # the thin dark line round the panel
gold_rect(-18.6, 18.6, ZG + 0.12, ZG + 0.3, DARKB)
gold_rect(11.0, 17.3, 7.35, 7.95, DARK)                      # OFF-ON track
gold_box(15.0, 16.9, 7.15, 8.15, 0.35, DARKB)                # the slider, at ON
gold_box(8.4, 10.6, 7.1, 8.2, 0.3, DARKB)                    # RESET

# ---------------------------------------------------------------- the vent block
YV = YL
m.box(-VX, YF, -ZT, VX, YV, ZT, BROWN, faces={'bottom': None, 'front': None, 'back': None})
for z0, z1 in ((-2.75, -0.45), (0.45, 2.75)):
    m.decal_xz([(-3.0, z0), (3.0, z0), (3.0, z1), (-3.0, z1)], YV, DARK)
    for i in range(7):
        x = -2.55 + i * 0.85
        m.decal_xz([(x - 0.2, z0 + 0.15), (x + 0.2, z0 + 0.15), (x + 0.2, z1 - 0.15), (x - 0.2, z1 - 0.15)],
                   YV, DARKB, lift=0.04)

# ---------------------------------------------------------------- the controllers
CY = YL + 0.35                # controller top
CW = 2.95                     # controller half width


def controller(s):
    """s = +1 right, -1 left: keypad towards the middle, disc at the end"""
    xi, xo = s * (VX + 0.25), s * (TX - 0.25)
    x0, x1 = min(xi, xo), max(xi, xo)
    m.box(x0, YF, -CW, x1, CY, CW, BROWN, faces={'bottom': None, 'front': DARKB, 'back': DARKB})
    # keypad: a light-grey frame round 4 x 3 keys (rows along x)
    kx0 = xi + s * 0.7
    kx1 = kx0 + s * 6.4
    fa, fb = min(kx0, kx1), max(kx0, kx1)
    m.box(fa, CY, -2.45, fb, CY + 0.28, 2.45, BEZEL, faces={'bottom': None})
    m.decal_xz([(fa + 0.25, -2.2), (fb - 0.25, -2.2), (fb - 0.25, 2.2), (fa + 0.25, 2.2)], CY + 0.28, DARK)
    for r in range(4):
        for c in range(3):
            kx = fa + 0.45 + r * 1.42
            kz = -2.0 + c * 1.38
            m.decal_xz([(kx, kz), (kx + 1.15, kz), (kx + 1.15, kz + 1.12), (kx, kz + 1.12)], CY + 0.28, KEY,
                       lift=0.04)
    # the disc in its dark ring
    dx = xo - s * 2.35
    m.decal_xz([(dx + 2.0 * math.cos(math.radians(a)), 2.0 * math.sin(math.radians(a))) for a in range(0, 360, 45)],
               CY, DARKB)
    m.decal_xz([(dx + 1.6 * math.cos(math.radians(a + 22.5)), 1.6 * math.sin(math.radians(a + 22.5)))
                for a in range(0, 360, 45)], CY, DISC, lift=0.04)


controller(1)
controller(-1)

if __name__ == '__main__':
    path = m.save()
    print(path, m.stats())
    print('slot z %.3f..%.3f y %.3f..%.3f end x %.3f  cart y %.3f' % (SZ0, SZ1, SY0, SY1, SLOT_END, CART_Y))
