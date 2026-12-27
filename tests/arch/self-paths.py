#!/usr/bin/env python3
"""self-paths.py - check-paths.py's own test.

A small repository of a few files, which the check must pass, and then the
same with one mistake at a time: the check must fail, and say what is wrong.
A rule nobody has seen fail proves nothing. The lists in check-paths.py
(FROZEN and the others) are replaced by the small tree's own.

    self-paths.py            all of them
    self-paths.py NAME...    the ones whose name begins so, with what is said
"""
import contextlib
import importlib.util
import io
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OVL = "br2-external/board/r36sx/overlay/"
APP = "br2-external/package/x7-app/src/"
LIB = "br2-external/common/"
DOC = "docs/CONTRACTS.md"
PART = OVL + "usr/libexec/x7-one-more.sh"

TREE = {
    # a script, its two parts' worth of work in one, and a sourced library
    OVL + "usr/bin/x7-one": """#!/bin/sh
. /usr/libexec/x7-lib.sh
STATE=/run/x7-one.state
look() {
	cat "$1"
}
echo on > "$STATE"
rm -f /run/x7-both
look /run/x7-lib.state
lib_put
""",
    OVL + "usr/bin/x7-two": """#!/bin/sh
. /usr/libexec/x7-lib.sh
lib_put
test -e /run/x7-one.state
""",
    OVL + "usr/libexec/x7-lib.sh": """LIB_STATE=/run/x7-lib.state
lib_put() {
	echo 1 > "$LIB_STATE"
}
""",
    # a library of the C programs
    LIB + "x7rec.h": """#define REC_EXT ".rec"
int x7rec_path(char *dst, size_t n, const char *dir, const char *key,
	       const char *ext);
int x7rec_drop(const char *dir, const char *key);
""",
    LIB + "x7rec.c": """#include "x7rec.h"
int x7rec_path(char *dst, size_t n, const char *dir, const char *key,
	       const char *ext)
{
	return snprintf(dst, n, "%s/%s%s", dir, key, ext) >= (int)n;
}
int x7rec_drop(const char *dir, const char *key)
{
	char path[600];

	x7rec_path(path, sizeof(path), dir, key, REC_EXT);
	return unlink(path);
}
""",
    # one program of two files, another, and a page of the first
    APP + "Makefile": """APP_SOURCES = main.c page.c
all: app tool
app: $(APP_SOURCES)
	$(CC) -o $@ $(APP_SOURCES)
tool: tool.c tool-pic.c
	$(CC) -o $@ tool.c tool-pic.c
host: $(APP_SOURCES) tool.c
.PHONY: all host
""",
    APP + "page.h": """struct page {
	char cache[64];
};
void pic_path(char *dst, size_t n, const char *key);
""",
    APP + "main.c": """#include "page.h"
#include "x7rec.h"
#define DIR "/share/system/recs"
static int peek(const char *path)
{
	return open(path, O_RDONLY);
}
int main(void)
{
	char path[600];

	unlink("/run/x7-both");
	peek("/run/x7-one.state");
	pic_path(path, sizeof(path), "a");
	peek(path);
	return x7rec_drop(DIR, "a");
}
""",
    APP + "page.c": """#include "page.h"
void pic_path(char *dst, size_t n, const char *key)
{
	snprintf(dst, n, "/share/system/recs/%s.pic", key);
}
""",
    APP + "tool.c": """#include "x7rec.h"
int main(void)
{
	return x7rec_drop("/share/system/recs", "a");
}
""",
    APP + "tool-pic.c": """void pic_save(const char *dir, const char *key)
{
	char path[600];

	snprintf(path, sizeof(path), "%s/%s.pic", dir, key);
	fopen(path, "wb");
}
""",
    DOC: """
<!-- parts:begin -->
| Program | Its files |
|---|---|
| `tool.c` | tool.c, tool-*.c |
<!-- parts:end -->
<!-- libraries:begin -->
| Library | Used by |
|---|---|
| `x7-lib.sh` | x7-one, x7-two |
| `x7rec.c` | main.c, tool.c |
<!-- libraries:end -->
<!-- paths:begin -->
| Path | Owner | Writers | Readers | Format | If missing |
|---|---|---|---|---|---|
| `/run/x7-one.state` | x7-one | x7-one | x7-two, main.c | a | b |
| `/run/x7-both` | unclear: x7-one or main.c | x7-one, main.c | - | a | b |
| `/run/x7-lib.state` | x7-lib.sh | x7-lib.sh | x7-one | a | b |
| `/share/system/recs` | outside: a person | - | main.c, tool.c | a | b |
| `/share/system/recs/<key>.rec` | x7rec.c | x7rec.c | - | a | b |
| `/share/system/recs/<key>.pic` | tool.c | tool.c | main.c, page.c | a | b |
<!-- paths:end -->
<!-- exceptions:begin -->
| Path | Why | Until |
|---|---|---|
| `/run/x7-both` | Two of them, for the test | never |
<!-- exceptions:end -->
""",
}
# check-paths.py's lists, for the small tree
LISTS = {
    "FROZEN": {"/run/x7-both": "x7-one, main.c"},
    "UNCLEAR": {"/run/x7-both"},
    "OUTSIDE": {"/share/system/recs"},
    "SOON": set(),
    "LIBRARIES": {"x7-lib.sh": "x7-one, x7-two", "x7rec.c": "main.c, tool.c"},
    "ELSEWHERE": {},
    "FILLS": {"pic_path": (0, "/share/system/recs/<key>.pic")},
    "RETURNS": {},
    "INTO": {"snprintf": "format", "strcpy": 1, "x7rec_path": "file"},
    "WRITES": {"unlink": (0,), "rename": (0, 1), "openat": (1,)},
    "READS": {"main.c:peek", "x7rec_drop", "lstat"},
    "GIVES": {"strdup"},
    "SH_WRITES": {"rm": "all", "mv": "all"},
    "SH_READS": {"x7-one:look"},
}
CASES = []


