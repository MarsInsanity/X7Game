#!/usr/bin/env python3
"""check-paths.py - the contract list test: docs/CONTRACTS.md against the code.

Every name under /run, /boot/x7game and /share/system (and /tmp/x7*) that our
C and shell use must be a row of the table in docs/CONTRACTS.md, with every
file that names it as a writer or a reader. A row with more than one writer
must be in the exceptions table there, with a reason; that table may only
shrink (EXCEPTIONS_MAX below).

    check-paths.py [--repo DIR]           check
    check-paths.py [--repo DIR] --list    what the code names, by path
    check-paths.py [--repo DIR] --counts  the numbers of the table

What is read (SOURCES below): the overlay's text files, our packages' src/,
the tools whose commands run on the console, and the lines our patches add to
RetroArch, PCSX4All and the kernel. A package's patches count as one program
("pcsx4all patches"): the numbers of the patches change, the program does not.
Comments do not count.

What it follows: shell variables (X=/run/x; "$X.tmp"), C string macros (also
of the headers next to the file), path_of()/snprintf() into a buffer of the
same function. What it cannot see: a name put together from a folder another
function found (x7-position.c's path_file()), a structure's fields
(x7-remoted.c's P.charge). A file that names only the folder may be listed in
the rows below it, and must be when it writes there: that part is by hand.

A writer is a file that makes, changes, renames or removes the path. A file
listed only as a reader is also failed when a write by it is plain to see:
"> path", rm, mv, open(O_CREAT), fopen("w"), unlink(), bootfile_write() ...
"""
import ast
import fnmatch
import os
import re
import sys

DOC = "docs/CONTRACTS.md"
# The exceptions the table has now. Only ever lower it: a row that has got
# one writer leaves the exceptions table, and this number goes down with it.
EXCEPTIONS_MAX = 32

OVERLAY = "br2-external/board/r36sx/overlay"
PACKAGE = "br2-external/package"
# (the files of the console; how to read them)
SOURCES = [
    (OVERLAY, "**", "shell"),
    (PACKAGE + "/x7-*/src", "*.c", "c"),
    (PACKAGE + "/x7-*/src", "*.h", "c"),
    (PACKAGE + "/x7-*/src", "*", "script"),
    ("tools/emu-perf/device", "*", "shell"),
    # these run on the PC, but the commands in their strings on the console
    ("tools/emu-perf", "*.py", "python"),
    ("tools/perf", "*.py", "python"),
    ("tools/remote", "*.py", "python"),
]
PATCHES = [
    (PACKAGE + "/retroarch", "retroarch patches"),
    (PACKAGE + "/pcsx4all", "pcsx4all patches"),
    ("br2-external/board/r36sx/patches/linux", "kernel patches"),
]

NAME = r"[A-Za-z0-9_.*?+@-]"
PATH_RE = re.compile(
    r"(?<![A-Za-z0-9_.*}/-])(?:/run|/boot/x7game|/share/system|/tmp(?=/x7))"
    r"(?:/" + NAME + r"+)*/?(?![A-Za-z0-9_])")
# a writer's temporary name (and the one a request is taken under) is the
# file itself; "*.x7new" (what an update clears away) is not
TEMP_RE = re.compile(r"(?<=[^*/])\.(?:tmp|x7new|new|taken)(?:\.\*)?$")


def norm(path):
    """One spelling for a path: no temporary suffix, no trailing dot or /."""
    path = re.sub(r"<[^<>]*>", "*", path)
    path = re.sub(r"\*+", "*", path).rstrip("/")
    path = TEMP_RE.sub("", path.rstrip("."))
    # any file of a folder: the folder
    return re.sub(r"(?:/\*)+$", "", path)


def paths_in(text):
    return [norm(m.group(0)) for m in PATH_RE.finditer(text)]


class Seen:
    """What the code names: {path: {file: {"lines": set, "writes": set}}}."""

    def __init__(self):
        self.by_path = {}
        self.where = {}		# short name -> path in the repo

    def add(self, path, name, line, write=False):
        e = self.by_path.setdefault(path, {}).setdefault(
            name, {"lines": set(), "writes": set()})
        e["lines"].add(line)
        if write:
            e["writes"].add(line)


