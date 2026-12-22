#!/usr/bin/env python3
"""self-lists.py - check-lists.py's own test: a small git repository, whose
first commit is the base, and one change of the lists at a time."""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
LISTS = """FROZEN = {
    "/run/x7-a": "one.c, two.c",
}
UNCLEAR = set([
    "/run/x7-a",
])
OUTSIDE = set([
])
SOON = set([
])
LIBRARIES = {
    "old.sh": "x7-one, x7-two",
}
ELSEWHERE = {
}
"""
DOC = """<!-- paths:begin -->
| Path | Owner | Writers | Readers | Format | If missing |
|---|---|---|---|---|---|
| `/run/x7-a` | unclear: who | one.c, two.c | - | a | b |
| `/run/x7-b` | old.sh | old.sh | three.c | a | b |
<!-- paths:end -->
"""
FROZEN = '"one.c, two.c",\n'
LIB = '"x7-one, x7-two",\n'
# (name, the edits of the lists, the edits of the table, the exit code, what
# is said)
CASES = [
    ("nothing", [], [], 0, "have not grown"),
    ("FROZEN: a path more", [(FROZEN, FROZEN + '    "/run/x7-b": "o, t",\n')],
     [], 1, "FROZEN has a new path, /run/x7-b"),
    ("FROZEN: a writer more", [(FROZEN, '"one.c, two.c, three.c",\n')], [],
     1, "FROZEN has a new writer of /run/x7-a, three.c"),
    ("FROZEN: a writer for another", [(FROZEN, '"one.c, three.c",\n')], [],
     1, "FROZEN has a new writer of /run/x7-a, three.c"),
    ("FROZEN: a library in the place of its user",
     [(FROZEN, '"one.c, lib.c",\n'), (LIB, LIB + '    "lib.c": "two.c",\n')],
     [("one.c, two.c |", "one.c, lib.c |")], 0, "have not grown"),
    ("FROZEN: shorter", [('    "/run/x7-a": "one.c, two.c",\n', "")], [], 0,
     "have not grown"),
    ("UNCLEAR", [('    "/run/x7-a",\n', '    "/run/x7-a",\n    "/run/x7-b",\n')],
     [], 1, "UNCLEAR has a new line, /run/x7-b"),
    ("SOON", [("SOON = set([\n", 'SOON = set([\n    "/run/x7-c",\n')], [], 1,
     "SOON has a new line, /run/x7-c"),
    ("OUTSIDE", [("OUTSIDE = set([\n", 'OUTSIDE = set([\n    "/run/x7-c",\n')],
     [], 0, "WARN: OUTSIDE has a new line, /run/x7-c"),
    ("ELSEWHERE", [("ELSEWHERE = {\n", 'ELSEWHERE = {\n    "one.c": "*.k",\n')],
     [], 0, "WARN: ELSEWHERE has a new name, *.k of one.c"),
    ("LIBRARIES: a user more", [(LIB, '"x7-one, x7-two, x7-three",\n')], [], 0,
     "WARN: x7-three is a new user of old.sh"),
    ("LIBRARIES: a new one, of the writers there were",
     [(LIB, LIB + '    "lib.c": "one.c, two.c",\n')],
     [("one.c, two.c |", "lib.c |")], 0, "have not grown"),
    ("LIBRARIES: a new one, with somebody new",
     [(LIB, LIB + '    "lib.c": "one.c, three.c, two.c",\n')],
     [("one.c, two.c |", "lib.c |")], 1,
     "three.c is a user of the new library lib.c"),
]


def git(top, *args):
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@localhost",
                    "-c", "commit.gpgsign=false", "-C", top] + list(args),
                   check=True, stdout=subprocess.DEVNULL)


def put(top, lists, doc):
    for name, text in (("tests/arch/check-paths.py", lists),
                       ("docs/CONTRACTS.md", doc)):
        os.makedirs(os.path.dirname(os.path.join(top, name)), exist_ok=True)
        with open(os.path.join(top, name), "w", encoding="utf-8") as f:
            f.write(text)


def run(top, base):
    env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
    env["X7_ARCH_BASE"] = base
    p = subprocess.run([sys.executable, "-B",
                        os.path.join(HERE, "check-lists.py"), "--repo", top],
                       env=env, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode("utf-8", "replace")


def main():
    if shutil.which("git") is None:
        print("FAIL: self-lists: there is no git")
        return 1
    for k in [k for k in os.environ if k.startswith("GIT_")]:
        del os.environ[k]
    top = tempfile.mkdtemp(prefix="self-lists.")
    bad = 0

    def expect(name, got, code, want):
        if got[0] != code or want not in got[1]:
            print("FAIL: self-lists: \"%s\" should end with %d and say \"%s\". "
                  "It ended with %d:\n%s" % (name, code, want, *got))
            return 1
        return 0
    try:
        git(top, "init", "-q")
        with open(os.path.join(top, "a"), "w") as f:
            f.write("a\n")
        git(top, "add", "-A")
        git(top, "commit", "-q", "-m", "before the lists")
        git(top, "tag", "none")
        # (the tests had no LIBRARIES at first)
        put(top, LISTS[:LISTS.index("LIBRARIES")], DOC)
        git(top, "add", "-A")
        git(top, "commit", "-q", "-m", "fewer lists")
        git(top, "tag", "fewer")
        put(top, LISTS, DOC)
        git(top, "add", "-A")
        git(top, "commit", "-q", "-m", "the base")
        git(top, "tag", "base")
        for name, edits, table, code, want in CASES:
            lists, doc = LISTS, DOC
            for a, b in edits:
                if a not in lists:
                    raise SystemExit("self-lists: %r is not there" % a)
                lists = lists.replace(a, b, 1)
            for a, b in table:
                if a not in doc:
                    raise SystemExit("self-lists: %r is not there" % a)
                doc = doc.replace(a, b, 1)
            put(top, lists, doc)
            bad += expect(name, run(top, "base"), code, want)
        put(top, LISTS, DOC)
        bad += expect("a list the base has not got", run(top, "fewer"), 0,
                      "have not grown")
        bad += expect("no lists in the base", run(top, "none"), 0,
                      "none has no lists yet")
        bad += expect("no origin/main", run(top, ""), 0,
                      "no git or no origin/main here")
        bad += expect("a base that is not there", run(top, "gone"), 1,
                      "X7_ARCH_BASE=gone is no commit here")
    finally:
        shutil.rmtree(top)
    if bad:
        print("self-lists: %d of %d cases went wrong" % (bad, len(CASES) + 4))
        return 1
    print("ok: check-lists.py answers %d changes of the lists as it should"
          % (len(CASES) + 4))
    return 0


if __name__ == "__main__":
    sys.exit(main())
