# SPDX-License-Identifier: GPL-3.0-or-later
"""
stretch.py - a model that stretches to its picture (type "stretch": the
Game Switcher's frame, assets/models/switcher/frame.json), as the frontend
draws it (br2-external/package/x7-frontend/src/frame3d.c does the same).

    from stretch import StretchModel
    f = StretchModel('assets/models/switcher/frame.json')
    model = f.scene(16 / 9)        # a load_model dict, ready for render.py
    f.opening(16 / 9)              # (width, height) of the opening, cm

A picture of aspect a (width / height, clamped to the json's "aspect"
range) gets an opening of that shape fitted inside the built one (the larger
side reaches it). dx, dy are the change of the opening's half-width and
half-height, and every vertex moves by (sign(x) * dx, sign(y) * dy): each
corner of the frame moves as a whole, so the corners keep their mitred shape
and the rails lengthen. The picture triangles are drawn unshaded, as the
frontend draws them (a picture lit from within: its true colours); the
scene gives them a glow colour for render.py.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from x7model import GLOW, load_model  # noqa: E402


def sign(v):
    return 1.0 if v > 0 else -1.0 if v < 0 else 0.0


class StretchModel:
    def __init__(self, path):
        with open(path) as f:
            self.cfg = json.load(f)
        if self.cfg.get('type') != 'stretch':
            raise ValueError('%s: type is not "stretch"' % path)
        base = os.path.dirname(os.path.abspath(path))
        self.model = load_model(os.path.join(base, self.cfg['model']))
        op = self.cfg['opening']
        self.w, self.h = float(op['width']), float(op['height'])
        self.amin, self.amax = (float(x) for x in self.cfg['aspect'])
        self.view = self.cfg.get('view', [0, 0])
        for x, y, _ in self.model['verts']:
            if x == 0 or y == 0:
                raise ValueError('%s: a vertex on an axis (%g, %g) belongs to no '
                                 'corner' % (path, x, y))

    def clamp(self, aspect):
        return min(self.amax, max(self.amin, float(aspect)))

    def opening(self, aspect):
        a = self.clamp(aspect)
        if a >= self.w / self.h:
            return self.w, self.w / a
        return self.h * a, self.h

    def scene(self, aspect):
        w, h = self.opening(aspect)
        dx, dy = (w - self.w) / 2, (h - self.h) / 2
        verts = [(x + sign(x) * dx, y + sign(y) * dy, z) for x, y, z in self.model['verts']]
        tris = []
        for ia, ib, ic, col, part, uv in self.model['tris']:
            if uv is not None:
                col = tuple(col[:3]) + (GLOW,)
            tris.append((ia, ib, ic, col, part, uv))
        return {'verts': verts, 'uvs': self.model['uvs'], 'tris': tris,
                'image_aspect': w / h}

    def corners(self, aspect):
        """The opening's corners: bottom left, bottom right, top right, top left."""
        w, h = self.opening(aspect)
        z = float(self.cfg['picture_z'])
        return [(-w / 2, -h / 2, z), (w / 2, -h / 2, z), (w / 2, h / 2, z), (-w / 2, h / 2, z)]


def parse_aspect(s):
    """"16:9", "1.5" -> a float"""
    if ':' in s:
        a, b = s.split(':')
        return float(a) / float(b)
    return float(s)
