# SPDX-License-Identifier: GPL-3.0-or-later
"""Settings-page mockups on a ledge: the storage and battery bars resting on a
dark shelf, with a soft shadow from the key light, a contact shadow where they
touch, and the battery's glow spilling onto the shelf.

Frontend look: a 240-wide 3D frame in RGB565, doubled to 480. Everything but
the shelf and the models is transparent (rendered on black and on white; a
pixel's opacity is 1 - (white - black) / 255, its colour black / opacity).
The shadows and the glow are painted into the shelf's surface before the
frame is drawn, so the glass shows them the way it shows anything behind it."""
import math
import os
import struct
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, '..', '..'))
OUT = os.path.join(HERE, 'out')                # the renders (not in git)
sys.path.insert(0, os.path.join(REPO, 'tools', 'models'))
import render as R  # noqa: E402
from settings import SettingsModel  # noqa: E402
from x7model import GLASS, GLOW  # noqa: E402
import shelftext  # noqa: E402

SET = os.path.join(REPO, 'assets', 'models', 'settings')

FW = 240                    # 3D frame width; the PNG is twice that
FILL = 0.70                 # share of the width the model takes
TEXT_PAD = 40                # clear PNG pixels each side of text on the shelf
BACK = 3.0                  # how far the shelf reaches behind the model (x model width / 12)
PANEL = 200                 # height of the shelf's front in the PNG (--panel PX);
                            # it's the backdrop for the page's own UI
LEDGE = 'F0F2F6'            # the shelf's colour: its top as it looks in the light
                            # (--ledge RRGGBB); the front and the rounded edge
                            # are worked out from it
CAST, AO_NEAR, AO_FAR = 0.70, 0.55, 0.25     # shadow strengths
UOFF = 100000.0
BAYER = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))
SPILL = 0.80                # glow spill gain


# ---------------------------------------------------------------- vectors
def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    l = math.sqrt(dot(a, a))
    return (a[0] / l, a[1] / l, a[2] / l)


# ---------------------------------------------------------------- plane grids
class Grid:
    """Values over the shelf top (x, z), texel centres at x0 + (i + .5) * res."""

    def __init__(self, x0, z0, x1, z1, res):
        self.x0, self.z0, self.res = x0, z0, res
        self.w = int(math.ceil((x1 - x0) / res))
        self.h = int(math.ceil((z1 - z0) / res))
        self.v = [0.0] * (self.w * self.h)

    def fill(self, pts, val):
        """max-combine `val` into the texels whose centres are in the triangle"""
        r, x0, z0 = self.res, self.x0, self.z0
        p = sorted((((x - x0) / r - 0.5, (z - z0) / r - 0.5) for x, z in pts), key=lambda q: q[1])
        (ax, az), (bx, bz), (cx, cz) = p
        if cz - az < 1e-9:
            return
        w, v = self.w, self.v
        for j in range(max(0, math.ceil(az)), min(self.h - 1, math.floor(cz)) + 1):
            xl = ax + (cx - ax) * (j - az) / (cz - az)
            if j < bz:
                xr = ax + (bx - ax) * (j - az) / (bz - az) if bz - az > 1e-12 else bx
            else:
                xr = bx + (cx - bx) * (j - bz) / (cz - bz) if cz - bz > 1e-12 else bx
            if xl > xr:
                xl, xr = xr, xl
            base = j * w
            for i in range(max(0, math.ceil(xl)), min(w - 1, math.floor(xr)) + 1):
                if v[base + i] < val:
                    v[base + i] = val

    def at(self, x, z):
        gx = (x - self.x0) / self.res - 0.5
        gz = (z - self.z0) / self.res - 0.5
        if gx < 0 or gz < 0 or gx >= self.w - 1 or gz >= self.h - 1:
            return 0.0
        i, j = int(gx), int(gz)
        fx, fz = gx - i, gz - j
        v, w = self.v, self.w
        k = j * w + i
        return ((v[k] * (1 - fx) + v[k + 1] * fx) * (1 - fz)
                + (v[k + w] * (1 - fx) + v[k + w + 1] * fx) * fz)

    def blurred(self, sigma):
        """a copy blurred by three box passes (close to a gaussian)"""
        g = Grid.__new__(Grid)
        g.x0, g.z0, g.res, g.w, g.h = self.x0, self.z0, self.res, self.w, self.h
        r = max(1, int(round(sigma / self.res)))
        v = self.v
        for _ in range(3):
            v = _box(v, self.w, self.h, r)
        g.v = v
        return g


