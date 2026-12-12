# SPDX-License-Identifier: GPL-3.0-or-later
"""A fake console for the performance harness' tests: a REAL interactive
shell (bash, dash or BusyBox ash) on a pty, with the console's prompt
(`x7game:~# `), and a fake `x7-bench` in its PATH that speaks the interface
of docs/PERF-HARNESS.md (--info, --list, --rm, --receive, the benchmark with
its baseline, run and summary lines).

              PC side                              console side
  x7perf --pyserial--> slave B  <-relay->  master A --> cooked tty --> shell

The shell sits behind a cooked tty (echo, line editing, Ctrl-C) as on the
console; x7perf opens the other pty with pyserial like a USB serial port.
`freeze()` makes the console go silent (powered off / shell stuck).

The fake's "cores" are text files of KEY=VALUE lines that decide what it
reports: FPS, JITTER, INSTR, CYCLES (per frame), STARTUP (instructions of
start-up), MHZ, TEMP, CHARGER, SLEEP (seconds before it answers), FAIL
(every run fails), FAILRUN (that run fails).
"""
import fcntl
import os
import select
import shutil
import signal
import stat
import subprocess
import tempfile
import termios
import threading
import time

FAKE_BENCH = r'''#!/usr/bin/env python3
import hashlib, json, os, re, socket, sys, time
BENCH = os.environ["X7_BENCH_DIR"]
BIND = os.environ.get("X7_BENCH_BIND", "127.0.0.1")
NAME_OK = re.compile(r"^[A-Za-z0-9_+][A-Za-z0-9._+-]{0,63}$")


def out(o):
    print(json.dumps(o)); sys.stdout.flush()


def fail(st, msg):
    out({"error": msg}); sys.stderr.write("x7-bench: %s\n" % msg); sys.exit(st)


def system(kv):
    return {"nzclk_mhz": int(kv.get("MHZ", "900")), "cpufreq_khz": None,
            "battery": {"percent": 80, "charging": kv.get("CHARGER", "off") == "on",
                        "charger": kv.get("CHARGER", "off") == "on"},
            "temp_c": float(kv["TEMP"]) if "TEMP" in kv else None,
            "mem_available_kb": 90000, "loadavg": "0.1 0.1 0.1", "kernel": "6.19",
            "version": "test", "fb_hwscale": False, "pmu": "mips/74K"}


def resolve(name):
    if "/" in name:
        return name if os.path.isfile(name) else None
    p = os.path.join(BENCH, name)
    return p if os.path.isfile(p) else None


def stats(xs, fmt="%.2f"):
    xs = sorted(xs); n = len(xs)
    med = xs[n // 2] if n % 2 else (xs[n // 2 - 1] + xs[n // 2]) / 2
    mean = sum(xs) / n
    sd = (sum((x - mean) ** 2 for x in xs) / (n - 1)) ** 0.5 if n > 1 else 0.0
    return {"median": float(fmt % med), "min": float(fmt % xs[0]),
            "max": float(fmt % xs[-1]), "stddev": float(fmt % sd)}


a = sys.argv[1:]
if not a:
    sys.exit(2)
if a[0] == "--info":
    out({"info": True, "dir": BENCH, "storage": "X7DATA", "system": system({}),
         "running": None}); sys.exit(0)
if a[0] == "--list":
    fs = [{"name": n, "bytes": os.path.getsize(os.path.join(BENCH, n))}
          for n in sorted(os.listdir(BENCH)) if os.path.isfile(os.path.join(BENCH, n))]
    out({"dir": BENCH, "storage": "X7DATA", "free_kb": 1000, "files": fs}); sys.exit(0)
if a[0] == "--rm":
    if not NAME_OK.match(a[1]) or not os.path.isfile(os.path.join(BENCH, a[1])):
        fail(1, "no such file: %s" % a[1])
    os.unlink(os.path.join(BENCH, a[1])); out({"removed": a[1]}); sys.exit(0)
if a[0] == "--receive":
    name = a[1]
    if not NAME_OK.match(name):
        fail(2, "bad file name")
    o = {"--port": "5000", "--timeout": "60"}
    for i in range(2, len(a), 2):
        o[a[i]] = a[i + 1]
    if os.path.exists(os.path.join(os.environ["FAKE_WORK"], "nc-down")):
        fail(1, "usb0 is not up at %s (USB debug shell off, or no network function)" % BIND)
    size = int(o["--size"]) if "--size" in o else None
    cap = size if size is not None else 128 << 20
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((BIND, int(o["--port"]))); s.listen(1); s.settimeout(int(o["--timeout"]))
    print("X7B-LISTENING"); sys.stdout.flush()
    t0 = time.time()
    try:
        c, _ = s.accept()
    except socket.timeout:
        fail(1, "nothing arrived within %s s" % o["--timeout"])
    with open(os.path.join(os.environ["FAKE_WORK"], "peer"), "w") as f:
        f.write(c.getpeername()[0])
    data = b""
    while len(data) <= cap:
        b = c.recv(65536)
        if not b:
            break
        data += b
    if len(data) > cap:
        fail(1, "more than %d bytes arrived: refused" % cap)
    if size is not None and len(data) != size:
        fail(1, "got %d bytes, expected %d" % (len(data), size))
    sha = hashlib.sha256(data).hexdigest()
    if "--sha256" in o and o["--sha256"] != sha:
        fail(1, "sha256 mismatch: got %s" % sha)
    tmp = os.path.join(BENCH, ".recv.%d" % os.getpid())
    with open(tmp, "wb") as f:
        # a console that stores something else than it reports (a bad card, a
        # bug): the PC must not take its word for it
        f.write(data + b"X" if os.path.exists(os.path.join(os.environ["FAKE_WORK"], "recv-corrupt")) else data)
    os.rename(tmp, os.path.join(BENCH, name))
    out({"received": name, "bytes": len(data), "sha256": sha,
         "seconds": round(time.time() - t0, 2)})
    sys.exit(0)

# the benchmark
o = {"frames": 1800, "repeat": 3, "counters": False, "present": False}
i = 0
while i < len(a):
    if a[i] in ("--core", "--content", "--state"):
        o[a[i][2:]] = a[i + 1]; i += 2
    elif a[i] in ("--frames", "--repeat"):
        v = int(a[i + 1])
        if (a[i] == "--frames" and not 10 <= v <= 1000000) or (a[i] == "--repeat" and not 1 <= v <= 20):
            fail(2, "%s out of range" % a[i])
        o[a[i][2:]] = v; i += 2
    elif a[i] in ("--counters", "--present", "--no-pause-frontend"):
        o[a[i][2:].replace("-", "_")] = True; i += 1
    else:
        fail(2, "unknown option %s" % a[i])
for k in ("core", "content"):
    if k not in o:
        fail(2, "--%s is required" % k)
core = resolve(o["core"])
if core is None:
    fail(1, "core not found: %s" % o["core"])
if resolve(o["content"]) is None:
    fail(1, "content not found: %s" % o["content"])
if "state" in o and resolve(o["state"]) is None:
    fail(1, "state not found: %s" % o["state"])
with open(core) as f:
    kv = dict(l.strip().split("=", 1) for l in f if "=" in l)
sys.stderr.write("x7-bench: retroarch -L %s\n" % core)
if "SLEEP" in kv:
    time.sleep(float(kv["SLEEP"]))
fps0 = float(kv.get("FPS", "60")); jit = float(kv.get("JITTER", "0.3"))
ins_f = float(kv.get("INSTR", "4000000")); cyc_f = float(kv.get("CYCLES", "8000000"))
startup = float(kv.get("STARTUP", "100000000"))


def counters(frames):
    ins = startup + ins_f * frames; cyc = 2 * startup + cyc_f * frames
    return {"cycles": int(cyc), "instructions": int(ins), "branches": int(ins * 0.15),
            "branch_misses": int(ins * 0.004), "l1i_access": int(ins * 0.5),
            "l1i_miss": int(ins * 0.002), "l1d_access": int(ins * 0.3),
            "l1d_miss": int(ins * 0.006)}


frames, repeat = o["frames"], o["repeat"]
bf = 0
if o["counters"] and frames >= 120:
    bf = 59
    print(json.dumps({"baseline": True, "frames": bf, "seconds": 1.0,
                      "counters": counters(bf)}))
fpss, secs = [], []
good = bad = 0
for r in range(1, repeat + 1):
    fr = frames - 1
    if "FAIL" in kv or str(r) == kv.get("FAILRUN"):
        bad += 1
        print(json.dumps({"run": r, "core": core, "content": o["content"], "frames": frames,
                          "exit": 139, "error": "retroarch failed: core crashed"}))
        continue
    fps = fps0 + jit * ((((r - 1) * 7919 + int(fps0 * 10)) % 11) - 5) / 5.0
    good += 1
    fpss.append(fps); secs.append(fr / fps)
    d = {"run": r, "core": core, "content": o["content"], "frames": fr,
         "seconds": round(fr / fps, 4), "fps": round(fps, 2), "cpu_seconds": round(fr / fps, 4),
         "timing": "runloop", "exit": 0}
    if o["counters"]:
        d["counters"] = counters(fr)
    print(json.dumps(d))
s = {"summary": True, "runs": good, "failed": bad, "core": core, "content": o["content"],
     "frames": frames, "state": "state" in o, "present": o["present"], "timing": "runloop"}
if good:
    s["fps"] = stats(fpss); s["seconds"] = stats(secs, "%.4f")
    if bf:
        c1, c2 = counters(100), counters(200)
        s["counters_per_frame"] = {k: round((c2[k] - c1[k]) / 100.0, 1) for k in c1}
s["system"] = system(kv)
print(json.dumps(s)); sys.stdout.flush()
sys.exit(0 if good else 1)
'''

