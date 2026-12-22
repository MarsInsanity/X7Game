#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""check-layers - the frontend's layer rule: a lower layer never includes a
higher one (common, store, draw, widgets, services, pages, shell). common is
the whole of br2-external/common, the code programs share: it knows nothing
of the UI, so it includes nothing of the frontend. store is the stored
settings: under draw, which reads them, so that they include no drawing.
Reading and writing them come in the same headers, so the drawing layers
(draw, widgets) may name a function that writes them only in STORE_WRITERS.

An include is the only way to name another file's function or variable that
the rule can see, so a .c file may not declare one by hand either: a
prototype or an extern of what another .c file defines is listed in
layers.allow as "<file> declares <name>", whatever the layers.

layers.map places every .c and .h of the frontend; layers.allow lists the
includes that break the rule today. That list may only shrink: a new upward
include fails, and so does a listed one that is gone (remove it from the
list). Every #include counts, also inside #ifdef.

A program of several files is one file for the list: the files are the
rows of docs/CONTRACTS.md between parts:begin and parts:end (check-paths.py
holds that table to what a part may be), the list names the program's first
file, and one line covers every part. The parts are all in one layer.

ALLOW_MAX is the list's length and LAYER_FILES each layer's number of
files; both must match exactly, so one edit of layers.allow or layers.map
alone cannot add a violation or move a file.

X7_SRC: other frontend sources, as for the other suites.
"""
import fnmatch
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
SRC = os.environ.get("X7_SRC") or os.path.join(
    REPO, "br2-external/package/x7-frontend/src")
COMMON = os.path.join(REPO, "br2-external/common")
DOC = "docs/CONTRACTS.md"       # the programs of several files
LAYERS = ["common", "store", "draw", "widgets", "services", "pages",
          "shell"]
# The lines layers.allow has. Lower it when a line goes; never raise it to
# get a new include past the check.
ALLOW_MAX = 31
# The files layers.map places in each layer. A move changes which includes
# are legal, without any line of layers.allow: change these with a new, a
# removed or a moved file, and give a move its reason in layers.map.
LAYER_FILES = {"store": 7, "draw": 45, "widgets": 36, "services": 64, "pages": 71,
               "shell": 18}
# The files of draw and widgets that write the stored settings today. The
# others only read them. An entry that writes nothing any more goes.
STORE_WRITERS = {"handheld.c", "i18n.c", "theme.c"}
STORE_WRITES = re.compile(r"\b(sysconf_set|sysconf_set_int|sysconf_clear|"
                          r"bootfile_write|bootfile_remove|cfgwrite_file)\b")
COMMENT = re.compile(r'''("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')'''
                     r'''|/\*.*?\*/|//[^\n]*''', re.S)
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*(["<])([^">\n]+)[">]', re.M)

failed = 0


def fail(msg):
    global failed
    failed = 1
    print("FAIL: " + msg)


LITERAL = re.compile(r""""(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'""")
DIRECTIVE = re.compile(r'^[ \t]*#(?:[^\n]*\\\n)*[^\n]*', re.M)
ATTRIBUTE = re.compile(r'__attribute__\s*\(\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\)\)')
WORD = re.compile(r'[A-Za-z_]\w*')
# a declaration inside a function: a type, a name, "(" (a call has one word)
LOCAL_PROTOTYPE = re.compile(
    r'(?:(?:const|unsigned|signed|volatile|struct|union|enum)\s+)*'
    r'([A-Za-z_]\w*)(?:\s+(?:int|long|char|short|const))*[\s*]+'
    r'([A-Za-z_]\w*)\s*\(')
NOT_A_TYPE = {"return", "else", "case", "goto", "do", "sizeof", "static",
              "typedef"}


def block_end(text, at):
    """the index after the brace that closes the one at text[at]"""
    depth = 0
    for i in range(at, len(text)):
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        if not depth:
            return i + 1
    return len(text)


def top_level(text):
    """text (no comments, literals or directives) as its file-scope
    declarations, braces emptied, and its functions (head, body)"""
    declarations, functions, head, i = [], [], "", 0
    while i < len(text):
        c = text[i]
        if c == "{":
            end = block_end(text, i)
            h = ATTRIBUTE.sub(" ", head).rstrip()
            if h.endswith(")") and "=" not in h:
                functions.append((h, text[i:end]))
                head = ""
            else:       # a struct, an enum or an initialiser: it goes on
                head += "{}"
            i = end
            continue
        if c == ";":
            declarations.append(ATTRIBUTE.sub(" ", head).strip())
            head = ""
        else:
            head += c
        i += 1
    return declarations, functions


def declarators(statement):
    """(name, is a function) for each thing a declaration declares"""
    parts, depth, part = [], 0, ""
    for c in statement:
        depth += {"(": 1, "[": 1, ")": -1, "]": -1}.get(c, 0)
        if c == "," and not depth:
            parts.append(part)
            part = ""
        else:
            part += c
    for n, part in enumerate(parts + [part]):
        part = re.sub(r'\[[^\]]*\]', "", part.split("=")[0])
        pointer = re.search(r'\(\s*\*\s*([A-Za-z_]\w*)', part)
        call = re.search(r'([A-Za-z_]\w*)\s*\(', part)
        if pointer:
            yield pointer.group(1), False
        elif call:
            # "NAME(x);" alone is a macro's use, not a prototype
            if n or part[:call.start()].strip():
                yield call.group(1), True
        else:
            words = WORD.findall(part)
            if words and (n or len(words) > 1):
                yield words[-1], False


