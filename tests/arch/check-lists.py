#!/usr/bin/env python3
"""check-lists.py - check-paths.py's lists against the base branch's.

FROZEN, UNCLEAR and SOON may only lose entries: a new one fails. The others
have an honest way to grow, and it is checked or said aloud:

  a library in the place of a writer that uses it (FROZEN), and a new library
  whose users all wrote one of its files before (LIBRARIES): passes
  another user of a library, a new line in OUTSIDE or ELSEWHERE: WARN, for
  the review

    check-lists.py [--repo DIR]
    X7_ARCH_BASE=<ref>      the base (origin/main). One that is given has to
                            be there; without it there is a SKIP

The base is where this branch left it (git merge-base).
"""
import ast
import importlib.util
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LISTS = "tests/arch/check-paths.py"
DOC = "docs/CONTRACTS.md"
SKIP = "SKIP: check-paths.py's lists against the base branch: "


def check_paths():
    spec = importlib.util.spec_from_file_location(
        "check_paths", os.path.join(HERE, "check-paths.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def git(repo, *args):
    """What git says, None when it fails."""
    env = dict(os.environ)
    link = os.path.join(repo, ".git")
    if os.path.isfile(link):
        # a worktree made by git for Windows, read under WSL
        with open(link, encoding="utf-8") as f:
            m = re.match(r"gitdir: ([A-Za-z]):[\\/](.*)", f.read().strip())
        if m and os.name == "posix":
            env["GIT_DIR"] = "/mnt/%s/%s" % (m.group(1).lower(),
                                             m.group(2).replace("\\", "/"))
            env["GIT_WORK_TREE"] = repo
    try:
        p = subprocess.run(["git", "-c", "safe.directory=*", "-C", repo] +
                           list(args), env=env, stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL)
    except OSError:
        return None
    return p.stdout.decode("utf-8", "replace") if p.returncode == 0 else None


def lists(text):
    """The lists of a check-paths.py, read and not run."""
    out = {}
    for node in ast.parse(text).body:
        if isinstance(node, ast.Assign) and node.targets[0].id in (
                "FROZEN", "UNCLEAR", "OUTSIDE", "SOON", "LIBRARIES",
                "ELSEWHERE"):
            v = node.value
            if isinstance(v, ast.Call):			# set([...])
                v = v.args[0] if v.args else ast.List([], ast.Load())
            out[node.targets[0].id] = ast.literal_eval(v)
    return out


def writers(cp, text):
    """{path: the writers the table of this CONTRACTS.md has for it}"""
    return {cp.norm(c[0]): set(cp.names(c[2]))
            for _, c in cp.block(text, "paths", 6)[0]}


def compare(cp, new, old, wrote, writes):
    """new, old: the lists; wrote, writes: writers() of the base and of now.
    Returns the lines to say. A list the base has not got yet says nothing."""
    new = {k: v for k, v in new.items() if k in old}

    def users(table, k):
        return set(cp.names(table.get(k, "")))

    out = []
    libs, had = new.get("LIBRARIES", {}), old.get("LIBRARIES", {})
    now, was = new.get("FROZEN", {}), old.get("FROZEN", {})
    for p in now:
        if p not in was:
            out.append("FAIL: FROZEN has a new path, %s: one program owns a "
                       "path and writes it" % p)
            continue
        gone = users(was, p) - users(now, p)
        for w in sorted(users(now, p) - users(was, p)):
            if not gone & users(libs, w):
                out.append("FAIL: FROZEN has a new writer of %s, %s: let one "
                           "of those that were there do it" % (p, w))
    for what in ("UNCLEAR", "SOON"):
        for p in sorted(set(new.get(what, ())) - set(old.get(what, ()))):
            out.append("FAIL: %s has a new line, %s: it only loses lines"
                       % (what, p))
    for lib in libs:
        if lib in had:
            for u in sorted(users(libs, lib) - users(had, lib)):
                out.append("WARN: %s is a new user of %s, which writes: is it "
                           "certain that it only reads with it?" % (u, lib))
            continue
        files = [p for p, w in writes.items() if lib in w]
        before = set().union(*[wrote.get(p, set()) for p in files]) \
            if files else set()
        for u in sorted(users(libs, lib) - before):
            out.append("FAIL: %s is a user of the new library %s, and wrote "
                       "none of its files before: that is one more writer"
                       % (u, lib))
    for p in sorted(set(new.get("OUTSIDE", ())) - set(old.get("OUTSIDE", ()))):
        out.append("WARN: OUTSIDE has a new line, %s: does really no program "
                   "of ours make it?" % p)
    for f in sorted(new.get("ELSEWHERE", ())):
        for n in sorted(users(new["ELSEWHERE"], f) -
                        users(old.get("ELSEWHERE", {}), f)):
            out.append("WARN: ELSEWHERE has a new name, %s of %s: is it really "
                       "not under /run, /boot/x7game or /share/system?"
                       % (n, f))
    return out


def main(argv):
    repo = os.path.join(HERE, "../..")
    if "--repo" in argv:
        repo = argv[argv.index("--repo") + 1]
    repo = os.path.realpath(repo)
    given = os.environ.get("X7_ARCH_BASE", "")
    base = given or "origin/main"
    if git(repo, "rev-parse", "-q", "--verify", base + "^{commit}") is None:
        if given:
            print("FAIL: check-lists: X7_ARCH_BASE=%s is no commit here" % base)
            return 1
        print(SKIP + "no git or no %s here" % base)
        return 0
    at = (git(repo, "merge-base", "HEAD", base) or base).strip()
    old, doc = git(repo, "show", at + ":" + LISTS), \
        git(repo, "show", at + ":" + DOC)
    if old is None or doc is None:
        print(SKIP + "%s has no lists yet" % base)
        return 0
    cp = check_paths()
    old = lists(old)
    # the base branch called the program "pcsx4all patches": that is a rename
    old = {k: {p.replace("pcsx4all patches", "PCSX4All"):
               (w.replace("pcsx4all patches", "PCSX4All")
                if isinstance(w, str) else w) for p, w in v.items()}
           if isinstance(v, dict) else
           (v.replace("pcsx4all patches", "PCSX4All")
            if isinstance(v, str) else v) for k, v in old.items()}
    said = compare(cp, lists(cp.read(os.path.join(repo, LISTS))), old,
                   writers(cp, doc),
                   writers(cp, cp.read(os.path.join(repo, DOC))))
    for line in said:
        print(line)
    if any(x.startswith("FAIL") for x in said):
        return 1
    print("ok: check-paths.py's lists have not grown since %s (%s)"
          % (base, at[:7]) if not said else
          "ok: check-paths.py's lists grew only where a review looks")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
