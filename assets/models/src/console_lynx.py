# SPDX-License-Identifier: GPL-3.0-or-later
"""Atari Lynx (first model, 1989): a long, flat, dark charcoal handheld,
27.3 x 11.1 x 4.35 cm, standing upright with the screen to +Z.

Measured from Commons photos (Atari-Lynx-Flat-Front, -Front-Top,
-Front-Bottom, -Back-Top, -Back-Botton, -Casing-Bottom), x from the centre,
y from the table:
  * silhouette: a long rounded slab; the grips are the full height (11.1)
    and reach the table, the middle section is a little lower at the top
    (10.64) and lifted off the table (0.58); big rounded ends
  * front: a raised middle panel (x -7.0 .. 8.2, slightly off centre: the
    left grip is wider); on it a square raised plate (x -5.2 .. 6.5) with
    the black screen bezel (x -3.6 .. 4.75, y 2.2 .. 9.3) and the LCD;
    ON / OFF buttons left of the screen, the three Option / Pause buttons
    right of it
  * left grip: the D-pad in a round raised well (centre -8.8, 5.75, r 2.2)
  * right grip: two pairs of round A / B buttons (top and bottom, so the
    console can be turned over for left-handers) with the speaker grille
    between them
  * back: thick rounded humps behind both grips (to z -2.9), a flat middle
    with the battery cover and stickers
  * the game card (owner's manual, the Commons photos above, photos of the
    card door with it lifted): the back of the LEFT hump (behind the D-pad)
    is the card door, a curved cap over the back and the outer end of the
    hump, between the hump's two rounded corners. It is hinged along its
    inner edge, next to the card sticker, and lifts at the outer end, where
    a finger notch sits at its lower edge. Under it the card slot opens at
    the end of the console: the card goes in at the end, lying flat
    against the back, "label side down" (towards the screen), and slides
    towards the middle. A card is 6.1 long, more than the hump, so the slot
    runs on under the back, past the hump, to the connector
  * top edge: volume wheel, headphone, ComLynx and power sockets
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

BODY = (64, 64, 70)          # charcoal shell
PANEL = (70, 70, 76)         # raised middle panel
PLATE = (78, 78, 84)         # square screen plate
BEZEL = (14, 14, 16)         # black screen surround
LCD = (60, 74, 72)           # the (off) LCD
RIM = (46, 46, 50)           # D-pad well
DPAD = (24, 24, 26)          # D-pad, buttons
BUTTON = (30, 30, 33)
GRILLE = (16, 16, 18)        # speaker holes, sockets
SLOT = (10, 10, 12)          # inside the card slot
STICKER = (112, 112, 118)    # silver stickers on the back
COVER = (54, 54, 60)         # battery cover

ZF = 1.1        # front face of the grips
ZP = 1.3        # front of the raised middle panel
ZS = 1.45       # front of the screen plate
ZB = -1.6       # back face (middle)
ZH = -2.5       # humps: straight sides to here ...
ZHB = -2.9      # ... then chamfered to the back

# the left hump: its inner wall, and the card door and slot in it
HUMP_X = -9.0                      # the hump's inner wall
BAND_Y0, BAND_Y1 = 2.4, 8.6        # the slot: between the left end's corners (silhouette points)
DOOR_GAP = 0.03                    # seam between the door and the hump's rounded corners
DOOR_T = 0.25                      # the door's end and inner walls
ZBD = ZB - 0.02                    # the door's lower edge on its inner side, just off the back
ZEND = -1.23                       # ... and round the end, down over the slot's mouth
ZDU = -1.8                         # the door's underside (clears the card's lip)
Z_FLOOR = -1.2                     # the slot's floor, sunk into the body
SLOT_IN = -6.65                    # the slot's inner end, the connector (a card is 6.1 long)
HINGE = (HUMP_X, ZH)               # the door's hinge line (x, z), along y
NOTCH_R = 0.45                     # the finger notch at the door's lower edge

# half silhouette (x >= 0), from the top centre round the right end to the bottom centre
HALF = [(5.5, 10.64), (10.5, 11.08), (12.3, 10.5), (13.2, 8.6), (13.65, 5.5),
        (13.2, 2.4), (12.3, 0.8), (10.5, 0.0), (5.5, 0.58)]


def silhouette():
    right = HALF                                         # clockwise on the right side
    left = [(-x, y) for x, y in reversed(HALF)]          # bottom centre round the left end to the top
    return right + left


def y_on(pts, x, top):
    """y of the silhouette edge (top or bottom) at x."""
    best = None
    n = len(pts)
    for i in range(n):
        (xa, ya), (xb, yb) = pts[i], pts[(i + 1) % n]
        if xa == xb or not (min(xa, xb) <= x <= max(xa, xb)):
            continue
        y = ya + (yb - ya) * (x - xa) / (xb - xa)
        if best is None or (top and y > best) or (not top and y < best):
            best = y
    return best


def offset(poly, d):
    """Inset a counter-clockwise 2D polygon by d."""
    n = len(poly)
    out = []
    for i in range(n):
        p0, p1, p2 = poly[i - 1], poly[i], poly[(i + 1) % n]

        def nrm(a, b):
            ex, ey = b[0] - a[0], b[1] - a[1]
            l = math.hypot(ex, ey)
            return (-ey / l, ex / l)               # left normal = inwards for CCW
        n0, n1 = nrm(p0, p1), nrm(p1, p2)
        bx, by = n0[0] + n1[0], n0[1] + n1[1]
        bl = math.hypot(bx, by)
        bx, by = bx / bl, by / bl
        k = d / max(0.3, bx * n1[0] + by * n1[1])
        out.append((p1[0] + bx * k, p1[1] + by * k))
    return out


def ccw(poly):
    s = sum(poly[i][0] * poly[(i + 1) % len(poly)][1] - poly[(i + 1) % len(poly)][0] * poly[i][1]
            for i in range(len(poly)))
    return poly if s > 0 else list(reversed(poly))


def pull_in(x, y, side):
    """Pull an outer point in a little so the hump sits inside the shell edge."""
    cx, cy = side * 11.5, 5.5
    d = math.hypot(x - cx, y - cy)
    return (x - 0.1 * (x - cx) / d, y - 0.1 * (y - cy) / d)


def hump_outline(sil, side, wall, keep_end=False):
    """The hump's outline (counter-clockwise): its straight inner wall at
    x = wall, then the shell edge round the end, pulled in a little."""
    lim = 13.7 if keep_end else 13.6          # the right hump drops the end point: budget
    pts = [p for p in sil if p[0] * side > abs(wall) + 0.3 and abs(p[0]) < lim]
    yb = y_on(sil, wall, False) + 0.1
    yt = y_on(sil, wall, True) - 0.1
    outer = [pull_in(x, y, side) for x, y in pts]
    return ccw([(wall, yt)] + outer + [(wall, yb)] if side > 0 else [(wall, yb)] + outer + [(wall, yt)])


def hump(m, sil, side):
    """The thick rounded hump behind a grip: straight sides from the back
    face ZB to ZH, then a chamfer to the back ZHB. side = -1 left, +1 right.
    Its inner wall is the straight edge at x = wall."""
    wall = HUMP_X if side < 0 else 9.25
    outer = hump_outline(sil, side, wall)
    inner = offset(outer, 0.5)
    n = len(outer)
    wall_seg = None
    for i in range(n):
        a, b = outer[i], outer[(i + 1) % n]
        if abs(a[0] - wall) < 1e-6 and abs(b[0] - wall) < 1e-6:
            wall_seg = i
            continue
        # straight side (outward normal), CCW seen from outside
        m.quad((a[0], a[1], ZB), (a[0], a[1], ZH), (b[0], b[1], ZH), (b[0], b[1], ZB), BODY)
    for i in range(n):
        a, b = outer[i], outer[(i + 1) % n]
        ai, bi = inner[i], inner[(i + 1) % n]
        m.quad((a[0], a[1], ZH), (ai[0], ai[1], ZHB), (bi[0], bi[1], ZHB), (b[0], b[1], ZH), BODY)
    m.polygon([(x, y, ZHB) for x, y in inner], BODY, normal=(0, 0, -1))
    # the inner wall, facing the middle of the console
    a, b = outer[wall_seg], outer[(wall_seg + 1) % n]
    y0, y1 = min(a[1], b[1]), max(a[1], b[1])
    m.polygon([(wall, y0, ZB), (wall, y1, ZB), (wall, y1, ZH), (wall, y0, ZH)], BODY, normal=(-side, 0, 0))


def clip_y(poly, lo=None, hi=None):
    """Clip a 2D polygon to lo <= y <= hi."""
    def clip(pts, inside, cut):
        out = []
        for i in range(len(pts)):
            a, b = pts[i], pts[(i + 1) % len(pts)]
            if inside(a):
                out.append(a)
            if inside(a) != inside(b):
                t = (cut - a[1]) / (b[1] - a[1])
                out.append((a[0] + (b[0] - a[0]) * t, cut))
        return out
    if lo is not None:
        poly = clip(poly, lambda p: p[1] >= lo, lo)
    if hi is not None:
        poly = clip(poly, lambda p: p[1] <= hi, hi)
    return poly


def inset_edges(poly, ds):
    """Inset a counter-clockwise 2D polygon, edge i (poly[i] -> poly[i+1])
    by ds[i]; each corner where the two moved edges meet."""
    n = len(poly)
    lines = []
    for i in range(n):
        a, b = poly[i], poly[(i + 1) % n]
        ex, ey = b[0] - a[0], b[1] - a[1]
        el = math.hypot(ex, ey)
        nx, ny = -ey / el, ex / el                     # inwards for CCW
        lines.append((nx, ny, nx * a[0] + ny * a[1] + ds[i]))
    out = []
    for i in range(n):
        n0x, n0y, c0 = lines[i - 1]
        n1x, n1y, c1 = lines[i]
        det = n0x * n1y - n0y * n1x
        if abs(det) < 1e-9:
            out.append((poly[i][0] + n1x * ds[i], poly[i][1] + n1y * ds[i]))
        else:
            out.append(((c0 * n1y - n0y * c1) / det, (n0x * c1 - c0 * n1x) / det))
    return out


def edge_kinds(poly, cuts):
    """'cut' along a clip line, 'wall' on the hump's inner wall, else 'out'."""
    ks = []
    for i in range(len(poly)):
        a, b = poly[i], poly[(i + 1) % len(poly)]
        if any(abs(a[1] - c) < 1e-6 and abs(b[1] - c) < 1e-6 for c in cuts):
            ks.append('cut')
        elif abs(a[0] - HUMP_X) < 1e-6 and abs(b[0] - HUMP_X) < 1e-6:
            ks.append('wall')
        else:
            ks.append('out')
    return ks


