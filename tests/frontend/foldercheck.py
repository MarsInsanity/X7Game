#!/usr/bin/env python3
"""foldercheck - what the frontend does with the folder
(assets/models/folder/folder.json) against tools/models/folder.py, the
reference.

  foldercheck.py REPO DUMP [ACCENTS]

DUMP is what `foldertest MODELSDIR dump ID...` printed: the json as
tools/frontend/mkmodels.py packed it and foldermodel.c read it back, and where
x7f_place() puts the media of every system in the pocket, for 1, 2 and 3
games. They are compared with folder.py's own place()/scene() for the same
media models:

  * the fields of the json (view, box, depth_max, back, gap, sink, the accent
    materials' l and s, the slots of 1, 2 and 3 games);
  * the model: its triangles, the papers last, every triangle's accent group
    and colour;
  * for each system with a medium, for 1, 2 and 3 games, every triangle of
    every game's medium (its centre), within 0.002 cm.

ACCENTS (optional) is what the frontend drew the folder's accent materials
in for each of the eight accents (lines "ACC <id> <flap> <back>", RGB565 as
hex, from the test build's log) against folder.py's shade().
Prints "ok:" / "FAIL:" lines; exit 1 on a failure.
"""
import json
import os
import sys

TOL = 2e-3
fails = 0
oks = 0


def ck(what, cond):
    global fails, oks
    if cond:
        oks += 1
        print('ok: %s' % what)
    else:
        fails += 1
        print('FAIL: %s' % what)


def near(a, b, tol=1e-5):
    return abs(float(a) - float(b)) <= tol


def c565(rgb):
    return ((rgb[0] >> 3) << 11) | ((rgb[1] >> 2) << 5) | (rgb[2] >> 3)