FAKE_BASE64 = r'''#!/bin/sh
# base64 that can be made to corrupt what it decodes (file b64-corrupt)
if [ -e "$FAKE_WORK/b64-corrupt" ] && [ "$1" = -d ]; then
	# one byte more at the end: the data ALWAYS differs (replacing a byte
	# with X left a file that began with X as it was: a flaky test)
	/usr/bin/base64 -d; printf X
	exit 0
fi
exec /usr/bin/base64 "$@"
'''


def _script(path, text):
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)


def available_shells():
    """[(name, argv)] of the shells the tests run under."""
    out = []
    for name in ("bash", "dash"):
        p = shutil.which(name)
        if p:
            out.append((name, [p, "--norc", "--noprofile", "-i"] if name == "bash"
                        else [p, "-i"]))
    bb = os.environ.get("X7PERF_TEST_BUSYBOX") or shutil.which("busybox")
    if bb and os.access(bb, os.X_OK):
        out.append(("busybox", [bb, "sh", "-i"]))
    return out


def busybox_follows_path():
    """Does the BusyBox of available_shells() run a program found first on
    the PATH (the plain package, as the console's) instead of its own applet
    (busybox-static)? Only then can a stand-in base64 in the PATH be seen."""
    bb = os.environ.get("X7PERF_TEST_BUSYBOX") or shutil.which("busybox")
    if not bb or not os.access(bb, os.X_OK):
        return False
    d = tempfile.mkdtemp(prefix="x7perf-bbpath.")
    try:
        _script(os.path.join(d, "uname"), "#!/bin/sh\necho stub\n")
        p = subprocess.run([bb, "sh", "-c", "uname"], cwd="/", capture_output=True, text=True,
                           env={"PATH": "%s:/usr/bin:/bin" % d}, timeout=30)
        return p.stdout.strip() == "stub"
    finally:
        shutil.rmtree(d, ignore_errors=True)