def hump_corner(m, poly, kinds):
    """One of the left hump's rounded corners, above or below the door: the
    hump's sides and chamfer, cut off straight beside the door."""
    ins = inset_edges(poly, [0.0 if k == 'cut' else 0.5 for k in kinds])
    n = len(poly)
    for i in range(n):
        a, b = poly[i], poly[(i + 1) % n]
        ai, bi = ins[i], ins[(i + 1) % n]
        m.quad((a[0], a[1], ZB), (a[0], a[1], ZH), (b[0], b[1], ZH), (b[0], b[1], ZB), BODY)
        m.quad((a[0], a[1], ZH), (ai[0], ai[1], ZHB), (bi[0], bi[1], ZHB), (b[0], b[1], ZH), BODY)
    m.polygon([(x, y, ZHB) for x, y in ins], BODY, normal=(0, 0, -1))


def card_door(m, sil):
    """The card door: the hump's back and end between its corners, closed.
    Outside the hump's sides and chamfer, its end coming down over the
    slot's mouth; inside a sloping skirt round the end and the inner edge,
    and an underside above the card."""
    top = pull_in(-13.2, 8.6, -1)                  # the end's corners, pulled in like the hump
    bot = pull_in(-13.2, 2.4, -1)
    apex = pull_in(-13.65, 5.5, -1)
    y0, y1 = BAND_Y0 + DOOR_GAP, BAND_Y1 - DOOR_GAP

    def on_end(p, y):                              # the end's slant, run on to y
        return (p[0] + (apex[0] - p[0]) * (y - p[1]) / (apex[1] - p[1]), y)
    poly = [on_end(bot, y0), (HUMP_X, y0), (HUMP_X, y1), on_end(top, y1), apex]
    kinds = ['cut', 'wall', 'cut', 'out', 'out']
    ins = inset_edges(poly, [0.0 if k == 'cut' else 0.5 for k in kinds])        # the top
    und = inset_edges(poly, [0.0 if k == 'cut' else DOOR_T for k in kinds])     # the underside
    n = len(poly)
    low = [ZBD if abs(p[0] - HUMP_X) < 1e-6 else ZEND for p in poly]       # each corner's lower edge
    for i in range(n):
        if kinds[i] == 'cut':
            continue
        j = (i + 1) % n
        a, b, za, zb = poly[i], poly[j], low[i], low[j]
        ai, bi = ins[i], ins[j]
        qa, qb = und[i], und[j]
        m.quad((a[0], a[1], za), (a[0], a[1], ZH), (b[0], b[1], ZH), (b[0], b[1], zb), BODY)
        m.quad((a[0], a[1], ZH), (ai[0], ai[1], ZHB), (bi[0], bi[1], ZHB), (b[0], b[1], ZH), BODY)
        m.quad((a[0], a[1], za), (b[0], b[1], zb), (qb[0], qb[1], ZDU), (qa[0], qa[1], ZDU), BODY)
    m.polygon([(x, y, ZHB) for x, y in ins], BODY, normal=(0, 0, -1))
    m.polygon([(x, y, ZDU) for x, y in und], BODY, normal=(0, 0, 1))
    # the two cut sides: the door's cross-section
    for i in range(n):
        if kinds[i] != 'cut':
            continue
        j = (i + 1) % n
        a, b, za, zb = poly[i], poly[j], low[i], low[j]
        ai, bi = ins[i], ins[j]
        qa, qb = und[i], und[j]
        y = a[1]
        m.polygon([(a[0], y, za), (a[0], y, ZH), (ai[0], y, ZHB), (bi[0], y, ZHB), (b[0], y, ZH),
                   (b[0], y, zb), (qb[0], y, ZDU), (qa[0], y, ZDU)],
                  BODY, normal=(0, -1 if b[0] > a[0] else 1, 0))
    # the finger notch at the lower edge of the end, either side of its point
    for p in (poly[0], poly[3]):
        k = (p[0] - apex[0]) / (p[1] - apex[1])

        def at(y, z):
            return (apex[0] + k * (y - apex[1]) - 0.02, y, z)
        sgn = 1 if p[1] > apex[1] else -1
        arc = [at(apex[1] + sgn * NOTCH_R * math.cos(math.radians(a)), ZEND - NOTCH_R * math.sin(math.radians(a)))
               for a in (0, 45, 90)]
        m.polygon([at(apex[1], ZEND)] + arc, GRILLE, normal=(-1, -k, 0))


