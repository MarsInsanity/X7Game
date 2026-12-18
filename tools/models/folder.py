# SPDX-License-Identifier: GPL-3.0-or-later
"""
folder.py - the folder (assets/models/folder/folder.json): a sub-folder of
a system's games, in the accent's colours, with up to three of the games'
media peeking out of its pocket. This is the reference for what the
frontend does with it, and it renders the previews.

folder.json:
  {"type": "folder", "model": "folder.obj", "view": [yaw, pitch],
   "accent": {"c_FFCF00": {"l": 0.56, "s": 1.5}, "c_EFAE00": {"l": 0.4, "s": 1.5}},
                     # materials that follow the accent: each becomes the
                     # accent's hue at lightness l, its saturation times s
                     # (at most 1), snapped to RGB565 - so every accent
                     # gives an equally light folder, and graphite a grey one
   "empty": ["papers"],   # groups drawn only when no media are shown
   "box": [w, h],    # what one item is fitted into (cm)
   "depth_max": d,   # the thickest an item may be
   "back": z0,       # the back of the backmost item
   "gap": g,         # between one item and the next
   "sink": y,        # no item's bottom higher than this: it stays in the pocket
   "slots": {"1": [slot], "2": [slot, slot], "3": [slot, slot, slot]}}
  slot: {"x": its centre, "top": the height of its top,
         "roll": degrees, + leans it left}

The folder shows its first games, up to three: slot i holds game i, for the
number of games shown (a folder of five shows three). Every item is that
system's media model (media/<id>.obj) with the game's picture on its label.
One item:
  1. Stood up: a model deeper than it is tall (the Intellivision cartridge
     lies flat) is stood on its far end (-z): its near end (+z, where such
     a cartridge's label is) up and its top to the front, which is
     (x, y, z) -> (-x, z, y).
  2. Fitted: scaled by s = min(w / width, h / height) in x and y, and by
     min(s, depth_max / depth) in z, so a thick cartridge is flattened.
  3. Placed: its bottom centre at x, at height min(top - height, sink).
     In depth the slots fill the pocket from the back in reverse order:
     the last slot's item has its back at z = back, and each slot before it
     stands gap in front of the one after it. So game 0 is the front-most.
  4. Rolled by roll about its bottom centre (around z).
The folder is drawn after the items or with them (it is opaque), the
accent's materials recoloured, the empty groups left out when there are
items.

  python tools/models/folder.py OUT.png [--accent purple|#RRGGBB]
                                [--media nes,nes,nes] [--view 18,8]
  python tools/models/folder.py --previews     # assets/models/previews/folder_*.png
"""
import argparse
import colorsys
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import render as R  # noqa: E402
from x7model import GLASS, GLOW, color_name, load_model, rgb565  # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
MODELS = os.path.join(ROOT, 'assets', 'models')
FOLDER_JSON = os.path.join(MODELS, 'folder', 'folder.json')

# the frontend's accent presets (theme.c, accents[]): their primary
ACCENTS = [('purple', '#4F43AE'), ('blue', '#1F63D1'), ('teal', '#00897B'),
           ('green', '#2E8B3E'), ('orange', '#D2600F'), ('red', '#D32F2F'),
           ('pink', '#C2185B'), ('graphite', '#4A4F57')]


def hex_rgb(h):
    h = h.lstrip('#')
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def accent_rgb(a):
    return hex_rgb(dict(ACCENTS).get(a, a))


def load(path=FOLDER_JSON):
    with open(path) as f:
        cfg = json.load(f)
    assert cfg['type'] == 'folder', cfg['type']
    return cfg, load_model(os.path.join(os.path.dirname(path), cfg['model']))


def shade(accent, spec, col):
    """an accent material's colour: the accent's hue at the spec's
    lightness, its saturation scaled, keeping the material's glass or glow"""
    h, _, s = colorsys.rgb_to_hls(*(c / 255.0 for c in accent))
    r, g, b = colorsys.hls_to_rgb(h, spec['l'], min(1.0, s * spec['s']))
    rgb = rgb565(int(round(r * 255)), int(round(g * 255)), int(round(b * 255)))
    return rgb + tuple(col[3:]) if len(col) > 3 and col[3] in (GLASS, GLOW) else rgb


def place(item, cfg, slot, zback):
    """one media model -> its vertices in the folder, and its front z"""
    vs = item['verts']
    xs, ys, zs = ([v[k] for v in vs] for k in range(3))
    if max(zs) - min(zs) > max(ys) - min(ys):          # lying flat: stand it up
        vs = [(-x, z, y) for x, y, z in vs]
        xs, ys, zs = ([v[k] for v in vs] for k in range(3))
    w, h, d = max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs)
    bw, bh = cfg['box']
    s = min(bw / w, bh / h)
    sz = min(s, cfg['depth_max'] / d) if d > 0 else s
    cx, y0, z0 = (max(xs) + min(xs)) / 2, min(ys), min(zs)
    bottom = min(slot['top'] - h * s, cfg['sink'])
    r = math.radians(slot['roll'])
    c, sn = math.cos(r), math.sin(r)
    out = []
    for x, y, z in vs:
        lx, ly = (x - cx) * s, (y - y0) * s
        out.append((slot['x'] + lx * c - ly * sn, bottom + lx * sn + ly * c, zback + (z - z0) * sz))
    return out, zback + d * sz