def _box(v, w, h, r):
    n = 2 * r + 1
    out = [0.0] * (w * h)
    for j in range(h):
        row = v[j * w:(j + 1) * w]
        s = row[0] * (r + 1) + sum(row[min(i, w - 1)] for i in range(1, r + 1))
        for i in range(w):
            out[j * w + i] = s / n
            s += row[min(w - 1, i + r + 1)] - row[max(0, i - r)]
    res = [0.0] * (w * h)
    for i in range(w):
        col = out[i::w]
        s = col[0] * (r + 1) + sum(col[min(j, h - 1)] for j in range(1, r + 1))
        for j in range(h):
            res[j * w + i] = s / n
            s += col[min(h - 1, j + r + 1)] - col[max(0, j - r)]
    return res


# ---------------------------------------------------------------- lighting
def light_dirs(ang_deg, n):
    """n directions spread over a small disc around the renderer's key light"""
    L = norm(R.LIGHT)
    t1 = norm(cross(L, (0.0, 0.0, 1.0)))
    t2 = cross(L, t1)
    rr = math.tan(math.radians(ang_deg))
    out = []
    for k in range(n):
        r = rr * math.sqrt((k + 0.5) / n)
        th = k * 2.399963
        out.append(norm(tuple(L[i] + t1[i] * r * math.cos(th) + t2[i] * r * math.sin(th) for i in range(3))))
    return out


def casters(sc):
    """triangles that throw shadow, with how dark: solid 1, glass by opacity
    (glass bends light away, so a little darker than it looks); glow none"""
    out = []
    for ia, ib, ic, col, part, uv in sc['tris']:
        kind = col[3] if len(col) > 3 else None
        if kind == GLOW:
            continue
        op = min(1.0, col[4] / 8 * 1.8) if kind == GLASS else 1.0
        out.append(((sc['verts'][ia], sc['verts'][ib], sc['verts'][ic]), op))
    return out


def project(tri, d, y0):
    return [(p[0] - d[0] * (p[1] - y0) / d[1], p[2] - d[2] * (p[1] - y0) / d[1]) for p in tri]


def shadows(sc, box, res, y0):
    cs = casters(sc)
    dirs = light_dirs(7.0, 16)
    cast = Grid(*box, res)
    for d in dirs:
        g = Grid(*box, res)
        for tri, op in cs:
            g.fill(project(tri, d, y0), op)
        cast.v = [a + b / len(dirs) for a, b in zip(cast.v, g.v)]
    cast = cast.blurred(res * 1.5)
    foot = Grid(*box, res)
    for tri, op in cs:
        foot.fill(project(tri, (0.0, 1.0, 0.0), y0), op)
    return cast, foot


def spill(sc, box, res, y0):
    """light from the glow faces landing on the shelf, as r, g, b grids
    (each glow face split into small patches; form factor patch -> texel),
    dimmed by the glass around it"""
    patches = []
    glass = max([t[3][4] for t in sc['tris'] if len(t[3]) > 3 and t[3][3] == GLASS] or [0])
    through = 1 - glass / 8
    for ia, ib, ic, col, part, uv in sc['tris']:
        if not (len(col) > 3 and col[3] == GLOW):
            continue
        stack = [(sc['verts'][ia], sc['verts'][ib], sc['verts'][ic])]
        while stack:
            a, b, c = stack.pop()
            n = cross(sub(b, a), sub(c, a))
            area = math.sqrt(dot(n, n)) / 2
            if area < 1e-9:
                continue
            if area > 0.15:
                ab = tuple((a[k] + b[k]) / 2 for k in range(3))
                bc = tuple((b[k] + c[k]) / 2 for k in range(3))
                ca = tuple((c[k] + a[k]) / 2 for k in range(3))
                stack += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
                continue
            nn = norm(n)
            if nn[1] > 0.2:          # faces pointing up light the ceiling, not the shelf
                continue
            p = tuple((a[k] + b[k] + c[k]) / 3 for k in range(3))
            patches.append((p, nn, area, col[:3]))
    grids = [Grid(*box, res) for _ in range(3)]
    w, h = grids[0].w, grids[0].h
    for j in range(h):
        tz = box[1] + (j + 0.5) * res
        for i in range(w):
            tx = box[0] + (i + 0.5) * res
            e = [0.0, 0.0, 0.0]
            for p, n, area, c in patches:
                rx, ry, rz = p[0] - tx, p[1] - y0, p[2] - tz
                d2 = rx * rx + ry * ry + rz * rz + 0.04
                d = math.sqrt(d2)
                ce = -(n[0] * rx + n[1] * ry + n[2] * rz) / d
                if ce <= 0:
                    continue
                f = area * ce * (ry / d) / (math.pi * d2)
                e[0] += f * c[0]
                e[1] += f * c[1]
                e[2] += f * c[2]
            k = j * w + i
            for ch in range(3):
                grids[ch].v[k] = e[ch] * through
    return grids, len(patches)