def shell(m, sil):
    """The body: a slab from the back ZB to the front ZF, its back open at
    the left end where the card slot is sunk into it, down to Z_FLOOR."""
    m.extrude_xy(sil, ZB, ZF, BODY, back=False, side=False)
    end = [(-13.2, 2.4), (-13.65, 5.5), (-13.2, 8.6)]
    # the back, with the slot's mouth cut out of it at the left end
    back = []
    for p in sil:
        if p == end[1]:
            back += [(HUMP_X, BAND_Y0), (HUMP_X, BAND_Y1)] if sil.index(end[0]) < sil.index(end[2]) \
                else [(HUMP_X, BAND_Y1), (HUMP_X, BAND_Y0)]
        else:
            back.append(p)
    m.polygon([(x, y, ZB) for x, y in back], BODY, normal=(0, 0, -1))
    # the sides; along the left end they stop at the slot's floor
    pts = sil if sum(sil[i][0] * sil[(i + 1) % len(sil)][1] - sil[(i + 1) % len(sil)][0] * sil[i][1]
                     for i in range(len(sil))) > 0 else list(reversed(sil))
    for i in range(len(pts)):
        a, b = pts[i], pts[(i + 1) % len(pts)]
        z0 = Z_FLOOR if a in end and b in end else ZB
        m.quad((a[0], a[1], ZF), (a[0], a[1], z0), (b[0], b[1], z0), (b[0], b[1], ZF), BODY)
    # the slot: its floor, its sides and the connector end, dark
    m.polygon([(x, y, Z_FLOOR) for x, y in [end[0], (SLOT_IN, BAND_Y0), (SLOT_IN, BAND_Y1), end[2], end[1]]],
              SLOT, normal=(0, 0, -1))
    m.polygon([(end[0][0], BAND_Y0, Z_FLOOR), (SLOT_IN, BAND_Y0, Z_FLOOR), (SLOT_IN, BAND_Y0, ZB),
               (end[0][0], BAND_Y0, ZB)], SLOT, normal=(0, 1, 0))
    m.polygon([(end[2][0], BAND_Y1, Z_FLOOR), (SLOT_IN, BAND_Y1, Z_FLOOR), (SLOT_IN, BAND_Y1, ZB),
               (end[2][0], BAND_Y1, ZB)], SLOT, normal=(0, -1, 0))
    m.polygon([(SLOT_IN, BAND_Y0, Z_FLOOR), (SLOT_IN, BAND_Y1, Z_FLOOR), (SLOT_IN, BAND_Y1, ZB),
               (SLOT_IN, BAND_Y0, ZB)], SLOT, normal=(-1, 0, 0))