def case(name, *want):
    """The change that follows must fail with this message, word for word a
    piece of it; no message: it must pass."""
    def keep(change):
        CASES.append((name, want, change))
        return change
    return keep


class Tree:
    """The small repository and the lists, to be changed."""

    def __init__(self):
        self.files = dict(TREE)
        self.fork = {}
        self.lists = {k: type(v)(v) for k, v in LISTS.items()}

    def add(self, name, text):
        self.files[name] = self.files.get(name, "") + text

    def sub(self, name, old, new):
        if old not in self.files[name]:
            raise SystemExit("self-paths: %r is not in %s" % (old, name))
        self.files[name] = self.files[name].replace(old, new)

    def row(self, text):
        self.sub(DOC, "| `/run/x7-one.state`", text + "\n| `/run/x7-one.state`")


def func(body, args="void"):
    return "\nvoid zz(%s)\n{\n\t%s\n}\n" % (args, body)


@case("clean")
def _(t):
    pass


# ----------------------------------------------- paths, writers, readers
@case("path: no row", "names /run/x7-new.state, which is not in")
def _(t):
    t.add(OVL + "usr/bin/x7-one", "echo 1 > /run/x7-new.state\n")


@case("reader: not in its row", "names /run/x7-lib.state, but",
      "does not list page.c")
def _(t):
    t.add(APP + "page.c", func('open("/run/x7-lib.state", O_RDONLY);'))


@case("writer: a second one", "page.c:9 writes (or removes) "
      "/run/x7-lib.state", "A second writer is not taken")
def _(t):
    t.add(APP + "page.c", func('unlink("/run/x7-lib.state");'))


@case("writer: a second one, written into the cell", "has 2 writers")
def _(t):
    t.add(OVL + "usr/bin/x7-two", "rm -f /run/x7-one.state\n")
    t.sub(DOC, "| x7-one | x7-two, main.c |", "| x7-one, x7-two | main.c |")


@case("writer: a third one of an exception",
      "x7-two is a new writer of /run/x7-both")
def _(t):
    t.add(OVL + "usr/bin/x7-two", "rm -f /run/x7-both\n")
    t.sub(DOC, "| x7-one, main.c | - |", "| x7-one, main.c, x7-two | - |")


@case("exception: a new one", "/run/x7-one.state is a new exception")
def _(t):
    t.add(OVL + "usr/bin/x7-two", "rm -f /run/x7-one.state\n")
    t.sub(DOC, "| x7-one | x7-two, main.c |", "| x7-one, x7-two | main.c |")
    t.add(DOC, "")
    t.sub(DOC, "<!-- exceptions:end -->", "| `/run/x7-one.state` | Because it "
          "is so | never |\n<!-- exceptions:end -->")


