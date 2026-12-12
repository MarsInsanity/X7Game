# SPDX-License-Identifier: GPL-3.0-or-later
"""Low-poly Nintendo Virtual Boy (VUE-001, 1995) on its stand (VUE-002).
The controller is left out.

+Z is the face with the logo and the V-shaped "nose bridge" in its lower
edge, the face Nintendo's product photos show (the instruction booklet
calls it the back; the player looks in from -Z, through the eyeshade).

Real size of the visor unit: 25.4 cm wide (Nintendo's spec, 10 in; it
includes the side caps) and 11 cm tall (GB Tsushin, 110 mm). The depth,
11.5 cm for the body plus 5.7 cm of eyeshade, and every other measurement
here, come from iFixit's straight photos of the underside and of the
eyeshade side (Virtual Boy teardown, step 2; 56.8 px per cm against the
25.4 cm width), checked against the underside drawing in the instruction
booklet and Commons photos (Virtual-Boy-Set.png, Virtual boy.jpg,
Virtual Boy system.png, Nintendo-Virtual-Boy-Stand-FL.jpg, ...):

red shell   22.9 x 11.5 cm, its lower edge 3.7 cm above the bottom of the
            under-housing, rising in a V to 4.9 cm in the middle of the
            logo face; rounded corners, a rounded top edge; the raised top
            plate with the cigar-shaped ridge across it that carries the
            grey focus slider, and the grey IPD dial in front of it.
black       the lower shell under the red one (a 1 cm band all round,
            following the V), the black side caps at the eyeshade end of
            each side (speaker slots, the Nintendo oval), the under-housing
            (13.3 x 2.7 cm) with the Game Pak slot, and the stand's mount.
eyeshade    the black foam hood on the -Z side, 18 cm across, its rim
            dipping at the brow, its cheek flaps either side of the nose
            cut; the dark lens window inside.
stand       its clamp on the mount (release button toward the player,
            knob on the player's right), the neck and the oval hub, two
            wire legs: each runs from the hub down to a corner toward the
            player, then along the floor to a rubber tip toward the logo
            side ("the ends of the stand should be pointing away from you",
            instruction booklet, set-up step 1). The unit's under-housing
            stands 19 cm above the table (estimated from photos).

The game: the slot is in the under-housing, its mouth in the housing's
logo-side face (z 5.3) under the V: the Game Pak goes in flat, label up,
sliding horizontally toward the eyeshade (-Z) "straight into the Virtual
Boy until it stops" (instruction booklet, set-up step 7). Seated, its end
is flush with the mouth (iFixit's underside photo shows the inserted Game
Pak's end there). Slot: x +-3.95, y 0.25 .. 1.05 above the housing bottom,
back wall at z -1.7; above the slot a shallow dark recess to 2.6. No
moving parts (the slot has no door).
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

RED = (208, 30, 36)          # the red upper shell
BLACK = (40, 40, 46)         # lower shell, side caps, under-housing
FOAM = (62, 62, 68)          # the eyeshade's foam
GREY = (136, 136, 140)       # focus slider, IPD dial
DARK = (12, 12, 14)          # slot, lens window, speaker slots
STAND = (32, 32, 36)         # the stand

YU = 19.0                    # bottom of the under-housing, above the table
m = Model('virtualboy', 'console')


# ------------------------------------------------------------ helpers
def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def tri_out(a, b, c, color, hint):
    """A triangle facing the side `hint` points to."""
    if dot(cross(sub(b, a), sub(c, a)), hint) < 0:
        b, c = c, b
    m.tri(a, b, c, color)


def quad_out(a, b, c, d, color, hint):
    tri_out(a, b, c, color, hint)
    tri_out(a, c, d, color, hint)


def P(x, y, z):
    """A point, y measured from the bottom of the under-housing."""
    return (x, YU + y, z)


def arc(cx, cz, r, a0, a1, seg):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / seg)),
             cz + r * math.sin(math.radians(a0 + (a1 - a0) * i / seg))) for i in range(seg + 1)]


def inset(poly, d):
    """Inset an outline (x, z), counter-clockwise seen from above, by d."""
    q = [(x, -z) for x, z in poly]
    n = len(q)
    out = []
    for i in range(n):
        p0, p1, p2 = q[i - 1], q[i], q[(i + 1) % n]

        def nrm(a, b):
            ex, ey = b[0] - a[0], b[1] - a[1]
            ln = math.hypot(ex, ey)
            return (-ey / ln, ex / ln)
        n0, n1 = nrm(p0, p1), nrm(p1, p2)
        bx, by = n0[0] + n1[0], n0[1] + n1[1]
        bl = math.hypot(bx, by)
        bx, by = bx / bl, by / bl
        k = d / max(0.3, bx * n1[0] + by * n1[1])
        out.append((p1[0] + bx * k, -(p1[1] + by * k)))
    return out


# ------------------------------------------------------------ the red shell
XW, ZL, ZE = 11.45, 5.75, -5.75       # half width; logo face; eyeshade end
outline = ([(-9.45, ZL), (-4.5, ZL), (-1.0, ZL), (1.0, ZL), (4.5, ZL), (9.45, ZL)]
           + arc(9.45, 3.75, 2.0, 90, 0, 2)[1:]
           + arc(10.45, -4.75, 1.0, 0, -90, 2)
           + arc(-10.45, -4.75, 1.0, -90, -180, 2)
           + arc(-9.45, 3.75, 2.0, 180, 90, 2)[:-1])
N = len(outline)


def lower_edge(x, z):
    """Height of the red shell's lower edge: the V in the logo face."""
    if z < ZL - 1e-6:
        return 3.7
    return 3.7 + 1.2 * min(1.0, max(0.0, (4.5 - abs(x)) / 3.5))