# ----------------------------------------------------------------- shell
ASSIGN_RE = re.compile(
    r"(?:^|[\s;(&|{])(?:local\s+|export\s+|readonly\s+)?"
    r"([A-Za-z_][A-Za-z0-9_]*)=(\"[^\"]*\"|'[^']*'|[^\s;|&()]*)")
VAR_RE = re.compile(
    r"\$(?:([A-Za-z_][A-Za-z0-9_]*|[0-9#?!$@*])|"
    r"\{([A-Za-z_][A-Za-z0-9_]*|[0-9])(?::?-([^}]*)|[#%][^}]*)?\})")
REDIR_RE = re.compile(r"(?<![<&=-])>{1,2}\|?\s*[\"']?([^\s\"';|&()]+)")
ALL_ARGS = {"rm", "rmdir", "touch", "mkdir", "mkfifo", "truncate", "tee", "mv"}
LAST_ARG = {"cp", "ln", "install"}
FIRST_ARG = {"x7_lock_take", "x7_lock_drop"}	# x7-lock.sh: the lock's folder
FOR_RE = re.compile(r"\bfor\s+([A-Za-z_][A-Za-z0-9_]*)\s+in\s+([^;]*)")


def strip_shell_comment(line):
    """The line without its comment (a # that starts a word, not quoted)."""
    quote = None
    i = 0
    while i < len(line):
        c = line[i]
        if c == "\\" and quote != "'":
            i += 2
            continue
        if quote:
            if c == quote:
                quote = None
        elif c in "\"'":
            quote = c
        elif c == "#" and (i == 0 or line[i - 1] in " \t;(") :
            return line[:i]
        i += 1
    return line


def shell_lines(text):
    """(line number, text) with comments gone and "\\" lines joined."""
    out, held, start = [], "", 0
    for n, line in enumerate(text.split("\n"), 1):
        line = line.rstrip("\r")
        if not held:
            start = n
        if re.match(r"\s*#", line):
            line = ""
        else:
            line = strip_shell_comment(line)
        if line.endswith("\\"):
            held += line[:-1] + " "
            continue
        out.append((start, held + line))
        held = ""
    if held:
        out.append((start, held))
    return out


def scan_shell(text, name, seen):
    lines = shell_lines(text)
    # "for f in a b": each line that uses $f, once for each word
    out, loops = [], {}
    for n, line in lines:
        m = FOR_RE.search(line)
        if m:
            loops[m.group(1)] = m.group(2).split()
        for m in ASSIGN_RE.finditer(line):
            loops.pop(m.group(1), None)
        more = [line]
        for var, words in loops.items():
            use = re.compile(r"\$(?:%s\b|\{%s\})" % (var, var))
            if use.search(line) and len(words) <= 16:
                more = [use.sub(lambda _: w.strip("\"'"), x)
                        for x in more for w in words]
        out += [(n, x) for x in more]
    lines = out
    assigns = {}		# variable -> [(line, raw value, indentation)]
    for n, line in lines:
        for m in ASSIGN_RE.finditer(line):
            val = m.group(2)
            if val[:1] in "\"'":
                val = val[1:-1]
            assigns.setdefault(m.group(1), []).append(
                (n, val, len(line) - len(line.lstrip())))

    def value(var, n, depth, other):
        """The assignment before line n, else the first one after it. other:
        the one before that, when the two are the arms of an "if" (SYS is
        /share/system, or /tmp/x7-system without a card)."""
        got = assigns.get(var)
        if not got or depth > 8:
            return None
        i = max([i for i, a in enumerate(got) if a[0] <= n] or [0])
        if other and i and got[i][2] and got[i - 1][2] == got[i][2] and \
                got[i][0] - got[i - 1][0] <= 6:
            i -= 1
        at, val, _ = got[i]
        got = expand(val, at - 1 if var in val else at, depth + 1, other)
        # (empty first, set for real later: not known here)
        return got if got or not any(a[1] for a in assigns[var]
                                     if var not in a[1]) else None

    def expand(s, n, depth=0, other=False):
        def sub(m):
            var = m.group(1) or m.group(2)
            v = value(var, n, depth, other) if var[0].isalpha() or \
                var[0] == "_" else None
            if v is None:
                v = m.group(3)
                if v is not None:
                    v = expand(v, n, depth + 1, other) if depth < 8 else v
            return "*" if v is None else v
        return VAR_RE.sub(sub, s)

    both = [(n, expand(line, n), expand(line, n, 0, True))
            for n, line in lines]
    for n, full in [(n, a) for n, a, _ in both] + \
            [(n, b) for n, a, b in both if a != b]:
        plain = full.replace('"', "").replace("'", "")
        # a folder kept in a variable (RUN=/run) is what the uses of the
        # variable say; the bare folder is no name of its own there
        bare = {norm(m.group(2).strip("\"'")) for m in
                ASSIGN_RE.finditer(full)}
        found = paths_in(plain)
        for p in found:
            if p in ROOTS and p in bare:
                continue
            seen.add(p, name, n)
        if not found:
            continue
        for m in REDIR_RE.finditer(full):
            for p in paths_in(m.group(1)):
                seen.add(p, name, n, True)
        for cmd in re.split(r"[;|&(){}`]|\b(?:then|else|do|if|while|until|!)\s",
                            REDIR_RE.sub(" ", full)):
            words = cmd.replace('"', "").replace("'", "").split()
            while words and re.match(r"[A-Za-z_][A-Za-z0-9_]*=", words[0]):
                words.pop(0)
            if not words:
                continue
            args = [w for w in words[1:] if not w.startswith("-")]
            if words[0] in LAST_ARG:
                args = args[-1:]
            elif words[0] in FIRST_ARG:
                args = args[:1]
            elif words[0] not in ALL_ARGS:
                continue
            for w in args:
                for p in paths_in(w):
                    seen.add(p, name, n, True)