@case("exception: not needed any more", "has one writer now")
def _(t):
    t.sub(APP + "main.c", '	unlink("/run/x7-both");\n', "")
    t.sub(DOC, "| x7-one, main.c | - |", "| x7-one | - |")


@case("row: a file that does not name it any more",
      "x7-two is listed for /run/x7-one.state, but does not name it")
def _(t):
    t.sub(OVL + "usr/bin/x7-two", "test -e /run/x7-one.state\n", "")


@case("row: a new unclear one", 'is a new row with "unclear:"')
def _(t):
    t.sub(DOC, "| `/run/x7-one.state` | x7-one |",
          "| `/run/x7-one.state` | unclear: who |")


@case("row: a new outside one", 'is a new row with "outside:"')
def _(t):
    t.sub(DOC, "| `/run/x7-one.state` | x7-one |",
          "| `/run/x7-one.state` | outside: them |")


@case("row: a new soon one", 'is a new row with "soon:"')
def _(t):
    t.row("| `/run/x7-new.state` | x7-one | x7-one | - | soon: a | b |")


# --------------------------------------------- functions that get a path
@case("function: not classified", "zz_keep() is given /run/x7-one.state")
def _(t):
    t.add(APP + "main.c", func('zz_keep("/run/x7-one.state");'))


@case("function: said to read, and writes", "peek() writes the file its "
      "argument 0 names")
def _(t):
    t.sub(APP + "main.c", "	return open(path, O_RDONLY);",
          "	return unlink(path);")


@case("function: said to read, and hands it to one that writes",
      "peek() writes the file its argument 0 names")
def _(t):
    t.sub(APP + "main.c", "	return open(path, O_RDONLY);",
          "	return second(path);")
    t.add(APP + "main.c", "static int second(const char *p)\n{\n"
          "	return page_drop(p);\n}\n")
    t.add(APP + "page.c", "int page_drop(const char *p)\n{\n"
          "	return unlink(p);\n}\n")


@case("function: said to read, and writes a name it makes",
      "drop_part() writes a file whose name it makes of its arguments")
def _(t):
    t.add(LIB + "x7rec.c", """static int drop_part(const char *dir, const char *key, const char *ext)
{
	char path[600];

	x7rec_path(path, sizeof(path), dir, key, ext);
	return unlink(path);
}
""")
    t.lists["READS"].add("x7rec.c:drop_part")


@case("function: one that is gone", "READS in", "has main.c:gone")
def _(t):
    t.lists["READS"].add("main.c:gone")


@case("function: one that moved to another program", "READS in",
      "has main.c:peek")
def _(t):
    t.sub(APP + "main.c", "peek(", "look_at(")
    t.lists["READS"].add("main.c:look_at")
    t.add(APP + "page.c", "static int peek(const char *path)\n{\n"
          "	return open(path, O_RDONLY);\n}\n")


@case("function: one of no single file that is gone", "WRITES in",
      "has old_put")
def _(t):
    t.lists["WRITES"]["old_put"] = (0,)


@case("function: a path maker that is gone", "INTO in", "has old_path")
def _(t):
    t.lists["INTO"]["old_path"] = 1


@case("function: a macro is there, too, and an odd declaration")
def _(t):
    t.add(APP + "page.c", "#define SHOW(p) puts(p)\n"
          "static void __attribute__((noinline)) say(const char *p)\n{\n"
          "	puts(p);\n}\n")
    t.lists["READS"].update({"SHOW", "page.c:say"})


@case("function: said to read, and puts it into another argument",
      "peek() puts a path it is given into another argument")
def _(t):
    t.sub(APP + "main.c", "static int peek(const char *path)\n{",
          "static int peek(const char *path, char *out)\n{\n"
          "	strcpy(out, path);")


@case("script function: not classified", "x7-two:keep() is given "
      "/run/x7-one.state")
def _(t):
    t.add(OVL + "usr/bin/x7-two", "keep() {\n	cat \"$1\"\n}\n"
          "keep /run/x7-one.state\n")


@case("script function: another script's of the same name",
      "x7-two:look() is given /run/x7-one.state")
def _(t):
    t.add(OVL + "usr/bin/x7-two", "look() {\n	rm -f \"$1\"\n}\n"
          "look /run/x7-one.state\n")


