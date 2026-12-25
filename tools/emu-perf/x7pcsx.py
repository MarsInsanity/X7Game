#!/usr/bin/env python3
"""x7pcsx: push, run and measure the X7 PCSX4ALL fork on an X7 Game console.

Uses X7 Game's tools/perf/x7perf.py for the serial shell and file pushes
(the USB network when this PC's adapter is 10.77.0.1/24, the serial line
otherwise; builds are sent gzip'd either way), and the bench mode of the
fork (src/port/r36sx/x7_bench.c) through tools/emu-perf/device/x7pcsx-bench.

  x7pcsx.py push [--build HASH]           send a build (default: the latest)
  x7pcsx.py bench --iso ROM [--state S]   time it (see --help)
  x7pcsx.py run 'cmd'                     a shell command on the console

Builds come from build.sh next to this file: $X7PCSX_OUT/builds/<hash>/
pcsx4all{,.stripped,.nm} ($X7PCSX_OUT defaults to out/ next to this file).
"""
import argparse
import base64
import bisect
import gzip
import struct
import zlib
import hashlib
import json
import os
import re
import statistics
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "perf"))
import x7perf  # noqa: E402

OUT = os.path.normpath(os.environ.get("X7PCSX_OUT") or os.path.join(HERE, "out"))
REMOTE = "/share/bench"
SCRIPT = os.path.join(HERE, "device", "x7pcsx-bench")
RESULTS = os.path.join(OUT, "results.jsonl")


def q(s):
    return x7perf.q(s)


def connect(args):
    con = x7perf.Console(args.port or os.environ.get("X7PERF_PORT") or None,
                         net=args.net)
    con.open()
    return con