# --------------------------------------------------------------------- C
C_TOKEN = re.compile(
    r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'|"
    r"[A-Za-z_][A-Za-z0-9_]*|\n|[^\sA-Za-z_]", re.S)
DEFINE_RE = re.compile(
    r"^[ \t]*#[ \t]*define[ \t]+([A-Za-z_][A-Za-z0-9_]*)(?![(A-Za-z0-9_])"
    r"((?:[^\n\\]|\\.|\\\n)*)", re.M | re.S)
# the functions that change the path of an argument (which one)
WRITES = {"unlink": 0, "remove": 0, "rmdir": 0, "mkdir": 0, "mkfifo": 0,
          "truncate": 0, "creat": 0, "symlink": 1, "bootfile_write": 0,
          "write_atomic": 0, "battlog_write": 0}
INTO = {"path_of", "snprintf", "strcpy"}	# (buffer, ..., the path)


def c_tokens(text):
    """[(line, kind, text)]: "s" a string, "i" a name, "p" the rest."""
    out, line = [], 1
    for m in C_TOKEN.finditer(text.replace("\\\r\n", "\\\n")):
        t = m.group(0)
        if t[0] == '"':
            out.append((line, "s", t[1:-1]))
        elif t[0].isalpha() or t[0] == "_":
            out.append((line, "i", t))
        elif t != "\n" and not t.startswith(("/*", "//")):
            out.append((line, "p", t))
        line += t.count("\n")
    return out


def c_text(text):
    """The text without its comments, without the lines only the test builds
    have (X7_HEADLESS) and without the other # lines but #define; as many
    lines as before."""
    text = C_TOKEN.sub(
        lambda m: " " + "\n" * m.group(0).count("\n")
        if m.group(0).startswith(("/*", "//")) else m.group(0),
        text.replace("\r\n", "\n"))
    out, stack, cont = [], [], False
    for line in text.split("\n"):
        was, cont = cont, line.endswith("\\")
        m = re.match(r"\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", line)
        if m:
            what, cond = m.groups()
            if what in ("ifdef", "ifndef", "if"):
                test = re.search(r"\bX7_HEADLESS\b", cond) and \
                    "||" not in cond
                no = what == "ifndef" or re.search(
                    r"!\s*(?:defined\s*\(?\s*)?X7_HEADLESS", cond)
                stack.append((bool(test), not no))
            elif what in ("else", "elif") and stack:
                stack[-1] = (stack[-1][0], not stack[-1][1])
            elif stack:
                stack.pop()
            out.append("")
        elif any(test and arm for test, arm in stack):
            out.append("")
        elif re.match(r"\s*#\s*(?!define\b)[a-z]", line) and not was:
            out.append("")
        else:
            out.append(line)
    return "\n".join(out)