@case("script function: said to read, and writes",
      "x7-one:look() writes the file that is its argument 1", "in SH_READS")
def _(t):
    t.sub(OVL + "usr/bin/x7-one", '	cat "$1"', '	rm -f "$1"')


@case("script function: ... in one line",
      "x7-one:look() writes the file that is its argument 1")
def _(t):
    t.sub(OVL + "usr/bin/x7-one", 'look() {\n	cat "$1"\n}',
          'look() { rm -f "$1"; }')


@case("script function: ... by a variable and a >",
      "x7-one:look() writes the file that is its argument 2")
def _(t):
    t.sub(OVL + "usr/bin/x7-one", '	cat "$1"',
          '	_to=$2\n	echo 1 > "$_to.new" && mv "$_to.new" "$_to"')


@case("script function: ... by another function",
      "x7-one:look() writes the file that is its argument 1")
def _(t):
    t.sub(OVL + "usr/bin/x7-one", '	cat "$1"', '	lib_drop x "$1"')
    t.add(OVL + "usr/libexec/x7-lib.sh", 'lib_drop() {\n	rm -f "$2"\n}\n')


@case("script function: ... after a shift",
      "x7-one:look() writes the file that is one of its arguments")
def _(t):
    t.sub(OVL + "usr/bin/x7-one", '	cat "$1"', '	shift\n	rm -f "$1"')


@case("script function: said to write the wrong argument",
      "x7-one:look() writes the file that is its argument 2",
      'SH_WRITES as "first"')
def _(t):
    t.sub(OVL + "usr/bin/x7-one", '	cat "$1"', '	cp "$1" "$2"')
    t.lists["SH_WRITES"].update({"cp": "last", "x7-one:look": "first"})
    t.lists["SH_READS"].clear()


@case("script function: a library's, that writes",
      "x7-two:5 writes (or removes) /run/x7-one.state")
def _(t):
    t.add(OVL + "usr/libexec/x7-lib.sh", 'lib_drop() {\n	rm -f "$1"\n}\n')
    t.add(OVL + "usr/bin/x7-two", "lib_drop /run/x7-one.state\n")
    t.lists["SH_WRITES"]["x7-lib.sh:lib_drop"] = "first"


@case("script function: one that is gone", "SH_READS in", "has x7-one:gone")
def _(t):
    t.lists["SH_READS"].add("x7-one:gone")


# --------------------------------------------- 1: the caller's buffer
@case("buffer: what the caller does with it",
      "main.c:15 writes (or removes) /share/system/recs/*.pic")
def _(t):
    t.sub(APP + "main.c", "	peek(path);\n", "	unlink(path);\n")


@case("buffer: the library's path function",
      "main.c:23 writes (or removes) /share/system/recs/*.rec")
def _(t):
    t.add(APP + "main.c", func("char p[600];\n\tx7rec_path(p, sizeof(p), DIR, "
                               "k, REC_EXT);\n\tunlink(p);", "const char *k"))


@case("buffer: a new function that fills it",
      "one_path() makes the path /run/x7-one.state and puts it into its "
      "argument 0", '"main.c:one_path": (0, "/run/x7-one.state")')
def _(t):
    t.add(APP + "main.c", "static void one_path(char *out)\n{\n"
          '	strcpy(out, "/run/x7-one.state");\n}\n')


@case("buffer: ... by another one",
      "my_pic() makes the path /share/system/recs/*.pic")
def _(t):
    t.add(APP + "main.c", "void my_pic(char *out, size_t n)\n{\n"
          '	pic_path(out, n, "b");\n}\n')


@case("buffer: ... or through the pointer (*out = path)",
      "one_path() makes the path /run/x7-one.state")
def _(t):
    t.add(APP + "main.c", "void one_path(const char **out)\n{\n"
          '	*out = "/run/x7-one.state";\n}\n')


@case("buffer: a function that returns it",
      "one_path() makes the path /run/x7-one.state and returns it")
def _(t):
    t.add(APP + "main.c", "const char *one_path(void)\n{\n"
          '	return "/run/x7-one.state";\n}\n')


@case("buffer: ... classified, and what a caller does with it",
      "page.c:9 writes (or removes) /run/x7-one.state")