# ---------------------------------------------------------------- the shelf
def add_ledge(sc, U, y0, zf, zb, thick, ch):
    verts, uvs, tris = list(sc['verts']), list(sc['uvs']), list(sc['tris'])
    X = 60.0 * U

    def quad(ps, uv, want):
        n = cross(sub(ps[1], ps[0]), sub(ps[2], ps[0]))
        if dot(n, want) < 0:
            ps, uv = ps[::-1], uv[::-1]
        b, ub = len(verts), len(uvs)
        verts.extend(ps)
        uvs.extend(uv)
        tris.append((b, b + 1, b + 2, (0, 0, 0), 'ledge', (ub, ub + 1, ub + 2)))
        tris.append((b, b + 2, b + 3, (0, 0, 0), 'ledge', (ub, ub + 2, ub + 3)))

    # uv: top (x, z); edge (x, 1000 + t); front (x, 2000 + depth below the edge);
    # u is offset by UOFF so a model's own picture (uv 0..1) can share the sampler
    O = UOFF
    quad([(-X, y0, zf - ch), (X, y0, zf - ch), (X, y0, zb), (-X, y0, zb)],
         [(O - X, zf - ch), (O + X, zf - ch), (O + X, zb), (O - X, zb)], (0, 1, 0))
    quad([(-X, y0 - ch, zf), (X, y0 - ch, zf), (X, y0, zf - ch), (-X, y0, zf - ch)],
         [(O - X, 1001), (O + X, 1001), (O + X, 1000), (O - X, 1000)], (0, 1, 1))
    quad([(-X, y0 - thick, zf), (X, y0 - thick, zf), (X, y0 - ch, zf), (-X, y0 - ch, zf)],
         [(O - X, 2000 + thick - ch), (O + X, 2000 + thick - ch), (O + X, 2000), (O - X, 2000)], (0, 0, 1))
    out = dict(sc)
    out.update(verts=verts, uvs=uvs, tris=tris)
    return out


def lit(n):
    """the renderer's flat-shading factor for a face with normal n"""
    n, L, F = norm(n), norm(R.LIGHT), norm(R.FILL)
    return 0.42 + 0.58 * max(0.0, dot(n, L)) + 0.18 * max(0.0, dot(n, F))


def shelf(hexcol, k_top, k_edge, k_face):
    """one colour -> the top, edge and front before the renderer lights them:
    the top looks like the colour, the front a little darker, the rounded edge
    halfway to white (it catches the key light)"""
    c = [int(hexcol[i:i + 2], 16) for i in (0, 2, 4)]
    top = [x / k_top for x in c]
    face = [x * 0.84 / k_face for x in c]
    edge = [(x + (255 - x) * 0.45) / k_edge for x in c]
    return top, face, edge