Y_SIDE, Y_TOP = 9.4, 10.1
LIP, STEP = 1.3, 0.3                  # the lower lip: its height, how far it stands out
upper = inset(outline, STEP)
top = inset(upper, 0.8)
for i in range(N):
    j = (i + 1) % N
    (xa, za), (xb, zb) = outline[i], outline[j]
    (xc, zc), (xd, zd) = upper[i], upper[j]
    (xe, ze), (xf, zf) = top[i], top[j]
    ya, yb = lower_edge(xa, za), lower_edge(xb, zb)
    hint = (za - zb, 0, xb - xa)               # outward (the outline is CCW seen from above)
    # the black lower shell, a band under the red one
    quad_out(P(xa, ya - 1.0, za), P(xb, yb - 1.0, zb), P(xb, yb, zb), P(xa, ya, za), BLACK, hint)
    # the red lip, its ledge, the shell above it, the rounded top edge
    quad_out(P(xa, ya, za), P(xb, yb, zb), P(xb, yb + LIP, zb), P(xa, ya + LIP, za), RED, hint)
    quad_out(P(xa, ya + LIP, za), P(xb, yb + LIP, zb), P(xd, yb + LIP, zd), P(xc, ya + LIP, zc), RED,
             (0, 1, 0))
    quad_out(P(xc, ya + LIP, zc), P(xd, yb + LIP, zd), P(xd, Y_SIDE, zd), P(xc, Y_SIDE, zc), RED, hint)
    quad_out(P(xc, Y_SIDE, zc), P(xd, Y_SIDE, zd), P(xf, Y_TOP, zf), P(xe, Y_TOP, ze), RED,
             (hint[0], 1.0, hint[2]))
m.polygon([P(x, Y_TOP, z) for x, z in top], RED, normal=(0, 1, 0))

# ------------------------------------------------------------ top
# the raised plate
plate = [(-4.85, -5.75), (-4.85, -1.2), (-3.4, 0.1), (-1.6, 0.5), (1.6, 0.5), (3.4, 0.1),
         (4.85, -1.2), (4.85, -5.75)]