def c_macros(text):
    """{name: (line, tokens)} of the macros that are only strings and names."""
    out = {}
    for m in DEFINE_RE.finditer(text):
        toks = c_tokens(m.group(2).replace("\\\n", " "))
        toks = [t for t in toks if t[2] not in ("(", ")") or t[1] == "s"]
        if toks and all(k in "si" for _, k, _ in toks):
            out.setdefault(m.group(1), (text.count("\n", 0, m.start()) + 1,
                                        [(k, t) for _, k, t in toks]))
    return out


def scan_c(text, name, seen, header_macros):
    text = c_text(text)
    own = c_macros(text)
    macros = dict(header_macros)
    macros.update(own)

    def macro(m, depth=0):
        """The string a macro is, None when it is something else."""
        if m not in macros or depth > 8:
            return None
        out = ""
        for k, t in macros[m][1]:
            v = t if k == "s" else macro(t, depth + 1)
            if v is None:
                return None
            out += v
        return out

    used = set()
    # the #define lines go: what counts is who uses the macro
    body = DEFINE_RE.sub(lambda m: "\n" * m.group(0).count("\n"), text)
    toks = c_tokens(body)
    # strings and string macros side by side are one string
    items = []			# (line, kind, text), kind also "S"
    for line, k, t in toks:
        v = t if k == "s" else macro(t) if k == "i" else None
        if v is None:
            items.append((line, k, t))
            continue
        if k == "i":
            used.add(t)
        if items and items[-1][1] == "S":
            items[-1] = (items[-1][0], "S", items[-1][2] + v)
        else:
            items.append((line, "S", v))

    def clean(s):
        s = re.sub(r"%[-+ 0#]*[0-9*]*(?:\.[0-9*]+)?(?:hh|h|ll|l|z|j)?"
                   r"[diuxXscp]", "*", s)
        # "system/positions": under /share, which the caller puts before it
        return re.sub(r"^system/", "/share/system/", s)

    def call_args(i):
        """The arguments of the call whose "(" is items[i]."""
        depth, args, cur = 0, [], []
        for j in range(i, min(i + 400, len(items))):
            t = items[j]
            if t[1] == "p" and t[2] in "([{":
                depth += 1
                if depth == 1:
                    continue
            elif t[1] == "p" and t[2] in ")]}":
                depth -= 1
                if depth == 0:
                    args.append(cur)
                    return args
            if depth == 1 and t[1] == "p" and t[2] == ",":
                args.append(cur)
                cur = []
            else:
                cur.append(t)
        return args

    buffers = {}		# a buffer of this function -> the path in it

    def arg_path(arg):
        if len(arg) == 1 and arg[0][1] == "S":
            return clean(arg[0][2])
        if arg and arg[0][1] == "i":
            if len(arg) == 1:
                return buffers.get(arg[0][2])
            # path_env("X7P_EMU_CMD", EMU_CMD): the last string of it
            last = [t for t in arg if t[1] == "S"]
            if last and arg[1][2] == "(":
                return clean(last[-1][2])
        return None

    depth = 0
    for i, (line, k, t) in enumerate(items):
        if k == "S":
            for p in paths_in(clean(t)):
                seen.add(p, name, line)
            # "x7-emu.info": a name for openat() in a folder held open
            if re.fullmatch(r"x7-[a-z0-9-]+\.[a-z0-9.]+", t):
                seen.add("?/" + norm(t), name, line)
            continue
        if k == "p":
            depth += (t == "{") - (t == "}")
            if t == "}" and depth <= 0:
                depth = 0
                buffers = {}
            continue
        if i + 1 >= len(items) or items[i + 1][2] != "(" or \
                items[i + 1][1] != "p":
            continue
        args = call_args(i + 1)
        if t in INTO and len(args) >= 2 and args[0] and \
                args[0][-1][1] == "i":
            buf = args[0][-1][2]
            if t != "snprintf":
                got = arg_path(args[-1])
            elif len(args) > 2:
                got = arg_path(args[2])
                vals = [arg_path(a) for a in args[3:]]
                if got and args[2][0][1] == "S":
                    for v in vals:
                        got = got.replace("*", v or "\0", 1)
                    got = got.replace("\0", "*")
                    if got.startswith(ROOTS):
                        for p in paths_in(got):
                            seen.add(p, name, line)
            else:
                got = None
            buffers[buf] = got
            continue
        write = []
        if t in WRITES and len(args) > WRITES[t]:
            write = [args[WRITES[t]]]
        elif t == "rename":
            write = args[:2]
        elif t in ("open", "openat"):
            if any(x[2] in ("O_WRONLY", "O_RDWR", "O_CREAT", "O_TRUNC",
                            "O_APPEND") for a in args for x in a):
                write = args[:2]
        elif t == "fopen" and len(args) == 2:
            mode = args[1][0][2] if args[1] else ""
            if mode[:1] in "wa" or "+" in mode:
                write = args[:1]
        for a in write:
            for p in paths_in(arg_path(a) or ""):
                seen.add(p, name, line, True)

    # a macro nothing uses still names the path (not in a header: there the
    # files that use it do)
    if name.endswith(".c"):
        for m, (line, _) in own.items():
            if m not in used and not re.search(r"\b%s\b" % m,
                                               DEFINE_RE.sub("", text)):
                chained = any(("i", m) in macros[o][1] for o in macros)
                v = macro(m)
                if v and not chained:
                    for p in paths_in(clean(v)):
                        seen.add(p, name, line)