def names_of(text):
    """(the names a .c file defines, the ones of them others can see, the
    ones it declares by prototype or extern)"""
    text = DIRECTIVE.sub("", LITERAL.sub('""', text))
    declarations, functions = top_level(text)
    own, public, declared = set(), set(), set()
    for head, body in functions:
        m = re.search(r'([A-Za-z_]\w*)\s*\(', head)
        if not m:
            continue
        own.add(m.group(1))
        if "static" not in head.split():
            public.add(m.group(1))
        for piece in re.split(r'[;{}]', body):
            piece = ATTRIBUTE.sub(" ", piece).strip()
            local = LOCAL_PROTOTYPE.match(piece)
            if piece.split()[:1] == ["extern"]:
                declared.update(n for n, _ in declarators(piece))
            elif local and local.group(1) not in NOT_A_TYPE:
                declared.add(local.group(2))
    for s in declarations:
        words = WORD.findall(s)
        if (not words or words[0] in ("typedef", "_Static_assert") or
                re.fullmatch(r'(struct|union|enum)\s+\w+', s)):
            continue
        for name, is_function in declarators(s):
            if "extern" in words or (is_function and "static" not in words):
                declared.add(name)
            else:
                own.add(name)
                if "static" not in words:
                    public.add(name)
    return own, public, declared


def program_parts(files):
    """{a frontend file: the first file of its program}, for the programs
    the table says are several files"""
    with open(os.path.join(REPO, DOC), encoding="utf-8") as f:
        block = re.search(r"^<!-- parts:begin -->$(.*?)^<!-- parts:end -->$",
                          f.read(), re.S | re.M)
    if not block:
        fail("%s: no parts:begin ... parts:end block" % DOC)
        return {}
    of = {}
    rows = [x.strip() for x in block.group(1).split("\n")]
    # (the first two are the titles and the line under them)
    for row in [x for x in rows if x.startswith("|")][2:]:
        cells = [re.sub(r"\([^()]*\)|`", "", c).strip()
                 for c in row.strip("|").split("|")]
        if len(cells) != 2:
            fail("%s: not two cells: %s" % (DOC, row))
        elif cells[0] in files:     # a program of the frontend's
            for pattern in cells[1].split(","):
                for name in files:
                    if fnmatch.fnmatchcase(name, pattern.strip()):
                        of[name] = cells[0]
    return of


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

parts = program_parts(files)


def program(name):
    """what layers.allow calls a file"""
    return parts.get(name, name)


for name, first in sorted(parts.items()):
    a, b = layer_of.get(name), layer_of.get(first)
    if a and b and a != b:
        fail("%s is in %s and %s, the first file of its program, in %s: the "
             "parts of a program are in one layer" % (name, a, first, b))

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


# (a line of the list: the files whose text makes it)
found = {}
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
            found.setdefault((program(name), "->", inc), []).append(name)

# prototypes and externs by hand, of what another .c file defines
names = {n: names_of(source(n)) for n in sorted(paths) if n.endswith(".c")}
defined_in = {}
for n, (_, public, _) in names.items():
    for symbol in public:
        defined_in.setdefault(symbol, []).append(n)
for n, (own, _, declared) in names.items():
    # what another part of the same program defines is this program's own
    for other in names:
        if program(other) == program(n):
            declared = declared - names[other][1]
    for symbol in declared - own:
        if symbol in defined_in:    # not the C library's (environ)
            found.setdefault((program(n), "declares", symbol), []).append(n)

# the drawing layers read the stored settings, and do not write them
writers = set()
for name in sorted(paths):
    if layer_of.get(name) not in ("draw", "widgets"):
        continue
    calls = sorted(set(STORE_WRITES.findall(LITERAL.sub('""', source(name)))))
    if not calls:
        continue
    writers.add(program(name))
    if program(name) not in STORE_WRITERS:
        fail("%s (%s) writes the stored settings (%s): drawing code reads "
             "them; do the writing in a page or a service" %
             (name, layer_of[name], ", ".join(calls)))
for name in sorted(STORE_WRITERS - writers):
    fail("STORE_WRITERS names %s, which writes no stored setting from draw "
         "or widgets: take it out of check-layers.py" % name)

allowed = set()
for line in lines("layers.allow"):
    m = re.fullmatch(r"(\S+)\s+(->|declares)\s+(\S+)", line)
    if not m:
        fail("layers.allow: cannot read '%s'" % line)
    elif m.groups() in allowed:
        fail("layers.allow: %s %s %s is listed twice" % m.groups())
    else:
        allowed.add(m.groups())

for key in sorted(set(found) - allowed):
    a, how, b = key
    for name in found[key]:
        if how == "->":
            fail('%s (%s) includes "%s" (%s): a lower layer never includes a '
                 "higher one" % (name, layer_of[name], b, layer_of[b]))
        else:
            fail("%s declares %s by hand (defined in %s): include a header of "
                 "its layer or a lower one" %
                 (name, b, ", ".join(defined_in[b])))
for a, how, b in sorted(allowed - set(found)):
    if program(a) != a:
        fail("layers.allow names %s, a part of %s: one line, \"%s %s %s\", "
             "covers every part" % (a, program(a), program(a), how, b))
    else:
        fail("layers.allow lists %s %s %s, which is no violation any more: "
             "remove it from the list" % (a, how, b))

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
    print("ok: no new upward include or hand-written declaration (%d known "
          "ones in layers.allow)" % len(allowed))
sys.exit(failed)