def make_sampler(cam, y0, cx, zc, wid, zf, zb, ch, thick, cast, foot_n, foot_f, glow, hexcol, art=None):
    """shelf colours; dithered (4x4 ordered, on the frame's pixels) so the
    soft shadows don't break into RGB565 bands"""
    k_top, k_edge, k_face = lit((0, 1, 0)), lit((0, 1, 1)), lit((0, 0, 1))
    steps = (255 / 31, 255 / 63, 255 / 31)
    TOP, FACE, EDGE = shelf(hexcol, k_top, k_edge, k_face)

    def pool(x, z):
        dx, dz = (x - cx) / (1.4 * wid), (z - zc) / (0.8 * wid)
        return math.exp(-dx * dx - dz * dz)

    def shade(x, z):
        s = 1 - CAST * cast.at(x, z) - AO_NEAR * foot_n.at(x, z) - AO_FAR * foot_f.at(x, z)
        return max(0.16, s)

    def light(x, z, k):
        if not glow:
            return (0, 0, 0)
        return tuple(SPILL * k * g.at(x, z) for g in glow)

    def dith(rgb, p, k):
        sx, sy, _ = cam.screen(p)
        t = (BAYER[int(sy) & 3][int(sx) & 3] + 0.5) / 16 - 0.5
        return tuple(max(0.0, min(255.0 / k, rgb[c] + t * steps[c] / k)) for c in range(3))

    def s(u, v):
        if u < UOFF / 2:                    # the model's own picture
            return art(u, v) if art else R.test_card(u, v)
        u -= UOFF
        if v >= 1500:                       # front panel: a little darker lower down
            t = (v - 2000) / max(1e-6, thick - ch)
            f = (0.92 + 0.08 * pool(u, zf)) * (1 - 0.12 * t)
            sp = light(u, zf - ch, 0.35 * math.exp(-(v - 2000) / (3.6 * ch)))
            c = [FACE[k] * f + sp[k] for k in range(3)]
            return dith(c, (u, y0 - ch - (v - 2000), zf), k_face)
        if v >= 500:                        # rounded edge
            f = (0.88 + 0.12 * pool(u, zf)) * shade(u, zf - ch)
            sp = light(u, zf - ch, 0.6)
            c = [EDGE[k] * f + sp[k] for k in range(3)]
            return dith(c, (u, y0 - ch / 2, zf - ch / 2), k_edge)
        back = min(1.0, max(0.0, (zf - v) / (zf - zb)))
        f = (0.90 + 0.10 * pool(u, v)) * (1 - 0.10 * back) * shade(u, v)
        sp = light(u, v, 1.0)
        c = [TOP[k] * f + sp[k] for k in range(3)]
        return dith(c, (u, y0, v), k_top)

    def top_light(x, z):
        """light and shadow on the shelf top, for ink printed on it"""
        back = min(1.0, max(0.0, (zf - z) / (zf - zb)))
        return (0.90 + 0.10 * pool(x, z)) * (1 - 0.10 * back) * shade(x, z)
    s.top_light = top_light
    return s


# ---------------------------------------------------------------- output
def matte(black, white):
    out = []
    for rb, rw in zip(black, white):
        row = []
        for b, w in zip(rb, rw):
            a = 1.0 - sum(w[k] - b[k] for k in range(3)) / (3 * 255.0)
            if a < 0.02:
                row.append((0, 0, 0, 0))
                continue
            a = min(1.0, a)
            row.append(tuple(min(255, int(round(b[k] / a))) for k in range(3)) + (int(round(a * 255)),))
        out.append(row)
    return out


def crop_rows(img, m=4):
    ys = [y for y, row in enumerate(img) if any(c[3] for c in row)]
    return img[max(0, ys[0] - m):min(len(img), ys[-1] + m + 1)]


def png(path, rows, alpha):
    raw = bytearray()
    for row in rows:
        raw.append(0)
        for c in row:
            raw += bytes(c[:4] if alpha else c[:3])

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    h, w = len(rows), len(rows[0])
    data = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6 if alpha else 2, 0, 0, 0))
    data += chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b'')
    with open(path, 'wb') as f:
        f.write(data)


def doubled(img):
    out = []
    for row in img:
        line = [c for c in row for _ in range(2)]
        out += [line, list(line)]
    return out


def over_bg(img):
    """the picture over the frontend's own background, to judge it"""
    h = len(img)
    out = []
    for j, row in enumerate(img):
        t = j / max(1, h - 1)
        bg = [R.BG_TOP[k] * (1 - t) + R.BG_BOTTOM[k] * t for k in range(3)]
        out.append([tuple(int(round(c[k] * c[3] / 255 + bg[k] * (1 - c[3] / 255))) for k in range(3)) for c in row])
    return out


