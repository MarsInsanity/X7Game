"""sigrun.py <INT|TERM|HUP|KILL> <marker> <stdout file> <stderr file> <command...>

Starts the command with the default signal dispositions (a job that the
shell's "&" starts has SIGINT ignored, and a shell cannot trap what was
ignored on entry: x7-bench is meant to be started in the foreground of the
serial shell), waits until <marker> shows in its stdout (10 s at most),
sends it the signal, and prints its exit status (or -N for death by signal).
Exit 0 when that worked, 2 when the marker never came.
"""
import os
import signal
import subprocess
import sys
import time

sig = getattr(signal, "SIG" + sys.argv[1])
marker = sys.argv[2].encode()
with open(sys.argv[3], "wb") as out, open(sys.argv[4], "wb") as err:
    p = subprocess.Popen(sys.argv[5:], stdout=out, stderr=err, stdin=subprocess.DEVNULL,
                         preexec_fn=lambda: [signal.signal(s, signal.SIG_DFL) for s in
                                             (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)])
    end = time.time() + 10
    seen = False
    while time.time() < end and p.poll() is None:
        if marker in open(sys.argv[3], "rb").read() or marker in open(sys.argv[4], "rb").read():
            seen = True
            break
        time.sleep(0.05)
    if seen:
        time.sleep(0.5)
    if not seen:
        p.kill()
        p.wait()
        print("no marker")
        sys.exit(2)
    os.kill(p.pid, sig)
    try:
        print(p.wait(timeout=10))
    except subprocess.TimeoutExpired:
        p.kill()
        p.wait()
        print("hung")
        sys.exit(3)
