#!/usr/bin/env python3
"""hingecheck - a moving part's hinge in the frontend against the model
tools (pages.sh's hinge unit test):

  1. r3d.c's hinge_xf() turns points as tools/models/scene.py's _axis_rot
     does, about the x, y, z and a skewed axis, and a point on the axis
     stays where it is;
  2. a hinge packed by tools/frontend/mkmodels.py reads back in scene.c as
     the JSON gave it (pivot, the axis normalised, angle: the packed
     order), for the Atari Lynx's door (the first part turning about y) and
     a skewed axis with a pivot and an angle of its own;
  3. those parts, as read, turn the points as scene.py turns them with
     the JSON's numbers.

    hingecheck.py HINGETEST REPO WORK

HINGETEST: tests/frontend/hingetest.c built; WORK: a scratch directory.
Exit 1 on any failure."""
import copy
import json
import math
import os
import subprocess
import sys

BIN, REPO, WORK = sys.argv[1:4]
sys.path.insert(0, os.path.join(REPO, 'tools', 'models'))
import scene  # noqa: E402

TOL = 1e-4      # model units (a console is ~30 wide): float against double
fails = 0


def ck(ok, msg):
    global fails
    print(('ok: ' if ok else 'FAIL: ') + msg)
    if not ok:
        fails += 1


def run(*args):
    r = subprocess.run([BIN] + list(args), capture_output=True, text=True)
    if r.returncode:
        print(r.stdout + r.stderr)
    return r.returncode, r.stdout


def norm(a):
    n = math.sqrt(sum(v * v for v in a))
    return [v / n for v in a]


def turned(lines, ref):
    """the xf lines (what pivot axis deg p q) against ref(what, pivot, axis,
    deg) -> (pivot, axis, deg) for scene.py; the worst error, and the worst
    move of a point on the axis, per axis"""
    out = {}
    for ln in lines:
        f = ln.split()
        what, v = f[0], [float(x) for x in f[1:]]
        pivot, axis, deg, p, q = v[0:3], v[3:6], v[6], v[7:10], v[10:13]
        rp, ra, rd = ref(what, pivot, axis, deg)
        want = scene._axis_rot(p, rp, ra, rd)
        err = max(abs(want[i] - q[i]) for i in range(3))
        # on the axis through the pivot: p - pivot parallel to the axis
        d = [p[i] - rp[i] for i in range(3)]
        cr = (ra[1] * d[2] - ra[2] * d[1], ra[2] * d[0] - ra[0] * d[2],
              ra[0] * d[1] - ra[1] * d[0])
        on = math.sqrt(sum(c * c for c in cr)) < 1e-5
        key = (what, tuple(round(a, 4) for a in axis))
        w = out.setdefault(key, [0.0, 0.0, 0, 0])
        w[0] = max(w[0], err)
        if on:
            w[1] = max(w[1], max(abs(q[i] - p[i]) for i in range(3)))
            w[3] += 1
        w[2] += 1
    return out


# ------------------------------------------------- 1. hinge_xf itself
rc, outp = run('xf')
lines = outp.splitlines()
ck(rc == 0 and len(lines) == 4 * 4 * 6,
   'hingetest xf: %d turned points (4 axes x 4 angles x 6)' % len(lines))
names = {(1.0, 0.0, 0.0): 'x', (0.0, 1.0, 0.0): 'y', (0.0, 0.0, 1.0): 'z'}
for (what, axis), (err, still, n, non) in sorted(
        turned(lines, lambda w, p, a, d: (p, a, d)).items()):
    name = names.get(axis, 'skewed %s' % (axis,))
    ck(err < TOL, 'hinge_xf about %s: %d points as scene.py _axis_rot turns '
       'them (worst %.1e)' % (name, n, err))
    ck(non > 0 and still < TOL, 'hinge_xf about %s: the %d points on the '
       'axis stay put (worst move %.1e)' % (name, non, still))

# ------------------------------------- 2. mkmodels.py -> scene.c, packed
src = os.path.join(REPO, 'assets', 'models', 'systems', 'lynx.json')
lynx = json.load(open(src, encoding='utf-8'))
for k in ('console', 'media'):
    lynx[k] = os.path.normpath(os.path.join(os.path.dirname(src), lynx[k]))
skew = copy.deepcopy(lynx)
skew['parts']['door'] = {'hinge': {'pivot': [1.25, -2.5, 3.75],
                                   'axis': [3, -4, 12], 'angle': 37.5}}
sysdir = os.path.join(WORK, 'models', 'systems')
outdir = os.path.join(WORK, 'out')
os.makedirs(sysdir, exist_ok=True)
specs = {'lynx': lynx, 'skew': skew}
for name, spec in specs.items():
    with open(os.path.join(sysdir, name + '.json'), 'w') as f:
        json.dump(spec, f)
r = subprocess.run([sys.executable, '-B',
                    os.path.join(REPO, 'tools', 'frontend', 'mkmodels.py'),
                    os.path.join(WORK, 'models'), outdir],
                   capture_output=True, text=True)
ck(r.returncode == 0, 'mkmodels.py packs the Lynx and the skewed hinge%s'
   % ('' if r.returncode == 0 else ': ' + r.stdout + r.stderr))

for name, spec in specs.items():
    h = spec['parts']['door']['hinge']
    x7s = os.path.join(outdir, name + '.x7s')
    rc, outp = run('parts', x7s)
    got = [ln.split() for ln in outp.splitlines() if ln.startswith('part ')]
    door = [g for g in got if g[1] == 'door']
    ok = rc == 0 and len(door) == 1
    if ok:
        v = [float(x) for x in door[0][2:]]
        kind, pivot, axis, angle = int(v[0]), v[1:4], v[4:7], v[7]
        want_axis = norm(h['axis'])
        ok = (kind == 0 and
              max(abs(pivot[i] - h['pivot'][i]) for i in range(3)) < 1e-6 and
              max(abs(axis[i] - want_axis[i]) for i in range(3)) < 1e-6 and
              abs(angle - h['angle']) < 1e-6)
    ck(ok, '%s: scene.c reads the door back as packed: hinge, pivot %s, '
       'axis %s (normalised), angle %s (got %s)'
       % (name, h['pivot'], h['axis'], h['angle'], door[0][2:] if door
          else outp.strip()))
    # ------------------------- 3. the parts as read, turned, half and all
    for o in (0.5, 1.0):
        rc, outp = run('apply', x7s, str(o))
        res = turned([ln for ln in outp.splitlines() if ln.startswith('door ')],
                     lambda w, p, a, d, h=h, o=o:
                     (h['pivot'], norm(h['axis']), h['angle'] * o))
        for (what, axis), (err, still, n, non) in res.items():
            ck(rc == 0 and n == 6 and err < TOL and still < TOL,
               '%s: the door open %g turns %d points as scene.py does with '
               'the JSON (worst %.1e, on the axis %.1e)'
               % (name, o, n, err, still))
        if not res:
            ck(False, '%s: no door turned at open %g' % (name, o))

print('hingecheck: %s' % ('PASS' if not fails else '%d FAILED' % fails))
sys.exit(1 if fails else 0)