# --------------------------------------------------- python and patches
def scan_python(text, name, seen):
    tree = ast.parse(text)
    docs = set()
    for node in ast.walk(tree):
        body = getattr(node, "body", None)
        if isinstance(body, list):
            docs.update(id(b.value) for b in body if isinstance(b, ast.Expr))
    for node in ast.walk(tree):
        if isinstance(node, ast.Constant) and isinstance(node.value, str) \
                and id(node) not in docs:
            tmp = Seen()
            scan_shell(node.value, name, tmp)
            for p, files in tmp.by_path.items():
                for e in files.values():
                    seen.add(p, name, node.lineno, bool(e["writes"]))


def scan_patches(repo, folder, name, seen):
    """The added lines of a package's patches, less the ones a later patch
    takes away again, read as one C file for each file they change."""
    files = {}
    for patch in sorted(os.listdir(os.path.join(repo, folder))):
        if not patch.endswith(".patch"):
            continue
        cur = None
        for line in read(os.path.join(repo, folder, patch)).split("\n"):
            if line.startswith("+++ "):
                cur = files.setdefault(line[4:].split("\t")[0], [])
            elif cur is None or line.startswith("--- "):
                continue
            elif line.startswith("+"):
                cur.append(line[1:])
            elif line.startswith("-"):
                if line[1:] in cur:
                    cur.remove(line[1:])
    for f, lines in files.items():
        text = "\n".join(lines)
        if f.endswith((".c", ".h")):
            tmp = Seen()
            scan_c(text, "x.c", tmp, {})
            for p, got in tmp.by_path.items():
                for e in got.values():
                    # (the line numbers are of no file: 0)
                    seen.add(p, name, 0, bool(e["writes"]))


BOX = "x7-sandbox.c"	# the one program that makes boxes
ROOTS = ("/run", "/boot/x7game", "/share/system", "/tmp")


def read(path):
    with open(path, "rb") as f:
        return f.read().decode("utf-8", "replace")


def is_text(path):
    with open(path, "rb") as f:
        return b"\0" not in f.read(8192)


