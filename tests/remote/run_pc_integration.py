"""Drive the real x7-remoted with the PC library (x7remote.py): the two
sides' contract, end to end on the host. argv: <scratch root> <daemon
binary>. Run by the suite's run-tests.sh; by hand the same way, with a fake
scratch root and a daemon built from br2-external/package/x7-remote/src."""
import os, socket, subprocess, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "..", "..", "tools", "remote"))
import x7remote

T, DBIN = sys.argv[1], sys.argv[2]
with socket.socket() as s:	# a free port: other runs may go on beside this
    s.bind(("127.0.0.1", 0))
    PORT = s.getsockname()[1]

def w(path, text):
    with open(path, "w") as f:
        f.write(text)

os.makedirs(T + "/fb", exist_ok=True)
os.makedirs(T + "/run", exist_ok=True)
os.makedirs(T + "/boot", exist_ok=True)
os.makedirs(T + "/bin", exist_ok=True)
w(T + "/fb/bits_per_pixel", "16\n")
w(T + "/fb/stride", "1280\n")
w(T + "/fb/pan", "0,0\n")
with open(T + "/fb/fb0", "wb") as f:
    f.write(bytes(1280 * 960))
w(T + "/boot/devopts", "usb_shell=on\n")
w(T + "/boot/security", "child=0\n")
# the launcher the daemon execs: it records its own argv and writes the
# info file the daemon waits for, the way x7-launch does
w(T + "/bin/x7-launch", "#!/bin/sh\n"
  'printf "%s\\n" "$@" > "$0.args"\n'
  ': > "' + T + '/run/emu.info"\n')
os.chmod(T + "/bin/x7-launch", 0o755)
# the daemon reads a system's core from systems.txt and checks it is
# installed (libretro/<core>_libretro.so), as the frontend does
os.makedirs(T + "/libretro", exist_ok=True)
open(T + "/libretro/mgba_libretro.so", "wb").close()
w(T + "/systems.txt", "# folder cores\ngba mgba\n")
env = dict(os.environ)
env.update(X7R_FAKE_FB=T + "/fb", X7R_STATE=T + "/run/x7-remote.state",
           X7R_BENCH_LOCK=T + "/run/x7-bench.lock",
           X7R_DEVOPS=T + "/boot/devopts", X7R_SECURITY=T + "/boot/security",
           X7R_BATTERY=T + "/run/battery", X7R_EMU_INFO=T + "/run/emu.info",
           X7R_EMU_LOG=T + "/run/emu.log", X7R_LAUNCH=T + "/bin/x7-launch",
           X7R_ROMS=T + "/share/roms", X7R_SYSTEMS=T + "/systems.txt",
           X7R_LIBRETRO=T + "/libretro",
           X7R_FAKE_UINPUT=T + "/run/inj",
           X7R_TEST_BIND="127.0.0.1:%d" % PORT, X7R_TEST_LIFETIME="120")
pid = subprocess.Popen([DBIN], env=env)
bad = 0

def check(ok, what):
    global bad
    print(("ok: " if ok else "FAIL: ") + what)
    if not ok:
        bad += 1

def first_connect():
    """Retried until the daemon listens, 10 s at most."""
    end = time.monotonic() + 10
    while True:
        r = x7remote.Remote(host="127.0.0.1", tcp_port=PORT, pc_host="any")
        try:
            r.connect()
            return r
        except x7remote.RemoteError:
            r.close()
            if pid.poll() is not None or time.monotonic() > end:
                raise
            time.sleep(0.05)

try:
    r = first_connect()
    f = r.shot()
    check(f.w == 640 and f.h == 480 and len(f.pixels) == 640 * 480 * 2,
          "shot(): a full frame from the library")
    check(all(b == 0 for b in f.pixels), "shot(): the black page")
    st = r.frame_stats()
    check("dirty" in st and int(st["dirty"]) == 0,
          "frame_stats(): the dirty count is there")
    # LAUNCH: the daemon execs x7-launch <core> <path> and answers when the
    # info file is there; the PC side waits on that reply, not the shell
    check(r.launch("gba", "sport.gba", timeout=40), "launch(): answered")
    with open(T + "/bin/x7-launch.args") as fh:
        argv = fh.read().split()
    check(argv == ["mgba", T + "/share/roms/gba/sport.gba"],
          "launch(): x7-launch got <core> <path> (%s)" % " ".join(argv))
    # one tile changes while wait_change is watching: it starts with a
    # SHOT as the base, so the change must happen after it
    import threading

    def poke():
        time.sleep(0.5)
        with open(T + "/fb/fb0", "r+b") as fh:
            fh.seek(100 * 1280 + 200 * 2)
            fh.write(b"\xcd\xab" * 60)
    threading.Thread(target=poke).start()
    took = r.wait_change(6.0, thr=1)
    check(took is not None, "wait_change(): the daemon's dirty count fired")
    r.stream(True, fps=15)
    time.sleep(2.0)
    st = r.frame_stats()
    # the fps is a 10-second average, so a just-started stream may read 0;
    # what must be true is that the stream moved bytes
    check(int(st["bytes"]) > 0 and "fps" in st,
          "frame_stats(): the stream's bytes and fps")
    got = 0
    stop_poke = threading.Event()

    def poke_loop():
        o = 300 * 1280 + 8 * 2
        while not stop_poke.is_set():
            time.sleep(0.4)
            with open(T + "/fb/fb0", "r+b") as fh:
                fh.seek(o)
                fh.write(b"\x11\x22")
                o += 2
                if o > 340 * 1280:
                    o = 300 * 1280 + 8 * 2
    pt = threading.Thread(target=poke_loop, daemon=True)
    pt.start()
    for fr in r.frames(1.0):
        got += 1
        if got >= 2:
            break
    stop_poke.set()
    pt.join(2)
    check(got >= 1, "frames(): the stream sends blocks")
    r.stream(False)
    r.press("b", ms=40)
    with open(T + "/run/inj", "rb") as fh:
        ev = fh.read()
    check(len(ev) > 0, "press(): events went through inject.c")
    r.press("left", ms=40)
    st = r.state()
    check(st.get("gate") == "on" and st.get("stream") is False,
          "state(): the flat facts (serial side optional)")
    r.close()
    # the gate off closes the library's next use
    w(T + "/boot/devopts", "usb_shell=off\n")
    os.kill(pid.pid, 10)  # SIGUSR1
    time.sleep(0.6)
    try:
        r2 = x7remote.Remote(host="127.0.0.1", tcp_port=PORT, pc_host="any")
        r2.connect()
        check(False, "the gate off: the PC library refused")
        r2.close()
    except x7remote.RemoteError as e:
        # a daemon that died would refuse too
        check(pid.poll() is None,
              "the gate off: the PC library refused, the daemon still runs (%s)" %
              str(e).splitlines()[0][:60])
finally:
    pid.terminate()
    time.sleep(0.3)
    pid.kill()
print("== integration %s ==" % ("FAILED" if bad else "passed"))
sys.exit(1 if bad else 0)