def _(t):
    t.add(APP + "main.c", "const char *one_path(void)\n{\n"
          '	return "/run/x7-one.state";\n}\n')
    t.lists["RETURNS"]["one_path"] = "/run/x7-one.state"
    t.add(APP + "page.c", func("unlink(one_path());"))


@case("buffer: it fills another path than FILLS says",
      "pic_path() makes the path /share/system/recs/*.rec",
      "it is there for another one")
def _(t):
    t.sub(APP + "page.c", "%s.pic", "%s.rec")


@case("buffer: FILLS has one that is gone", "FILLS in", "has old_path")
def _(t):
    t.lists["FILLS"]["old_path"] = (0, "/run/x7-one.state")


@case("buffer: a structure's field, filled in one file and used in another",
      "main.c:21 writes (or removes) /share/system/recs/a.pic")
def _(t):
    t.add(APP + "page.c", func('snprintf(p->cache, 64, "/share/system/recs/'
                               '%s.pic", "a");', "struct page *p"))
    t.add(APP + "main.c", func("unlink(p->cache);", "struct page *p"))


# ------------------------------------------- 2: the users of a library
@case("library: a new user, written into its line",
      "page.c is a new user of x7rec.c, which writes files of the table")
def _(t):
    t.add(APP + "page.c", '#include "x7rec.h"\n' + func('x7rec_drop(d, "a");',
                                                       "const char *d"))
    t.sub(DOC, "| main.c, tool.c |\n<", "| main.c, page.c, tool.c |\n<")


@case("library: a new user, not written down",
      "page.c uses x7rec.c now: add it to the line")
def _(t):
    t.add(APP + "page.c", '#include "x7rec.h"\n')


@case("library: a user that writes the declaration by hand",
      "page.c uses x7rec.c now")
def _(t):
    t.add(APP + "page.c", "int x7rec_drop(const char *, const char *);\n" +
          func('x7rec_drop(d, "a");', "const char *d"))


@case("library: a script more",
      "x7-new is a new user of x7-lib.sh, which writes files of the table")
def _(t):
    t.add(OVL + "usr/bin/x7-new", "#!/bin/sh\n. /usr/libexec/x7-lib.sh\n")
    t.sub(DOC, "| x7-one, x7-two |", "| x7-new, x7-one, x7-two |")


@case("library: a script more, by a file between", "x7-new uses x7-lib.sh now")
def _(t):
    t.add(OVL + "usr/bin/x7-new", "#!/bin/sh\n. /usr/libexec/x7-mid.sh\n")
    t.add(OVL + "usr/libexec/x7-mid.sh", ". /usr/libexec/x7-lib.sh\n")


@case("library: a new one that writes",
      "x7-lib.sh is a library now and writes files of the table")
def _(t):
    del t.lists["LIBRARIES"]["x7-lib.sh"]


@case("library: a user less", "tool.c does not use x7rec.c any more, good")
def _(t):
    t.sub(APP + "tool.c", '#include "x7rec.h"\n', "")
    t.sub(APP + "tool.c", 'x7rec_drop("/share/system/recs", "a")',
          'open("/share/system/recs", O_RDONLY)')
    t.sub(DOC, "| main.c, tool.c |\n<", "| main.c |\n<")


# --------------------------------------- 3: a name in an unknown folder
@case("tail: a file that no row can be", "x7rec.c:19 writes */*.lock in a "
      "folder the test does not know")
def _(t):
    t.add(LIB + "x7rec.c", "int x7rec_lock(const char *dir, const char *key)"
          "\n{\n	char path[600];\n\n"
          '	snprintf(path, sizeof(path), "%s/%s.lock", dir, key);\n'
          "	return open(path, O_WRONLY | O_CREAT, 0644);\n}\n")


@case("tail: a plain word", "writes */index in a folder")
def _(t):
    t.add(LIB + "x7rec.c", "int x7rec_index(const char *dir)\n{\n"
          '	char path[600];\n\n	snprintf(path, sizeof(path), "%s/index", '
          "dir);\n	return unlink(path);\n}\n")


@case("tail: in the caller's buffer", "writes */*.lock in a folder")
def _(t):
    t.add(LIB + "x7rec.c", "void x7rec_lock(char *out, size_t n, const char "
          '*dir, const char *key)\n{\n	snprintf(out, n, "%s/%s.lock", dir, '
          "key);\n}\n")