m.prism([(x, z) for x, z in plate], YU + 9.3, YU + 10.75, RED, bottom=False)
# the cigar-shaped ridge across it, carrying the focus slider
ZR, YR, RR = -3.6, 10.6, 0.55
ring = [(YR + RR * math.sin(math.radians(a)), ZR + RR * math.cos(math.radians(a))) for a in range(0, 360, 60)]
for k in range(6):
    (ya, za), (yb, zb) = ring[k], ring[(k + 1) % 6]
    hint = (0, (ya + yb) / 2 - YR, (za + zb) / 2 - ZR)
    quad_out(P(-7.2, ya, za), P(7.2, ya, za), P(7.2, yb, zb), P(-7.2, yb, zb), RED, hint)
    for s in (-1, 1):
        tri_out(P(s * 7.2, ya, za), P(s * 7.2, yb, zb), P(s * 9.2, YR, ZR), RED,
                (s * 1.0, (ya + yb) / 2 - YR, (za + zb) / 2 - ZR))
# the grey focus slider on it
m.cylinder_x(ZR, YU + YR, 0.72, -2.6, 2.6, GREY, segments=6)
# the IPD dial in front of it
m.prism([(-1.7, -1.0), (-0.9, -1.85), (0.9, -1.85), (1.7, -1.0), (0.9, -0.15), (-0.9, -0.15)],
        YU + 10.7, YU + 11.0, GREY, bottom=False)

# ------------------------------------------------------------ side caps
for s in (-1, 1):
    x0, x1 = sorted((s * 11.0, s * 12.35))
    m.box(x0, YU + 2.5, -5.85, x1, YU + 7.8, 1.4, BLACK,
          faces={'bottom': None})
    xo = s * 12.35 + s * 0.02
    for k in range(4):                                  # speaker slots
        y = 5.6 + 0.5 * k
        m.polygon([P(xo, y, -4.6), P(xo, y, -2.4), P(xo, y + 0.18, -2.4), P(xo, y + 0.18, -4.6)],
                  DARK, normal=(s, 0, 0))
    m.polygon([P(xo, 4.0 + 0.32 * math.sin(math.radians(a)), -0.4 + 0.75 * math.cos(math.radians(a)))
               for a in range(0, 360, 60)], DARK, normal=(s, 0, 0))   # the Nintendo oval

# ------------------------------------------------------------ under-housing
HX, HZ0, HZ1 = 6.65, -5.75, 5.3       # half width, back (under the eyeshade), slot face
SX, SY0, SY1, SZ = 3.95, 0.25, 1.05, -1.7   # slot: half width, floor, roof, back wall
RY, RZ = 2.6, 4.5                     # the dark recess above it: top, back


def housing_top(x):
    return max(2.7, lower_edge(x, ZL) - 1.0)


m.polygon([P(-HX, 0, HZ0), P(-HX, 0, HZ1), P(-HX, 2.7, HZ1), P(-HX, 2.7, HZ0)], BLACK, normal=(-1, 0, 0))
m.polygon([P(HX, 0, HZ0), P(HX, 0, HZ1), P(HX, 2.7, HZ1), P(HX, 2.7, HZ0)], BLACK, normal=(1, 0, 0))
m.polygon([P(-HX, 0, HZ0), P(HX, 0, HZ0), P(HX, 2.7, HZ0), P(-HX, 2.7, HZ0)], BLACK, normal=(0, 0, -1))
face = [(-HX, 0), (-SX, 0), (-SX, RY), (SX, RY), (SX, 0), (HX, 0), (HX, 2.7), (4.5, 2.7),
        (1.0, housing_top(1.0)), (-1.0, housing_top(-1.0)), (-4.5, 2.7), (-HX, 2.7)]
m.polygon([P(x, y, HZ1) for x, y in face], BLACK, normal=(0, 0, 1))
m.polygon([P(-SX, 0, HZ1), P(SX, 0, HZ1), P(SX, SY0, HZ1), P(-SX, SY0, HZ1)], BLACK, normal=(0, 0, 1))
# inside the mouth: the side walls, the floor, the slot's back wall, the recess's back wall
for s in (-1, 1):
    side = [(HZ1, SY0), (HZ1, RY), (RZ, RY), (RZ, SY1), (SZ, SY1), (SZ, SY0)]
    m.polygon([P(s * SX, y, z) for z, y in side], DARK, normal=(-s, 0, 0))