def main():
    repo, dump = sys.argv[1], sys.argv[2]
    sys.path.insert(0, os.path.join(repo, 'tools', 'models'))
    import folder as F
    from x7model import color_name, load_model

    cfg, folder = F.load(os.path.join(repo, 'assets', 'models', 'folder', 'folder.json'))
    names = sorted(cfg['accent'])
    empty = set(cfg.get('empty', []))

    rec = {'V': None, 'B': None, 'A': {}, 'S': {}, 'M': None, 'G': {}}
    places = {}               # (id, n) -> [(item, tri) -> centre]
    cur = None
    bad = []
    for line in (open(dump) if dump != '-' else []):
        p = line.split()
        if not p:
            continue
        if p[0] == 'V':
            rec['V'] = [float(x) for x in p[1:]]
        elif p[0] == 'B':
            rec['B'] = [float(x) for x in p[1:]]
        elif p[0] == 'A':
            rec['A'][int(p[1])] = (float(p[2]), float(p[3]))
        elif p[0] == 'S':
            rec['S'][(int(p[1]), int(p[2]))] = [float(x) for x in p[3:]]
        elif p[0] == 'M':
            rec['M'] = (int(p[1]), int(p[2]))
        elif p[0] == 'G':
            rec['G'][int(p[1])] = (int(p[2]), int(p[3], 16))
        elif p[0] == 'P':
            cur = (p[1], int(p[2]))
            places[cur] = {'ntris': int(p[3]), 'c': {}}
        elif p[0] == 'T':
            places[cur]['c'][(int(p[1]), int(p[2]))] = [float(x) for x in p[3:6]]
        elif p[0] == 'FAIL:':
            bad.append(line.strip())
    for b in bad:
        ck(b, False)

    if dump == '-':
        return accents(F, cfg, folder, names, color_name)

    # the json
    ck('view', rec['V'] and near(rec['V'][0], cfg['view'][0]) and
       near(rec['V'][1], cfg['view'][1]))
    ck('box, depth_max, back, gap, sink', rec['B'] and all(
        near(a, b) for a, b in zip(rec['B'], cfg['box'] +
                                   [cfg['depth_max'], cfg['back'], cfg['gap'],
                                    cfg['sink']])))
    ck('the accent materials (sorted by name): l and s',
       len(rec['A']) == len(names) and all(
           near(rec['A'][i + 1][0], cfg['accent'][n]['l']) and
           near(rec['A'][i + 1][1], cfg['accent'][n]['s'])
           for i, n in enumerate(names)))
    ok = True
    for n in (1, 2, 3):
        for i, s in enumerate(cfg['slots'][str(n)]):
            got = rec['S'].get((n, i))
            if not got or not (near(got[0], s['x']) and near(got[1], s['top']) and
                               near(got[2], s['roll'])):
                ok = False
    ck('the slots of 1, 2 and 3 games', ok)

    # the model: the triangles of the stay groups, then the empty ones
    order = sorted(range(len(folder['tris'])),
                   key=lambda i: (folder['tris'][i][4] in empty, i))
    nbare = sum(1 for t in folder['tris'] if t[4] not in empty)
    ck('the model: %d triangles, %d without the papers' % (len(order), nbare),
       rec['M'] == (len(order), nbare))
    good = len(rec['G']) == len(order)
    for k, i in enumerate(order):
        t = folder['tris'][i]
        g = 0
        if color_name(t[3]) in cfg['accent']:
            g = names.index(color_name(t[3])) + 1
        if t[4] in empty:
            g |= 0x80
        want = (g, c565(t[3]))
        if rec['G'].get(k) != want:
            good = False
    ck("every triangle's accent group and colour, the papers last", good)

    # the media in the pocket
    systems = os.path.join(repo, 'assets', 'models', 'systems')
    media_of = {}
    for fn in sorted(os.listdir(systems)):
        if fn.endswith('.json'):
            with open(os.path.join(systems, fn)) as f:
                j = json.load(f)
            media_of[fn[:-5]] = os.path.normpath(os.path.join(systems, j['media']))
    cache = {}
    nsys = ncmp = 0
    worst = 0.0
    for (sid, n), pl in sorted(places.items()):
        if sid not in cache:
            cache[sid] = load_model(media_of[sid])
        mdl = cache[sid]
        sc = F.scene(cfg, folder, (79, 67, 174), [mdl] * n)
        tris = sc['tris'][nbare:]
        per = len(mdl['tris'])
        good = len(tris) == per * n and pl['ntris'] == per
        for i in range(n):
            for k in range(per):
                t = tris[i * per + k]
                vs = [sc['verts'][t[j]] for j in range(3)]
                c = [sum(v[q] for v in vs) / 3.0 for q in range(3)]
                got = pl['c'].get((i, k))
                if got is None:
                    good = False
                    continue
                d = max(abs(c[q] - got[q]) for q in range(3))
                worst = max(worst, d)
                ncmp += 1
                if d > TOL:
                    good = False
        ck('%s, %d game%s: every triangle of every game in its place'
           % (sid, n, '' if n == 1 else 's'), good)
        nsys += 1
    ck('systems compared: %d (x3 counts), %d triangles, worst %.5f cm'
       % (len({s for s, _ in places}), ncmp, worst),
       len({s for s, _ in places}) >= 20 and worst <= TOL)

    if len(sys.argv) > 3:
        return accents(F, cfg, folder, names, color_name)
    print('== foldercheck: %d ok, %d fail ==' % (oks, fails))
    return 1 if fails else 0


def accents(F, cfg, folder, names, color_name):
    """the accent: what the frontend drew the folder's accent materials in
    for each of the eight accents (the test build's log) against shade()"""
    seen = {}
    for line in open(sys.argv[3]):
        p = line.split()
        if p and p[0] == 'ACC':
            seen[p[1]] = tuple(int(x, 16) for x in p[2:])
    for aid, _hex in F.ACCENTS:
        want = []
        for n in names:       # accent materials by sorted name
            col = next(t[3] for t in folder['tris'] if color_name(t[3]) == n)
            want.append(c565(F.shade(F.accent_rgb(aid), cfg['accent'][n], col)))
        got = seen.get(aid)
        ck('accent %s: the frontend draws the folder in %s (reference %s)'
           % (aid, ' '.join('%04X' % c for c in got) if got else 'nothing',
              ' '.join('%04X' % c for c in want)),
           got is not None and list(got) == want)
    ck('all eight accents were drawn', len(seen) == 8)
    print('== foldercheck: %d ok, %d fail ==' % (oks, fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
