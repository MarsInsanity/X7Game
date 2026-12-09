# SPDX-License-Identifier: GPL-3.0-or-later
"""
settings.py - the settings-page models (assets/models/settings/<id>.json):
a model whose look follows live values. This is the reference for what the
frontend does with them; render.py --settings draws them through it.

Three types:

"shell"     a device with a recolourable shell (the R36S):
            {"type": "shell", "model": "r36s.obj", "view": [yaw, pitch],
             "shell": ["g_7859DE_4"],           # materials that are the shell
             "presets": [{"name": "Transparent purple", "color": "#7858D8",
                          "opacity": 0.5}, ...],
             "default": "Transparent purple"}
            Every shell material becomes the chosen colour. Opacity 1 makes
            the shell solid (an ordinary colour); below 1 it stays glass,
            with the opacity rounded to eighths.
            state: a preset name, or "#RRGGBB" / "#RRGGBB/0.5"

"level"     a gauge filled from one end (the battery):
            {"type": "level", "model": "battery.obj", "view": [...],
             "fill": {"groups": ["level"], "axis": "x", "from": a, "to": b},
             "materials": ["e_38F070"],         # recoloured by "colors"
             "colors": [{"upto": 0.1, "color": "#F04040"}, ...],
             "charging": ["bolt"]}              # groups shown only then
            The fill groups are modelled full (from a to b). At level f a
            vertex's coordinate x on the axis becomes a + (x - a) * f, so the
            block shrinks towards a. Below 1% the fill is not drawn. The fill
            materials take the colour of the first entry with f <= upto
            (glow stays glow, glass stays glass with its opacity).
            state: "0.65" or "0.65,charging"

"segments"  a bar split into coloured parts, the rest free (storage):
            {"type": "segments", "model": "storage.obj", "view": [...],
             "axis": "x", "from": a, "to": b,
             "segment": "seg", "material": "c_808080",
             "start_cap": "cap_l", "end_cap": "cap_r",
             "free": ["free", "free_cap"],
             "categories": [{"id": "games", "name": "Games",
                             "color": "#F8D030"}, ...],
             "preview": {"games": 0.30, ...}}
            The bar runs from a to b. Each category with a share s > 0
            (fractions of the whole card, in the categories' order) gets a
            copy of the segment group mapped from [a, b] onto its own
            stretch [p, q], recoloured: x -> p + (x - a) * (q - p) / (b - a).
            The start cap (at a) takes the first drawn category's colour,
            the end cap (modelled at b) moves to the end of the last one and
            takes its colour. The free groups are mapped from [a, b] onto
            [end, b], except a group modelled entirely at b (a cap), which
            stays.
            state: "games:0.30,music:0.05,..." (default: "preview")

Every other group is drawn as it is.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from x7model import GLASS, color_name, load_model, rgb565  # noqa: E402

AXES = 'xyz'


def hex_rgb(h):
    h = h.lstrip('#')
    return rgb565(int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))


class SettingsModel:
    def __init__(self, path):
        with open(path) as f:
            self.cfg = json.load(f)
        self.type = self.cfg['type']
        assert self.type in ('shell', 'level', 'segments'), self.type
        self.model = load_model(os.path.join(os.path.dirname(path), self.cfg['model']))
        self.view = tuple(self.cfg.get('view', (35, 22)))

    # ------------------------------------------------------------ building
    def _out(self):
        return {'verts': [], 'uvs': self.model['uvs'], 'tris': [],
                'image_aspect': self.model['image_aspect']}

    def _add(self, out, tri, fn=None, col=None):
        """Copy one triangle into out, its vertices through fn(p)."""
        ia, ib, ic, c, part, uv = tri
        ids = []
        for i in (ia, ib, ic):
            p = self.model['verts'][i]
            out['verts'].append(fn(p) if fn else p)
            ids.append(len(out['verts']) - 1)
        out['tris'].append((ids[0], ids[1], ids[2], col if col is not None else c, part, uv))

    @staticmethod
    def _map(axis, a, b, p, q):
        """The vertex map taking [a, b] on the axis onto [p, q]."""
        k = AXES.index(axis)
        s = (q - p) / (b - a)

        def fn(v):
            v = list(v)
            v[k] = p + (v[k] - a) * s
            return tuple(v)
        return fn

    # ------------------------------------------------------------ states
    def scene(self, state=None):
        return getattr(self, '_' + self.type)(state)

    def _shell(self, state):
        cfg = self.cfg
        state = state or cfg['default']
        presets = {p['name'].lower(): p for p in cfg['presets']}
        if state.lower() in presets:
            p = presets[state.lower()]
            rgb, op = hex_rgb(p['color']), p.get('opacity', 1.0)
        else:
            c, _, op = state.partition('/')
            rgb, op = hex_rgb(c), float(op or 1.0)
        n = int(round(op * 8))
        new = rgb if n >= 8 else rgb + (GLASS, max(1, n))
        shell = set(cfg['shell'])
        out = self._out()
        for t in self.model['tris']:
            self._add(out, t, col=new if color_name(t[3]) in shell else None)
        return out

    def _level(self, state):
        cfg = self.cfg
        f, charging = 1.0, False
        if state:
            bits = state.split(',')
            f = max(0.0, min(1.0, float(bits[0])))
            charging = 'charging' in bits[1:]
        fill = cfg['fill']
        groups = set(fill['groups'])
        fn = self._map(fill['axis'], fill['from'], fill['to'],
                       fill['from'], fill['from'] + (fill['to'] - fill['from']) * f)
        color = None
        for c in cfg.get('colors', []):
            if f <= c['upto']:
                color = hex_rgb(c['color'])
                break
        out = self._out()
        for t in self.model['tris']:
            part = t[4]
            if part in cfg.get('charging', []) and not charging:
                continue
            if part in groups:
                if f < 0.01:
                    continue
                col = None
                if color and color_name(t[3]) in cfg.get('materials', []):
                    col = color + t[3][3:]
                self._add(out, t, fn, col)
            else:
                self._add(out, t)
        return out

    def _segments(self, state):
        cfg = self.cfg
        if state:
            shares = {}
            for item in state.split(','):
                k, _, v = item.partition(':')
                shares[k.strip()] = float(v)
        else:
            shares = cfg['preview']
        ax, a, b = cfg['axis'], cfg['from'], cfg['to']
        k = AXES.index(ax)
        tris = self.model['tris']
        seg = [t for t in tris if t[4] == cfg['segment']]
        out = self._out()
        end, first, last = a, None, None
        for c in cfg['categories']:
            s = shares.get(c['id'], 0.0)
            if s <= 0:
                continue
            p, q = end, min(b, end + (b - a) * s)
            rgb = hex_rgb(c['color'])
            fn = self._map(ax, a, b, p, q)
            for t in seg:
                self._add(out, t, fn, rgb if color_name(t[3]) == cfg['material'] else None)
            first = first or rgb
            last, end = rgb, q
        free = set(cfg['free'])
        for t in tris:
            part = t[4]
            if part == cfg['segment']:
                continue
            if part == cfg['start_cap']:
                if first:
                    self._add(out, t, col=first)
            elif part == cfg['end_cap']:
                if last:
                    self._add(out, t, self._map(ax, a, b, a + (end - b), end), last)
            elif part in free:
                vs = [self.model['verts'][i][k] for i in t[:3]]
                if min(vs) > b - 1e-6:
                    self._add(out, t)                   # the cap at the far end
                elif end < b - 1e-6:
                    self._add(out, t, self._map(ax, a, b, end, b))
            else:
                self._add(out, t)
        return out