m.polygon([P(-SX, SY0, SZ), P(SX, SY0, SZ), P(SX, SY0, HZ1), P(-SX, SY0, HZ1)], DARK, normal=(0, 1, 0))
m.polygon([P(-SX, SY0, SZ), P(SX, SY0, SZ), P(SX, SY1, SZ), P(-SX, SY1, SZ)], DARK, normal=(0, 0, 1))
m.polygon([P(-SX, SY1, RZ), P(SX, SY1, RZ), P(SX, RY, RZ), P(-SX, RY, RZ)], BLACK, normal=(0, 0, 1))
# the mount under it, that the stand clamps
m.box(-2.45, YU - 1.1, -2.9, 2.45, YU, 1.4, BLACK, faces={'top': None, 'bottom': None})

# ------------------------------------------------------------ eyeshade
# (x, y, rim z) round the rim, right half from the brow to the nose; the
# base loop where it meets the shell at z -5.7
RIM = [(0.0, 9.1, -9.4), (4.6, 9.7, -10.4), (8.4, 8.4, -11.0), (9.1, 4.8, -11.4),
       (8.3, 1.2, -11.0), (4.6, 0.45, -10.4), (2.1, 1.3, -8.2), (1.5, 3.6, -6.3)]
BASE = [(0.0, 9.0), (4.2, 9.2), (7.6, 8.4), (8.2, 5.0), (7.4, 2.8), (4.2, 1.6), (2.1, 1.6), (1.5, 3.6)]
ZB = -5.4


def mirror(seq):
    return seq + [(-p[0],) + tuple(p[1:]) for p in reversed(seq[1:])]


rim, base = mirror(RIM), mirror(BASE)
NL = len(rim)
area = sum(base[i][0] * base[(i + 1) % NL][1] - base[(i + 1) % NL][0] * base[i][1] for i in range(NL))


def outward(loop, i, j):
    """The 2D normal of loop segment i -> j pointing out of the hood."""
    dx, dy = loop[j][0] - loop[i][0], loop[j][1] - loop[i][1]
    ln = math.hypot(dx, dy)
    return (dy / ln, -dx / ln) if area > 0 else (-dy / ln, dx / ln)


def thin(loop, t):
    """The loop moved t into the hood (the foam is t thick)."""
    out = []
    for i in range(NL):
        n0, n1 = outward(loop, i - 1, i), outward(loop, i, (i + 1) % NL)
        nx, ny = n0[0] + n1[0], n0[1] + n1[1]
        nl = math.hypot(nx, ny)
        k = t / max(0.4, (nx * n1[0] + ny * n1[1]) / nl)
        out.append((loop[i][0] - nx / nl * k, loop[i][1] - ny / nl * k) + tuple(loop[i][2:]))
    return out


rim_in, base_in = thin(rim, 0.3), thin(base, 0.3)
HOOD_IN = set()                       # the hood's inside: kept even where it faces down
for i in range(NL):
    j = (i + 1) % NL
    o = outward(base, i, j) + (0,)
    quad_out(P(base[i][0], base[i][1], ZB), P(base[j][0], base[j][1], ZB),
             P(rim[j][0], rim[j][1], rim[j][2]), P(rim[i][0], rim[i][1], rim[i][2]), FOAM, o)
    t0 = len(m.tris)
    quad_out(P(base_in[i][0], base_in[i][1], ZB), P(base_in[j][0], base_in[j][1], ZB),
             P(rim_in[j][0], rim_in[j][1], rim_in[j][2]), P(rim_in[i][0], rim_in[i][1], rim_in[i][2]),
             FOAM, (-o[0], -o[1], 0))
    HOOD_IN.update(range(t0, len(m.tris)))
    quad_out(P(rim[i][0], rim[i][1], rim[i][2]), P(rim[j][0], rim[j][1], rim[j][2]),
             P(rim_in[j][0], rim_in[j][1], rim_in[j][2]), P(rim_in[i][0], rim_in[i][1], rim_in[i][2]),
             FOAM, (0, 0, -1))