def left_hump(m, sil):
    """The left hump: its two rounded corners, and the card door between them."""
    outer = hump_outline(sil, -1, HUMP_X, keep_end=True)
    for piece, cuts in ((clip_y(outer, hi=BAND_Y0), [BAND_Y0]), (clip_y(outer, lo=BAND_Y1), [BAND_Y1])):
        hump_corner(m, piece, edge_kinds(piece, cuts))
    with m.part('door'):
        card_door(m, sil)

def drop_undersides(m):
    """Leave out the faces that point straight down. Every frontend camera
    looks from above (pitch 8 to 30 degrees, any yaw), so they are never
    seen; the door's lower side still points down when it is open, as it
    turns about an upright hinge. The other models do the same with
    faces={'bottom': None}. Saves the triangles the card door costs."""
    keep = []
    for t, (ia, ib, ic, _) in enumerate(m.tris):
        a, b, c = m.verts[ia], m.verts[ib], m.verts[ic]
        u = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
        v = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        if n[1] > -0.98 * math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2):
            keep.append(t)
    m.tris = [m.tris[t] for t in keep]
    m.parts = {i: m.parts[t] for i, t in enumerate(keep) if t in m.parts}
    m.uvs = {i: m.uvs[t] for i, t in enumerate(keep) if t in m.uvs}


