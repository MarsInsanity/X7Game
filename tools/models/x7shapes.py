# SPDX-License-Identifier: GPL-3.0-or-later
"""
x7shapes.py - shapes the model scripts share, on top of x7model.Model:

  Plane     flat work on any surface, level or sloped: panels with openings,
            decals, raised blocks and studs, keys, wells
  body      a side profile run across the console, a colour per face
  loft      a skin between two outlines (tapered and rounded bodies)
  skin      the smoothest band between two rows of points
  tri_holes a polygon with holes, cut into triangles
  even      keeps shaded greys grey on a 16-bit screen

    top = Plane(m, (0, 4, 0), (1, 0, 0), (0, 0, -1))      # a level top: a = x, b = -z
    top.sheet([(-9, -5), (9, -5), (9, 5), (-9, 5)], [slot], GREY)
    top.well(*slot, depth=3, color=BLACK)                 # slot = (a0, b0, a1, b1)

Centimetres, Y up, the front to +Z, as everywhere.
"""
import math

from x7model import material, rgb565


def _add(p, d, k=1.0):
    return (p[0] + d[0] * k, p[1] + d[1] * k, p[2] + d[2] * k)


def _sub(p, q):
    return (p[0] - q[0], p[1] - q[1], p[2] - q[2])


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _unit(a):
    l = math.sqrt(_dot(a, a))
    return (a[0] / l, a[1] / l, a[2] / l)


def _area2(p):
    return sum(p[i][0] * p[(i + 1) % len(p)][1] - p[(i + 1) % len(p)][0] * p[i][1] for i in range(len(p)))


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def ngon(cx, cy, r, seg=8, phase=0.5, ry=None):
    """a regular polygon (ry: an oval)"""
    ry = r if ry is None else ry
    return [(cx + r * math.cos(2 * math.pi * (i + phase) / seg),
             cy + ry * math.sin(2 * math.pi * (i + phase) / seg)) for i in range(seg)]


def shrink(pts, d):
    """a 2D outline moved in by d all round (a lid in its opening)"""
    ccw = _area2(pts) > 0
    p = pts if ccw else pts[::-1]
    n, out = len(p), []
    for i in range(n):
        (ax, ay), (bx, by), (cx, cy) = p[i - 1], p[i], p[(i + 1) % n]
        u, v = (bx - ax, by - ay), (cx - bx, cy - by)
        lu, lv = math.hypot(*u), math.hypot(*v)
        p0 = (bx - u[1] / lu * d, by + u[0] / lu * d)    # on the first edge, moved in
        p1 = (bx - v[1] / lv * d, by + v[0] / lv * d)    # on the second
        k = u[0] * v[1] - u[1] * v[0]
        if abs(k) < 1e-9:
            out.append(p0)
            continue
        t = ((p1[0] - p0[0]) * v[1] - (p1[1] - p0[1]) * v[0]) / k
        out.append((p0[0] + u[0] * t, p0[1] + u[1] * t))
    return out if ccw else out[::-1]