m.polygon([P(x, y, ZE - 0.05) for x, y in base_in], DARK, normal=(0, 0, -1))   # lens window

# ------------------------------------------------------------ stand
# clamp on the mount, its release button toward the player, knob on the player's right (-X)
m.box(-2.6, YU - 3.2, -2.75, 2.6, YU - 0.6, 1.25, STAND, faces={'bottom': None})
m.polygon([P(-1.0, -2.8, -2.77), P(1.0, -2.8, -2.77), P(1.0, -1.4, -2.77), P(-1.0, -1.4, -2.77)],
          DARK, normal=(0, 0, -1))
m.cylinder_x(-0.75, YU - 1.9, 0.3, -3.1, -2.6, STAND, segments=4, right=False)
m.cylinder_x(-0.75, YU - 1.9, 0.8, -3.7, -3.1, STAND, segments=6)
# neck
m.box(-0.9, YU - 4.9, -1.6, 0.9, YU - 3.2, 0.1, STAND, faces={'bottom': None, 'top': None})
# the oval hub, facing the player, tilted up


def hub_xf(p):
    x, y, z = p[0] * 2.0, p[1] * 1.4, p[2]                     # an oval 4.0 x 2.8
    a = math.radians(30)                                        # tilted to face up a little
    y, z = y * math.cos(a) - z * math.sin(a), y * math.sin(a) + z * math.cos(a)
    return (x, y + YU - 5.7, z - 1.2)


HUB_N = hub_xf((0, 0, -1))
HUB_N = (HUB_N[0], HUB_N[1] - (YU - 5.7), HUB_N[2] + 1.2)      # the face's normal, toward the player
ov = [(math.cos(math.radians(22.5 + 45 * k)), math.sin(math.radians(22.5 + 45 * k))) for k in range(8)]
front = [hub_xf((x, y, -0.6)) for x, y in ov]
rear = [hub_xf((x, y, 0.6)) for x, y in ov]
m.polygon(front, STAND, normal=HUB_N)
m.polygon(rear, STAND, normal=(-HUB_N[0], -HUB_N[1], -HUB_N[2]))
for k in range(8):
    k1 = (k + 1) % 8
    mid = hub_xf(((ov[k][0] + ov[k1][0]) / 2, (ov[k][1] + ov[k1][1]) / 2, 0))
    cen = hub_xf((0, 0, 0))
    quad_out(front[k], front[k1], rear[k1], rear[k], STAND, sub(mid, cen))
m.polygon([hub_xf((0.55 * math.cos(math.radians(a)), 0.25 * math.sin(math.radians(a)), -0.62))
           for a in range(0, 360, 60)], DARK, normal=HUB_N)        # the Nintendo oval


def rod(p, q, color, r=0.22):
    """A wire: a three-sided bar from p to q."""
    d = sub(q, p)
    ln = math.sqrt(dot(d, d))
    d = (d[0] / ln, d[1] / ln, d[2] / ln)
    u = cross(d, (0, 1, 0))
    if dot(u, u) < 1e-6:
        u = (1, 0, 0)
    ul = math.sqrt(dot(u, u))
    u = (u[0] / ul, u[1] / ul, u[2] / ul)
    v = cross(u, d)
    corners = []
    for k in range(3):
        a = math.radians(90 + 120 * k)
        corners.append((math.cos(a) * u[0] + math.sin(a) * v[0], math.cos(a) * u[1] + math.sin(a) * v[1],
                        math.cos(a) * u[2] + math.sin(a) * v[2]))
    for k in range(3):
        c0, c1 = corners[k], corners[(k + 1) % 3]
        a0 = tuple(p[i] + r * c0[i] for i in range(3))
        a1 = tuple(p[i] + r * c1[i] for i in range(3))
        b1 = tuple(q[i] + r * c1[i] for i in range(3))
        b0 = tuple(q[i] + r * c0[i] for i in range(3))
        quad_out(a0, a1, b1, b0, color, tuple(c0[i] + c1[i] for i in range(3)))
    for e, sg in ((p, -1), (q, 1)):                       # end caps
        tri_out(*[tuple(e[i] + r * c[i] for i in range(3)) for c in corners], color,
                tuple(sg * d[i] for i in range(3)))


