#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""check-layers - the frontend's layer rule: a lower layer never includes a
higher one (draw, widgets, services, pages, shell).

layers.map places every .c and .h of the frontend; layers.allow lists the
includes that break the rule today. That list may only shrink: a new upward
include fails, and so does a listed one that is gone (remove it from the
list). Every #include counts, also inside #ifdef.

ALLOW_MAX is the list's length and LAYER_FILES each layer's number of
files; both must match exactly, so one edit of layers.allow or layers.map
alone cannot add a violation or move a file.

X7_SRC: other frontend sources, as for the other suites.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
SRC = os.environ.get("X7_SRC") or os.path.join(
    REPO, "br2-external/package/x7-frontend/src")
LAYERS = ["draw", "widgets", "services", "pages", "shell"]
# The lines layers.allow has. Lower it when a line goes; never raise it to
# get a new include past the check.
ALLOW_MAX = 56
# The files layers.map places in each layer. A move changes which includes
# are legal, without any line of layers.allow: change these with a new, a
# removed or a moved file, and give a move its reason in layers.map.
LAYER_FILES = {"draw": 42, "widgets": 36, "services": 70, "pages": 69,
               "shell": 16}
COMMENT = re.compile(r'''("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')'''
                     r'''|/\*.*?\*/|//[^\n]*''', re.S)
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*(["<])([^">\n]+)[">]', re.M)

failed = 0


def fail(msg):
    global failed
    failed = 1
    print("FAIL: " + msg)


def lines(name):
    with open(os.path.join(HERE, name), encoding="utf-8") as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if line:
                yield line


layer_of, excluded = {}, set()
for line in lines("layers.map"):
    layer, *names = line.split()
    if layer not in LAYERS and layer != "excluded":
        fail("layers.map: unknown layer '%s'" % layer)
        continue
    for name in names:
        if name in layer_of or name in excluded:
            fail("layers.map: %s is listed twice" % name)
        if layer == "excluded":
            excluded.add(name)
        else:
            layer_of[name] = layer

files = set()
for top, _, names in os.walk(SRC):
    for name in names:
        if name.endswith((".c", ".h")):
            files.add(os.path.relpath(os.path.join(top, name), SRC)
                      .replace(os.sep, "/"))
if not files:
    fail("no sources in " + SRC)
    sys.exit(1)
for name in sorted(files - set(layer_of) - excluded):
    fail("%s has no layer: add it to tests/arch/layers.map" % name)
for name in sorted(set(layer_of) - files):
    fail("layers.map lists %s, which is not there" % name)

found = set()
for name in sorted(files - excluded):
    with open(os.path.join(SRC, name), encoding="utf-8",
              errors="replace") as f:
        text = f.read()
    # comments out, string literals kept (an include's name is one)
    text = COMMENT.sub(lambda m: m.group(1) or " ", text)
    for quote, inc in INCLUDE.findall(text):
        if inc not in files and inc not in excluded:
            # <stdio.h> is the system's; a quoted name must be known, or a
            # path out of this folder would slip past the rule
            if quote == '"':
                fail('%s includes "%s", which is not in the frontend' %
                     (name, inc))
            continue
        a, b = layer_of.get(name), layer_of.get(inc)
        if a and b and LAYERS.index(b) > LAYERS.index(a):
            found.add((name, inc))

allowed = set()
for line in lines("layers.allow"):
    m = re.fullmatch(r"(\S+)\s*->\s*(\S+)", line)
    if not m:
        fail("layers.allow: cannot read '%s'" % line)
    elif m.groups() in allowed:
        fail("layers.allow: %s -> %s is listed twice" % m.groups())
    else:
        allowed.add(m.groups())

for a, b in sorted(found - allowed):
    fail('%s (%s) includes "%s" (%s): a lower layer never includes a higher '
         "one" % (a, layer_of[a], b, layer_of[b]))
for a, b in sorted(allowed - found):
    fail("layers.allow lists %s -> %s, which is no violation any more: "
         "remove it from the list" % (a, b))

if len(allowed) > ALLOW_MAX:
    fail("layers.allow has %d lines, ALLOW_MAX is %d: the list only shrinks - "
         "move the code instead of adding a line" % (len(allowed), ALLOW_MAX))
elif len(allowed) < ALLOW_MAX:
    fail("layers.allow has %d lines, ALLOW_MAX is %d: lower ALLOW_MAX in "
         "check-layers.py to %d" % (len(allowed), ALLOW_MAX, len(allowed)))
for layer in LAYERS:
    n = sum(1 for v in layer_of.values() if v == layer)
    if n != LAYER_FILES[layer]:
        fail("%s has %d files, LAYER_FILES says %d: for a new or removed file "
             "write %d in check-layers.py; a file moved from another layer "
             "also needs its reason in layers.map" %
             (layer, n, LAYER_FILES[layer], n))

if not failed:
    count = ", ".join("%s %d" % (x, sum(1 for v in layer_of.values()
                                        if v == x)) for x in LAYERS)
    print("ok: every frontend file has a layer (%s; %d excluded)" %
          (count, len(excluded & files)))
    print("ok: no new upward include (%d known ones in layers.allow)" %
          len(allowed))
sys.exit(failed)
