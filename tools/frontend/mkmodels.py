# SPDX-License-Identifier: GPL-3.0-or-later
"""
mkmodels.py - pack X7 Game's models into the frontend's .x7s files (build
time; host python3, stdlib only).

For every ASSETS_MODELS_DIR/systems/<id>.json, read the console and media
OBJ (through tools/models/x7model.py:load_model, like tools/models/scene.py)
and the system file, and write OUT_DIR/<id>.x7s. The x7-frontend package
runs this while building (x7-frontend.mk); the files go to
/usr/share/x7game/frontend/models/.

    python3 tools/frontend/mkmodels.py ASSETS_MODELS_DIR OUT_DIR

.x7s format (little-endian, no padding except where listed):

    char  magic[4]      "X7S1"
    u32   version       1
    f32   view_yaw, view_pitch          (json "view", default 35, 22)
    u32   nparts                         (<= 8; order = sorted part names)
    part[nparts]:
      char name[16]     NUL-padded
      u32  kind         0 = hinge, 1 = slide
      f32  pivot[3]     (hinge; else 0)
      f32  axis[3]      (hinge, normalised; else 0)
      f32  angle        (hinge, degrees; else 0)
      f32  slide[3]     (slide vector; else 0)
    u32   npath
    path[npath]: f32 pos[3], f32 rot[3]      (rot default 0,0,0)
    u32   nsteps
    step[nsteps]: f32 time, i32 media_a, i32 media_b (both -1 if the step
                  has no "media"), u32 open_mask, u32 close_mask
                  (bit i = part i)
    mesh console
    mesh media
    mesh:
      u32 nverts, u32 ntris
      f32 image_aspect            (0 if none)
      u16 image_fallback_565      (RGB565 of the fallback colour of the
                                   image triangles, 0 if none)
      u16 pad = 0
      vert[nverts]: f32 x, y, z;  u8 part (0xFF = body / not a moving part,
                    else part index); u8 pad[3]
      tri[ntris]:  u16 a, b, c;  u16 color565;  u8 flags (bit0 = image
                    triangle, bit1 = shell triangle);  u8 pad[3];
                    f32 uv[6] (u0 v0 u1 v1 u2 v2; zeros if not image)

The media OBJ may carry a header comment "shell c_RRGGBB c_RRGGBB ..."
that names the plastic shell's materials (the body colour and its darker /
lighter variants). Triangles drawn with those colours get flag bit1, which
lets the frontend recolour the cartridge without touching labels,
contacts, screws or windows. The line is optional: a model without it loads
exactly as before, with no shell triangles.

A vertex used by triangles of different parts is duplicated, one copy per
(vertex index, part), exactly like scene.py's vmap. OBJ groups that are not
in the json "parts" count as body (0xFF). The media mesh is all body.
"""
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'models'))
from x7model import load_model  # noqa: E402

MAGIC = b'X7S1'
VERSION = 1
MAX_PARTS = 8
# the frontend's renderer transforms at most 4096 vertices per mesh (MAXV in
# br2-external/package/x7-frontend/src/r3d.c); a bigger mesh would load and
# then draw nothing, so it is refused here (the u16 indices allow 65536)
MAX_INDEX = 4096
BODY = 0xFF                # the "part" byte of a vertex that is not moving
HINGE, SLIDE = 0, 1


def _fail(msg):
    raise ValueError(msg)


def _color565(c):
    """The (r, g, b) the loader returns -> RGB565."""
    r, g, b = c
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def _norm(a):
    l = math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])
    if l < 1e-12:
        _fail('degenerate axis %r' % (a,))
    return (a[0] / l, a[1] / l, a[2] / l)


def pack_part(name, spec):
    if len(name) > 15:
        _fail('part name "%s" does not fit in 16 bytes' % name)
    if 'hinge' in spec:
        h = spec['hinge']
        kind = HINGE
        pivot = tuple(h['pivot'])
        axis = _norm(tuple(h['axis']))
        angle = float(h['angle'])
        slide = (0.0, 0.0, 0.0)
    elif 'slide' in spec:
        kind = SLIDE
        pivot = (0.0, 0.0, 0.0)
        axis = (0.0, 0.0, 0.0)
        angle = 0.0
        slide = tuple(spec['slide'])
    else:
        _fail('part "%s" needs "hinge" or "slide": %r' % (name))
    for v in pivot + axis + slide:
        if not isinstance(v, (int, float)):
            _fail('part "%s": not a number' % name)
    return struct.pack('<16sI3f3ff3f', name.encode('ascii'), kind,
                       *pivot, *axis, angle, *slide)


