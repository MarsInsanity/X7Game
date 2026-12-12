#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""bench.py - run a set of scenes on the console and write the results.

  bench.py --scenes my-scenes.toml --out base.json
  bench.py --scenes my-scenes.toml --core-override snes9x2005=build/snes9x2005_libretro.so \\
           --out cand.json
  compare.py base.json cand.json --goal fps:+10% --max-regress 2%

A candidate core is pushed to the console (once: a file the console already
has with the same sha256 is not sent again) and used instead of the system's
core for every scene that names it. The scenes file is TOML or JSON, see
scenes.example.toml. The ROMs stay on the console: scenes name them by their
path THERE.
"""
import argparse
import json
import os
import re
import sys
import time

import x7perf
import x7stats

SCHEMA = 1
SYSTEM_CORE_DIR = "/usr/lib/libretro"


# ------------------------------------------------------------------ scenes


def _load_file(path):
    ext = os.path.splitext(path)[1].lower()
    with open(path, "rb") as f:
        raw = f.read()
    if ext == ".json":
        return json.loads(raw.decode("utf-8"))
    try:
        import tomllib
    except ImportError:
        try:
            import tomli as tomllib
        except ImportError:
            raise x7perf.X7PerfError("TOML needs Python 3.11+ (or `pip install tomli`); "
                                     "or write the scenes as .json")
    return tomllib.loads(raw.decode("utf-8"))


def load_scenes(path):
    """Read and check a scenes file: returns the list of scene dicts with the
    [defaults] applied. Every error names the scene."""
    doc = _load_file(path)
    if not isinstance(doc, dict):
        raise x7perf.X7PerfError("%s: the top level must be a table" % path)
    defaults = {"frames": 600, "repeat": 5, "counters": True}
    defaults.update(doc.get("defaults") or {})
    scenes = doc.get("scene")
    if scenes is None:
        scenes = doc.get("scenes")
    if not isinstance(scenes, list) or not scenes:
        raise x7perf.X7PerfError("%s: no [[scene]] entries" % path)
    out, seen = [], set()
    for i, raw in enumerate(scenes):
        if not isinstance(raw, dict):
            raise x7perf.X7PerfError("%s: scene %d is not a table" % (path, i + 1))
        s = dict(defaults)
        s.update(raw)
        name = s.get("name")
        if not isinstance(name, str) or not re.match(r"^[A-Za-z0-9._-]{1,64}$", name):
            raise x7perf.X7PerfError("%s: scene %d: name must be 1-64 of A-Z a-z 0-9 . _ -"
                                     % (path, i + 1))
        if name in seen:
            raise x7perf.X7PerfError("%s: scene name %r used twice" % (path, name))
        seen.add(name)
        # a path ON THE CONSOLE, or a bare name x7-bench looks up in its
        # folder (/share/bench) - never a path of this PC
        for key in ("content", "state"):
            v = s.get(key)
            if key == "state" and v is None:
                continue
            if (not isinstance(v, str) or not v or "\\" in v or ".." in v.split("/") or
                    not (v.startswith("/") or "/" not in v)):
                raise x7perf.X7PerfError("%s: scene %s: %s must be a path ON THE CONSOLE "
                                         "(/share/roms/...) or a bare file name in "
                                         "/share/bench" % (path, name, key))
        if "present" in s and not isinstance(s["present"], bool):
            raise x7perf.X7PerfError("%s: scene %s: present must be true or false"
                                     % (path, name))
        s["present"] = bool(s.get("present"))
        if not s.get("core") and not s.get("core_path"):
            raise x7perf.X7PerfError("%s: scene %s: needs core (a name) or core_path"
                                     % (path, name))
        if s.get("core") and not re.match(r"^[A-Za-z0-9._-]+$", str(s["core"])):
            raise x7perf.X7PerfError("%s: scene %s: bad core name" % (path, name))
        # x7-bench's own limits: --frames 10..1000000, --repeat 1..20
        for key, lo, hi in (("frames", 10, 1000000), ("repeat", 1, 20)):
            v = s.get(key)
            if not isinstance(v, int) or isinstance(v, bool) or not lo <= v <= hi:
                raise x7perf.X7PerfError("%s: scene %s: %s must be a whole number from "
                                         "%d to %d" % (path, name, key, lo, hi))
        if s["counters"] and s["frames"] < 120:
            sys.stderr.write("bench: scene %s: counters with fewer than 120 frames have no "
                             "start-up correction (x7-bench skips its baseline run)\n" % name)
        s["counters"] = bool(s.get("counters"))
        s.setdefault("system", "")
        out.append(s)
    return out


def parse_overrides(items):
    ov = {}
    for it in items or []:
        key, sep, path = it.partition("=")
        if not sep or not key or not path:
            raise x7perf.X7PerfError("--core-override wants NAME=PATH, got %r" % it)
        if not os.path.isfile(path):
            raise x7perf.X7PerfError("--core-override %s: no file %s" % (key, path))
        ov[key] = path
    return ov


def pick_override(scene, overrides):
    """A scene's override: by the scene's name, else its core, else its system."""
    for key in (scene["name"], scene.get("core"), scene.get("system")):
        if key and key in overrides:
            return overrides[key]
    return None


# ----------------------------------------------------------------- running


def scene_record(scene, core_file, pushed):
    rec = {"name": scene["name"], "system": scene.get("system", ""),
           "core": scene.get("core") or "", "core_file": core_file,
           "content": scene["content"], "state": scene.get("state"),
           "frames": scene["frames"], "repeat": scene["repeat"],
           "counters": scene["counters"], "present": scene["present"], "ok": False}
    if pushed:
        rec["candidate"] = pushed
    return rec


def summarise(rec, res):
    rec["runs"] = res.runs
    rec["failed_runs"] = res.failed
    rec["baseline"] = res.baseline
    rec["summary"] = res.summary
    rec["device"] = x7stats.device_facts(res.summary)
    per = {}
    for run in res.runs:
        for k, v in x7stats.run_metrics(run, rec["frames"], res.baseline).items():
            per.setdefault(k, []).append(v)
    rec["metrics"] = {k: x7stats.describe(v) for k, v in per.items()}
    rec["ok"] = True
    return rec


def is_console_path(p):
    return p and p.startswith("/")


def run_scenes(con, scenes, overrides, only=None, fail_fast=False, log=None):
    log = log or (lambda m: sys.stderr.write(m + "\n"))
    results, pushed = [], {}
    for scene in scenes:
        if only and not re.search(only, scene["name"]):
            continue
        cand = pick_override(scene, overrides)
        pinfo = None
        if cand:
            if cand not in pushed:
                sha = x7perf.sha256_file(cand)
                # x7-bench's folder takes plain names: the hash first, so that
                # every build of a candidate has a file of its own
                name = x7perf.safe_name("%s-%s" % (sha[:8], os.path.basename(cand)))
                log("pushing %s (%d bytes) ..." % (cand, os.path.getsize(cand)))
                r = con.push(cand, name)
                log("  %s in %.1f s" % (r["method"], r["seconds"]))
                pushed[cand] = {"file": os.path.basename(cand), "sha256": sha,
                                "remote": r["path"], "method": r["method"]}
            pinfo = pushed[cand]
            core_file = pinfo["remote"]
        else:
            core_file = scene.get("core_path") or "%s/%s_libretro.so" % (
                SYSTEM_CORE_DIR, scene["core"])
        rec = scene_record(scene, core_file, pinfo)
        try:
            for what, path in (("core", core_file), ("content", scene["content"]),
                               ("state", scene.get("state"))):
                # (a bare name is looked up by x7-bench itself)
                if is_console_path(path) and not con.exists(path):
                    raise x7perf.BenchError("%s not found on the console: %s" % (what, path))
            t0 = time.monotonic()
            res = con.bench(core_file, scene["content"], scene.get("state"),
                            scene["frames"], scene["repeat"], scene["counters"],
                            scene["present"])
            summarise(rec, res)
            rec["wall_seconds"] = round(time.monotonic() - t0, 1)
            m = rec["metrics"]["fps"]
            log("%-24s %7.2f fps  (sd %.2f, %d runs%s)" %
                (rec["name"], m["median"], m["stddev"], m["n"],
                 ", %d failed" % len(res.failed) if res.failed else ""))
        except x7perf.ConsoleLost:
            raise
        except x7perf.X7PerfError as e:
            rec["error"] = str(e)
            log("%-24s FAILED: %s" % (rec["name"], str(e)[:300]))
            if fail_fast:
                results.append(rec)
                break
        results.append(rec)
    return results


def build_output(results, args, scenes_file):
    facts = {}
    for r in results:
        if r.get("ok") and r.get("device"):
            facts = r["device"]
            break
    return {"schema": SCHEMA, "created": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
            "label": args.label, "scenes_file": os.path.basename(scenes_file),
            "overrides": sorted(args.core_override or []), "device": facts,
            "scenes": {r["name"]: r for r in results}}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    x7perf.add_connection_args(ap)
    ap.add_argument("--scenes", required=True, help="the scenes file (.toml or .json)")
    ap.add_argument("--core-override", action="append", metavar="NAME=PATH",
                    help="use this local .so for the scenes whose name, core or system is "
                    "NAME (repeatable)")
    ap.add_argument("--out", help="write the results here (JSON); default: stdout")
    ap.add_argument("--only", help="run only the scenes whose name matches this regex")
    ap.add_argument("--label", default="", help="a note stored in the results")
    ap.add_argument("--fail-fast", action="store_true")
    ap.add_argument("--dry-run", action="store_true",
                    help="check the scenes file and print what would run; no console needed")
    args = ap.parse_args(argv)
    try:
        scenes = load_scenes(args.scenes)
        overrides = parse_overrides(args.core_override)
        if args.dry_run:
            for s in scenes:
                if args.only and not re.search(args.only, s["name"]):
                    continue
                ov = pick_override(s, overrides)
                print("%-24s %-8s core=%s %s frames=%d repeat=%d counters=%s content=%s" %
                      (s["name"], s["system"], s.get("core") or s.get("core_path"),
                       "(OVERRIDE %s)" % ov if ov else "", s["frames"], s["repeat"],
                       s["counters"], s["content"]))
            return 0
        with x7perf.console_from_args(args) as con:
            results = run_scenes(con, scenes, overrides, args.only, args.fail_fast)
        if not results:
            raise x7perf.X7PerfError("no scene ran (--only %r?)" % args.only)
        out = build_output(results, args, args.scenes)
    except x7perf.X7PerfError as e:
        sys.stderr.write("bench: %s\n" % e)
        return 3
    text = json.dumps(out, indent=1, sort_keys=True)
    if args.out:
        with open(args.out, "w") as f:
            f.write(text + "\n")
    else:
        print(text)
    return 0 if all(r["ok"] for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