def build():
    m = Model('lynx', 'console')
    sil = silhouette()

    # ---- the shell, with the card slot sunk into its back at the left end
    shell(m, sil)

    # ---- raised middle panel (follows the top and bottom edges)
    xl, xr = -7.0, 8.2
    panel = [(xl, y_on(sil, xl, False)), (-5.5, 0.58), (5.5, 0.58), (xr, y_on(sil, xr, False)),
             (xr, y_on(sil, xr, True)), (5.5, 10.64), (-5.5, 10.64), (xl, y_on(sil, xl, True))]
    m.extrude_xy(panel, ZF, ZP, PANEL, back=False)

    # ---- square screen plate, bezel, LCD
    m.box(-5.2, 1.1, ZP, 6.5, 10.0, ZS, PLATE, faces={'back': None})
    m.decal_xy([(-3.6, 2.2), (4.75, 2.2), (4.75, 9.3), (-3.6, 9.3)], ZS, BEZEL)
    m.decal_xy([(-3.15, 3.3), (4.3, 3.3), (4.3, 8.15), (-3.15, 8.15)], ZS, LCD, lift=0.04)

    # ON / OFF (left of the screen) and Option 1 / Pause / Option 2 (right)
    for y in (6.6, 5.0):
        m.box(-5.0, y - 0.26, ZS, -3.9, y + 0.26, ZS + 0.18, BUTTON, faces={'back': None})
    for y in (7.2, 5.75, 4.2):
        m.box(6.75, y - 0.24, ZP, 7.85, y + 0.24, ZP + 0.2, BUTTON, faces={'back': None})

    # ---- D-pad in its round well (left grip)
    cx, cy = -8.8, 5.75
    m.cylinder_z(cx, cy, 2.15, ZF, ZF + 0.12, RIM, segments=10, back=False, side=PANEL)
    a, b = 1.35, 0.42
    cross = [(b, -a), (b, -b), (a, -b), (a, b), (b, b), (b, a), (-b, a), (-b, b), (-a, b), (-a, -b), (-b, -b), (-b, -a)]
    m.extrude_xy([(cx + x, cy + y) for x, y in cross], ZF + 0.12, ZF + 0.4, BEZEL, back=False, side=DPAD)

    # ---- A / B buttons (two pairs, right grip) and the speaker grille
    for bx, by in ((9.65, 9.2), (11.5, 9.4), (9.65, 2.2), (11.5, 2.0)):
        m.cylinder_z(bx, by, 0.78, ZF, ZF + 0.3, BUTTON, segments=8, back=False, side=DPAD)
    for i in range(4):
        for j in range(5):
            x = 9.6 + i * 0.85
            y = 3.65 + j * 0.95
            m.decal_xy([(x - 0.2, y - 0.2), (x + 0.2, y - 0.2), (x + 0.2, y + 0.2), (x - 0.2, y + 0.2)],
                       ZF, GRILLE)

    # ---- humps behind the grips; the card door in the left one
    left_hump(m, sil)
    hump(m, sil, +1)

    # ---- back: battery cover, the Atari sticker, the card pictogram sticker
    def back_decal(x0, y0, x1, y1, col):
        m.polygon([(x1, y0, ZB - 0.02), (x0, y0, ZB - 0.02), (x0, y1, ZB - 0.02), (x1, y1, ZB - 0.02)],
                  col, normal=(0, 0, -1))
    back_decal(-5.1, 1.3, 0.9, 9.6, COVER)
    back_decal(1.8, 4.6, 8.6, 9.1, STICKER)
    back_decal(-8.7, 4.3, -5.9, 8.6, STICKER)

    # ---- top edge: volume wheel, headphones, ComLynx, power
    yt = 10.64 + 0.02
    for x, w, d, col in ((-6.4, 0.9, 0.6, DPAD), (-3.6, 0.45, 0.45, GRILLE), (-1.15, 0.45, 0.45, GRILLE),
                         (0.7, 0.5, 0.5, GRILLE)):
        m.decal_xz([(x - w / 2, -0.4 + d / 2), (x + w / 2, -0.4 + d / 2), (x + w / 2, -0.4 - d / 2),
                    (x - w / 2, -0.4 - d / 2)], 10.64, col)
    _ = yt
    drop_undersides(m)
    return m


if __name__ == '__main__':
    m = build()
    print(m.stats())
    print(m.save())