def sha256_file(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def push_gz(con, local, name, mode="755"):
    """local -> /share/bench/name (gzip'd on the way), verified by sha256."""
    with open(local, "rb") as f:
        data = f.read()
    want = hashlib.sha256(data).hexdigest()
    path = "%s/%s" % (REMOTE, name)
    if con.sha256(path) == want:
        return "cached", 0.0
    t0 = time.monotonic()
    with tempfile.TemporaryDirectory() as td:
        gzpath = os.path.join(td, name + ".gz")
        with open(gzpath, "wb") as f:
            f.write(gzip.compress(data, 9))
        r = con.push(gzpath, name + ".gz")
    con.run("gunzip -c %s > %s && rm -f %s && chmod %s %s && mv -f %s %s" %
            (q(path + ".gz"), q(path + ".part"), q(path + ".gz"), mode,
             q(path + ".part"), q(path + ".part"), q(path)), timeout=120, check=True)
    got = con.sha256(path)
    if got != want:
        con.run("rm -f %s" % q(path))
        raise SystemExit("pushed %s but the console has sha256 %s, want %s" % (name, got, want))
    return r["method"], time.monotonic() - t0


def ppm_to_png(data):
    """a P6 PPM (as bench mode writes them) -> PNG bytes"""
    parts, pos = [], 0
    while len(parts) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        end = pos
        while not data[end:end + 1].isspace():
            end += 1
        parts.append(data[pos:end])
        pos = end
    pos += 1
    w, h = int(parts[1]), int(parts[2])
    rows = b"".join(b"\0" + data[pos + y * w * 3:pos + (y + 1) * w * 3] for y in range(h))

    def chunk(kind, body):
        c = struct.pack(">I", len(body)) + kind + body
        return c + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def input_env(con, script=None, script_file=None, shots=None, shot_every=None):
    """--input/--input-file/--shots/--shot-every -> NAME=VALUE for the emulator"""
    env = []
    if script:
        env.append("X7_BENCH_INPUT=%s" % script)
    elif script_file:
        with open(script_file, "rb") as f:
            name = "input-%s.txt" % hashlib.sha256(f.read()).hexdigest()[:12]
        push_gz(con, script_file, name, mode="644")
        env.append("X7_BENCH_INPUT_FILE=%s/%s" % (REMOTE, name))
    if shots:
        env.append("X7_BENCH_SHOTS=%s" % shots)
    if shot_every:
        env.append("X7_BENCH_SHOT_EVERY=%d" % shot_every)
    return env


def build_dir(build):
    if build in (None, "latest"):
        h = sha256_file(os.path.join(OUT, "pcsx4all.stripped"))[:8]
    else:
        h = build
    d = os.path.join(OUT, "builds", h)
    if not os.path.isdir(d):
        raise SystemExit("no build %s in %s" % (h, os.path.join(OUT, "builds")))
    return h, d


def ensure_build(con, build):
    h, d = build_dir(build)
    name = "pcsx-%s" % h
    m, s = push_gz(con, os.path.join(d, "pcsx4all.stripped"), name)
    if m != "cached":
        print("pushed %s (%s, %.1f s)" % (name, m, s), file=sys.stderr)
    # a libretro build (lrbench/x7lr + the core): the core goes next to
    # the runner as NAME.core.so, where x7lr looks for it
    core = os.path.join(d, "core.so")
    if os.path.exists(core):
        m, s = push_gz(con, core, name + ".core.so")
        if m != "cached":
            print("pushed %s.core.so (%s, %.1f s)" % (name, m, s), file=sys.stderr)
    m, s = push_gz(con, SCRIPT, "x7pcsx-bench")
    if m != "cached":
        print("pushed x7pcsx-bench (%s, %.1f s)" % (m, s), file=sys.stderr)
    return h, d, "%s/%s" % (REMOTE, name)


# ------------------------------------------------------------------ profile

class Symbols:
    def __init__(self, nm_path):
        self.addrs, self.ends, self.names = [], [], []
        with open(nm_path) as f:
            for line in f:
                # "ADDR [SIZE] TYPE NAME"; demangled C++ names (nm -C) have
                # spaces, undefined symbols no address
                m = re.match(r"^([0-9a-fA-F]+)\s+(?:([0-9a-fA-F]+)\s+)?([A-Za-z])\s+(.+)$", line.rstrip("\r\n"))
                if not m:
                    continue
                a, sz, t, n = int(m.group(1), 16), int(m.group(2) or "0", 16), m.group(3), m.group(4)
                if t.lower() not in "tbdw" and t not in "TBDW":
                    continue
                self.addrs.append(a)
                self.ends.append(a + sz if sz else None)
                self.names.append(n)

    def lookup(self, pc):
        i = bisect.bisect_right(self.addrs, pc) - 1
        if i < 0:
            return "?"
        # past the binary's last byte (_end has no size, so it would claim
        # everything above it): shared libraries, the heap, mmap'd memory
        if self.names[i] in ("_end", "end", "__end"):
            return "[outside the binary]"
        end = self.ends[i]
        if end is None:
            end = self.addrs[i + 1] if i + 1 < len(self.addrs) else pc + 1
        if pc >= end:
            return "?"
        n = self.names[i]
        if n == "recMemBase":
            return "[dynarec code]"
        return n


def report_profile(text, nm_path, top=40, core_nm=None, libc_nm=None):
    syms = Symbols(nm_path) if os.path.exists(nm_path) else None
    # a libretro build: the core is a shared library at core_base (from the
    # profile's header); core.nm has its symbols relative to that
    csyms = Symbols(core_nm) if core_nm and os.path.exists(core_nm) else None
    core_base, core_end = 0, 0
    m = re.search(r"core_base=([0-9a-fA-F]+)", text)
    if csyms and m:
        core_base = int(m.group(1), 16)
        core_end = core_base + max(e or a for a, e in zip(csyms.addrs, csyms.ends))
    # and libc (exported symbols only: it is stripped) at libc_base
    lsyms = Symbols(libc_nm) if libc_nm and os.path.exists(libc_nm) else None
    libc_base, libc_end = 0, 0
    m = re.search(r"libc_base=([0-9a-fA-F]+)", text)
    if lsyms and m and int(m.group(1), 16):
        libc_base = int(m.group(1), 16)
        libc_end = libc_base + max(e or a for a, e in zip(lsyms.addrs, lsyms.ends))

    class _Both:
        def lookup(self, pc):
            if csyms and core_base <= pc < core_end:
                n = csyms.lookup(pc - core_base)
                return n if n.startswith("[") or n == "?" else "core:" + n
            if lsyms and libc_base <= pc < libc_end:
                n = lsyms.lookup(pc - libc_base)
                return n if n.startswith("[") or n == "?" else "libc:" + n
            return syms.lookup(pc) if syms else "?"
    both = _Both()
    pcs, pairs, total = {}, {}, 0
    for line in text.splitlines():
        p = line.split()
        if not p or p[0].startswith("#"):
            continue
        if p[0] == "P":
            pcs[int(p[1], 16)] = int(p[2])
            total += int(p[2])
        elif p[0] == "C":
            pairs[(int(p[1], 16), int(p[2], 16))] = int(p[3])
    by_fn = {}
    for pc, n in pcs.items():
        if pc >= 0x80000000:
            fn = "[kernel]"
        else:
            fn = both.lookup(pc)
            if fn == "?" and pc >= 0x70000000:
                fn = "[shared libs]"
        by_fn[fn] = by_fn.get(fn, 0) + n
    callers = {}
    for (pc, ra), n in pairs.items():
        fn = both.lookup(pc)
        callers.setdefault(fn, {})
        c = both.lookup(ra)
        callers[fn][c] = callers[fn].get(c, 0) + n
    rows = sorted(by_fn.items(), key=lambda kv: -kv[1])
    out = ["profile: %d samples" % total]
    cum = 0
    for fn, n in rows[:top]:
        cum += n
        cs = callers.get(fn, {})
        cs = sorted(cs.items(), key=lambda kv: -kv[1])[:3]
        cstr = ", ".join("%s %d%%" % (c, 100 * k // max(n, 1)) for c, k in cs if c != fn)
        out.append("%6.2f%% %6.2f%%  %-40s %s" % (100.0 * n / total, 100.0 * cum / total, fn,
                                                 ("<- " + cstr) if cstr else ""))
    return "\n".join(out), by_fn, total


# -------------------------------------------------------------------- bench

LINE_RE = re.compile(r"^RUN (\d+) exit=(\d+) ?(.*)$")


def parse_bench_line(s):
    d = {}
    for kv in s.replace("[X7 bench]", "").split():
        if "=" in kv:
            k, v = kv.split("=", 1)
            try:
                d[k] = float(v) if k in ("seconds", "cpu", "s") else (v if k in ("ram", "vram") else int(float(v)))
            except ValueError:
                d[k] = v
    return d


def bench_once(con, h, d, remote_bin, iso, state=None, load_at=1, frames=1800, warmup=120,
               repeat=3, present=False, profile=False, events="", env=(), label="",
               top=40, scene=None, quiet=False):
    for e in env:
        if not re.match(r"^(CFG:[A-Za-z_]+|[A-Z0-9_]+)=[A-Za-z0-9_.,:/+=-]*$", e):
            raise SystemExit("--env wants NAME=VALUE (plain characters): %r" % e)
    # Picture settings the emulator would otherwise take from the player's
    # pcsx4all.cfg: pinned to X7's defaults unless given, so that results do
    # not change when the player changes a setting in the menu
    env = list(env)
    given = {e.split("=", 1)[0] for e in env}
    for k, cfg, v in (("X7_HALF480", "CFG:half480", "1"), ("X7_HALFWIDTH", "CFG:halfwidth", "0")):
        if k not in given and cfg not in given:
            env.append("%s=%s" % (k, v))
    cmd = "%s/x7pcsx-bench %s %s %s %d %d %d %d %d %s %d %s 2>&1" % (
        REMOTE, q(remote_bin), q(iso), q(state or "-"), frames, warmup,
        repeat, 1 if present else 0, 1 if profile else 0, q(events or "-"),
        load_at, " ".join(env))
    per_run = 120 + (frames + warmup) / 4.0
    r = con.run(cmd, timeout=int(per_run * repeat + 120))
    runs, prof_b64, in_prof, errors = [], [], False, []
    shots, shot_name, shot_b64, mcd = [], None, [], []
    sdir = os.path.join(OUT, "shots", re.sub(r"[^A-Za-z0-9._-]+", "_", label or h),
                        re.sub(r"[^A-Za-z0-9]+", "_", scene if scene and scene != "sweep"
                               else os.path.splitext(os.path.basename(iso))[0])[:50])
    for line in r.output.splitlines():
        line = line.rstrip("\r")
        if line.startswith("SHOT-BEGIN "):
            shot_name, shot_b64 = line.split(" ", 1)[1].strip(), []
            continue
        if line == "SHOT-END" and shot_name:
            try:
                png = ppm_to_png(gzip.decompress(base64.b64decode("".join(shot_b64))))
                os.makedirs(sdir, exist_ok=True)
                path = os.path.join(sdir, os.path.splitext(shot_name)[0] + ".png")
                with open(path, "wb") as f:
                    f.write(png)
                shots.append(path)
            except Exception as e:
                errors.append("shot %s: %s" % (shot_name, e))
            shot_name = None
            continue
        if shot_name:
            shot_b64.append(line)
            continue
        if line == "PROFILE-BEGIN":
            in_prof = True
            continue
        if line == "PROFILE-END":
            in_prof = False
            continue
        if in_prof:
            prof_b64.append(line)
            continue
        m = LINE_RE.match(line)
        if m:
            run = parse_bench_line(m.group(3))
            run["exit"] = int(m.group(2))
            if "seconds" in run and run["seconds"] > 0:
                run["fps"] = run["frames"] / run["seconds"]
            runs.append(run)
        elif line.startswith("[X7 seg] ") and runs:
            seg = parse_bench_line(line.replace("[X7 seg]", ""))
            runs[-1].setdefault("segs", []).append([seg.get("f"), seg.get("s"), seg.get("drawn")])
        elif line.startswith("[fsm-alsa] ") and runs:
            runs[-1].update(parse_bench_line(line[11:]))
        elif line.startswith("[X7 tex4] ") and runs:
            runs[-1].setdefault("tex4", []).append(line[10:])
            print("    tex4:", line[10:])
        elif line.startswith("MCD "):
            mcd.append(line[4:])
        elif line.startswith("[hwstats] "):
            print("   ", line)
        elif line.startswith("[X7 hash] ") and runs:
            runs[-1].setdefault("hashes", []).append(line[10:])
        elif line.startswith("ERROR") or errors or (runs and "fps" not in runs[-1]):
            errors.append(line)
    good = [x for x in runs if "fps" in x]
    res = {"time": time.strftime("%Y-%m-%d %H:%M:%S"), "build": h, "label": label,
           "scene": scene, "iso": iso, "state": state, "load_at": load_at, "env": list(env),
           "frames": frames, "warmup": warmup, "present": present, "runs": runs}
    if good:
        fps = [x["fps"] for x in good]
        res["fps_median"] = statistics.median(fps)
        res["fps_stdev"] = statistics.pstdev(fps) if len(fps) > 1 else 0.0
        res["hashes"] = sorted({"%s/%s" % (x.get("ram"), x.get("vram")) for x in good})
        res["drawn"] = statistics.median([x.get("drawn", 0) for x in good])
        res["cpu_ratio"] = statistics.median([x["cpu"] / x["seconds"] for x in good])
        per = {}
        for k in ("cycles", "instructions", "l1i_miss", "l1d_miss", "branches",
                  "branch_misses", "l1i_access", "l1d_access"):
            vals = [x[k] / x["frames"] for x in good if k in x]
            if vals:
                per[k] = statistics.median(vals)
        if "cycles" in per and "instructions" in per:
            per["ipc"] = per["instructions"] / per["cycles"]
        res["per_frame"] = per
    if errors:
        res["errors"] = errors[-40:]
    if shots:
        res["shots"] = shots
    if mcd:
        res["mcd"] = mcd
    if prof_b64:
        text = gzip.decompress(base64.b64decode("".join(prof_b64))).decode()
        pdir = os.path.join(OUT, "profiles")
        os.makedirs(pdir, exist_ok=True)
        stem = "%s-%s-%s" % (time.strftime("%Y%m%d-%H%M%S"), h,
                             scene or re.sub(r"[^A-Za-z0-9]+", "_", os.path.basename(iso))[:40])
        with open(os.path.join(pdir, stem + ".txt"), "w") as f:
            f.write(text)
        rep, by_fn, total = report_profile(text, os.path.join(d, "pcsx4all.nm"), top,
                                           os.path.join(d, "core.nm"),
                                           os.path.join(d, "libc.nm"))
        with open(os.path.join(pdir, stem + ".report.txt"), "w") as f:
            f.write(rep + "\n")
        res["profile"] = os.path.join(pdir, stem + ".txt")
        res["profile_top"] = {k: round(100.0 * v / total, 2)
                              for k, v in sorted(by_fn.items(), key=lambda kv: -kv[1])[:25]}
        if not quiet:
            print(rep)
    os.makedirs(OUT, exist_ok=True)
    with open(RESULTS, "a") as f:
        f.write(json.dumps(res) + "\n")
    return res


def cmd_bench(args):
    con = connect(args)
    h, d, remote_bin = ensure_build(con, args.build)
    env = args.env + input_env(con, args.input, args.input_file, args.shots, args.shot_every)
    res = bench_once(con, h, d, remote_bin, args.iso, args.state, args.load_at, args.frames,
                     args.warmup, args.repeat, args.present, args.profile, args.events or "",
                     env, args.label, args.top)
    summary = {k: res.get(k) for k in ("build", "label", "fps_median", "fps_stdev", "hashes",
                                         "drawn", "cpu_ratio", "per_frame", "errors", "shots", "mcd")}
    run = next((x for x in res["runs"] if "segs" in x), None)
    if run:
        summary["segs"] = run["segs"]
    summary["fps"] = [round(x["fps"], 2) for x in res["runs"] if "fps" in x]
    print(json.dumps(summary, indent=1))
    return 0 if summary["fps"] else 1


def load_scenes(path):
    with open(path) as f:
        cfg = json.load(f)
    out = []
    for sc in cfg["scenes"]:
        x = dict(cfg.get("defaults", {}))
        x.update(sc)
        out.append(x)
    return out


def fmt_row(res):
    per = res.get("per_frame") or {}
    return "%-8s %8.2f fps  sd %5.2f  drawn %4s  cpu %.2f  Minstr/f %6.2f  Mcyc/f %6.2f  ipc %.3f  %s" % (
        res.get("scene"), res.get("fps_median") or 0, res.get("fps_stdev") or 0,
        res.get("drawn"), res.get("cpu_ratio") or 0, per.get("instructions", 0) / 1e6,
        per.get("cycles", 0) / 1e6, per.get("ipc", 0), ",".join(res.get("hashes") or ["FAILED"]))


def battery_low(con, min_battery):
    """Read /run/x7-battery.state; return (state, message-if-too-low).

    Uses percent_raw, not percent: x7-hwmon's shown percent only moves up
    while a charger is in, so a charger that cannot keep up with a benchmark
    hides the drain (the console ran flat at a shown "36% charging",
    2026-12-17). The raw level reads high on the charger (the cable's
    voltage step), so ask for 10 points more there."""
    # The raw level comes from the battery voltage, which sags under load
    #  and recovers over a few seconds idle: one reading right after a game
    #  can be several points off (38, 31, 34 on three games in a row). Let
    #  it settle, then take the median of five readings a second apart.
    bat = {}
    r = con.run("sleep 3; for i in 1 2 3 4 5; do grep -E '^percent_raw=' /run/x7-battery.state; sleep 1; done; "
                "cat /run/x7-battery.state", timeout=60)
    raws = []
    for line in r.output.splitlines():
        k, _, v = line.strip().partition("=")
        if k == "percent_raw" and len(raws) < 5:
            try:
                raws.append(int(v))
            except ValueError:
                pass
        bat[k] = v
    if raws:
        raw = sorted(raws)[len(raws) // 2]
        bat["percent_raw"] = str(raw)
        bat["percent_raw_samples"] = ",".join(map(str, raws))
    else:
        try:
            raw = int(bat.get("percent_raw") or bat.get("percent") or 100)
        except ValueError:
            raw = 100
    on = bat.get("charger") == "1"
    if raw >= 0 and raw < min_battery + (10 if on else 0):
        return bat, "battery at %d%% (raw%s): stopping (resume with the same command)" % (
            raw, ", on the charger" if on else "")
    return bat, None


def cmd_suite(args):
    con = connect(args)
    h, d, remote_bin = ensure_build(con, args.build)
    scenes = load_scenes(args.scenes)
    if args.only:
        scenes = [s for s in scenes if re.search(args.only, s["name"])]
    label = args.label or h
    print("build %s label %s" % (h, label))
    for sc in scenes:
        if not args.no_battery_check:
            _, low = battery_low(con, args.min_battery)
            if low:
                print(low, flush=True)
                return 1
        env = args.env + list(sc.get("env", [])) + input_env(con, sc.get("input"), sc.get("input_file") and
                                   os.path.join(HERE, sc["input_file"]))
        res = bench_once(con, h, d, remote_bin, sc["iso"], sc.get("state"), sc.get("load_at", 1),
                         args.frames or sc["frames"], sc["warmup"], args.repeat or sc["repeat"],
                         args.present, args.profile, args.events or "", env, label,
                         args.top, scene=sc["name"], quiet=True)
        print(fmt_row(res), flush=True)
        if res.get("errors"):
            print("   errors: %s" % " | ".join(res["errors"][-6:]))
        if args.profile and res.get("profile_top"):
            for k, v in list(res["profile_top"].items())[:args.top_inline]:
                print("      %5.2f%%  %s" % (v, k))


def latest_by_label(label, present=None):
    rows = {}
    with open(RESULTS) as f:
        for line in f:
            r = json.loads(line)
            if r.get("label") != label or not r.get("scene"):
                continue
            if present is not None and bool(r.get("present")) != present:
                continue
            rows[r["scene"]] = r
    return rows


def cmd_compare(args):
    a = latest_by_label(args.base, args.present)
    b = latest_by_label(args.cand, args.present)
    print("%-8s %9s %9s %8s  %s" % ("scene", args.base[:9], args.cand[:9], "change", "notes"))
    ratios = []
    for sc in a:
        if sc not in b:
            continue
        ra, rb = a[sc], b[sc]
        fa, fb = ra.get("fps_median"), rb.get("fps_median")
        if not fa or not fb:
            print("%-8s failed" % sc)
            continue
        fa_runs = [x["fps"] for x in ra["runs"] if "fps" in x]
        fb_runs = [x["fps"] for x in rb["runs"] if "fps" in x]
        sep = min(fb_runs) > max(fa_runs) or max(fb_runs) < min(fa_runs)
        notes = []
        notes.append("separated" if sep else "overlap")
        if ra.get("hashes") != rb.get("hashes"):
            notes.append("HASH CHANGED %s -> %s" % (ra.get("hashes"), rb.get("hashes")))
        ia = (ra.get("per_frame") or {}).get("instructions")
        ib = (rb.get("per_frame") or {}).get("instructions")
        if ia and ib:
            notes.append("instr %+.1f%%" % (100.0 * (ib / ia - 1)))
        ratios.append(fb / fa)
        print("%-8s %9.2f %9.2f %+7.2f%%  %s" % (sc, fa, fb, 100.0 * (fb / fa - 1), ", ".join(notes)))
    if ratios:
        g = 1.0
        for x in ratios:
            g *= x
        g **= 1.0 / len(ratios)
        print("geomean %+.2f%%" % (100.0 * (g - 1)))


def cmd_script(args):
    """push a local shell script to /share/bench and run it with sh"""
    con = connect(args)
    name = "script-" + os.path.basename(args.file)
    with open(args.file, "rb") as f:
        body = f.read().replace(b"\r\n", b"\n")
    with tempfile.TemporaryDirectory() as td:
        tmp = os.path.join(td, name)
        with open(tmp, "wb") as f:
            f.write(body)
        push_gz(con, tmp, name, "644")
    r = con.run("sh %s/%s %s 2>&1" % (REMOTE, name, " ".join(q(a) for a in args.args)),
                timeout=args.timeout)
    print(r.output)


def sweep_summary(res, seg_frames):
    """avg fps, slowest segment's fps and where it starts (timed frames)"""
    run = next((x for x in res["runs"] if "fps" in x), None)
    if not run:
        return None
    segs = [s for s in run.get("segs", []) if s[1]]
    live = [s for s in segs if (s[2] or 0) > 0] or segs
    slow = min(live, key=lambda s: seg_frames / s[1]) if live else None
    return {"fps": run["fps"], "drawn": run.get("drawn"),
            "min_fps": seg_frames / slow[1] if slow else None,
            "min_at": (slow[0] - seg_frames) if slow else None,
            "segs": [[s[0], round(seg_frames / s[1], 1), s[2]] for s in segs]}


def cmd_sweep(args):
    """every game from boot, headless, no input: average and slowest stretch"""
    con = connect(args)
    h, d, remote_bin = ensure_build(con, args.build)
    # not ls: the console's shell colours its output
    r = con.run("for f in %s/*; do echo \"${f##*/}\"; done" % q(args.dir), timeout=30)
    games = [g.strip() for g in r.output.splitlines()
             if re.search(r"\.(pbp|cue|chd|iso|img|m3u|ecm)$", g.strip(), re.I)]
    if args.only:
        games = [g for g in games if re.search(args.only, g, re.I)]
    out = os.path.join(OUT, "sweep-%s.jsonl" % (args.label or h))
    done = set()
    if os.path.exists(out):
        with open(out) as f:
            done = {json.loads(l)["game"] for l in f}
    print("build %s, %d games, %s" % (h, len(games), out), flush=True)
    for g in games:
        if g in done:
            continue
        bat, low = battery_low(con, args.min_battery)
        if low:
            print(low, flush=True)
            return
        t0 = time.monotonic()
        stem = os.path.splitext(g)[0]
        gfile = args.inputs and os.path.join(args.inputs, stem + ".txt")
        if gfile and os.path.exists(gfile):
            ienv = input_env(con, None, gfile, args.shots, args.shot_every)
        else:
            ienv = input_env(con, args.input, args.input_file, args.shots, args.shot_every)
        for attempt in range(10):
            res = bench_once(con, h, d, remote_bin, "%s/%s" % (args.dir, g), None, 1,
                         args.frames, args.warmup, 1, False, False, "none",
                         ["X7_BENCH_SEG=%d" % args.seg] + args.env + ienv, args.label or "sweep",
                         10, scene="sweep", quiet=True)
            # an earlier run, cut off on the PC side, still finishing
            if any("another benchmark is running" in e for e in res.get("errors") or []):
                time.sleep(20)
                continue
            break
        sm = sweep_summary(res, args.seg)
        row = {"game": g, "build": h, "warmup": args.warmup, "frames": args.frames,
               "seg": args.seg, "summary": sm, "errors": res.get("errors"),
               "exit": [x.get("exit") for x in res["runs"]],
               "battery": bat.get("percent"), "battery_raw": bat.get("percent_raw"),
               "charger": bat.get("charger"),
               "input": [e for e in ienv if e.startswith("X7_BENCH_INPUT")],
               "shots": res.get("shots")}
        with open(out, "a") as f:
            f.write(json.dumps(row) + "\n")
        if sm:
            print("%-58s avg %6.1f  min %6.1f @%5d  drawn %4s  (%.0f s, battery %s%% raw%s)" % (
                g[:58], sm["fps"], sm["min_fps"] or 0, sm["min_at"] or 0,
                sm["drawn"], time.monotonic() - t0, bat.get("percent_raw"),
                " charging" if bat.get("charger") == "1" else ""), flush=True)
        else:
            print("%-58s FAILED exit=%s  (%.0f s)" % (g[:58], row["exit"],
                  time.monotonic() - t0), flush=True)


def cmd_push(args):
    con = connect(args)
    h, d, remote_bin = ensure_build(con, args.build)
    print(remote_bin)


def cmd_pushrun(args):
    """push a local program to /share/bench and run it there"""
    con = connect(args)
    name = "tool-" + os.path.basename(args.file)
    push_gz(con, args.file, name, "755")
    r = con.run("cd %s && ./%s %s 2>&1" % (REMOTE, name, " ".join(q(a) for a in args.args)),
                timeout=args.timeout)
    print(r.output)
    return r.status


def cmd_run(args):
    con = connect(args)
    r = con.run(args.command, timeout=args.timeout)
    sys.stdout.write(r.output + "\n")
    return r.status


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="the console's serial port (default $X7PERF_PORT)")
    ap.add_argument("--net", default="auto", choices=("auto", "on", "off"))
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("push")
    p.add_argument("--build")
    p.set_defaults(fn=cmd_push)

    p = sub.add_parser("pushrun", help="push a local program and run it")
    p.add_argument("file")
    p.add_argument("args", nargs="*")
    p.add_argument("--timeout", type=int, default=300)
    p.set_defaults(fn=cmd_pushrun)

    p = sub.add_parser("bench")
    p.add_argument("--build", help="build hash (default: the latest)")
    p.add_argument("--iso", required=True, help="the game on the console")
    p.add_argument("--state", help="a PCSX4ALL save state on the console")
    p.add_argument("--frames", type=int, default=1800)
    p.add_argument("--warmup", type=int, default=120)
    p.add_argument("--repeat", type=int, default=3)
    p.add_argument("--present", action="store_true", help="draw to the screen too")
    p.add_argument("--profile", action="store_true", help="sample the last run")
    p.add_argument("--events", help="counter names, comma-separated, or none")
    p.add_argument("--load-at", type=int, default=1, help="vsync to load the state at")
    p.add_argument("--env", action="append", default=[], help="NAME=VALUE for the emulator")
    p.add_argument("--label", default="")
    p.add_argument("--top", type=int, default=40)
    p.add_argument("--input", help="X7_BENCH_INPUT script (items separated by commas)")
    p.add_argument("--input-file", help="a local input script file")
    p.add_argument("--shots", help="frames to keep the picture of, comma-separated")
    p.add_argument("--shot-every", type=int, help="keep the picture every N frames")
    p.set_defaults(fn=cmd_bench)

    p = sub.add_parser("suite", help="run the scenes file")
    p.add_argument("--build")
    p.add_argument("--scenes", default=os.path.join(HERE, "scenes.json"))
    p.add_argument("--only", help="regex on scene names")
    p.add_argument("--frames", type=int)
    p.add_argument("--repeat", type=int)
    p.add_argument("--present", action="store_true")
    p.add_argument("--profile", action="store_true")
    p.add_argument("--events")
    p.add_argument("--env", action="append", default=[])
    p.add_argument("--label")
    p.add_argument("--top", type=int, default=40)
    p.add_argument("--top-inline", type=int, default=12)
    p.add_argument("--min-battery", type=int, default=20,
                   help="stop below this raw battery level (+10 on the charger)")
    p.add_argument("--no-battery-check", action="store_true")
    p.set_defaults(fn=cmd_suite)

    p = sub.add_parser("compare", help="two labels' latest suite results")
    p.add_argument("base")
    p.add_argument("cand")
    p.add_argument("--present", action="store_true", default=None)
    p.set_defaults(fn=cmd_compare)

    p = sub.add_parser("sweep", help="every game from boot: average and slowest stretch")
    p.add_argument("--build")
    p.add_argument("--dir", default="/share/roms/psx")
    p.add_argument("--only", help="regex on file names")
    p.add_argument("--warmup", type=int, default=300)
    p.add_argument("--frames", type=int, default=4500)
    p.add_argument("--seg", type=int, default=300)
    p.add_argument("--min-battery", type=int, default=20,
                   help="stop below this battery %% when not on the charger")
    p.add_argument("--input", help="X7_BENCH_INPUT script (items separated by commas)")
    p.add_argument("--input-file", help="a local input script file")
    p.add_argument("--shots", help="frames to keep the picture of, comma-separated")
    p.add_argument("--shot-every", type=int, help="keep the picture every N frames")
    p.add_argument("--inputs", help="folder of per-game scripts, <file name without extension>.txt")
    p.add_argument("--env", action="append", default=[])
    p.add_argument("--label")
    p.set_defaults(fn=cmd_sweep)

    p = sub.add_parser("script", help="run a local shell script on the console")
    p.add_argument("file")
    p.add_argument("args", nargs="*")
    p.add_argument("--timeout", type=int, default=300)
    p.set_defaults(fn=cmd_script)

    p = sub.add_parser("run")
    p.add_argument("command")
    p.add_argument("--timeout", type=int, default=60)
    p.set_defaults(fn=cmd_run)

    args = ap.parse_args()
    sys.exit(args.fn(args) or 0)


if __name__ == "__main__":
    main()