def walk(repo, folder, pattern):
    """The files of a SOURCES line, sorted, paths from the repo's top."""
    top = folder.split("*")[0].rsplit("/", 1)[0] if "*" in folder else folder
    out = []
    for d, _, files in os.walk(os.path.join(repo, top)):
        rel = os.path.relpath(d, repo).replace(os.sep, "/")
        inside = (rel == folder or rel.startswith(folder + "/")) \
            if "*" not in folder else fnmatch.fnmatch(rel, folder)
        if not inside or (pattern != "**" and "*" not in folder and
                          rel != folder):
            continue
        out += [rel + "/" + f for f in files
                if pattern == "**" or fnmatch.fnmatch(f, pattern)]
    return sorted(out)


def scan(repo):
    seen, done, errors = Seen(), set(), []
    for folder, pattern, kind in SOURCES:
        files = walk(repo, folder, pattern)
        macros = {}
        if kind == "c":
            for f in files:
                d = os.path.dirname(f)
                if d not in macros:
                    macros[d] = {}
                    for h in sorted(os.listdir(os.path.join(repo, d))):
                        if h.endswith(".h"):
                            macros[d].update(c_macros(c_text(
                                read(os.path.join(repo, d, h)))))
        for f in files:
            if f in done or f.endswith((".md", ".txt", ".png", ".o", ".d")):
                continue
            base = os.path.basename(f)
            if kind == "script" and ("." in base and not base.endswith(".sh")
                                     or base == "Makefile"):
                continue
            if not is_text(os.path.join(repo, f)):
                continue
            done.add(f)
            before = len(seen.by_path), sum(map(len, seen.by_path.values()))
            text = read(os.path.join(repo, f))
            if kind == "c":
                scan_c(text, base, seen, macros[os.path.dirname(f)])
            elif kind == "python":
                scan_python(text, base, seen)
            else:
                scan_shell(text, base, seen)
            if before != (len(seen.by_path),
                          sum(map(len, seen.by_path.values()))):
                if seen.where.setdefault(base, f) != f:
                    errors.append(
                        "%s and %s have the same name, and the table goes by "
                        "file names: rename one" % (seen.where[base], f))
    for folder, name in PATCHES:
        scan_patches(repo, folder, name, seen)
        seen.where[name] = folder
    if not seen.by_path:
        errors.append("no paths found under %s: is --repo right?" % repo)
    return seen, errors


# -------------------------------------------------------------- the table
def cells(line):
    return [c.strip().replace("`", "").replace("\\|", "|")
            for c in re.split(r"(?<!\\)\|", line.strip())[1:-1]]


def box_copies(cell):
    """The readers of a cell that write a copy of the file in an app's box,
    where /run is another folder: "x7-sandbox.c (box copy)"."""
    return [n.strip() for n in
            re.findall(r"([^,()]+)\(box copy[^()]*\)", cell)]


def names(cell):
    """The files of a Writers or Readers cell; what is in () is for people."""
    cell = re.sub(r"\([^()]*\)", "", cell)
    return [n.strip() for n in cell.split(",") if n.strip() not in ("", "-")]


def block(text, which, columns):
    """The table rows between <!-- which:begin --> and <!-- which:end -->."""
    rows, errors, inside, found = [], [], False, False
    for n, line in enumerate(text.split("\n"), 1):
        line = line.strip()
        if line == "<!-- %s:begin -->" % which:
            inside = found = True
        elif line == "<!-- %s:end -->" % which:
            inside = False
        elif inside and line.startswith("|"):
            c = cells(line)
            if set("".join(c)) <= set("-: ") or c[0] == "Path":
                continue
            if len(c) != columns or not all(c):
                errors.append("%s:%d: %d cells, not %d filled ones (an empty "
                              "one is \"-\"): %s" % (DOC, n, len(c), columns,
                                                    c[0] if c else ""))
                continue
            rows.append((n, c))
    if not found or inside:
        errors.append("%s: no \"%s:begin\" ... \"%s:end\" block"
                      % (DOC, which, which))
    return rows, errors


class Row:
    def __init__(self, line, c):
        self.line, self.shown = line, c[0]
        self.tree = c[0].endswith("/")
        self.path = norm(c[0])
        self.owner = c[1]
        self.writers, self.readers = names(c[2]), names(c[3])
        self.files = self.writers + self.readers
        self.copies = box_copies(c[3])
        self.soon = c[4].startswith("soon:")


