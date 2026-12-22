#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""check-layers - the frontend's layer rule: a lower layer never includes a
higher one (common, draw, widgets, services, pages, shell). common is the
whole of br2-external/common, the code programs share: it knows nothing of
the UI, so it includes nothing of the frontend.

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
COMMON = os.path.join(REPO, "br2-external/common")
LAYERS = ["common", "draw", "widgets", "services", "pages", "shell"]
# The lines layers.allow has. Lower it when a line goes; never raise it to
# get a new include past the check.
ALLOW_MAX = 60
# The files layers.map places in each layer. A move changes which includes
# are legal, without any line of layers.allow: change these with a new, a
# removed or a moved file, and give a move its reason in layers.map.
LAYER_FILES = {"draw": 42, "widgets": 36, "services": 69, "pages": 70,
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
    if layer not in LAYERS[1:] and layer != "excluded":
        fail("layers.map: unknown layer '%s'" % layer)
        continue
    for name in names:
        if name in layer_of or name in excluded:
            fail("layers.map: %s is listed twice" % name)
        if layer == "excluded":
            excluded.add(name)
        else:
            layer_of[name] = layer



def sources(top_dir):
    """the .c and .h under a folder, as paths from it"""
    return {os.path.relpath(os.path.join(top, name), top_dir)
            .replace(os.sep, "/")
            for top, _, names in os.walk(top_dir)
            for name in names if name.endswith((".c", ".h"))}


files = sources(SRC)
common = sources(COMMON)    # none when the folder is not there
if not files:
    fail("no sources in " + SRC)
    sys.exit(1)
for name in sorted(files - set(layer_of) - excluded):
    fail("%s has no layer: add it to tests/arch/layers.map" % name)
for name in sorted(set(layer_of) - files):
    fail("layers.map lists %s, which is not there" % name)
# by the bare name both folders are on the compiler's path
for name in sorted(common & files):
    fail("%s is in the frontend and in br2-external/common" % name)

# every source file: what it is called, where it is, its layer
paths = {n: os.path.join(SRC, n) for n in files - excluded}
for n in common:
    paths["common/" + n] = os.path.join(COMMON, n)
    layer_of["common/" + n] = "common"


def included(name, inc):
    """the file an #include of <name> means: a frontend or excluded one, a
    common one (by its bare name or a path into the folder), else None"""
    if inc in files or inc in excluded:
        return inc
    if inc in common:
        return "common/" + inc
    at = os.path.normpath(os.path.join(os.path.dirname(paths[name]), inc))
    if os.path.isfile(at) and at.startswith(os.path.normpath(COMMON) + os.sep):
        return "common/" + os.path.relpath(at, COMMON).replace(os.sep, "/")
    return None


def source(name):
    """a file's text, comments out and string literals kept (an include's
    name is one)"""
    with open(paths[name], encoding="utf-8", errors="replace") as f:
        text = f.read()
    return COMMENT.sub(lambda m: m.group(1) or " ", text)


found = set()
for name in sorted(paths):
    for quote, inc in INCLUDE.findall(source(name)):
        target = included(name, inc)
        if target is None:
            # <stdio.h> is the system's; a quoted name must be known, or a
            # path out of these folders would slip past the rule
            if quote == '"':
                fail('%s includes "%s", which is not in the frontend or in '
                     'br2-external/common' % (name, inc))
            continue
        inc = target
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
for layer in LAYERS[1:]:
    n = sum(1 for v in layer_of.values() if v == layer)
    if n != LAYER_FILES[layer]:
        fail("%s has %d files, LAYER_FILES says %d: for a new or removed file "
             "write %d in check-layers.py; a file moved from another layer "
             "also needs its reason in layers.map" %
             (layer, n, LAYER_FILES[layer], n))

if not failed:
    count = ", ".join("%s %d" % (x, sum(1 for v in layer_of.values()
                                        if v == x)) for x in LAYERS[1:])
    print("ok: every frontend file has a layer (%s; %d excluded; %d in "
          "common)" % (count, len(excluded & files), len(common)))
    print("ok: no new upward include (%d known ones in layers.allow)" %
          len(allowed))
sys.exit(failed)