for s in (-1, 1):
    hub = (s * 0.7, YU - 6.4, -1.5)
    corner = (s * 9.5, 0.12, -7.0)
    tip = (s * 6.2, 0.21, 7.5)
    rod(hub, corner, STAND)
    rod(corner, tip, STAND)
    # the plastic web in the corner
    w1 = tuple(corner[i] + (hub[i] - corner[i]) * 0.3 for i in range(3))
    w2 = tuple(corner[i] + (tip[i] - corner[i]) * 0.28 for i in range(3))
    n = cross(sub(w1, corner), sub(w2, corner))
    nl = math.sqrt(dot(n, n))
    n = (n[0] / nl * 0.08, n[1] / nl * 0.08, n[2] / nl * 0.08)
    web = [corner, w1, w2]
    fr = [tuple(p[i] + n[i] for i in range(3)) for p in web]
    bk = [tuple(p[i] - n[i] for i in range(3)) for p in web]
    tri_out(*fr, STAND, n)
    tri_out(*bk, STAND, (-n[0], -n[1], -n[2]))
    cen = tuple(sum(p[i] for p in web) / 3 for i in range(3))
    for k in range(3):
        e0, e1 = k, (k + 1) % 3
        mid = tuple((web[e0][i] + web[e1][i]) / 2 - cen[i] for i in range(3))
        quad_out(fr[e0], fr[e1], bk[e1], bk[e0], STAND, mid)
    # the rubber tip
    d = sub(tip, corner)
    ln = math.sqrt(dot(d, d))
    back = tuple(tip[i] - d[i] / ln * 1.3 for i in range(3))
    rod(back, tuple(tip[i] + d[i] / ln * 0.2 for i in range(3)), STAND, r=0.4)


def drop_undersides(model, spare=()):
    """Leave out the faces that point straight down (every frontend camera
    looks from above), except the triangles in spare: the camera is lower
    than the top of the hood, so it sees the hood's inside top from below."""
    keep = []
    for t, (ia, ib, ic, _) in enumerate(model.tris):
        if t in spare:
            keep.append(t)
            continue
        a, b, c = model.verts[ia], model.verts[ib], model.verts[ic]
        u = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
        v = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        if n[1] > -0.98 * math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2):
            keep.append(t)
    model.tris = [model.tris[t] for t in keep]
    model.parts = {i: model.parts[t] for i, t in enumerate(keep) if t in model.parts}
    model.uvs = {i: model.uvs[t] for i, t in enumerate(keep) if t in model.uvs}


drop_undersides(m, HOOD_IN)

# kept although they face down: the lower shell's underside round the
# under-housing and the side caps' bottoms close the shell for a camera
# level with the unit (it stands 19 cm up, so a low camera sees under it)
for s in (-1, 1):                     # either side of the under-housing
    side = [(s * x, z) for x, z in outline if x > HX]          # from the front edge round to the back
    m.polygon([P(x, 2.7, z) for x, z in [(s * HX, ZE), (s * HX, ZL)] + side], BLACK, normal=(0, -1, 0))
xs = [-HX, -4.5, -1.0, 1.0, 4.5, HX]      # in front of it, following the V
for x0, x1 in zip(xs, xs[1:]):
    y0, y1 = lower_edge(x0, ZL) - 1.0, lower_edge(x1, ZL) - 1.0
    quad_out(P(x0, y0, HZ1), P(x1, y1, HZ1), P(x1, y1, ZL), P(x0, y0, ZL), BLACK, (0, -1, 0))
for s in (-1, 1):
    x0, x1 = sorted((s * 11.0, s * 12.35))
    m.polygon([P(x0, 2.5, -5.85), P(x1, 2.5, -5.85), P(x1, 2.5, 1.4), P(x0, 2.5, 1.4)], BLACK, normal=(0, -1, 0))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