def covers(row, path):
    return path == row.path or \
        (row.tree and path.startswith(row.path + "/")) or \
        ("*" in row.path and row.writers and
         fnmatch.fnmatch(path, row.path))


def main(argv):
    repo = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
    if "--repo" in argv:
        repo = argv[argv.index("--repo") + 1]
    repo = os.path.normpath(repo)
    seen, errors = scan(repo)
    if "--list" in argv:
        for p in sorted(seen.by_path):
            print(p.replace("?/", "(a folder held open)/"))
            for f, e in sorted(seen.by_path[p].items()):
                print("    %-20s %s%s" % (
                    f, ",".join(map(str, sorted(e["lines"]))),
                    "  WRITES " + ",".join(map(str, sorted(e["writes"])))
                    if e["writes"] else ""))
        return 0

    text = read(os.path.join(repo, DOC))
    # the names without a folder: the ones of a row in /run
    in_run = {}
    for p in [p for p in seen.by_path if p.startswith("?/")]:
        in_run[p] = seen.by_path.pop(p)
    raw, e = block(text, "paths", 6)
    errors += e
    exc, e = block(text, "exceptions", 3)
    errors += e
    rows = [Row(n, c) for n, c in raw]
    by_path = {}
    for r in rows:
        if r.path in by_path:
            errors.append("%s:%d: %s is there twice (line %d)"
                          % (DOC, r.line, r.shown, by_path[r.path].line))
        by_path[r.path] = r

    for p, files in in_run.items():
        if "/run/" + p[2:] in by_path:
            for f, u in files.items():
                for n in u["lines"]:
                    seen.add("/run/" + p[2:], f, n)

    def row_of(path):
        got = [r for r in rows if covers(r, path)]
        return max(got, key=lambda r: (r.path == path, len(r.path))) \
            if got else None

    def at(name, lines):
        w = seen.where.get(name, name)
        n = min(lines)
        return "%s:%d" % (w, n) if n else w

    # (a) every path is a row, every file that names it is in the row
    for p in sorted(seen.by_path):
        files = seen.by_path[p]
        row = row_of(p)
        # "rm -f /run/x7-emu.*" removes every one of them
        hit = [r for r in rows if "*" in p and r is not row and
               fnmatch.fnmatch(r.path, p)]
        for r in hit:
            for f, u in sorted(files.items()):
                if u["writes"] and f not in r.writers:
                    errors.append(
                        "%s changes %s, so also %s, but %s:%d does not "
                        "have %s among its writers."
                        % (at(f, u["writes"]), p, r.path, DOC, r.line, f))
        if hit and row is None and all(u["writes"] for u in files.values()):
            continue
        if row is None:
            for f, u in sorted(files.items()):
                errors.append(
                    "%s names %s, which is not in %s. Add a row for it between "
                    "\"paths:begin\" and \"paths:end\": its owner, %s as a %s, "
                    "every other writer and reader, the format, and what a "
                    "reader does when it is missing or broken."
                    % (at(f, u["lines"]), p, DOC, f,
                       "writer" if u["writes"] else "writer or a reader"))
            continue
        for f, u in sorted(files.items()):
            if u["writes"] and f in row.copies and f == BOX:
                continue
            if u["writes"] and f not in row.writers:
                errors.append(
                    "%s writes (or removes) %s, but %s:%d does not have %s "
                    "among its writers%s. Its owner is %s: let that program do "
                    "it, or, when it really must be this one, add %s to the "
                    "Writers cell%s."
                    % (at(f, u["writes"]), p, DOC, row.line, f,
                       " (only among its readers)" if f in row.readers else "",
                       row.owner, f,
                       "" if not row.writers else
                       " and the path, with the reason, to the exceptions "
                       "(a second writer)"))
            elif f not in row.files:
                errors.append(
                    "%s names %s, but %s:%d does not list %s. Add it to the "
                    "Readers cell, or to the Writers when it makes, changes or "
                    "removes the file (then it is a second writer: see the "
                    "exceptions)."
                    % (at(f, u["lines"]), p, DOC, row.line, f))

    # the table says nothing the code does not: a listed file names the
    # path, a pattern of it, or a folder it is in
    def named(f, r):
        for p, files in seen.by_path.items():
            if f in files and (covers(r, p) or r.path.startswith(p + "/")
                               and p not in ROOTS
                               or "*" in p and fnmatch.fnmatch(r.path, p)):
                return True
        return False

    for r in rows:
        if r.soon:
            # agreed, but not in the code yet: no reason to fail
            left = [f for f in r.files if not named(f, r)]
            print("note: %s:%d: %s is marked \"soon:\", %s" % (
                DOC, r.line, r.shown, "and %s does not name it yet" %
                ", ".join(left) if left else "but it is there: take the "
                "mark away"))
        for f in r.files:
            if not r.soon and not named(f, r):
                errors.append(
                    "%s:%d: %s is listed for %s, but does not name it (any "
                    "more). Take it out%s."
                    % (DOC, r.line, f, r.shown,
                       "" if len(r.files) > 1 else ", and the row with it"))
        twice = {f for f in r.files if r.files.count(f) > 1}
        for f in sorted(twice):
            errors.append("%s:%d: %s is listed twice for %s (a writer that "
                          "also reads is a writer)" % (DOC, r.line, f, r.shown))
        if r.owner not in r.writers and \
                not re.match(r"unclear\b|outside\b", r.owner):
            errors.append(
                "%s:%d: the owner of %s is \"%s\", which is not one of its "
                "writers: name the one that is, or \"unclear: ...\" with the "
                "candidates, or \"outside: ...\" for a file no program here "
                "writes" % (DOC, r.line, r.shown, r.owner))

    # (b) one writer, or an exception with a reason; the exceptions shrink
    excepted = {}
    for n, c in exc:
        p = norm(c[0])
        if p in excepted:
            errors.append("%s:%d: the exception %s is there twice"
                          % (DOC, n, c[0]))
        excepted[p] = n
        r = by_path.get(p)
        if r is None:
            errors.append("%s:%d: the exception %s has no row any more: take "
                          "it out and lower EXCEPTIONS_MAX in "
                          "tests/arch/check-paths.py" % (DOC, n, c[0]))
        elif len(r.writers) < 2:
            errors.append("%s:%d: %s has one writer now: take the exception "
                          "out and lower EXCEPTIONS_MAX in "
                          "tests/arch/check-paths.py" % (DOC, n, c[0]))
        if len(c[1]) < 15:
            errors.append("%s:%d: the exception %s needs a reason"
                          % (DOC, n, c[0]))
    for r in rows:
        if len(r.writers) > 1 and r.path not in excepted:
            errors.append(
                "%s:%d: %s has %d writers (%s). One program owns a path: let "
                "%s do the writing. The exceptions are the ones there were "
                "when this test came, and may only get fewer."
                % (DOC, r.line, r.shown, len(r.writers), ", ".join(r.writers),
                   r.owner))
    if len(exc) > EXCEPTIONS_MAX:
        errors.append("%d exceptions, %d allowed (EXCEPTIONS_MAX in "
                      "tests/arch/check-paths.py): the list may only shrink"
                      % (len(exc), EXCEPTIONS_MAX))
    elif len(exc) < EXCEPTIONS_MAX:
        errors.append("%d exceptions: lower EXCEPTIONS_MAX in "
                      "tests/arch/check-paths.py from %d to that, so that "
                      "none comes back" % (len(exc), EXCEPTIONS_MAX))

    if "--counts" in argv:
        print("%d paths, %d writers and %d readers listed (%d different "
              "files), %d exceptions, %d with an unclear owner" % (
                  len(rows), sum(len(r.writers) for r in rows),
                  sum(len(r.readers) for r in rows),
                  len({f for r in rows for f in r.files}), len(exc),
                  sum(r.owner.startswith("unclear") for r in rows)))
        return 0
    for e in errors:
        print("FAIL: " + e)
    if errors:
        print("check-paths: %d problem%s" % (len(errors),
                                             "s" if len(errors) > 1 else ""))
        return 1
    print("ok: %d paths, every file that names one is listed; %d have more "
          "than one writer, all of them named exceptions"
          % (len(rows), len(exc)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