@case("tail: given to a function that writes it", "writes */*.lock in a "
      "folder")
def _(t):
    t.add(LIB + "x7rec.c", "static int put(const char *path)\n{\n"
          "	return unlink(path);\n}\n"
          "int x7rec_lock(const char *dir, const char *key)\n{\n"
          "	char path[600];\n\n"
          '	snprintf(path, sizeof(path), "%s/%s.lock", dir, key);\n'
          "	return put(path);\n}\n")


@case("tail: a script's", "x7-one:11 writes */new.lock in a folder")
def _(t):
    t.add(OVL + "usr/bin/x7-one", 'rm -f "$1/new.lock"\n')


@case("tail: elsewhere, somebody has looked")
def _(t):
    t.add(APP + "page.c", func('char p[99];\n\tsnprintf(p, 99, "%s/%s.png", d,'
                               ' k);\n\tunlink(p);', "char *d, char *k"))
    t.lists["ELSEWHERE"]["page.c"] = "*/*.png"


@case("tail: elsewhere, and gone", "ELSEWHERE in", "has *.png for page.c")
def _(t):
    t.lists["ELSEWHERE"]["page.c"] = "*.png"


# ------------------------------------------ 4: the files of one program
@case("parts: a writer moves between them")
def _(t):
    t.sub(APP + "tool-pic.c", '	fopen(path, "wb");\n', "")
    t.add(APP + "tool.c", func('unlink("/share/system/recs/a.pic");'))


@case("parts: a program of its own, by FROZEN",
      "tool-pic.c cannot be a part of tool.c: it is a program of its own in "
      "FROZEN")
def _(t):
    t.lists["FROZEN"]["/run/x7-both"] = "x7-one, main.c, tool-pic.c"


@case("parts: a program of its own, by its header",
      "tool-pic.c cannot be a part of tool.c: tool-pic.h says what others may "
      "ask it")
def _(t):
    t.add(APP + "tool-pic.h", "void pic_save(const char *dir);\n")


@case("parts: also linked into another program",
      "makes app and tool of it, and tool of tool.c")
def _(t):
    t.sub(APP + "Makefile", "main.c page.c\n", "main.c page.c \\\n"
          "	tool-pic.c\n")


@case("parts: ... by the command alone", "makes app and tool of it")
def _(t):
    t.sub(APP + "Makefile", "-o $@ $(APP_SOURCES)",
          "-o $@ $(APP_SOURCES) tool-pic.c")


@case("parts: ... by its object, in a library",
      "makes app and libpic.a and tool of it")
def _(t):
    t.sub(APP + "Makefile", "app: $(APP_SOURCES)\n",
          "PIC = tool-pic.c\nlibpic.a: $(PIC:.c=.o)\n	ar rcs $@ $^\n"
          "app: $(APP_SOURCES) libpic.a\n")


@case("parts: linked into nothing", "makes nothing of it")
def _(t):
    t.sub(APP + "Makefile", " tool-pic.c", "")


@case("parts: another name", 'its name does not begin with "tool"')
def _(t):
    t.sub(DOC, "tool.c, tool-*.c", "tool.c, tool-*.c, page.c")


@case("parts: a main() of its own", "it has a main() of its own")
def _(t):
    t.add(APP + "tool-pic.c", "int main(void)\n{\n	return 0;\n}\n")


@case("parts: named in a row", "tool-pic.c is a part of tool.c")
def _(t):
    t.sub(DOC, "| tool.c | main.c, page.c |", "| tool.c | main.c, page.c, "
          "tool-pic.c |")


# ---------------------------------------------- PCSX4All's fork as one program
@case("PCSX4All's fork: a path written in its port",
      "writes (or removes) /run/x7-one.state",
      "does not have PCSX4All among its writers")
def _(t):
    t.fork["src/port/r36sx/port.c"] = """#include <unistd.h>
int main(void)
{
	return unlink("/run/x7-one.state");
}
"""


def split_script(t, line=True):
    """x7-one in two files: the part writes a file of the script's own, by a
    variable that the script sets, and one of the exceptions."""
    t.sub(OVL + "usr/bin/x7-one", 'echo on > "$STATE"\nrm -f /run/x7-both\n',
          ". /usr/libexec/x7-one-more.sh\nmore\n")
    t.add(PART, "more() {\n	echo on > \"$STATE\"\n	rm -f /run/x7-both\n"
          "}\n")
    if line:
        t.sub(DOC, "| `tool.c` | tool.c, tool-*.c |",
              "| `tool.c` | tool.c, tool-*.c |\n"
              "| `x7-one` | x7-one, x7-one-more.sh |")


