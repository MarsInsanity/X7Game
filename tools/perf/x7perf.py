#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""x7perf - the PC side of X7 Game's on-device performance harness
(docs/PERF-HARNESS.md is the contract with the console's side).

A library (Console) and a small command line:

  x7perf.py ports                       list the serial ports
  x7perf.py info                        x7-bench --info (is the console alive?)
  x7perf.py run "uname -a"              one command on the console's root shell
  x7perf.py push core.so [--name N]     copy a file into /share/bench (sha256 checked)
  x7perf.py bench --core C --content R [--state S] [--frames N] [--repeat R] [--counters]
  x7perf.py bridge COM5 --listen 127.0.0.1:7777   serial -> TCP (WSL, see the docs)

Screenshots of the screen: x7shot.py (docs/PERF-HARNESS.md section 10).

Global options: --port (COMx, /dev/ttyACM0, or a pyserial URL such as
socket://127.0.0.1:7777; default: $X7PERF_PORT, else the only USB serial
port), --baud, --host (the console's USB network address), --net
auto|off|on, -v.

Needs Python 3.8+ and pyserial (`python -m pip install pyserial`); nothing else.
"""
import argparse
import base64
import hashlib
import hmac
import ipaddress
import json
import os
import re
import secrets
import shlex
import socket
import sys
import threading
import time

DEFAULT_PROMPT = rb"[^\r\n]*[#$] $"
DEFAULT_HOST = "10.77.0.2"
DEFAULT_PC_HOST = "10.77.0.1"
DEFAULT_NC_PORT = 5000
MAX_LINE = 3000		# the console's tty holds 4095 bytes per line
NAME_RE = re.compile(r"^[A-Za-z0-9_+][A-Za-z0-9._+-]{0,63}$")	# x7-bench's file names


class X7PerfError(Exception):
    pass


class ConsoleTimeout(X7PerfError):
    """A command did not finish in time (the console was interrupted)."""

    def __init__(self, msg, partial=""):
        X7PerfError.__init__(self, msg)
        self.partial = partial


class ConsoleLost(X7PerfError):
    """No prompt could be got back (powered off, shell stuck, wrong port)."""


class CommandFailed(X7PerfError):
    def __init__(self, cmd, status, output):
        X7PerfError.__init__(self, "%s: exit status %d: %s" %
                             (cmd, status, output.strip()[-400:]))
        self.cmd, self.status, self.output = cmd, status, output


class PushError(X7PerfError):
    pass


class PushMismatch(PushError):
    """What the console holds is not what was sent (its sha256 differs)."""


class BenchError(X7PerfError):
    pass


def q(s):
    """Quote for the console's shell."""
    return shlex.quote(str(s))


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for blk in iter(lambda: f.read(1 << 20), b""):
            h.update(blk)
    return h.hexdigest()


_ANSI = re.compile(rb"\x1b\[[0-?]*[ -/]*[@-~]"		# CSI: ESC[6n, ESC[?2004h, colours...
                   rb"|\x1b\][^\x07\x1b]*(?:\x07|\x1b\\)"		# OSC: a window title
                   rb"|\x1b[()][0-9A-Za-z]|\x1b[=>78cDEHMNO]")	# a few two-byte ones


def strip_ansi(buf):
    """`buf` (bytes) without terminal control sequences."""
    return _ANSI.sub(b"", buf)


def safe_name(name):
    """A file name x7-bench accepts (letters, digits and . _ + -, at most 64,
    not starting with . or -), made from any string: the end of it is kept."""
    n = re.sub(r"[^A-Za-z0-9._+-]", "_", name)
    n = n[-64:].lstrip(".-") or "file"
    return n


def last_json(text):
    """The last line of `text` that is a JSON object, as a dict (or None)."""
    for line in reversed(text.splitlines()):
        s = line.strip()
        if s.startswith("{") and s.endswith("}"):
            try:
                obj = json.loads(s)
            except ValueError:
                continue
            if isinstance(obj, dict):
                return obj
    return None


# ------------------------------------------------------------------ serial


BRIDGE_HELLO = b"X7PERF-BRIDGE "		# the first line of a bridge client: + the token
BRIDGE_OK = b"X7PERF-BRIDGE-OK\n"
BRIDGE_TOKEN_FILE = os.path.join(os.path.expanduser("~"), ".x7perf-bridge-token")
HELLO_TIMEOUT = 5.0		# seconds a bridge client has to say its token


def bridge_token(explicit=None, token_file=None):
    """The bridge's token: given, else $X7PERF_BRIDGE_TOKEN, else the first
    line of the token file ($X7PERF_BRIDGE_TOKEN_FILE or ~/.x7perf-bridge-token);
    None when there is none."""
    if explicit:
        return explicit.strip()
    env = os.environ.get("X7PERF_BRIDGE_TOKEN")
    if env:
        return env.strip()
    path = token_file or os.environ.get("X7PERF_BRIDGE_TOKEN_FILE") or BRIDGE_TOKEN_FILE
    try:
        with open(path) as f:
            return f.readline().strip() or None
    except OSError:
        return None


class SerialLink:
    """A pyserial port (COMx, /dev/ttyACM0 or a URL like socket://h:p, which
    is x7perf's own bridge and needs its token)."""

    def __init__(self, port, baud=115200, token=None, token_file=None):
        try:
            import serial
        except ImportError:
            raise X7PerfError("pyserial is not installed: python -m pip install pyserial")
        tok = None
        if port.startswith("socket://"):
            tok = bridge_token(token, token_file)
            if not tok:
                raise X7PerfError("%s is the bridge (`x7perf.py bridge`), which wants its "
                                  "token: --bridge-token, $X7PERF_BRIDGE_TOKEN, or its token "
                                  "file (--bridge-token-file; %s by default)" %
                                  (port, BRIDGE_TOKEN_FILE))
        try:
            self.ser = serial.serial_for_url(port, baudrate=baud, timeout=0.1,
                                             write_timeout=10)
        except (serial.SerialException, OSError, ValueError) as e:
            raise X7PerfError("cannot open %s: %s" % (port, e))
        self.port = port
        if tok:
            # nothing but the token goes first; the bridge answers OK
            self.ser.write(BRIDGE_HELLO + tok.encode() + b"\n")
            self.ser.flush()
            self.ser.timeout = HELLO_TIMEOUT + 2
            try:
                line = self.ser.readline()
            except serial.SerialException:		# the bridge hung up on us
                line = b""
            self.ser.timeout = 0.1
            if line != BRIDGE_OK:
                self.ser.close()
                raise X7PerfError("the bridge at %s refused the connection (a wrong token, "
                                  "or another client is connected): %r" % (port, line[:40]))

    def read_some(self, timeout):
        """Whatever arrives within `timeout` seconds (b'' when nothing)."""
        self.ser.timeout = timeout
        b = self.ser.read(1)
        if b:
            n = self.ser.in_waiting
            if n:
                b += self.ser.read(n)
        return b

    def write(self, data):
        self.ser.write(data)
        self.ser.flush()

    def close(self):
        try:
            self.ser.close()
        except Exception:
            pass


def list_ports():
    try:
        from serial.tools import list_ports as lp
    except ImportError:
        raise X7PerfError("pyserial is not installed: python -m pip install pyserial")
    return [(p.device, p.description, p.hwid) for p in lp.comports()]


def autodetect_port():
    env = os.environ.get("X7PERF_PORT")
    if env:
        return env
    ports = list_ports()
    usb = [p for p in ports if "USB" in (p[1] + p[2]).upper() or
           "ttyACM" in p[0] or "ttyUSB" in p[0]]
    if len(usb) == 1:
        return usb[0][0]
    if not ports:
        raise X7PerfError("no serial port found (is the USB debug shell on and the "
                          "console plugged in? set --port or $X7PERF_PORT)")
    raise X7PerfError("which serial port? use --port or $X7PERF_PORT; found: " +
                      "; ".join("%s (%s)" % (p[0], p[1]) for p in ports))


# ----------------------------------------------------------------- console


class Result:
    def __init__(self, output, status):
        self.output, self.status = output, status

    @property
    def ok(self):
        return self.status == 0

    def json(self):
        return last_json(self.output)


class Pending:
    """A command that has been sent and whose end has not been seen yet."""

    def __init__(self, cmd, nonce):
        self.cmd = cmd
        self.beg_re = re.compile(rb"^__X7B_" + nonce.encode() + rb"\r?\n", re.M)
        self.end_re = re.compile(rb"^__X7E_" + nonce.encode() + rb"_(\d+)__\r?$", re.M)


class Console:
    """The console's root shell over its USB serial port.

    A command is sent as ONE line, between two markers with a nonce of its
    own, the exit status in the end marker: the shell echoes the line (or not)
    and prints its prompt before anything runs, so neither can get between the
    markers; the output is exact, and output left over from an earlier
    (timed-out) command can never be mistaken for this one's.
    """

    def __init__(self, port=None, baud=115200, link=None, prompt=DEFAULT_PROMPT,
                 host=DEFAULT_HOST, nc_port=DEFAULT_NC_PORT, net="auto",
                 remote_dir=None, bench_cmd="x7-bench", verbose=False, log=None,
                 pc_host=DEFAULT_PC_HOST, bridge_token=None, bridge_token_file=None):
        self.link = link
        self.port = port
        self.baud = baud
        self.pc_host = pc_host		# this PC's address on the USB network
        self.bridge_token = bridge_token
        self.bridge_token_file = bridge_token_file
        self.prompt_re = re.compile(prompt)
        self.host = host
        self.nc_port = nc_port
        self.net = net
        self._dir = remote_dir.rstrip("/") if remote_dir else None
        self.bench_cmd = bench_cmd
        self.verbose = verbose
        self._log = log or (lambda m: sys.stderr.write(m + "\n"))
        self._seq = 0
        self._buf = b""
        self._syncing = False
        self._info = None
        self.resync_timeout = 15	# seconds to get the prompt back after a timeout
        self.connect_timeout = 5	# seconds to wait for the console's listener

    # -- plumbing
    def say(self, msg):
        if self.verbose:
            self._log("x7perf: " + msg)

    def open(self, timeout=30):
        if self.link is None:
            port = self.port or autodetect_port()
            self.link = SerialLink(port, self.baud, self.bridge_token,
                                   self.bridge_token_file)
            self.port = port
        self.sync(timeout)
        return self

    def close(self):
        if self.link is not None:
            self.link.close()
            self.link = None

    def __enter__(self):
        return self.open()

    def __exit__(self, *exc):
        self.close()

    def _read_until(self, pred, timeout):
        """Read into the buffer until pred(buf) is true; False on timeout."""
        deadline = time.monotonic() + timeout
        while True:
            if pred(self._buf):
                return True
            left = deadline - time.monotonic()
            if left <= 0:
                return False
            chunk = self.link.read_some(min(left, 0.25))
            if chunk:
                self._buf += chunk

    def _prompt_here(self, buf):
        """Is the prompt the last thing the shell said? Terminal control
        sequences after it do not count: BusyBox's line editor follows every
        prompt with ESC[6n (a cursor position query, which nothing answers and
        nothing needs: it goes on without), bash's with ESC[?2004h."""
        return self.prompt_re.search(strip_ansi(buf).replace(b"\r", b"")) is not None

    def sync(self, timeout=15):
        """Get to a clean prompt, whatever the shell was doing: Ctrl-C, a
        newline, wait for the prompt, then prove the framing works."""
        deadline = time.monotonic() + timeout
        attempts = 0
        seen = b""
        while True:
            attempts += 1
            self._buf = b""
            # Ctrl-C (SIGINT) and Enter; from the third try also Ctrl-\ (SIGQUIT),
            # which a program that ignores SIGINT usually does not ignore
            self.link.write(b"\x03\r\n" if attempts < 3 else b"\x03\x1c\r\n")
            if self._read_until(self._prompt_here, 2.0 + attempts):
                break
            seen = (seen + self._buf)[-300:]
            if time.monotonic() > deadline:
                raise ConsoleLost("no prompt on %s after %d s and %d tries of Ctrl-C + Enter "
                                  "(got %r%s)" % (self.port, timeout, attempts, seen[-200:],
                                                  "" if seen else ": not a byte: the "
                                                  "foreground program ignores Ctrl-C, or the "
                                                  "port is not the console's shell"))
        # stray output of what Ctrl-C stopped, then a quiet line
        self._drain(0.2)
        # echo off if the line discipline lets us (the framing does not need
        # it); a failure here must not start another sync
        self._syncing = True
        try:
            self.run("stty -echo 2>/dev/null; true", timeout=10)
        finally:
            self._syncing = False
        self.say("console ready")

    def _drain(self, quiet):
        end = time.monotonic() + quiet
        while time.monotonic() < end:
            if self.link.read_some(0.05):
                end = time.monotonic() + quiet

    def start(self, cmd):
        """Send `cmd` (one line; join commands with ';') and return at once;
        see wait_text and finish. Most callers want run()."""
        if "\n" in cmd or "\r" in cmd or "\x00" in cmd or "\x03" in cmd:
            raise ValueError("a command must be one line without control characters "
                             "(join commands with ';')")
        if len(cmd) > MAX_LINE:
            raise ValueError("a command line of %d bytes is too long" % len(cmd))
        cmd = cmd.rstrip()
        sep = " " if cmd.endswith("&") else "; "
        if cmd.endswith(";"):
            cmd = cmd[:-1]
        self._seq += 1
        nonce = "%08x%04x" % (int.from_bytes(os.urandom(4), "big"), self._seq & 0xffff)
        script = ("printf '\\n%%s%%s\\n' __X7B_ %s; %s%sprintf '\\n%%s%%s_%%d__\\n' "
                  "__X7E_ %s $?\n" % (nonce, cmd, sep, nonce))
        self._buf = b""
        self.say("run: " + cmd[:200])
        self.link.write(script.encode())
        return Pending(cmd, nonce)

    def _after_begin(self, p):
        m = p.beg_re.search(self._buf)
        return self._buf[m.end():] if m else None

    def wait_text(self, p, text, timeout):
        """Wait until the command's output so far contains `text` (a str);
        False when it did not come in time, or when the command ended
        without printing it (finish() then gives its output and status)."""
        want = text.encode()

        def done(buf):
            body = self._after_begin(p)
            return (body is not None and want in body) or p.end_re.search(buf) is not None

        if not self._read_until(done, timeout):
            return False
        body = self._after_begin(p)
        return body is not None and want in body

    def finish(self, p, timeout=30, check=False):
        """Wait for the end of a started command: Result(output, status). On
        a timeout the console is interrupted and resynchronised, and
        ConsoleTimeout raised."""
        if not self._read_until(lambda b: p.end_re.search(b) is not None, timeout):
            partial = self._buf.decode("utf-8", "replace")
            if self._syncing:
                raise ConsoleLost("the console does not answer on %s" % self.port)
            try:
                self.sync(self.resync_timeout)
            except (ConsoleLost, ConsoleTimeout):
                raise ConsoleTimeout("%r: no end after %s s and the console did not "
                                     "come back" % (p.cmd[:80], timeout), partial)
            raise ConsoleTimeout("%r: no end after %s s (interrupted)" %
                                 (p.cmd[:80], timeout), partial)
        m_end = p.end_re.search(self._buf)
        m_beg = p.beg_re.search(self._buf)
        body = self._buf[m_beg.end() if m_beg else 0:m_end.start()]
        text = body.decode("utf-8", "replace").replace("\r\n", "\n")
        # the newline the end marker's printf adds, and then the output's own
        # last one: "echo hi" gives "hi", "printf 'a\n\n'" gives "a\n"
        for _ in range(2):
            if text.endswith("\n"):
                text = text[:-1]
        status = int(m_end.group(1))
        # let the prompt come back (best effort: the next command does not need it)
        self._buf = self._buf[m_end.end():]
        self._read_until(self._prompt_here, 1.0)
        res = Result(text, status)
        if check and status != 0:
            raise CommandFailed(p.cmd, status, text)
        return res

    def run(self, cmd, timeout=30, check=False):
        """Run `cmd` (one line; join commands with ';') in the console's
        shell; returns Result(output, status): stdout and stderr as printed,
        without the last newline (like $(...) but only one). Raises
        ConsoleTimeout (after interrupting and resyncing) when it takes
        longer than `timeout` seconds."""
        return self.finish(self.start(cmd), timeout, check)

    # -- the console's state
    def info(self, refresh=False):
        """`x7-bench --info` as a dict: dir, storage, system{...}, running."""
        if self._info is None or refresh:
            r = self.run("%s --info 2>/dev/null" % self.bench_cmd, timeout=20)
            obj = r.json()
            if not obj or not obj.get("info"):
                raise X7PerfError("`%s --info` gave no answer (status %d): %r. Is the "
                                  "console's image new enough to have it?" %
                                  (self.bench_cmd, r.status, r.output[-200:]))
            self._info = obj
        return self._info

    @property
    def remote_dir(self):
        """Where x7-bench keeps files: /share/bench, or /tmp/x7-bench when the
        data partition is missing."""
        return self._dir or self.info()["dir"]

    def exists(self, path):
        return self.run("[ -f %s ]" % q(path)).ok

    def sha256(self, path):
        r = self.run("sha256sum %s 2>/dev/null" % q(path))
        m = re.match(r"([0-9a-f]{64})\s", r.output.strip())
        return m.group(1) if r.ok and m else None

    def size(self, path):
        r = self.run("wc -c < %s 2>/dev/null" % q(path))
        try:
            return int(r.output.strip()) if r.ok else None
        except ValueError:
            return None

    # -- files
    def push(self, local, name=None, net=None, progress=None):
        """Copy a file into the console's bench folder as `name` (letters,
        digits and . _ + -; default: the file's own) and verify its sha256
        there. Over the USB network with `x7-bench --receive` when it is up,
        else as base64 over the serial line (slow: about 8 KB/s). Returns
        {'method', 'seconds', 'bytes', 'sha256', 'name', 'path'}; an identical
        file already there is not sent again ('cached')."""
        net = net or self.net
        name = name or safe_name(os.path.basename(local))
        if not NAME_RE.match(name):
            raise PushError("%r is not a name x7-bench accepts" % name)
        with open(local, "rb") as f:
            data = f.read()
        want = hashlib.sha256(data).hexdigest()
        path = "%s/%s" % (self.remote_dir, name)
        t0 = time.monotonic()

        def result(method):
            return {"method": method, "seconds": max(time.monotonic() - t0, 1e-6),
                    "bytes": len(data), "sha256": want, "name": name, "path": path}

        if self.sha256(path) == want:
            return result("cached")
        if net != "off":
            try:
                self._push_net(data, name, want, progress)
                # the console says it checked; check what is THERE (the file
                # that will run as root) against this PC's copy as well
                got = self.sha256(path)
                if got != want:
                    raise PushMismatch("the file stored on the console has sha256 %s, "
                                       "want %s" % (got, want))
                return result("net")
            except PushError as e:
                if isinstance(e, PushMismatch):
                    self.run("rm -f %s" % q(path))     # never leave a wrong file behind
                if net == "on":
                    raise
                self._log("x7perf: network push failed: %s\nx7perf: using the serial line "
                          "(slow)" % e)
        self._push_serial(data, path, want, progress)
        got = self.sha256(path)		# and what is THERE, as for the network
        if got != want:
            self.run("rm -f %s" % q(path))
            raise PushMismatch("the file stored on the console has sha256 %s, want %s" %
                               (got, want))
        return result("serial")

    def _check_pc_address(self):
        """The file may only leave through the USB network: the connection is
        made FROM this PC's address on it (10.77.0.1), never by the default
        route, which would take it to an unrelated host if the adapter is not
        set up. No interface with that address: no network push."""
        if not self.pc_host or self.pc_host == "any":
            return None
        s = socket.socket()
        try:
            s.bind((self.pc_host, 0))
        except OSError:
            raise PushError("this PC has no network interface with the address %s, so the "
                            "USB network is not set up here (the new adapter must be "
                            "%s/24); not sending the file over any other network" %
                            (self.pc_host, self.pc_host))
        finally:
            s.close()
        return (self.pc_host, 0)

    def _push_net(self, data, name, want, progress):
        source = self._check_pc_address()
        tmo = 20 + len(data) // 100000
        p = self.start("%s --receive %s --size %d --sha256 %s --port %d --timeout %d "
                       "2>/dev/null" % (self.bench_cmd, q(name), len(data), want,
                                        self.nc_port, tmo))
        try:
            if not self.wait_text(p, "X7B-LISTENING", 15):
                r = self.finish(p, 10)
                obj = r.json() or {}
                raise PushError("the console does not listen: %s" %
                                (obj.get("error") or r.output.strip()[-200:] or "no answer"))
        except ConsoleTimeout:
            raise PushError("the console did not start the receiver in time")
        sock, err = None, None
        deadline = time.monotonic() + self.connect_timeout
        while time.monotonic() < deadline:
            try:
                sock = socket.create_connection((self.host, self.nc_port), timeout=3,
                                                source_address=source)
                break
            except OSError as e:
                err = e
                time.sleep(0.2)
        if sock is None:
            # Ctrl-C: x7-bench traps it and kills its listener (section 4), so
            # the port is free again for the serial fallback or the next try
            self.sync(self.resync_timeout)
            raise PushError("cannot connect to %s:%d from %s (%s): the USB network is not "
                            "up? (the PC's adapter must be %s/24)" %
                            (self.host, self.nc_port, self.pc_host, err, self.pc_host))
        try:
            sock.settimeout(30)
            sent = 0
            view = memoryview(data)
            while sent < len(data):
                sent += sock.send(view[sent:sent + 65536])
                if progress:
                    progress(sent, len(data))
            sock.shutdown(socket.SHUT_WR)
        except OSError as e:
            sock.close()
            self.sync(self.resync_timeout)
            raise PushError("the network transfer failed: %s" % e)
        sock.close()
        r = self.finish(p, tmo + 20)
        obj = r.json() or {}
        if r.status != 0 or "received" not in obj:
            raise PushError("x7-bench --receive: %s" %
                            (obj.get("error") or r.output.strip()[-200:]))
        if obj.get("sha256") != want:
            raise PushMismatch("sha256 on the console is %s, want %s" % (obj.get("sha256"), want))

    def _push_serial(self, data, path, want, progress, chunk=450):
        b64 = base64.b64encode(data).decode()
        part = path + ".part"
        enc = part + ".b64"
        self.run("mkdir -p %s; rm -f %s %s; : > %s" % (q(os.path.dirname(path)), q(part),
                                                      q(enc), q(enc)), check=True)
        step = (chunk // 3) * 4
        pieces = [b64[i:i + step] for i in range(0, len(b64), step)]
        cmds, size = [], 0
        for i, piece in enumerate(pieces):
            cmds.append("printf %%s '%s' >> %s" % (piece, q(enc)))
            size += len(piece) + len(enc) + 20
            if size > 2600 or i == len(pieces) - 1:
                self.run("; ".join(cmds), timeout=60, check=True)
                cmds, size = [], 0
                if progress:
                    progress(min(len(data), (i + 1) * (chunk // 3) * 3), len(data))
        r = self.run("base64 -d < %s > %s && rm -f %s" % (q(enc), q(part), q(enc)),
                     timeout=60)
        if not r.ok:
            self.run("rm -f %s %s" % (q(part), q(enc)))
            raise PushError("base64 -d failed on the console: %s" % r.output.strip())
        got = self.sha256(part)
        if got != want:
            self.run("rm -f %s" % q(part))
            raise PushError("sha256 on the console is %s, want %s" % (got, want))
        self.run("mv -f %s %s" % (q(part), q(path)), check=True)

    # -- the benchmark
    def bench(self, core, content, state=None, frames=None, repeat=None,
              counters=False, present=False, timeout=None, extra=()):
        """Run x7-bench; returns a BenchResult. Raises BenchError when it
        fails (its error is in the message)."""
        cmd = "%s --core %s --content %s" % (self.bench_cmd, q(core), q(content))
        if state:
            cmd += " --state %s" % q(state)
        if frames:
            cmd += " --frames %d" % frames
        if repeat:
            cmd += " --repeat %d" % repeat
        if counters:
            cmd += " --counters"
        if present:
            cmd += " --present"
        for e in extra:
            cmd += " " + q(e)
        if timeout is None:
            # x7-bench's own limit is 60 s + frames/5 a run (+ the counters'
            # short first run); a slow core at 5 fps is already generous
            timeout = 120 + ((frames or 1800) / 4.0 + 60) * ((repeat or 3) + 1)
        r = self.run(cmd + " 2>/dev/null", timeout=timeout)
        res = parse_bench_output(r.output)
        res.status = r.status
        if r.status != 0 or not res.runs:
            why = res.error or (res.failed and res.failed[0].get("error")) or \
                res.log.strip()[-300:] or r.output.strip()[-300:]
            raise BenchError("x7-bench exit status %d: %s" % (r.status, why))
        return res


# ------------------------------------------------------------- bench output


class BenchResult:
    def __init__(self):
        self.runs = []		# the good runs (they have an fps)
        self.failed = []	# runs that failed ({"run", "error", ...})
        self.baseline = None	# {"frames", "seconds", "counters"} (--counters)
        self.summary = None	# the device's summary object
        self.error = None	# {"error": ...} when x7-bench refused or failed
        self.log = ""
        self.raw = ""
        self.status = 0

    def to_dict(self):
        return {"runs": self.runs, "failed": self.failed, "baseline": self.baseline,
                "summary": self.summary}


def parse_bench_output(text):
    """Parse x7-bench's stdout (docs/PERF-HARNESS.md section 5): a JSON object
    per run ("run"; the good ones have "fps"), `{"baseline":true,...}` before
    them with --counters, a `{"summary":true,...}` object last, and
    `{"error":"..."}` when it refused. Anything else is log text."""
    res = BenchResult()
    res.raw = text
    log = []
    for line in text.splitlines():
        s = line.strip()
        if s.startswith("{") and s.endswith("}"):
            try:
                obj = json.loads(s)
            except ValueError:
                log.append(line)
                continue
            if not isinstance(obj, dict):
                log.append(line)
            elif "run" in obj:
                (res.runs if "fps" in obj and "error" not in obj else res.failed).append(obj)
            elif obj.get("baseline"):
                res.baseline = obj
            elif obj.get("summary"):
                res.summary = obj
            elif "error" in obj:
                res.error = str(obj["error"])
            continue
        if s:
            log.append(line)
    res.log = "\n".join(log)
    return res


# ------------------------------------------------------------------ bridge


def _is_loopback(host):
    try:
        infos = socket.getaddrinfo(host, None)
    except OSError:
        return False
    return bool(infos) and all(ipaddress.ip_address(i[4][0].split("%")[0]).is_loopback
                               for i in infos)


_HTTP_METHODS = (b"GET ", b"POST ", b"PUT ", b"HEAD ", b"DELETE ", b"OPTIONS ", b"PATCH ",
                 b"CONNECT ", b"TRACE ")


def _foreign_start(first):
    """Why the bytes read so far are a browser's (a page can POST to localhost)
    and not x7perf's: a web request, or a TLS ClientHello; else None."""
    if first[:1] == b"\x16":
        return "a TLS handshake, not x7perf"
    if any(m.startswith(first) or first.startswith(m) for m in _HTTP_METHODS):
        return "a web request, not x7perf"
    return None


def _hello_ok(conn, token, timeout):
    """Read the client's first line (byte by byte: nothing past it is
    consumed) and check it is `X7PERF-BRIDGE <token>`. Nothing is sent to the
    serial port before this succeeds. False (and why) otherwise."""
    conn.settimeout(timeout)
    deadline = time.monotonic() + timeout
    first = b""
    while len(first) < 128 and not first.endswith(b"\n"):
        left = deadline - time.monotonic()
        if left <= 0:
            return False, "no token within %.0f s" % timeout
        conn.settimeout(left)
        try:
            b = conn.recv(1)
        except (socket.timeout, OSError):
            return False, "no token within %.0f s" % timeout
        if not b:
            return False, "closed before a token"
        first += b
        why = _foreign_start(first)
        if why:
            return False, why
        if not (BRIDGE_HELLO.startswith(first) or first.startswith(BRIDGE_HELLO)):
            return False, "not a bridge hello"
    if not first.endswith(b"\n"):
        return False, "hello too long"
    got = first[len(BRIDGE_HELLO):].rstrip(b"\r\n")
    if not hmac.compare_digest(got, token.encode()):
        return False, "wrong token"
    return True, ""


def serve_bridge(serial_port, baud, listen, once=False, stop=None, token=None,
                 token_file=None, unsafe_listen=False):
    """Serial port -> TCP: lets x7perf in WSL reach a COM port that only
    Windows can open (`--port socket://HOST:PORT`).

    It is a ROOT SHELL on a TCP port, so: it listens on loopback only (any
    other address needs `unsafe_listen`), and a client must send the
    bridge's random token as its FIRST line, before a single byte goes to the
    serial port (a web page can make a browser POST to localhost, but cannot
    know the token); web requests and TLS handshakes are dropped on sight; one
    authenticated client at a time. The token is written to `token_file` (mode
    0600) and never printed unless asked. `stop` (an Event) ends it."""
    host, _, port = listen.rpartition(":")
    host = host or "127.0.0.1"
    if not _is_loopback(host) and not unsafe_listen:
        raise X7PerfError("refusing to listen on %s: the bridge is a root shell on the "
                          "console and anything that can reach this address could use it; "
                          "listen on 127.0.0.1 (WSL mirrored networking shares it), or "
                          "give --unsafe-listen if you know the network is private and "
                          "accept the risk" % host)
    token = token or secrets.token_hex(16)
    link = SerialLink(serial_port, baud)
    srv = socket.socket(socket.AF_INET6 if ":" in host else socket.AF_INET)
    if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
        # Windows: SO_REUSEADDR would let another program take over the port
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
    else:
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        srv.bind((host, int(port)))
    except OSError as e:
        link.close()
        srv.close()
        raise X7PerfError("cannot listen on %s:%s: %s" % (host, port, e))
    srv.listen(4)
    srv.settimeout(0.3)
    if token_file:
        fd = os.open(token_file, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(fd, "w") as f:
            f.write(token + "\n")
        try:
            os.chmod(token_file, 0o600)
        except OSError:
            pass
    sys.stderr.write("x7perf bridge: %s -> %s; clients must send the token%s\n" %
                     (serial_port, listen,
                      " (in %s)" % token_file if token_file else ""))
    session = threading.Lock()
    pending = [0]
    plock = threading.Lock()
    done = threading.Event()

    def serve(conn, peer):
        try:
            ok, why = _hello_ok(conn, token, HELLO_TIMEOUT)
            if not ok:
                sys.stderr.write("x7perf bridge: dropped %s: %s\n" % (peer, why))
                return
            if not session.acquire(False):
                sys.stderr.write("x7perf bridge: dropped %s: a client is connected\n" % (peer,))
                return
            try:
                conn.sendall(BRIDGE_OK)
                sys.stderr.write("x7perf bridge: client %s\n" % (peer,))
                alive = threading.Event()
                alive.set()

                def s2n():
                    while alive.is_set():
                        b = link.read_some(0.2)
                        if b:
                            try:
                                conn.sendall(b)
                            except OSError:
                                break
                    alive.clear()

                t = threading.Thread(target=s2n, daemon=True)
                t.start()
                conn.settimeout(0.5)
                try:
                    while alive.is_set() and not (stop and stop.is_set()):
                        try:
                            b = conn.recv(4096)
                        except socket.timeout:
                            continue
                        if not b:
                            break
                        link.write(b)
                except OSError:
                    pass
                alive.clear()
                t.join()
            finally:
                session.release()
                if once:
                    done.set()
        finally:
            conn.close()
            with plock:
                pending[0] -= 1

    threads = []
    try:
        while not (stop and stop.is_set()) and not done.is_set():
            try:
                conn, peer = srv.accept()
            except socket.timeout:
                continue
            with plock:
                if pending[0] >= 8:		# too many waiting for a token
                    conn.close()
                    continue
                pending[0] += 1
            th = threading.Thread(target=serve, args=(conn, peer), daemon=True)
            th.start()
            threads.append(th)
    finally:
        srv.close()
        for th in threads:
            th.join(2)
        link.close()


# --------------------------------------------------------------------- CLI


def add_connection_args(ap):
    """The options every tool shares (also used by bench.py)."""
    ap.add_argument("--port", help="serial port (COMx, /dev/ttyACM0, socket://h:p); "
                    "default $X7PERF_PORT or the only USB serial port")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--host", default=os.environ.get("X7PERF_HOST", DEFAULT_HOST),
                    help="the console's USB network address (default %(default)s)")
    ap.add_argument("--net", choices=("auto", "off", "on"), default="auto",
                    help="file transfers: auto = network, else serial; off = serial only; "
                    "on = network only")
    ap.add_argument("--nc-port", type=int, default=DEFAULT_NC_PORT,
                    help="the TCP port of x7-bench --receive (default %(default)s)")
    ap.add_argument("--pc-host", default=os.environ.get("X7PERF_PC_HOST", DEFAULT_PC_HOST),
                    help="this PC's address on the USB network (default %(default)s): file "
                    "transfers are made FROM it, so they cannot leave by another route; "
                    "`any` turns that off")
    ap.add_argument("--bridge-token", help="the token of `x7perf.py bridge` (for a "
                    "socket:// port; default $X7PERF_BRIDGE_TOKEN)")
    ap.add_argument("--bridge-token-file", help="a file with the bridge's token (default "
                    "$X7PERF_BRIDGE_TOKEN_FILE or ~/.x7perf-bridge-token)")
    ap.add_argument("-v", "--verbose", action="store_true")


def console_from_args(args):
    return Console(args.port, args.baud, host=args.host, nc_port=args.nc_port,
                   net=args.net, verbose=args.verbose, pc_host=args.pc_host,
                   bridge_token=args.bridge_token,
                   bridge_token_file=args.bridge_token_file)


def build_parser():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    add_connection_args(ap)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("ports", help="list the serial ports")
    sub.add_parser("info", help="x7-bench --info")
    p = sub.add_parser("run", help="run a command on the console")
    p.add_argument("command")
    p.add_argument("--timeout", type=float, default=30)
    p = sub.add_parser("push", help="copy a file into /share/bench (sha256 checked)")
    p.add_argument("local")
    p.add_argument("--name", help="its name on the console (default: the file's)")
    p = sub.add_parser("bench", help="run x7-bench and print its results as JSON")
    p.add_argument("--core", required=True)
    p.add_argument("--content", required=True)
    p.add_argument("--state")
    p.add_argument("--frames", type=int)
    p.add_argument("--repeat", type=int)
    p.add_argument("--counters", action="store_true")
    p.add_argument("--present", action="store_true")
    p.add_argument("--timeout", type=float)
    p = sub.add_parser("bridge", help="serial port -> TCP (for WSL; see docs/PERF-HARNESS.md)")
    p.add_argument("serial_port")
    p.add_argument("--listen", default="127.0.0.1:7777",
                   help="loopback only unless --unsafe-listen (default %(default)s)")
    p.add_argument("--unsafe-listen", action="store_true",
                   help="allow a listen address that is not loopback: the bridge is a root "
                   "shell on the console; only on a network you trust completely")
    p.add_argument("--token-file", default=BRIDGE_TOKEN_FILE,
                   help="where the random token of this run is written, user-only "
                   "(default %(default)s)")
    p.add_argument("--print-token", action="store_true",
                   help="also print the token (it is not, by default)")
    return ap


def main(argv=None):
    args = build_parser().parse_args(argv)
    try:
        if args.cmd == "ports":
            for dev, desc, hwid in list_ports():
                print("%s\t%s\t%s" % (dev, desc, hwid))
            return 0
        if args.cmd == "bridge":
            token = secrets.token_hex(16)
            if args.print_token:
                sys.stderr.write("x7perf bridge: token %s\n" % token)
            serve_bridge(args.serial_port, args.baud, args.listen, token=token,
                         token_file=args.token_file, unsafe_listen=args.unsafe_listen)
            return 0
        with console_from_args(args) as con:
            if args.cmd == "info":
                print(json.dumps(con.info(), indent=1))
                return 0
            if args.cmd == "run":
                r = con.run(args.command, timeout=args.timeout)
                sys.stdout.write(r.output + ("\n" if r.output else ""))
                return r.status
            if args.cmd == "push":
                def prog(a, b):
                    sys.stderr.write("\r%d%%" % (100 * a // max(b, 1)))
                r = con.push(args.local, args.name, progress=prog)
                sys.stderr.write("\n")
                print(json.dumps(r))
                return 0
            if args.cmd == "bench":
                r = con.bench(args.core, args.content, args.state, args.frames,
                              args.repeat, args.counters, args.present, args.timeout)
                print(json.dumps(r.to_dict(), indent=1))
                return 0
    except X7PerfError as e:
        sys.stderr.write("x7perf: %s\n" % e)
        return 3
    return 0


if __name__ == "__main__":
    sys.exit(main())