def scene(cfg, folder, accent, items=()):
    """the folder in the accent (r, g, b) with the media models `items`
    (load_model dicts, game 0 first) in its slots. Returns a render.py
    model; item i's picture coordinates are shifted by 2 * (i + 1) in u,
    so a sampler can tell the items' pictures apart (sampler_for())."""
    items = list(items)[:3]
    verts, uvs, tris = [], [], []
    acc = cfg['accent']
    hide = set(cfg.get('empty', [])) if items else set()
    for t in folder['tris']:
        if t[4] in hide:
            continue
        col = t[3]
        if color_name(col) in acc:
            col = shade(accent, acc[color_name(col)], col)
        tris.append((t[0], t[1], t[2], col, t[4], t[5]))
    verts += folder['verts']
    uvs += folder['uvs']
    if items:
        slots = cfg['slots'][str(len(items))]
        zback = cfg['back']
        placed = [None] * len(items)
        for i in reversed(range(len(items))):          # from the back: the last slot first
            placed[i], front = place(items[i], cfg, slots[i], zback)
            zback = front + cfg['gap']
        for i, item in enumerate(items):
            vo, uo = len(verts), len(uvs)
            verts += placed[i]
            uvs += [(u + 2.0 * (i + 1), v) for u, v in item['uvs']]
            for i0, i1, i2, col, part, uv in item['tris']:
                tris.append((i0 + vo, i1 + vo, i2 + vo, col, part,
                             None if uv is None else tuple(k + uo for k in uv)))
    return {'verts': verts, 'uvs': uvs, 'tris': tris, 'image_aspect': None}


def label(k):
    """a stand-in for game k's picture: render.py's test card in its own hue"""
    def s(u, v):
        r, g, b = R.test_card(u, v)
        hh, ll, ss = colorsys.rgb_to_hls(r / 255, g / 255, b / 255)
        r, g, b = colorsys.hls_to_rgb((hh + 0.37 * k) % 1.0, ll, ss)
        return (int(r * 255), int(g * 255), int(b * 255))
    return s


def sampler_for(pictures):
    """one sampler for scene(): pictures[i] draws item i"""
    def s(u, v):
        i = int(math.floor(u / 2.0)) - 1
        if 0 <= i < len(pictures):
            return pictures[i](u - 2.0 * (i + 1), v)
        return R.test_card(u, v)
    return s


def media(ids):
    return [load_model(os.path.join(MODELS, 'media', i + '.obj')) for i in ids]


def draw(cfg, folder, accent, ids, view):
    sc = scene(cfg, folder, accent_rgb(accent), media(ids))
    cam = R.Camera(view[0], view[1], [sc['verts']])
    return R.render(sc, cam, sampler=sampler_for([label(i) for i in range(len(ids))]))


def previews(cfg, folder):
    out = os.path.join(MODELS, 'previews')
    view = cfg['view']
    # the empty folder: as built (the icon's yellow) and in the eight accents
    parts = [R.render(folder, R.Camera(view[0], view[1], [folder['verts']]))]
    parts += [draw(cfg, folder, a, [], view) for a, _ in ACCENTS]
    R.write_png(os.path.join(out, 'folder_accents.png'), R.tile(parts, 3))
    # one, two and three games, the media of several systems
    sets = [(['nes'], view), (['nes', 'nes'], view), (['nes', 'nes', 'nes'], view),
            (['snes'] * 3, view), (['gba'] * 3, view), (['psx'] * 3, view),
            (['megadrive'] * 3, view), (['intellivision'] * 3, view), (['nes'] * 3, (35, 22))]
    accents = ['purple', 'purple', 'purple', 'blue', 'teal', 'orange', 'red', 'green', 'pink']
    parts = [draw(cfg, folder, a, ids, v) for (ids, v), a in zip(sets, accents)]
    R.write_png(os.path.join(out, 'folder_media.png'), R.tile(parts, 3))
    R.write_png(os.path.join(out, 'folder.png'), draw(cfg, folder, 'purple', ['snes'] * 3, view), 2)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out', nargs='?')
    ap.add_argument('--accent', default='purple')
    ap.add_argument('--media', default='')
    ap.add_argument('--view', default=None)
    ap.add_argument('--previews', action='store_true')
    a = ap.parse_args()
    cfg, folder = load()
    if a.previews:
        previews(cfg, folder)
        return
    view = [float(v) for v in a.view.split(',')] if a.view else cfg['view']
    ids = [i for i in a.media.split(',') if i]
    R.write_png(a.out, draw(cfg, folder, a.accent, ids, view), 2)


if __name__ == '__main__':
    main()