def _read_mtl_colors(mtl_path):
    """material name -> (r, g, b) as load_model reads it from Kd."""
    mats = {}
    name = None
    for line in open(mtl_path):
        if line.startswith('newmtl '):
            name = line.split(None, 1)[1].strip()
        elif line.startswith('Kd ') and name:
            r, g, b = (float(x) for x in line.split()[1:4])
            mats[name] = (int(round(r * 255)), int(round(g * 255)),
                          int(round(b * 255)))
    return mats


def read_shell_colors(obj_path):
    """The RGB565 colours of the materials named on the OBJ's "# shell"
    header line, as pack_mesh sees them (from the MTL Kd, the same source
    load_model uses). Returns a set; an empty set means the model has no
    shell line, which is legal. Raises ValueError for an empty shell line,
    a missing material, or a Kd that disagrees with the c_RRGGBB name."""
    materials = []
    seen = False
    have = set()
    mtl_path = None
    with open(obj_path) as f:
        for line in f:
            line = line.rstrip('\n')
            if line.startswith('mtllib '):
                mtl_path = os.path.join(os.path.dirname(obj_path),
                                        line.split(None, 1)[1].strip())
            elif line.startswith('usemtl '):
                have.add(line.split(None, 1)[1].strip())
            elif line == '# shell' or line.startswith('# shell '):
                seen = True
                materials += line[len('# shell'):].split()
    if not seen:
        return set()
    if not materials:
        _fail('%s: the "# shell" line is present but names no materials'
              % obj_path)
    missing = [m for m in materials if m not in have]
    if missing:
        _fail('%s: "# shell" names materials the model does not use: %s'
              % (obj_path, ', '.join(missing)))
    if not mtl_path or not os.path.exists(mtl_path):
        _fail('%s: "# shell" but no readable mtllib (load_model would draw '
              'its fallback grey)' % obj_path)
    mtl = _read_mtl_colors(mtl_path)
    colors = set()
    for m in materials:
        if len(m) != 8 or not m.startswith('c_'):
            _fail('%s: "# shell": "%s" is not a c_RRGGBB material'
                  % (obj_path, m))
        try:
            rgb = tuple(int(m[2 + 2 * k:4 + 2 * k], 16) for k in range(3))
        except ValueError:
            _fail('%s: "# shell": "%s" is not a c_RRGGBB material'
                  % (obj_path, m))
        if m not in mtl:
            _fail('%s: "# shell": "%s" has no Kd in %s (load_model would '
                  'fall back to grey)' % (obj_path, m, mtl_path))
        actual = _color565(mtl[m])
        if actual != _color565(rgb):
            _fail('%s: "# shell": "%s" expands to 0x%04X but its Kd gives '
                  '0x%04X; the tags would not match any triangle'
                  % (obj_path, m, _color565(rgb), actual))
        colors.add(actual)
    return colors


