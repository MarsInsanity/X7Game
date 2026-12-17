# SPDX-License-Identifier: GPL-3.0-or-later
"""framecheck - the Game Switcher's picture frame (assets/models/switcher)
against assets/models/README.md's conventions, at every aspect it takes:

  - the generator writes the files in the repository byte for byte (they
    are not edited by hand or stale);
  - triangles only, at most 300; at most 14 colours, every one c_RRGGBB an
    exact RGB565 colour whose Kd says the same; the picture is the material
    "image" with its fallback Kd and texture coordinates over the opening,
    and the OBJ's image_aspect is 4:3;
  - every triangle wound counter-clockwise seen from outside: the surface
    is closed (every edge used once each way) and encloses a positive
    volume, built and stretched to 1:2 and 2:1 (tools/models/stretch.py);
  - no vertex on an axis (each belongs to one corner), the json's opening
    and depths are the model's, and mkmodels.py packs it.

    python3 framecheck.py REPO SCRATCH
"""
import filecmp
import os
import shutil
import subprocess
import sys

REPO, SCRATCH = sys.argv[1], sys.argv[2]
sys.path.insert(0, os.path.join(REPO, 'tools', 'models'))
sys.path.insert(0, os.path.join(REPO, 'tools', 'frontend'))
from x7model import load_model, rgb565  # noqa: E402
from stretch import StretchModel  # noqa: E402
import mkmodels  # noqa: E402

fails = 0


def ck(cond, msg):
    global fails
    print('%s: %s' % ('ok' if cond else 'FAIL', msg))
    if not cond:
        fails += 1


SW = os.path.join(REPO, 'assets', 'models', 'switcher')
OBJ = os.path.join(SW, 'frame.obj')
JSN = os.path.join(SW, 'frame.json')

# 1. the generator, run on a copy of the tree's tools and assets layout
gen = os.path.join(SCRATCH, 'gen')
shutil.rmtree(gen, ignore_errors=True)
os.makedirs(os.path.join(gen, 'assets', 'models', 'src'))
shutil.copytree(os.path.join(REPO, 'tools', 'models'), os.path.join(gen, 'tools', 'models'),
                ignore=shutil.ignore_patterns('__pycache__'))
shutil.copy(os.path.join(REPO, 'assets', 'models', 'src', 'frame_switcher.py'),
            os.path.join(gen, 'assets', 'models', 'src'))
r = subprocess.run([sys.executable, '-B', os.path.join(gen, 'assets', 'models', 'src',
                                                         'frame_switcher.py')],
                   capture_output=True, text=True)
ck(r.returncode == 0, 'frame_switcher.py runs%s' % ('' if r.returncode == 0 else ': ' + r.stderr))
same = all(filecmp.cmp(os.path.join(SW, f), os.path.join(gen, 'assets', 'models', 'switcher', f),
                       shallow=False)
           for f in ('frame.obj', 'frame.mtl', 'frame.json')
           if os.path.exists(os.path.join(gen, 'assets', 'models', 'switcher', f)))
ck(r.returncode == 0 and same, 'the committed frame.obj, .mtl and .json are what the generator writes')

# 2. the conventions
m = load_model(OBJ)
lines = open(OBJ).read().splitlines()
ck(all(len(ln.split()) == 4 for ln in lines if ln.startswith('f ')), 'triangles only')
ck(0 < len(m['tris']) <= 300, '%d triangles, at most 300' % len(m['tris']))
mtl = {}
name = None
for ln in open(os.path.join(SW, 'frame.mtl')).read().splitlines():
    if ln.startswith('newmtl '):
        name = ln.split()[1]
    elif ln.startswith('Kd ') and name:
        mtl[name] = tuple(int(round(float(x) * 255)) for x in ln.split()[1:4])
used = {ln.split()[1] for ln in lines if ln.startswith('usemtl ')}
colours = sorted(u for u in used if u != 'image')
ck(len(colours) <= 14, '%d colours, at most 14' % len(colours))
bad = []
for c in colours:
    try:
        rgb = tuple(int(c[2 + 2 * k:4 + 2 * k], 16) for k in range(3))
    except ValueError:
        rgb = None
    if not c.startswith('c_') or len(c) != 8 or rgb is None or rgb565(*rgb) != rgb or mtl.get(c) != rgb:
        bad.append(c)
ck(not bad, 'every colour is c_RRGGBB, exact RGB565, its Kd the same (%s)' % (bad or 'all'))
ck('image' in used and 'image' in mtl, 'the picture is the material "image", with a fallback Kd')
ck(m['image_aspect'] and abs(m['image_aspect'] - 4 / 3) < 1e-3, 'image_aspect 4:3 (%s)' % m['image_aspect'])
img = [t for t in m['tris'] if t[5] is not None]
ck(len(img) == 2, 'the picture is two triangles (%d)' % len(img))
ck(not any(v[0] == 0 or v[1] == 0 for v in m['verts']),
   'no vertex on an axis: every one belongs to one corner')

# 3. closed and wound outwards, built and stretched
f = StretchModel(JSN)


def closed_outward(sc):
    edges = {}
    vol = 0.0
    vs = sc['verts']
    for a, b, c, *_ in sc['tris']:
        for e in ((a, b), (b, c), (c, a)):
            edges[e] = edges.get(e, 0) + 1
        A, B, C = vs[a], vs[b], vs[c]
        vol += (A[0] * (B[1] * C[2] - B[2] * C[1]) - A[1] * (B[0] * C[2] - B[2] * C[0]) +
                A[2] * (B[0] * C[1] - B[1] * C[0])) / 6
    closed = all(n == 1 and edges.get((e[1], e[0])) == 1 for e, n in edges.items())
    return closed, vol


for asp, label in ((4 / 3, '4:3'), (0.5, '1:2'), (2.0, '2:1'), (16 / 9, '16:9')):
    closed, vol = closed_outward(f.scene(asp))
    w, h = f.opening(asp)
    ck(closed and vol > 0, 'at %s: closed, every triangle wound outwards (volume %.1f cm3)'
       % (label, vol))
    ck(abs(w / h - asp) < 1e-6 and max(w / 12, h / 9) > 1 - 1e-6 and w <= 12 + 1e-6 and h <= 9 + 1e-6,
       'at %s: the opening %.2f x %.2f cm, fitted inside 12 x 9' % (label, w, h))

zs = [v[2] for v in m['verts']]
ck(abs(max(zs) - f.cfg['front_z']) < 1e-4 and abs(min(zs) - f.cfg['back_z']) < 1e-4 and
   f.cfg['back_z'] < f.cfg['picture_z'] < f.cfg['front_z'],
   'front_z, back_z and the picture between them are the model\'s')
pic_z = {m['verts'][i][2] for t in img for i in t[:3]}
ck(pic_z == {f.cfg['picture_z']}, 'the picture lies on picture_z')
ck(f.cfg['aspect'] == [0.5, 2.0], 'it takes 1:2 to 2:1')

# 4. packed
try:
    data, summary = mkmodels.pack_stretch(JSN)
    ck(data[:4] == b'X7P1' and summary[1] == len(m['tris']),
       'mkmodels.py packs it: %s, %d bytes' % (summary, len(data)))
except ValueError as e:
    ck(False, 'mkmodels.py packs it: %s' % e)

print('framecheck: %s' % ('PASS' if not fails else 'FAIL'))
sys.exit(1 if fails else 0)