def tri_holes(outline, holes=()):
    """Cut a simple polygon with holes (2D points, any winding) into
    triangles: 2D point triples, counter-clockwise."""
    poly = list(outline) if _area2(outline) > 0 else list(outline)[::-1]
    todo = [list(h) if _area2(h) < 0 else list(h)[::-1] for h in holes]   # clockwise
    todo.sort(key=lambda h: -max(p[0] for p in h))

    def cross2(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

    def blocked(a, b, rings):
        for ring in rings:
            for i in range(len(ring)):
                c, d = ring[i], ring[(i + 1) % len(ring)]
                if a in (c, d) or b in (c, d):
                    continue
                if cross2(a, b, c) * cross2(a, b, d) < 0 and cross2(c, d, a) * cross2(c, d, b) < 0:
                    return True
        return False

    while todo:
        h = todo.pop(0)
        best = None
        for i, a in enumerate(poly):          # the shortest free bridge to the hole
            for j, b in enumerate(h):
                d = (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2
                if (best is None or d < best[0]) and not blocked(a, b, [poly, h] + todo):
                    p, q = poly[i - 1], poly[(i + 1) % len(poly)]
                    # the bridge has to leave a into the inside of the polygon
                    if cross2(p, a, q) >= 0:
                        ok = cross2(p, a, b) >= -1e-12 and cross2(a, q, b) >= -1e-12
                    else:
                        ok = cross2(p, a, b) > 0 or cross2(a, q, b) > 0
                    if ok:
                        best = (d, i, j)
        _, i, j = best
        poly = poly[:i + 1] + h[j:] + h[:j + 1] + poly[i:]

    out, idx = [], list(range(len(poly)))
    while len(idx) > 3:
        for k in range(len(idx)):
            a, b, c = poly[idx[k - 1]], poly[idx[k]], poly[idx[(k + 1) % len(idx)]]
            if cross2(a, b, c) <= 1e-10:
                continue
            if any(p not in (a, b, c) and cross2(a, b, p) >= -1e-10 and cross2(b, c, p) >= -1e-10
                   and cross2(c, a, p) >= -1e-10 for p in (poly[n] for n in idx)):
                continue
            out.append((a, b, c))
            idx.pop(k)
            break
        else:                                  # only flat corners are left: drop one
            flat = [k for k in range(len(idx)) if abs(cross2(poly[idx[k - 1]], poly[idx[k]],
                                                             poly[idx[(k + 1) % len(idx)]])) <= 1e-10]
            assert flat, 'cannot cut this outline'
            idx.pop(flat[0])
    if len(idx) == 3 and cross2(*(poly[n] for n in idx)) > 1e-10:
        out.append(tuple(poly[n] for n in idx))
    return out


class Plane:
    """A flat work surface. The point (a, b, h) on it is origin + a u + b v
    + h n; u and v run along the surface, n = u x v is its normal and points
    out of the model."""

    def __init__(self, m, origin, u, v):
        self.m, self.o = m, origin
        self.u, self.n = _unit(u), _unit(_cross(u, v))
        self.v = _cross(self.n, self.u)

    def at(self, a, b, h=0.0):
        return _add(_add(_add(self.o, self.u, a), self.v, b), self.n, h)

    def poly(self, pts, color, h=0.0):
        """a flat polygon on the plane (h: lifted off it, a decal)"""
        self.m.polygon([self.at(a, b, h) for a, b in pts], color, normal=self.n)

    def rect(self, a0, b0, a1, b1, color, h=0.02):
        self.poly(rect(a0, b0, a1, b1), color, h)

    def disc(self, a, b, r, color, h=0.02, seg=8, phase=0.5, ry=None):
        self.poly(ngon(a, b, r, seg, phase, ry), color, h)

    def sheet(self, outline, holes, color, h=0.0):
        """the surface itself, with openings: each hole is a rectangle
        (a0, b0, a1, b1) or a list of points"""
        hs = [rect(*o) if len(o) == 4 and not isinstance(o[0], (tuple, list)) else o for o in holes]
        for t in tri_holes(outline, hs):
            self.m.polygon([self.at(a, b, h) for a, b in t], color, normal=self.n)

    def walls(self, pts, h0, h1, color, inward=False, skip=()):
        """the wall over an outline, from h0 to h1; inward: seen from the
        inside (a well). skip: the edges to leave out"""
        if _area2(pts) < 0:
            pts = pts[::-1]
        for i in range(len(pts)):
            if i in skip:
                continue
            (a0, b0), (a1, b1) = pts[i], pts[(i + 1) % len(pts)]
            n = _add(_add((0, 0, 0), self.u, b1 - b0), self.v, a0 - a1)
            if inward:
                n = (-n[0], -n[1], -n[2])
            self.m.polygon([self.at(a0, b0, h0), self.at(a1, b1, h0), self.at(a1, b1, h1), self.at(a0, b0, h1)],
                           color, normal=n)

    def raise_(self, pts, h, color, base=0.0, inset=0.0, top=None, skip=()):
        """a raised block over an outline (counter-clockwise), its top
        inset cm smaller all round; top: its colour (False: none)"""
        if _area2(pts) < 0:
            pts = pts[::-1]
        ca = (min(p[0] for p in pts) + max(p[0] for p in pts)) / 2
        cb = (min(p[1] for p in pts) + max(p[1] for p in pts)) / 2
        up = [(a - math.copysign(min(inset, abs(a - ca)), a - ca) if abs(a - ca) > 1e-9 else a,
               b - math.copysign(min(inset, abs(b - cb)), b - cb) if abs(b - cb) > 1e-9 else b) for a, b in pts]
        for i in range(len(pts)):
            if i in skip:
                continue
            j = (i + 1) % len(pts)
            n = _add(_add((0, 0, 0), self.u, pts[j][1] - pts[i][1]), self.v, pts[i][0] - pts[j][0])
            self.m.polygon([self.at(*pts[i], base), self.at(*pts[j], base), self.at(*up[j], base + h),
                            self.at(*up[i], base + h)], color, normal=n)
        if top is not False:
            self.poly(up, top or color, base + h)

    def block(self, a0, b0, a1, b1, h, color, **kw):
        """a raised rectangle; its edges are 0 near (b0), 1 right, 2 far, 3 left"""
        self.raise_(rect(a0, b0, a1, b1), h, color, **kw)

    def stud(self, a, b, r, h, color, seg=8, phase=0.5, **kw):
        """a raised disc (a button, a bolt, a foot)"""
        self.raise_(ngon(a, b, r, seg, phase), h, color, **kw)

    def well(self, a0, b0, a1, b1, depth, color, floor=None, skip=()):
        """the walls and the floor of a rectangular opening (floor False:
        none); leave the opening out of the surface with sheet()"""
        self.walls(rect(a0, b0, a1, b1), -depth, 0.0, color, inward=True, skip=skip)
        if floor is not False:
            self.poly(rect(a0, b0, a1, b1), floor or color, -depth)

    def keys(self, a0, b0, b1, widths, color, gap, h=0.6, inset=0.12, space=0.16, front=False, skip=(2,)):
        """a row of keys from a0 to the right: one block with the gaps drawn
        on its top (and front). widths in cm. The far side is left out: the
        next row or the case hides it."""
        a1 = a0 + sum(widths)
        self.block(a0, b0, a1, b1, h, color, inset=inset, skip=skip)
        a = a0
        for w in widths[:-1]:
            a += w
            self.rect(a - space / 2, b0 + inset, a + space / 2, b1 - inset, gap, h + 0.02)
            if front:
                f = Plane(self.m, self.at(a, b0), self.u,
                          _sub(self.at(a, b0 + inset, h), self.at(a, b0)))
                f.rect(-space / 2, 0.0, space / 2, math.hypot(h, inset), gap, 0.02)
        return a1


def level(m, y):
    """a level plane seen from above: a = x, b = -z"""
    return Plane(m, (0, y, 0), (1, 0, 0), (0, 0, -1))


def slope(m, y0, z0, y1, z1):
    """a plane that rises to the back: b = 0 at (y0, z0), its front edge,
    and b grows towards (y1, z1), a = x. Its length is slope(...).len"""
    p = Plane(m, (0, y0, z0), (1, 0, 0), (0, y1 - y0, z1 - z0))
    p.len = math.hypot(y1 - y0, z1 - z0)
    return p


def front(m, z):
    """an upright plane facing the front: a = x, b = y"""
    return Plane(m, (0, 0, z), (1, 0, 0), (0, 1, 0))


def back(m, z):
    """an upright plane facing the back: a = -x, b = y"""
    return Plane(m, (0, 0, z), (-1, 0, 0), (0, 1, 0))


def right(m, x):
    """an upright plane facing right: a = -z, b = y"""
    return Plane(m, (x, 0, 0), (0, 0, -1), (0, 1, 0))


def left(m, x):
    """an upright plane facing left: a = z, b = y"""
    return Plane(m, (x, 0, 0), (0, 0, 1), (0, 1, 0))


def body(m, profile, x0, x1, color, faces=None, caps=(None, None)):
    """A side profile, (z, y) points in order, run from x0 to x1. faces:
    {edge number: colour, or None to leave the face out}; edge i goes from
    point i to point i + 1. caps: the colours of the left and right ends
    (None: color, False: left out)."""
    faces = faces or {}
    s = 1 if _area2(profile) > 0 else -1
    for i in range(len(profile)):
        c = faces.get(i, color)
        if c is None:
            continue
        (z0, y0), (z1, y1) = profile[i], profile[(i + 1) % len(profile)]
        m.polygon([(x0, y0, z0), (x1, y0, z0), (x1, y1, z1), (x0, y1, z1)], c,
                  normal=(0, -s * (z1 - z0), s * (y1 - y0)))
    for x, n, c in ((x0, -1, caps[0]), (x1, 1, caps[1])):
        if c is not False:
            m.polygon([(x, y, z) for z, y in profile], c or color, normal=(n, 0, 0))


def loft(m, a, b, color, closed=True, skip=(), inward=False):
    """The skin between two outlines of 3D points with the same number of
    corners. It faces away from the middle of the two, or towards it (inward:
    the sides of a dish or a channel)."""
    n = len(a)
    mid = [sum(p[k] for p in a + b) / (2 * n) for k in range(3)]
    for i in range(n if closed else n - 1):
        if i in skip:
            continue
        j = (i + 1) % n
        q = [a[i], a[j], b[j], b[i]]
        for t in ((q[0], q[1], q[2]), (q[0], q[2], q[3])):
            nn = _cross(_sub(t[1], t[0]), _sub(t[2], t[0]))
            if _dot(nn, nn) < 1e-12:
                continue
            c = [sum(p[k] for p in t) / 3 - mid[k] for k in range(3)]
            m.polygon(list(t), color, normal=nn if (_dot(nn, c) > 0) != inward else (-nn[0], -nn[1], -nn[2]))


def skin(m, p, q, color, up=(0, 1, 0)):
    """The band between two rows of 3D points, which need not have as many
    points each, cut into the triangles that bend least at their creases. It
    faces the way up points."""
    def normal(a, b, c):
        n = _cross(_sub(b, a), _sub(c, a))
        d = math.sqrt(sum(v * v for v in n)) or 1.0
        return [v / d for v in n]

    def piece(i, j, side):                       # the triangle that ends at p[i], q[j]
        return (p[i - 1], q[j], p[i]) if side == 0 else (p[i], q[j - 1], q[j])

    best = {}                                    # (i, j, side) -> (cost, the piece before)
    for i in range(len(p)):
        for j in range(len(q)):
            for side in (0, 1):
                if (i if side == 0 else j) == 0:
                    continue
                a, b = (i - 1, j) if side == 0 else (i, j - 1)
                n = normal(*piece(i, j, side))
                if (a, b) == (0, 0):
                    best[i, j, side] = (0.0, None)
                    continue
                reach = math.dist(p[a], q[b])
                ways = [(best[a, b, k][0] + reach * (1 - sum(u * v for u, v in zip(n, normal(*piece(a, b, k))))), (a, b, k))
                        for k in (0, 1) if (a, b, k) in best]
                best[i, j, side] = min(ways)
    i, j = len(p) - 1, len(q) - 1
    at = min((best[i, j, k][0], (i, j, k)) for k in (0, 1) if (i, j, k) in best)[1]
    while at:
        a, b, c = piece(*at)
        n = _cross(_sub(b, a), _sub(c, a))
        m.tri(*((a, b, c) if sum(u * v for u, v in zip(n, up)) > 0 else (a, c, b)), color)
        at = best[at][1]


def even(m, *greys, twins=1):
    """Keep grey plastic grey. The screens have 16-bit colours, so a shaded grey
    can come out a step too green or too purple, and on a dark shell that shows
    as blotches. Each face of the greys given takes its own grey or the one with
    a step more or less green, whichever comes out nearest to neutral. Costs one
    colour per grey, or two (twins=2: a step more and a step less). Call it last,
    before save()."""
    def unit(v):
        d = math.sqrt(sum(c * c for c in v))
        return tuple(c / d for c in v)

    def off(c, k):
        r, g, b = rgb565(*[min(255, v * k) for v in c])
        return abs(g - (r + b) / 2)
    key, fill = unit((-0.45, 0.80, 0.55)), unit((0.6, 0.2, -0.4))        # the frontends' lights
    for grey in greys:
        c = material(grey)
        faces = []
        for t, (i, j, k, col) in enumerate(m.tris):
            if col == c:
                n = _cross(_sub(m.verts[j], m.verts[i]), _sub(m.verts[k], m.verts[i]))
                area = math.sqrt(sum(v * v for v in n))
                n = unit(n)
                lit = sum(p * q for p, q in zip(n, key)), sum(p * q for p, q in zip(n, fill))
                faces.append((t, area, round(0.42 + 0.58 * max(0, lit[0]) + 0.18 * max(0, lit[1]), 3)))
        more = [material((c[0], c[1] + d, c[2])) for d in (4, -4)]
        if twins == 1:
            more = [min(more, key=lambda w: sum(a * min(off(c, k), off(w, k)) for t, a, k in faces))]
        for t, a, k in faces:
            near = min(more, key=lambda w: off(w, k))
            if off(near, k) < off(c, k) - 0.5:
                m.tris[t] = m.tris[t][:3] + (near,)


def save_system(name, view, path, steps, parts=None, media=None):
    """Write systems/<name>.json. path: (pos, rot) pairs, the ready pose
    first and the seated one last."""
    import json
    import os
    from x7model import ROOT

    def num(v):
        v = round(v, 3) + 0.0
        return int(v) if v == int(v) else v

    out = ['{', '  "console": "../consoles/%s.obj",' % name, '  "media": "../media/%s.obj",' % (media or name),
           '  "view": %s,' % json.dumps(list(view))]
    if parts:
        out += ['  "parts": {', ',\n'.join('    %s: %s' % (json.dumps(k), json.dumps(v)) for k, v in parts.items()),
                '  },']
    else:
        out += ['  "parts": {},']
    out += ['  "path": [', ',\n'.join('    {"pos": %s, "rot": %s}' % (json.dumps([num(v) for v in p]),
                                                                    json.dumps([num(v) for v in r]))
                                      for p, r in path), '  ],']
    out += ['  "steps": [', ',\n'.join('    ' + json.dumps(s) for s in steps), '  ]', '}']
    f = os.path.join(ROOT, 'assets', 'models', 'systems', name + '.json')
    with open(f, 'w', newline='\n') as h:
        h.write('\n'.join(out) + '\n')
    return f


def drive525(m, z, cx, y0, y1, sy, bezel, hole, width=14.6, depth=14.4):
    """The front of a 5.25" floppy drive at depth z, its slot (13.7 x 0.5 cm,
    a real one, deep enough for the disk) at height sy. The case needs an
    opening of the same size there. Returns the front plane."""
    f = front(m, z)
    s = (cx - 6.85, sy - 0.25, cx + 6.85, sy + 0.25)
    f.sheet(rect(cx - width / 2, y0, cx + width / 2, y1), [s], bezel)
    f.well(*s, depth=depth, color=hole)
    return f


def desk_keys(p, rows, u, key, dark, gap, h=0.75):
    """Rows of keys on a desk keyboard. rows: (b, a0, [(units, d), ...])
    per row, b its middle, a0 its left edge, d true for a dark key. A dark key
    is a cap of the other colour on the row's block."""
    for b, a0, ks in rows:
        p.rect(a0 - 0.12, b - 1.0, a0 + sum(k[0] for k in ks) * u + 0.12, b + 1.0, gap)
        body_dark = sum(k[0] for k in ks if k[1]) * 2 > sum(k[0] for k in ks)
        p.keys(a0, b - 0.87, b + 0.87, [k[0] * u for k in ks], dark if body_dark else key, gap, h=h, inset=0.2, space=0.22)
        a, i = a0, 0
        while i < len(ks):                       # caps for runs of keys of the other colour
            j, w = i, 0
            while j < len(ks) and bool(ks[j][1]) == bool(ks[i][1]):
                w += ks[j][0] * u
                j += 1
            if bool(ks[i][1]) != body_dark:
                p.rect(a + (0.2 if i == 0 else 0.11), b - 0.67, a + w - (0.2 if j == len(ks) else 0.11), b + 0.67,
                       key if body_dark else dark, h + 0.012)
            a += w
            i = j


def drive_sa400(m, f, inner, r, slot, bottom, top, crease, foot, face, lip, hole):
    """The front of a full-height 5.25" drive (Shugart SA400 and its kin, as
    in the Disk II and Acorn's drive): f is its front plane with the origin at
    the bottom centre, inner the black face's outline, r its depth (negative).
    The slot's height is slot; the finger opening runs from bottom to top; the
    door (part 'door') is flat from top to crease and leans out down to foot.
    Returns the hinge for save_system's parts: the door swings up inside."""
    x1, x2, e, g = 1.95, 7.35, 6.95, r - 0.45
    s0, s1, yl, yh = slot - 0.26, slot + 0.26, slot - 0.57, slot + 0.63
    f.sheet(inner, [[(-x1, bottom), (x1, bottom), (x1, yl), (x2, yl), (x2, yh), (x1, yh), (x1, top), (-x1, top),
                     (-x1, yh), (-x2, yh), (-x2, yl), (-x1, yl)]], face, h=r)
    up, out = f.v, f.n

    def nrm(a, b, c):
        return tuple(a * f.u[i] + b * up[i] + c * out[i] for i in range(3))
    for s in (-1, 1):                                     # the grooves' slanting sides
        for y0, y1, n in ((yl, s0, 1), (yh, s1, -1)):
            m.polygon([f.at(s * x1, y0, r), f.at(s * x2, y0, r), f.at(s * e, y1, g), f.at(s * x1, y1, g)], face, normal=nrm(0, n, 0.6))
        m.polygon([f.at(s * x2, yl, r), f.at(s * x2, yh, r), f.at(s * e, s1, g), f.at(s * e, s0, g)], face, normal=nrm(-s, 0, 0.6))
        for y0, y1 in ((bottom, s0), (s1, top)):          # the opening's sides
            m.polygon([f.at(s * x1, y0, r), f.at(s * x1, y1, r), f.at(s * x1, y1, g), f.at(s * x1, y0, g)], hole, normal=nrm(-s, 0, 0))
    ceil = top + 0.6
    sl = [(-x1, bottom), (x1, bottom), (x1, s0), (e, s0), (e, s1), (x1, s1), (x1, ceil), (-x1, ceil), (-x1, s1), (-e, s1), (-e, s0), (-x1, s0)]
    f.walls(sl, -15.0, g, hole, inward=True)
    f.poly(sl, hole, -15.0)
    m.polygon([f.at(-x1, bottom, r), f.at(x1, bottom, r), f.at(x1, s0 - 0.35, -3.4), f.at(-x1, s0 - 0.35, -3.4)], lip, normal=nrm(0, 1, 1))     # the finger ramp
    lean = 0.5 if crease - foot > 0.8 else 0.12
    with m.part('door'):
        d, q = x1 - 0.1, [(top - 0.1, r), (crease, r), (foot, r + lean), (foot - 0.15, r + lean - 0.15), (crease - 0.15, r - 0.2)]
        for i, c, n in ((0, face, (0, 0, 1)), (1, lip, (0, 0.4, 1)), (2, face, (0, -1, 0.5))):
            m.polygon([f.at(-d, *q[i]), f.at(d, *q[i]), f.at(d, *q[i + 1]), f.at(-d, *q[i + 1])], c, normal=nrm(*n))
        for s in (-1, 1):
            m.polygon([f.at(s * d, *q[i]) for i in (1, 2, 3, 4)], face, normal=nrm(s, 0, 0))
    # turned by 90 degrees the door would lie just under the opening's top edge
    dif, tot = top - 0.75 - (r + lean), foot + r + 0.55
    return {'hinge': {'pivot': list(f.at(0, (dif + tot) / 2, (tot - dif) / 2)), 'axis': [1, 0, 0], 'angle': -80}}