def pack_mesh(mdl, part_index, all_body, shell=None):
    """One mesh. mdl: load_model dict; part_index: part name -> index ({}
    for the media, which is all body); shell: RGB565 colours of the plastic
    shell (media only), flagged with bit1. Vertices shared by triangles of
    different parts are duplicated, one copy per (vertex, part), like
    scene.py's vmap. Returns (bytes, ntris, nshell)."""
    verts = []                       # (x, y, z, part byte)
    vmap = {}
    tris = []
    fallback = 0
    nshell = 0
    for ia, ib, ic, col, part, uvi in mdl['tris']:
        idx = []
        for i in (ia, ib, ic):
            key = (i, part)
            if key not in vmap:
                p = None if all_body else part_index.get(part)
                v = mdl['verts'][i]
                vmap[key] = len(verts)
                verts.append((v[0], v[1], v[2], BODY if p is None else p))
            idx.append(vmap[key])
        if uvi is None:
            flags, uv = 0, (0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
            if shell and _color565(col) in shell:
                flags |= 2
                nshell += 1
        else:
            flags = 1
            if fallback == 0:
                fallback = _color565(col)   # the image material's Kd is the fallback
            uv = []
            for k in uvi:
                u, v = mdl['uvs'][k]
                uv += (u, v)
            uv = tuple(uv)
        tris.append((idx[0], idx[1], idx[2], _color565(col), flags, uv))
    if len(verts) > MAX_INDEX:
        _fail('%d vertices: the frontend draws at most %d per mesh' % (len(verts), MAX_INDEX))
    out = struct.pack('<II', len(verts), len(tris))
    aspect = mdl['image_aspect']
    out += struct.pack('<fHH', aspect if aspect else 0.0, fallback, 0)
    for x, y, z, p in verts:
        out += struct.pack('<fffBBBB', x, y, z, p, 0, 0, 0)
    for a, b, c, col, flags, uv in tris:
        out += struct.pack('<HHHHBBBB6f', a, b, c, col, flags, 0, 0, 0, *uv)
    return out, len(tris), nshell


def pack_system(path):
    """One system file -> .x7s bytes, plus (console tris, media tris,
    nparts) for the summary line."""
    with open(path) as f:
        s = json.load(f)
    base = os.path.dirname(os.path.abspath(path))
    console = load_model(os.path.normpath(os.path.join(base, s['console'])))
    media_path = os.path.normpath(os.path.join(base, s['media']))
    media = load_model(media_path)
    shell_colors = read_shell_colors(media_path)
    parts = s.get('parts', {})
    path_pts = s['path']
    steps = s.get('steps', [])
    view = s.get('view', [35, 22])
    if not path_pts:
        _fail('the path is empty')
    # the same checks as scene.py's System
    have = {t[4] for t in console['tris']}
    for name in parts:
        if name not in have:
            _fail('part "%s" is not a group in the console OBJ (it has: %s)'
                  % (name, sorted(have)))
    for st in steps:
        for n in st.get('open', []) + st.get('close', []):
            if n not in parts:
                _fail('step uses unknown part "%s"' % n)
        if 'media' in st:
            a, b = st['media']
            if not (0 <= a < len(path_pts) and 0 <= b < len(path_pts)):
                _fail('step media range %r outside the path' % (st['media'],))

    names = sorted(parts)
    if len(names) > MAX_PARTS:
        _fail('%d parts, at most %d' % (len(names), MAX_PARTS))
    part_index = {n: i for i, n in enumerate(names)}

    out = bytearray()
    out += MAGIC
    out += struct.pack('<I', VERSION)
    out += struct.pack('<ff', float(view[0]), float(view[1]))
    out += struct.pack('<I', len(names))
    for n in names:
        out += pack_part(n, parts[n])
    out += struct.pack('<I', len(path_pts))
    for pose in path_pts:
        out += struct.pack('<6f', *pose['pos'], *pose.get('rot', [0, 0, 0]))
    out += struct.pack('<I', len(steps))
    for st in steps:
        if 'media' in st:
            ma, mb = st['media']
        else:
            ma = mb = -1
        omask = 0
        for n in st.get('open', []):
            omask |= 1 << part_index[n]
        cmask = 0
        for n in st.get('close', []):
            cmask |= 1 << part_index[n]
        out += struct.pack('<fiiII', float(st['time']), ma, mb, omask, cmask)
    cdata, nct, _ncs = pack_mesh(console, part_index, False)
    mdata, nmt, nshell = pack_mesh(media, {}, True, shell_colors)
    if shell_colors and nshell == 0:
        _fail('%s: "# shell" names materials but no media triangle got the '
              'shell flag (are they all image triangles, or missing from '
              'the MTL?)' % media_path)
    out += cdata
    out += mdata
    return bytes(out), nct, nmt, len(names)


def main(argv):
    if len(argv) != 3:
        print('usage: mkmodels.py ASSETS_MODELS_DIR OUT_DIR', file=sys.stderr)
        return 2
    assets, outdir = argv[1], argv[2]
    sysdir = os.path.join(assets, 'systems')
    if not os.path.isdir(sysdir):
        print('error: %s: no systems directory' % sysdir, file=sys.stderr)
        return 1
    os.makedirs(outdir, exist_ok=True)
    # a rebuild must not keep (and install) the pack of a system whose
    # json was removed since
    for old in os.listdir(outdir):
        if old.endswith('.x7s'):
            os.remove(os.path.join(outdir, old))
    failed = False
    for fn in sorted(os.listdir(sysdir)):
        if not fn.endswith('.json'):
            continue
        sid = fn[:-len('.json')]
        try:
            data, nct, nmt, nparts = pack_system(os.path.join(sysdir, fn))
        except Exception as e:                      # noqa: BLE001: report and go on
            print('error: %s: %s' % (sid, e), file=sys.stderr)
            failed = True
            continue
        with open(os.path.join(outdir, sid + '.x7s'), 'wb') as f:
            f.write(data)
        print('%s: console %d tris, media %d tris, %d parts' % (sid, nct, nmt, nparts))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))