# ---------------------------------------------------------------- focus
def pull_out(sc, color, dz, dy):
    """the storage stretch drawn in `color` slid forward by dz and up by dy,
    like a drawer: its own copy of the vertices, and flat caps where it
    and its neighbours are now open"""
    tris = sc['tris']
    moved = {n for n, t in enumerate(tris)
             if t[4] in ('seg', 'cap_l', 'cap_r') and len(t[3]) == 3 and tuple(t[3]) == tuple(color)}
    if not moved:
        return sc
    verts = list(sc['verts'])
    remap = {}

    def mv(i):
        if i not in remap:
            x, y, z = verts[i]
            remap[i] = len(verts)
            verts.append((x, y + dy, z + dz))
        return remap[i]
    out = [(mv(t[0]), mv(t[1]), mv(t[2])) + tuple(t[3:]) if n in moved else t for n, t in enumerate(tris)]
    seg_x = [sc['verts'][i][0] for n in moved if tris[n][4] == 'seg' for i in tris[n][:3]]
    a, b = min(seg_x), max(seg_x)
    parts = {tris[n][4] for n in moved}

    def cap(x, own, want_x, shift):
        """a flat cap over the ring of seg vertices at x of the triangles `own`"""
        src = [t for n, t in enumerate(tris) if t[4] == 'seg' and (n in moved) == own]
        pts, col = {}, None
        for t in src:
            for i in t[:3]:
                v = sc['verts'][i]
                if abs(v[0] - x) < 1e-4:
                    pts[(round(v[1], 5), round(v[2], 5))] = v
                    col = t[3]
        if len(pts) < 3:
            return
        ring = list(pts.values())
        cy = sum(v[1] for v in ring) / len(ring)
        cz = sum(v[2] for v in ring) / len(ring)
        ring.sort(key=lambda v: math.atan2(v[1] - cy, v[2] - cz))
        base = len(verts)
        verts.append((x, cy + shift[0], cz + shift[1]))
        for v in ring:
            verts.append((x, v[1] + shift[0], v[2] + shift[1]))
        k = len(ring)
        for i in range(k):
            ia, ib = base + 1 + i, base + 1 + (i + 1) % k
            nx = cross(sub(verts[ia], verts[base]), sub(verts[ib], verts[base]))[0]
            out.append((base, ia, ib, col, 'cap', None) if nx * want_x > 0 else (base, ib, ia, col, 'cap', None))
    if 'cap_l' not in parts:
        cap(a, True, -1, (dy, dz))
        cap(a, False, +1, (0, 0))
    if 'cap_r' not in parts:
        cap(b, True, +1, (dy, dz))
        cap(b, False, -1, (0, 0))
    res = dict(sc)
    res.update(verts=verts, tris=out)
    return res


# ---------------------------------------------------------------- shots
def shoot(json_name, state, name, hexcol, panel=PANEL, legend=None, total=None, focus=None,
          yaw=0, pitch=30):
    """`total`: make the picture this tall (PNG px) by sizing the panel;
    `focus`: (colour, dz, dy) of a storage stretch to pull out"""
    sc = SettingsModel(os.path.join(SET, json_name)).scene(state)
    if focus:
        sc = pull_out(sc, *focus)
    return shoot_scene(sc, name, hexcol, panel, legend, total, yaw, pitch)