class FakeConsole:
    def __init__(self, work, shell_argv, ps1="x7game:~# "):
        self.work = work
        self.bin = os.path.join(work, "bin")
        self.bench_dir = os.path.join(work, "bench")
        os.makedirs(self.bin, exist_ok=True)
        os.makedirs(self.bench_dir, exist_ok=True)
        _script(os.path.join(self.bin, "x7-bench"), FAKE_BENCH)
        _script(os.path.join(self.bin, "base64"), FAKE_BASE64)
        self.shell_argv = shell_argv
        self.frozen = False
        self.stop = False
        # the console's tty
        self.ma, self.sa = os.openpty()
        # the PC's serial port
        self.mb, self.sb = os.openpty()
        self.port = os.ttyname(self.sb)
        attr = termios.tcgetattr(self.sb)
        attr[3] &= ~(termios.ECHO | termios.ICANON)
        termios.tcsetattr(self.sb, termios.TCSANOW, attr)
        env = {"PATH": "%s:/usr/local/bin:/usr/bin:/bin" % self.bin, "PS1": ps1,
               "PS2": "> ", "HOME": work, "FAKE_WORK": work, "TERM": "dumb",
               "LC_ALL": "C", "X7_BENCH_DIR": self.bench_dir, "X7_BENCH_BIND": "127.0.0.1"}
        sa = self.sa

        def child():
            fcntl.ioctl(0, termios.TIOCSCTTY, 0)
            # init starts the console's shell with default signals; a test
            # started as a background job of a script (as tests/run.sh does)
            # has SIGINT and SIGQUIT ignored, and the shell and everything it
            # runs would inherit that: Ctrl-C could not stop anything
            for sig in (signal.SIGINT, signal.SIGQUIT, signal.SIGTSTP, signal.SIGTTIN,
                        signal.SIGTTOU):
                signal.signal(sig, signal.SIG_DFL)

        self.proc = subprocess.Popen(shell_argv, stdin=sa, stdout=sa, stderr=sa, env=env,
                                     cwd=work, start_new_session=True, preexec_fn=child)
        self.relay = threading.Thread(target=self._relay, daemon=True)
        self.relay.start()
        # The real console's shell has been up for a long time: let this one
        # start (a Ctrl-C while bash is still setting up would kill it). Not by
        # waiting a while: wait for its prompt, then make it run a command and
        # wait for that and for the next prompt.
        self._wait_for(b"x7game:~# ", 60)
        os.write(self.sb, b"printf 'X7READY%s\\n' ok\r\n")
        self._wait_for(b"X7READYok\n", 60)
        self._wait_for(b"x7game:~# ", 60)

    def _wait_for(self, text, timeout):
        """Read what the shell says (the PC side of the line) until `text`
        has come after everything read before; a generous bound, not a delay."""
        seen = getattr(self, "_seen", b"")
        end = time.monotonic() + timeout
        while text not in seen and time.monotonic() < end:
            if select.select([self.sb], [], [], 0.1)[0]:
                seen += os.read(self.sb, 4096)
        if text not in seen:
            raise RuntimeError("the fake console's shell did not say %r: %r" % (text, seen))
        self._seen = seen.split(text, 1)[1]

    def _relay(self):
        while not self.stop:
            try:
                r, _, _ = select.select([self.ma, self.mb], [], [], 0.1)
            except (OSError, ValueError):
                return
            for fd in r:
                try:
                    data = os.read(fd, 4096)
                except OSError:
                    return
                if not data or self.frozen:
                    continue
                other = self.mb if fd == self.ma else self.ma
                try:
                    os.write(other, data)
                except OSError:
                    return

    def freeze(self, on=True):
        self.frozen = on

    def flag(self, name, on=True):
        p = os.path.join(self.work, name)
        if on:
            with open(p, "w"):
                pass
        elif os.path.exists(p):
            os.unlink(p)

    def close(self):
        self.stop = True
        try:
            os.killpg(self.proc.pid, signal.SIGKILL)
        except OSError:
            pass
        self.proc.wait()
        self.relay.join(1)
        for fd in (self.ma, self.sa, self.mb, self.sb):
            try:
                os.close(fd)
            except OSError:
                pass
