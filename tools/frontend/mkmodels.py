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
                    triangle, bit1 = shell triangle, bit2 = glow, bit3 =
                    glass, bits 4-6 = glass opacity in eighths: scene.h's
                    X7_TRI_* bits);  u8 pad[3];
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

Settings-page models (assets/models/settings/*.json) are packed, one file
per model, into OUT_DIR/settings/<id>.x7m. The .x7s output above is not
changed. .x7m format (little-endian, no padding except where listed):

    char  magic[4]      "X7M1"
    u32   version       1
    u32   type          0 = shell, 1 = level, 2 = segments
    f32   view_yaw, view_pitch
    u32   ngroups
    group[ngroups]: char name[16] NUL-padded   (index 1..ngroups; 0 = none)
    ...type-specific block...
    mesh                                     (same record as .x7s)

type shell:
    u32   npresets
    preset[npresets]: char name[32] NUL-padded; u16 color565;
                      u8 opacity_eighths; u8 pad
    u32   default_preset                 (index into preset[])

type level:
    u8    axis (0 x, 1 y, 2 z); u8 pad[3]
    f32   from, to                       (from < to; the modelled fill range)
    u32   nfill; u32 fill_group[nfill]
    u32   ncharging; u32 charging_group[ncharging]
    u32   ncolors
    color[ncolors]: f32 upto; u16 color565; u16 pad

type segments:
    u8    axis (0 x, 1 y, 2 z); u8 pad[3]
    f32   from, to                       (from < to; the bar)
    u32   segment_group, start_cap_group, end_cap_group
    u32   nfree; u32 free_group[nfree]
    u32   ncategories
    cat[ncategories]: char id[16]; char name[32]; u16 color565; u16 pad;
                      f32 preview_share

The mesh record is scene.c's: u32 nverts, ntris; f32 image_aspect;
u16 image_fallback_565; u16 pad; then verts (f32 x,y,z; u8 part = 0xFF;
u8 pad[3]) and triangles (u16 a,b,c; u16 color565; u8 flags; u8 group;
u8 pad[2]; f32 uv[6]). The group byte is the first padding byte after the
flags, as scene.c already reads it. Triangle flags are scene.h's IMAGE,
SHELL, GLOW, GLASS+N, plus the pack-only TINT bit 7:

  * SHELL (bit 1): the R36S triangles whose material the json names in
    "shell". They take the chosen colour.
  * TINT (bit 7): the triangles the live value recolours. For a level model
    this is every triangle whose material the json names in "materials";
    for a segments model it is the segment group's triangles whose material
    is the json's "material". Solving this at pack time keeps the colours
    comparable at run time: an RGB565 colour alone cannot say which material
    it came from.

Group names are all the OBJ groups the model uses, sorted. The packer
refuses a model whose per-triangle output (the worst state) would need more
than X7M_MAX_OUT_TRIS triangles, because the frontend's renderer transforms
at most 4096 vertices per mesh (r3d.c MAXV). See setmodel.c for the states.

The Game Switcher's models (assets/models/switcher/*.json, type "stretch":
the picture frame) are packed into OUT_DIR/switcher/<id>.x7p, read by
br2-external/package/x7-frontend/src/frame3d.c (tools/models/stretch.py is
the reference for what it does with them). .x7p format (little-endian):

    char  magic[4]      "X7P1"
    u32   version       1
    f32   view_yaw, view_pitch
    f32   half_w, half_h                 the built opening's half-size
    f32   picture_z, front_z, back_z
    f32   aspect_min, aspect_max         (0 < min <= built aspect <= max)
    mesh                                  scene.c's record, with:
      vert.part = the vertex's corner, the way it moves when the opening
                  changes: bit0 x moves by +dx, bit1 by -dx, bit2 y moves by
                  +dy, bit3 by -dy (sign(x), sign(y): exactly one of each)
      tri.flags = 0, or IMAGE|GLOW for the picture (drawn unshaded)
      tri.group = 0

The folder (assets/models/folder/folder.json, type "folder": a sub-folder of
a system's games; tools/models/folder.py is the reference for what the
frontend does with it) is packed into OUT_DIR/folder/folder.x7f, read by
br2-external/package/x7-frontend/src/foldermodel.c. .x7f format
(little-endian):

    char  magic[4]      "X7F1"
    u32   version       1
    f32   view_yaw, view_pitch
    f32   box_w, box_h                  what one game's media are fitted into
    f32   depth_max, back, gap, sink    the json's (see folder.py)
    u32   naccent                       (<= 4)
    accent[naccent]: f32 l, s           lightness, saturation factor of the
                                        material number i + 1 (sorted names)
    slots for 1, 2 and 3 games, in that order (1 + 2 + 3 = 6 of):
      f32 x, top, roll
    u32   nbare                         the triangles drawn with games shown
    mesh                                the record above; the triangles after
                                        nbare are the json's "empty" groups
                                        (the papers), drawn only for a folder
                                        with no games. No picture areas.
      tri.group = bits 0-3: 0 an ordinary colour, i the accent material i
                  (the frontend recolours it); bit 7: an "empty" group's
"""
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'models'))
from x7model import load_model, rgb565, color_name  # noqa: E402

MAGIC = b'X7S1'
VERSION = 1
MAX_PARTS = 8
# the frontend's renderer transforms at most 4096 vertices per mesh (MAXV in
# br2-external/package/x7-frontend/src/r3d.c); a bigger mesh would load and
# then draw nothing, so it is refused here (the u16 indices allow 65536)
MAX_INDEX = 4096
BODY = 0xFF                # the "part" byte of a vertex that is not moving
HINGE, SLIDE = 0, 1

# settings-page models (.x7m): the same v1 loader shapes as the .x7s mesh,
# plus the live-value settings. These limits match setmodel.h.
XM_MAGIC = b'X7M1'
XM_VERSION = 1
XM_SHELL, XM_LEVEL, XM_SEGMENTS = 0, 1, 2
XM_GROUP_NAME = 16
XM_PRESET_NAME = 32
XM_CAT_ID = 16
XM_CAT_NAME = 32
XM_MAX_GROUPS = 16
XM_MAX_PRESETS = 16
XM_MAX_COLORS = 8
XM_MAX_CATEGORIES = 16
XM_MAX_FREE = 8
XM_MAX_OUT_TRIS = 1365     # 3 per triangle must fit r3d's 4096 vertices
XM_TRI_IMAGE = 0x01
XM_TRI_SHELL = 0x02
XM_TRI_GLOW = 0x04
XM_TRI_GLASS = 0x08
XM_TRI_ALPHA_SHIFT = 4
XM_TRI_TINT = 0x80
XM_AXES = {'x': 0, 'y': 1, 'z': 2}


def _fail(msg):
    raise ValueError(msg)


def _color565(c):
    """The (r, g, b) at the start of a loader colour -> RGB565. A glass
    colour is (r, g, b, 'g', N) and a glow colour (r, g, b, 'e'); the extra
    parts say how the triangle is drawn, not what its RGB is."""
    r, g, b = c[0], c[1], c[2]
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


def pack_mesh(mdl, part_index, all_body, shell=None, groups=None):
    """One mesh. mdl: load_model dict; part_index: part name -> index ({}
    for the media, which is all body); shell: RGB565 colours of the plastic
    shell (media only), flagged with bit1. Glass and glow materials get
    their bits as in the settings models (bit2 glow, bit3 glass, the
    opacity in bits 4-6). Vertices shared by triangles of
    different parts are duplicated, one copy per (vertex, part), like
    scene.py's vmap. groups: a byte per triangle for the byte after the
    flags (the folder's; a .x7s leaves it 0). Returns (bytes, ntris,
    nshell)."""
    verts = []                       # (x, y, z, part byte)
    vmap = {}
    tris = []
    fallback = 0
    nshell = 0
    for ti, (ia, ib, ic, col, part, uvi) in enumerate(mdl['tris']):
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
            _, flags = _tri_color(col)       # glass and glow bits, if any
            uv = (0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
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
        tris.append((idx[0], idx[1], idx[2], _color565(col), flags, uv,
                     groups[ti] if groups else 0))
    if len(verts) > MAX_INDEX:
        _fail('%d vertices: the frontend draws at most %d per mesh' % (len(verts), MAX_INDEX))
    out = struct.pack('<II', len(verts), len(tris))
    aspect = mdl['image_aspect']
    out += struct.pack('<fHH', aspect if aspect else 0.0, fallback, 0)
    for x, y, z, p in verts:
        out += struct.pack('<fffBBBB', x, y, z, p, 0, 0, 0)
    for a, b, c, col, flags, uv, group in tris:
        out += struct.pack('<HHHHBBBB6f', a, b, c, col, flags, group, 0, 0, *uv)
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


# ------------------------------------------------------- the folder model

FD_MAGIC = b'X7F1'
FD_VERSION = 1
FD_MAX_TRIS = 250          # the same ceiling as a cartridge (assets/models/README.md)
FD_MAX_COLORS = 14
FD_MAX_ACCENT = 4          # the accent group is the low bits of the group byte
FD_EMPTY = 0x80            # group bit: drawn only when the folder shows no games
FD_SLOT_COUNTS = (1, 2, 3)


def _num(spec, key, what, lo=None, hi=None):
    v = spec.get(key)
    if not isinstance(v, (int, float)) or isinstance(v, bool):
        _fail('%s: "%s" is not a number' % (what, key))
    if (lo is not None and v < lo) or (hi is not None and v > hi):
        _fail('%s: "%s" = %s is outside %s..%s' % (what, key, v, lo, hi))
    return float(v)


def pack_folder(path):
    """The folder (assets/models/folder/folder.json, type "folder") ->
    .x7f bytes, plus a summary string. The model's triangles are packed
    with the `empty` groups last and a group byte each: the accent material
    (1..) in the low bits, FD_EMPTY for a triangle of an `empty` group. See
    the module docstring for the format."""
    with open(path) as f:
        cfg = json.load(f)
    if cfg.get('type') != 'folder':
        _fail('%s: type is not "folder"' % path)
    mdl = load_model(os.path.join(os.path.dirname(os.path.abspath(path)),
                                  cfg['model']))
    n = len(mdl['tris'])
    if n == 0:
        _fail('%s: no triangles' % cfg['model'])
    if n > FD_MAX_TRIS:
        _fail('%s: %d triangles, at most %d' % (cfg['model'], n, FD_MAX_TRIS))
    if any(t[5] is not None for t in mdl['tris']):
        _fail("%s: a picture area: the folder shows its games' own media, "
              'it has none' % cfg['model'])
    colors = set()
    for t in mdl['tris']:
        col = t[3]
        if len(col) != 3:
            _fail('%s: glass and glow do not belong on the folder' % cfg['model'])
        if rgb565(*col) != tuple(col):
            _fail('%s: colour %s is not an exact RGB565 colour'
                  % (cfg['model'], color_name(col)))
        colors.add(tuple(col))
    if len(colors) > FD_MAX_COLORS:
        _fail('%s: %d colours, at most %d' % (cfg['model'], len(colors),
                                              FD_MAX_COLORS))
    accent = cfg.get('accent') or {}
    if not accent or len(accent) > FD_MAX_ACCENT:
        _fail('"accent": 1 to %d materials' % FD_MAX_ACCENT)
    names = sorted(accent)
    have = {color_name(t[3]) for t in mdl['tris']}
    for nm in names:
        if nm not in have:
            _fail('"accent": the model has no material %s (it has: %s)'
                  % (nm, ', '.join(sorted(have))))
    groups_have = {t[4] for t in mdl['tris']}
    empty = set(cfg.get('empty') or [])
    for g in empty:
        if g not in groups_have:
            _fail('"empty": the model has no group %s (it has: %s)'
                  % (g, ', '.join(sorted(groups_have))))
    # the triangles that stay, then the ones drawn only for an empty folder
    order = sorted(range(n), key=lambda i: (mdl['tris'][i][4] in empty, i))
    tris = [mdl['tris'][i] for i in order]
    groups = []
    for t in tris:
        g = 0
        if color_name(t[3]) in accent:
            g = names.index(color_name(t[3])) + 1
        if t[4] in empty:
            g |= FD_EMPTY
        groups.append(g)
    nbare = sum(1 for t in tris if t[4] not in empty)
    sub = dict(mdl, tris=tris)
    out = bytearray()
    out += struct.pack('<4sI', FD_MAGIC, FD_VERSION)
    view = cfg.get('view', [18, 8])
    out += struct.pack('<ff', float(view[0]), float(view[1]))
    box = cfg['box']
    if len(box) != 2 or not all(isinstance(v, (int, float)) and v > 0 for v in box):
        _fail('"box" is [width, height] in cm')
    out += struct.pack('<ff', float(box[0]), float(box[1]))
    out += struct.pack('<ffff', _num(cfg, 'depth_max', 'folder', 0.01),
                       _num(cfg, 'back', 'folder', 0),
                       _num(cfg, 'gap', 'folder', 0),
                       _num(cfg, 'sink', 'folder', 0))
    out += struct.pack('<I', len(names))
    for nm in names:
        out += struct.pack('<ff', _num(accent[nm], 'l', nm, 0, 1),
                           _num(accent[nm], 's', nm, 0, 8))
    slots = cfg['slots']
    for k in FD_SLOT_COUNTS:
        sl = slots.get(str(k))
        if not sl or len(sl) != k:
            _fail('"slots" "%d": %d slots wanted' % (k, k))
        for s in sl:
            out += struct.pack('<fff', _num(s, 'x', 'slot'),
                               _num(s, 'top', 'slot'),
                               _num(s, 'roll', 'slot', -90, 90))
    out += struct.pack('<I', nbare)
    mdata, nmt, _ = pack_mesh(sub, {}, True, None, groups)
    out += mdata
    return bytes(out), ('%d tris (%d with the papers), %d colours, %d accent '
                        'materials' % (nbare, nmt, len(colors), len(names)))


# ------------------------------------------------------- settings models

def _fixed(s, n, what):
    """A NUL-padded fixed-size name. n counts the NUL: a name of n-1 bytes
    fits."""
    b = str(s).encode('utf-8')
    if len(b) > n - 1:
        _fail('%s "%s" does not fit in %d bytes' % (what, s, n))
    return b + b'\0' * (n - len(b))


def _hex565(s):
    """A json "#RRGGBB" colour -> RGB565, rounded the way settings.py's
    hex_rgb/rgb565 rounds it (not by truncating the bytes)."""
    h = str(s).lstrip('#')
    if len(h) != 6:
        _fail('colour "%s" is not #RRGGBB' % (s,))
    try:
        r, g, b = (int(h[k:k + 2], 16) for k in (0, 2, 4))
    except ValueError:
        _fail('colour "%s" is not #RRGGBB' % (s,))
    return _color565(rgb565(r, g, b))


def _axis_code(name):
    if name not in XM_AXES:
        _fail('axis "%s" is not x, y or z' % (name,))
    return XM_AXES[name]


def _gidx(groups, name, what):
    if name not in groups:
        _fail('%s "%s" is not an OBJ group (the model has: %s)'
              % (what, name, ', '.join(groups)))
    return groups[name]


def _tri_color(c):
    """The RGB565 and the material bits of a loader colour."""
    flags = 0
    if len(c) > 3 and c[3] == 'g':
        flags = XM_TRI_GLASS | (int(c[4]) << XM_TRI_ALPHA_SHIFT)
    elif len(c) > 3 and c[3] == 'e':
        flags = XM_TRI_GLOW
    return _color565(c), flags


def pack_settings_mesh(mdl, groups, shell=None, tint_materials=None,
                       segment=None, segment_material=None):
    """The .x7m mesh record (scene.c's layout). groups: name -> 1-based
    index. shell, tint_materials, segment/segment_material: what the json
    asks to recolour; see the module docstring. Returns (bytes, ntris,
    nshell, ntint)."""
    verts = mdl['verts']
    if len(verts) > MAX_INDEX:
        _fail('%d vertices: the frontend draws at most %d per mesh'
              % (len(verts), MAX_INDEX))
    fallback = 0
    nshell = ntint = 0
    tris = []
    for ia, ib, ic, col, part, uvi in mdl['tris']:
        color, flags = _tri_color(col)
        if uvi is not None:
            flags |= XM_TRI_IMAGE
            if fallback == 0:
                fallback = color       # the image material's Kd
        if shell is not None and color_name(col) in shell:
            flags |= XM_TRI_SHELL
            nshell += 1
        if tint_materials and color_name(col) in tint_materials:
            flags |= XM_TRI_TINT
            ntint += 1
        if (segment is not None and groups[part] == segment and
                color_name(col) == segment_material):
            flags |= XM_TRI_TINT
            ntint += 1
        if uvi is None:
            uv = (0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
        else:
            uv = []
            for k in uvi:
                u, v = mdl['uvs'][k]
                uv += (u, v)
            uv = tuple(uv)
        tris.append((ia, ib, ic, color, flags, groups[part], uv))
    out = struct.pack('<II', len(verts), len(tris))
    aspect = mdl['image_aspect']
    out += struct.pack('<fHH', aspect if aspect else 0.0, fallback, 0)
    for x, y, z in verts:
        out += struct.pack('<fffBBBB', x, y, z, BODY, 0, 0, 0)
    for a, b, c, color, flags, group, uv in tris:
        out += struct.pack('<HHHHBBBB6f', a, b, c, color, flags, group, 0, 0,
                           *uv)
    return out, len(tris), nshell, ntint


def pack_settings(path):
    """One settings json -> .x7m bytes, plus a summary tuple."""
    with open(path) as f:
        s = json.load(f)
    base = os.path.dirname(os.path.abspath(path))
    mdl = load_model(os.path.normpath(os.path.join(base, s['model'])))
    kind = s.get('type')
    if kind not in ('shell', 'level', 'segments'):
        _fail('type "%s" is not shell, level or segments' % (kind,))
    tcode = {'shell': XM_SHELL, 'level': XM_LEVEL,
             'segments': XM_SEGMENTS}[kind]
    names = sorted({t[4] for t in mdl['tris']})
    if len(names) > XM_MAX_GROUPS:
        _fail('%d OBJ groups, at most %d' % (len(names), XM_MAX_GROUPS))
    groups = {n: i + 1 for i, n in enumerate(names)}
    view = s.get('view', [35, 22])

    out = bytearray()
    out += struct.pack('<4sIIffI', XM_MAGIC, XM_VERSION, tcode,
                       float(view[0]), float(view[1]), len(names))
    for n in names:
        out += _fixed(n, XM_GROUP_NAME, 'group name')

    if kind == 'shell':
        shell = set(s.get('shell', []))
        if not shell:
            _fail('a shell model needs a non-empty "shell" list')
        presets = s.get('presets', [])
        if not presets:
            _fail('a shell model needs at least one preset')
        if len(presets) > XM_MAX_PRESETS:
            _fail('%d presets, at most %d' % (len(presets), XM_MAX_PRESETS))
        out += struct.pack('<I', len(presets))
        for p in presets:
            op = int(round(float(p.get('opacity', 1.0)) * 8))
            op = max(0, min(255, op))
            out += struct.pack('<32sHBB', _fixed(p['name'], XM_PRESET_NAME,
                                                 'preset name'),
                               _hex565(p['color']), op, 0)
        default = s.get('default')
        if default is None:
            _fail('a shell model needs a default preset')
        byname = [p['name'].lower() for p in presets]
        try:
            di = byname.index(str(default).lower())
        except ValueError:
            _fail('the default "%s" is not a preset' % (default,))
        out += struct.pack('<I', di)
        mdata, ntris, nshell, _ntint = pack_settings_mesh(
            mdl, groups, shell=shell)
        if shell and nshell == 0:
            _fail('"shell" names materials no triangle uses')
        if ntris > XM_MAX_OUT_TRIS:
            _fail('%d triangles in a state, more than the %d the renderer '
                  'draws' % (ntris, XM_MAX_OUT_TRIS))
        summary = ('shell', ntris, nshell, len(presets))
    elif kind == 'level':
        fill = s['fill']
        axis = _axis_code(fill['axis'])
        a, b = float(fill['from']), float(fill['to'])
        if not a < b:
            _fail('fill from %r is not below to %r' % (a, b))
        fgroups = [_gidx(groups, n, 'fill group') for n in fill['groups']]
        if not fgroups:
            _fail('the fill has no groups')
        cgroups = [_gidx(groups, n, 'charging group')
                   for n in s.get('charging', [])]
        colors = s.get('colors', [])
        if len(colors) > XM_MAX_COLORS:
            _fail('%d colours, at most %d' % (len(colors), XM_MAX_COLORS))
        out += struct.pack('<B3xff', axis, a, b)
        out += struct.pack('<I', len(fgroups))
        out += struct.pack('<%dI' % len(fgroups), *fgroups)
        out += struct.pack('<I', len(cgroups))
        out += struct.pack('<%dI' % len(cgroups), *cgroups)
        out += struct.pack('<I', len(colors))
        for c in colors:
            out += struct.pack('<fHH', float(c['upto']), _hex565(c['color']), 0)
        tint = set(s.get('materials', []))
        mdata, ntris, _nshell, ntint = pack_settings_mesh(
            mdl, groups, tint_materials=tint)
        if tint and ntint == 0:
            _fail('"materials" names materials no triangle uses')
        if ntris > XM_MAX_OUT_TRIS:
            _fail('%d triangles in a state, more than the %d the renderer '
                  'draws' % (ntris, XM_MAX_OUT_TRIS))
        summary = ('level', ntris, len(fgroups), ntint)
    else:
        axis = _axis_code(s['axis'])
        a, b = float(s['from']), float(s['to'])
        if not a < b:
            _fail('bar from %r is not below to %r' % (a, b))
        seg = _gidx(groups, s['segment'], 'segment')
        cap_l = _gidx(groups, s['start_cap'], 'start cap')
        cap_r = _gidx(groups, s['end_cap'], 'end cap')
        free = [_gidx(groups, n, 'free group') for n in s.get('free', [])]
        if len(free) > XM_MAX_FREE:
            _fail('%d free groups, at most %d' % (len(free), XM_MAX_FREE))
        cats = s.get('categories', [])
        if len(cats) > XM_MAX_CATEGORIES:
            _fail('%d categories, at most %d'
                  % (len(cats), XM_MAX_CATEGORIES))
        preview = s.get('preview', {})
        out += struct.pack('<B3xff', axis, a, b)
        out += struct.pack('<III', seg, cap_l, cap_r)
        out += struct.pack('<I', len(free))
        out += struct.pack('<%dI' % len(free), *free)
        out += struct.pack('<I', len(cats))
        for c in cats:
            out += struct.pack('<16s32sHHf',
                               _fixed(c['id'], XM_CAT_ID, 'category id'),
                               _fixed(c['name'], XM_CAT_NAME, 'category name'),
                               _hex565(c['color']), 0,
                               float(preview.get(c['id'], 0.0)))
        material = s.get('material')
        if not material:
            _fail('a segments model needs a "material"')
        mdata, ntris, _nshell, ntint = pack_settings_mesh(
            mdl, groups, segment=seg, segment_material=material)
        if material and ntint == 0:
            _fail('"material" %s is not on a segment triangle' % (material,))
        nseg = sum(1 for t in mdl['tris'] if t[4] == s['segment'])
        maxtris = ntris + max(0, len(cats) - 1) * nseg
        if maxtris > XM_MAX_OUT_TRIS:
            _fail('%d triangles with every category, more than the %d the '
                  'renderer draws' % (maxtris, XM_MAX_OUT_TRIS))
        summary = ('segments', ntris, len(cats), ntint)

    out += mdata
    return bytes(out), summary


# ------------------------------------------------- the switcher's models

XP_MAGIC = b'X7P1'
XP_VERSION = 1
XP_MAX_TRIS = 300          # assets/models/README.md's limit for the frame
XP_MAX_VERTS = 512         # frame3d.c's ceilings
XP_X_POS, XP_X_NEG, XP_Y_POS, XP_Y_NEG = 1, 2, 4, 8


def pack_stretch(path):
    """One stretch json -> .x7p bytes, plus a summary tuple."""
    with open(path) as f:
        s = json.load(f)
    if s.get('type') != 'stretch':
        _fail('type "%s" is not stretch' % (s.get('type'),))
    if s.get('stretch') != 'corners':
        _fail('"stretch" is "%s"; only "corners" is known' % (s.get('stretch'),))
    base = os.path.dirname(os.path.abspath(path))
    mdl = load_model(os.path.normpath(os.path.join(base, s['model'])))
    op = s['opening']
    w, h = float(op['width']), float(op['height'])
    hw, hh = w / 2, h / 2
    want = [[-hw, -hh], [hw, -hh], [hw, hh], [-hw, hh]]
    if not (w > 0 and h > 0):
        _fail('the opening %r x %r is empty' % (w, h))
    if [[float(x), float(y)] for x, y in op['corners']] != want:
        _fail('the opening\'s corners %r are not its width and height, centred '
              '(%r)' % (op['corners'], want))
    amin, amax = (float(x) for x in s['aspect'])
    if not (0 < amin <= w / h <= amax):
        _fail('the aspect range %r does not hold the built %r' % (s['aspect'], w / h))
    pz, fz, bz = float(s['picture_z']), float(s['front_z']), float(s['back_z'])
    if not (bz < pz < fz):
        _fail('picture_z %r is not between back_z %r and front_z %r' % (pz, bz, fz))
    if {t[4] for t in mdl['tris']} != {'body'}:
        _fail('a stretch model has no moving parts (groups %s)'
              % sorted({t[4] for t in mdl['tris']}))
    verts = mdl['verts']
    if len(verts) > XP_MAX_VERTS or len(mdl['tris']) > XP_MAX_TRIS:
        _fail('%d vertices, %d triangles: at most %d and %d'
              % (len(verts), len(mdl['tris']), XP_MAX_VERTS, XP_MAX_TRIS))
    zs = [v[2] for v in verts]
    if abs(max(zs) - fz) > 1e-3 or abs(min(zs) - bz) > 1e-3:
        _fail('front_z/back_z %r/%r are not the model\'s (%r/%r)'
              % (fz, bz, max(zs), min(zs)))
    out = bytearray()
    view = s.get('view', [0, 0])
    out += struct.pack('<4sIff', XP_MAGIC, XP_VERSION, float(view[0]), float(view[1]))
    out += struct.pack('<7f', hw, hh, pz, fz, bz, amin, amax)
    fallback = 0
    tris = []
    nimg = 0
    for ia, ib, ic, col, part, uvi in mdl['tris']:
        color, flags = _tri_color(col)
        if flags:
            _fail('glass or glow in a stretch model (it is drawn as solids)')
        uv = (0.0,) * 6
        if uvi is not None:
            flags = XM_TRI_IMAGE | XM_TRI_GLOW
            nimg += 1
            if fallback == 0:
                fallback = color
            uv = []
            for i, k in zip((ia, ib, ic), uvi):
                x, y, z = verts[i]
                if abs(abs(x) - hw) > 1e-3 or abs(abs(y) - hh) > 1e-3 or abs(z - pz) > 1e-3:
                    _fail('a picture vertex (%g, %g, %g) is not an opening '
                          'corner on the picture plane' % (x, y, z))
                u, v = mdl['uvs'][k]
                if abs(u - (x > 0)) > 1e-3 or abs(v - (y > 0)) > 1e-3:
                    _fail('the picture\'s uv (%g, %g) at (%g, %g) is not its '
                          'corner\'s' % (u, v, x, y))
                uv += (u, v)
            uv = tuple(uv)
        tris.append((ia, ib, ic, color, flags, uv))
    if nimg == 0:
        _fail('no picture (material "image") in the model')
    out += struct.pack('<II', len(verts), len(tris))
    out += struct.pack('<fHH', w / h, fallback, 0)
    for x, y, z in verts:
        if x == 0 or y == 0:
            _fail('the vertex (%g, %g, %g) is on an axis: it belongs to no '
                  'corner' % (x, y, z))
        q = (XP_X_POS if x > 0 else XP_X_NEG) | (XP_Y_POS if y > 0 else XP_Y_NEG)
        out += struct.pack('<fffBBBB', x, y, z, q, 0, 0, 0)
    for a, b, c, color, flags, uv in tris:
        out += struct.pack('<HHHHBBBB6f', a, b, c, color, flags, 0, 0, 0, *uv)
    return bytes(out), ('stretch', len(tris), nimg, round(w / h, 4))


def main(argv):
    if len(argv) != 3:
        print('usage: mkmodels.py ASSETS_MODELS_DIR OUT_DIR', file=sys.stderr)
        return 2
    assets, outdir = argv[1], argv[2]
    sysdir = os.path.join(assets, 'systems')
    setdir = os.path.join(assets, 'settings')
    if not os.path.isdir(sysdir):
        print('error: %s: no systems directory' % sysdir, file=sys.stderr)
        return 1
    have_settings = os.path.isdir(setdir)
    if not have_settings:
        print('note: %s: no settings directory; settings models skipped'
              % setdir, file=sys.stderr)
    os.makedirs(outdir, exist_ok=True)
    outset = os.path.join(outdir, 'settings')
    if have_settings:
        os.makedirs(outset, exist_ok=True)
    # a rebuild must not keep (and install) the pack of a system whose
    # json was removed since
    for old in os.listdir(outdir):
        if old.endswith('.x7s'):
            os.remove(os.path.join(outdir, old))
    if have_settings:
        for old in os.listdir(outset):
            if old.endswith('.x7m'):
                os.remove(os.path.join(outset, old))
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
    if have_settings:
        for fn in sorted(os.listdir(setdir)):
            if not fn.endswith('.json'):
                continue
            sid = fn[:-len('.json')]
            try:
                data, summary = pack_settings(os.path.join(setdir, fn))
            except Exception as e:                  # noqa: BLE001: report and go on
                print('error: %s: %s' % (sid, e), file=sys.stderr)
                failed = True
                continue
            with open(os.path.join(outset, sid + '.x7m'), 'wb') as f:
                f.write(data)
            print('settings/%s: %s' % (sid, summary))
    # the Game Switcher's picture frame (optional, like the settings models)
    swdir = os.path.join(assets, 'switcher')
    if os.path.isdir(swdir):
        outsw = os.path.join(outdir, 'switcher')
        os.makedirs(outsw, exist_ok=True)
        for old in os.listdir(outsw):
            if old.endswith('.x7p'):
                os.remove(os.path.join(outsw, old))
        for fn in sorted(os.listdir(swdir)):
            if not fn.endswith('.json'):
                continue
            sid = fn[:-len('.json')]
            try:
                data, summary = pack_stretch(os.path.join(swdir, fn))
            except Exception as e:                  # noqa: BLE001: report and go on
                print('error: switcher/%s: %s' % (sid, e), file=sys.stderr)
                failed = True
                continue
            with open(os.path.join(outsw, sid + '.x7p'), 'wb') as f:
                f.write(data)
            print('switcher/%s: %s' % (sid, summary))
    # the folder the game list shows for a sub-folder (optional too: with
    # none, a folder is a plain entry with a picture of its own)
    fdir = os.path.join(assets, 'folder')
    if os.path.isdir(fdir):
        outfd = os.path.join(outdir, 'folder')
        os.makedirs(outfd, exist_ok=True)
        for old in os.listdir(outfd):
            if old.endswith('.x7f'):
                os.remove(os.path.join(outfd, old))
        for fn in sorted(os.listdir(fdir)):
            if not fn.endswith('.json'):
                continue
            sid = fn[:-len('.json')]
            try:
                data, summary = pack_folder(os.path.join(fdir, fn))
            except Exception as e:                  # noqa: BLE001: report and go on
                print('error: folder/%s: %s' % (sid, e), file=sys.stderr)
                failed = True
                continue
            with open(os.path.join(outfd, sid + '.x7f'), 'wb') as f:
                f.write(data)
            print('folder/%s: %s' % (sid, summary))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))