def shoot_scene(sc, name, hexcol, panel=PANEL, legend=None, total=None, yaw=0, pitch=30, art=None):
    """any scene (verts on y >= 0) on the shelf; `art` samples its picture area"""
    t0 = time.time()
    vs = sc['verts']
    xmin, xmax = min(v[0] for v in vs), max(v[0] for v in vs)
    zmin, zmax = min(v[2] for v in vs), max(v[2] for v in vs)
    wid = xmax - xmin
    U = wid / 12.0                          # shelf measures scale with the model
    y0 = -0.004 * U                         # a hair under the model's base
    zb = zmin - BACK * U
    ch = 0.22 * U
    cx, zc = (xmin + xmax) / 2, (zmin + zmax) / 2

    fw_fit = FILL * FW / 0.86
    cam = R.Camera(yaw, pitch, [vs], w=fw_fit, h=10000)
    cam.ox += (FW - fw_fit) / 2
    cam.w = FW
    if legend is not None:
        # the shelf comes forward far enough to carry the text in front of the model
        zl = zmax + 0.45 * U
        zm = zl + 1.5 * U
        ppc = cam.screen((cx + 1, y0, zm))[0] - cam.screen((cx - 1, y0, zm))[0]   # PNG px per cm
        probe = legend(400)                                  # (the height doesn't depend on the width)
        depth = probe.h * shelftext.STRETCH / ppc
        # as wide as it can be with TEXT_PAD clear at each side of the nearest
        # row, which perspective makes the widest
        zfr = zl + probe.front_mid * shelftext.STRETCH / ppc
        front = cam.screen((cx + 1, y0, zfr))[0] - cam.screen((cx - 1, y0, zfr))[0]
        legend = legend(int((2 * FW - 2 * TEXT_PAD) * ppc / front))
        zf = zl + depth + 0.45 * U + ch
    else:
        zf = zmax + 2.2 * U

    box = (xmin - 12 * U, zb, xmax + 14 * U, zf)   # past the frame's edges
    cast, foot = shadows(sc, box, 0.06 * U, y0)
    foot_n, foot_f = foot.blurred(0.30 * U), foot.blurred(1.4 * U)
    glow = None
    if any(len(t[3]) > 3 and t[3][3] == GLOW for t in sc['tris']):
        glow, npatch = spill(sc, box, 0.2 * U, y0)
        glow = [g.blurred(0.35 * U) for g in glow]     # smooth out the patches
        print('  glow patches', npatch)

    # the frame starts 4 rows above the model (or the shelf's back edge) and
    # ends at the bottom of the panel, which is the bottom of the picture
    top = min([cam.screen(v)[1] for v in vs] + [cam.screen((cx, y0, zb))[1]]) - 4
    edge_y = cam.screen((cx, y0 - ch, zf))[1]
    if total:
        panel = total - 2 * (edge_y - top)
    # how thick the shelf must be for its front to show `panel` PNG pixels
    lo, hi = ch, 500 * U
    for _ in range(80):
        mid = (lo + hi) / 2
        if (cam.screen((cx, y0 - mid, zf))[1] - edge_y) * 2 < panel + (2 if total else 0):
            lo = mid
        else:
            hi = mid
    thick = (lo + hi) / 2
    cam.oy -= top
    cam.h = total // 2 if total else int(cam.screen((cx, y0 - thick, zf))[1])
    full = add_ledge(sc, U, y0, zf, zb, thick, ch)
    samp = make_sampler(cam, y0, cx, zc, wid, zf, zb, ch, thick, cast, foot_n, foot_f, glow, hexcol, art)
    black = R.render(full, cam, sampler=samp, bg=(0, 0, 0))
    white = R.render(full, cam, sampler=samp, bg=(255, 255, 255))
    img = doubled(matte(black, white))
    if legend is not None:
        shelftext.overlay(img, cam, y0, legend, cx, zl, ppc, samp.top_light, R.rgb565)
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + '.png')
    png(path, img, True)
    png(os.path.join(OUT, name + '_onbg.png'), over_bg(img), False)
    print(path, len(img[0]), 'x', len(img), '%.1fs' % (time.time() - t0))
    return {'edge_y': (edge_y - top) * 2, 'height': len(img), 'img': img}


def opt(args, flag, conv, default):
    if flag in args:
        i = args.index(flag)
        v = conv(args[i + 1])
        del args[i:i + 2]
        return v
    return default


if __name__ == '__main__':
    args = sys.argv[1:]
    col = opt(args, '--ledge', lambda v: v.lstrip('#').upper(), LEDGE)
    panel = opt(args, '--panel', int, PANEL)
    tag = ('' if col == LEDGE else '_' + col) + ('' if panel == PANEL else '_p%d' % panel)
    which = args or ['storage', 'battery', 'charging']
    if 'storage' in which:
        shoot('storage.json', None, 'ledge_storage' + tag, col, panel, legend=lambda w: shelftext.storage_legend(width=w))
    if 'battery' in which:
        shoot('battery.json', '0.72', 'ledge_battery' + tag, col, panel)
    if 'charging' in which:
        shoot('battery.json', '0.72,charging', 'ledge_battery_charging' + tag, col, panel)