@case("parts: a script's: what it writes, the script writes")
def _(t):
    split_script(t)


@case("parts: a script's, not written down",
      "x7-one-more.sh names contract paths and is part of x7-one")
def _(t):
    split_script(t, line=False)


@case("parts: a script's, that writes what the script only reads",
      "x7-one-more.sh:5 writes (or removes) /run/x7-lib.state",
      "does not have x7-one among its writers")
def _(t):
    split_script(t)
    t.add(PART, "rm -f /run/x7-lib.state\n")


@case("parts: a script's, that reads what the script does not",
      "x7-one-more.sh:5 names /share/system/recs", "does not list x7-one")
def _(t):
    split_script(t)
    t.add(PART, "ls /share/system/recs\n")


@case("parts: a script's: a function there is the script's",
      "x7-one:keep() is given /run/x7-lib.state")
def _(t):
    split_script(t)
    t.add(PART, 'keep() {\n	cat "$1"\n}\nkeep /run/x7-lib.state\n')


@case("parts: a script's, sourced by another script",
      "x7-one-more.sh cannot be a part of x7-one: x7-two sources it too")
def _(t):
    split_script(t)
    t.add(OVL + "usr/bin/x7-two", ". /usr/libexec/x7-one-more.sh\n")


@case("parts: ... by a file between",
      "x7-one-more.sh cannot be a part of x7-one", "x7-two")
def _(t):
    split_script(t)
    t.add(OVL + "usr/bin/x7-two", ". /usr/libexec/x7-mid.sh\n")
    t.add(OVL + "usr/libexec/x7-mid.sh", ". /usr/libexec/x7-one-more.sh\n")


@case("parts: a script's, sourced by nothing",
      "x7-one-more.sh cannot be a part of x7-one: no script sources it")
def _(t):
    split_script(t)
    t.sub(OVL + "usr/bin/x7-one", ". /usr/libexec/x7-one-more.sh\nmore\n",
          'echo on > "$STATE"\nrm -f /run/x7-both\n')


def run(check, tree, top):
    """(exit code, what was said) of the check on this tree."""
    shutil.rmtree(top, ignore_errors=True)
    for name, text in list(tree.files.items()) + \
            [("fork/" + n, t) for n, t in tree.fork.items()]:
        path = os.path.join(top, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="") as f:
            f.write(text)
    for k, v in tree.lists.items():
        setattr(check, k, v)
    os.environ["X7_PCSX4ALL_SRC"] = os.path.join(top, "fork") \
        if tree.fork else ""
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = check.main(["--repo", top])
    os.environ.pop("X7_PCSX4ALL_SRC", None)
    return code, out.getvalue()


def main(only):
    spec = importlib.util.spec_from_file_location(
        "check_paths", os.path.join(HERE, "check-paths.py"))
    check = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(check)
    bad = ran = 0
    top = tempfile.mkdtemp(prefix="self-paths.")
    try:
        for name, want, change in CASES:
            if only and not name.startswith(tuple(only)):
                continue
            tree = Tree()
            change(tree)
            code, said = run(check, tree, os.path.join(top, "repo"))
            ran += 1
            fails = [x for x in said.split("\n") if x.startswith("FAIL: ")]
            good = code == 1 and any(all(w in x for w in want)
                                     for x in fails) if want else code == 0
            if not good:
                bad += 1
                print("FAIL: self-paths: \"%s\" should %s. It said:"
                      % (name, "fail with \"%s\"" % " ... ".join(want)
                         if want else "pass"))
            if not good or only:
                print("    " + "\n    ".join(said.strip().split("\n")))
    finally:
        shutil.rmtree(top)
    if not ran:
        print("FAIL: self-paths: no such case")
        return 1
    if bad:
        print("self-paths: %d of %d cases went wrong" % (bad, ran))
        return 1
    print("ok: check-paths.py passes a clean tree and names each of %d "
          "mistakes" % (ran - sum(not w for n, w, _ in CASES
                                  if not only or n.startswith(tuple(only)))))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
