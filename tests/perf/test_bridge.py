# SPDX-License-Identifier: GPL-3.0-or-later
"""`x7perf.py bridge`: a serial port (a root shell) on a TCP port. It must not
be usable by a web page or by anyone without the run's token, and nothing
may reach the serial side before the token is right."""
import os
import select
import shutil
import socket
import stat
import sys
import tempfile
import termios
import threading
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "perf"))
sys.path.insert(0, HERE)

import fakeconsole  # noqa: E402
import x7perf  # noqa: E402
from test_x7perf import SHELLS, free_port  # noqa: E402

TOKEN = "0123456789abcdef0123456789abcdef"


def wait_port(port, errs=(), timeout=60):
    """Until something listens on 127.0.0.1:port (a condition, not a delay)."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            socket.create_connection(("127.0.0.1", port), timeout=1).close()
            return
        except OSError:
            if errs:
                raise AssertionError("the bridge failed: %r" % (errs[0],))
            time.sleep(0.05)
    raise AssertionError("nothing listens on port %d" % port)


class Serial:
    """The serial side of a bridge under test: a pty whose master we read, to
    see exactly which bytes reach it."""

    def __init__(self):
        self.master, self.slave = os.openpty()
        attr = termios.tcgetattr(self.slave)
        attr[3] &= ~(termios.ECHO | termios.ICANON)
        termios.tcsetattr(self.slave, termios.TCSANOW, attr)
        self.path = os.ttyname(self.slave)

    def got(self, wait=0.6):
        """What reached the serial port within `wait` seconds."""
        data = b""
        end = time.monotonic() + wait
        while time.monotonic() < end:
            if select.select([self.master], [], [], 0.1)[0]:
                data += os.read(self.master, 4096)
        return data

    def close(self):
        os.close(self.master)
        os.close(self.slave)


class BridgeCase(unittest.TestCase):
    def setUp(self):
        self._hello = x7perf.HELLO_TIMEOUT
        x7perf.HELLO_TIMEOUT = 2.0
        self.addCleanup(setattr, x7perf, "HELLO_TIMEOUT", self._hello)
        self.work = tempfile.mkdtemp(prefix="x7perf-bridge.")
        self.addCleanup(shutil.rmtree, self.work, True)
        self.ser = Serial()
        self.addCleanup(self.ser.close)
        self.port = free_port()
        self.stop = threading.Event()
        self.err = None
        self.th = threading.Thread(target=self._serve, daemon=True)
        self.th.start()
        self.addCleanup(self._stop)
        self.wait_listening()

    def _serve(self, **kw):
        try:
            x7perf.serve_bridge(self.ser.path, 115200, "127.0.0.1:%d" % self.port,
                                stop=self.stop, token=TOKEN, **kw)
        except Exception as e:      # noqa: BLE001
            self.err = e

    def _stop(self):
        self.stop.set()
        self.th.join(5)

    def wait_listening(self):
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", self.port), timeout=0.5).close()
                return
            except OSError:
                time.sleep(0.1)
        self.fail("the bridge does not listen: %r" % self.err)

    def connect(self):
        return socket.create_connection(("127.0.0.1", self.port), timeout=30)

    def closed_without_reply(self, s):
        """True when the bridge closes the connection and says nothing."""
        s.settimeout(30)
        data = b""
        try:
            while True:
                b = s.recv(1024)
                if not b:
                    return data == b""
                data += b
        except socket.timeout:
            return False
        except ConnectionError:
            return data == b""


class Attacks(BridgeCase):
    def test_a_browser_post_is_dropped_and_nothing_reaches_the_shell(self):
        # what fetch('http://127.0.0.1:PORT/', {method:'POST', mode:'no-cors',
        # body:'\ntouch /tmp/pwned\n'}) sends
        body = "\ntouch /tmp/pwned\n"
        req = ("POST / HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nContent-Length: %d\r\n"
               "Content-Type: text/plain;charset=UTF-8\r\nOrigin: http://evil.example\r\n\r\n%s"
               % (self.port, len(body), body))
        s = self.connect()
        s.sendall(req.encode())
        self.assertTrue(self.closed_without_reply(s))
        s.close()
        self.assertEqual(self.ser.got(), b"")

    def test_other_http_methods_and_tls_are_dropped(self):
        for first in (b"GET / HTTP/1.1\r\n\r\n", b"PUT /x HTTP/1.1\r\n\r\n",
                      b"OPTIONS * HTTP/1.1\r\n\r\n", b"CONNECT a:1 HTTP/1.1\r\n\r\n",
                      b"\x16\x03\x01\x02\x00\x01\x00\x01\xfc\x03\x03" + os.urandom(40)):
            s = self.connect()
            s.sendall(first + b"\nid\n")
            self.assertTrue(self.closed_without_reply(s), first[:12])
            s.close()
        self.assertEqual(self.ser.got(), b"")

    def test_a_wrong_token_is_dropped_before_any_byte_reaches_serial(self):
        for hello in (b"X7PERF-BRIDGE wrong\n", b"X7PERF-BRIDGE " + TOKEN.encode()[:-1] + b"\n",
                      b"X7PERF-BRIDGE " + TOKEN.encode() + b"x\n", b"X7PERF-BRIDGE \n",
                      b"X7PERF-BRIDGE" + TOKEN.encode() + b"\n", b"\n", b"echo hi\n"):
            s = self.connect()
            # the commands follow in the same packet: they must not go through either
            s.sendall(hello + b"touch /tmp/pwned\n")
            self.assertTrue(self.closed_without_reply(s), hello)
            s.close()
        self.assertEqual(self.ser.got(), b"")

    def test_a_silent_client_is_dropped(self):
        s = self.connect()
        self.assertTrue(self.closed_without_reply(s))
        s.close()
        self.assertEqual(self.ser.got(), b"")

    def test_a_slow_attacker_does_not_lock_out_the_real_client(self):
        s = self.connect()          # connected, says nothing
        s2 = self.connect()
        s2.sendall(x7perf.BRIDGE_HELLO + TOKEN.encode() + b"\n")
        s2.settimeout(30)
        self.assertEqual(s2.recv(100), x7perf.BRIDGE_OK)
        s.close()
        s2.close()


class Session(BridgeCase):
    def hello(self, s, token=TOKEN):
        s.sendall(x7perf.BRIDGE_HELLO + token.encode() + b"\n")
        s.settimeout(30)
        return s.recv(len(x7perf.BRIDGE_OK))

    def test_the_right_token_is_answered_and_bytes_flow_both_ways(self):
        s = self.connect()
        self.assertEqual(self.hello(s), x7perf.BRIDGE_OK)
        self.assertEqual(self.ser.got(0.3), b"")          # the hello itself is not forwarded
        s.sendall(b"echo hi\n")
        self.assertEqual(self.ser.got(), b"echo hi\n")
        os.write(self.ser.master, b"hi\r\n")
        s.settimeout(30)
        self.assertEqual(s.recv(100), b"hi\r\n")
        s.close()

    def test_one_client_at_a_time(self):
        a = self.connect()
        self.assertEqual(self.hello(a), x7perf.BRIDGE_OK)
        b = self.connect()
        b.sendall(x7perf.BRIDGE_HELLO + TOKEN.encode() + b"\n")
        self.assertTrue(self.closed_without_reply(b))      # refused, even with the token
        b.close()
        a.sendall(b"x\n")
        self.assertEqual(self.ser.got(), b"x\n")           # the first one is undisturbed
        a.close()
        # and the next may come, as soon as the bridge has seen the first leave
        for _ in range(100):
            c = self.connect()
            if self.hello(c) == x7perf.BRIDGE_OK:
                break
            c.close()
            time.sleep(0.1)
        else:
            self.fail("the bridge never took a new client after the first left")
        c.close()

    @unittest.skipUnless(SHELLS, "no shell to be the console")
    def test_a_console_through_the_bridge(self):
        fc = fakeconsole.FakeConsole(self.work, SHELLS[0][1])
        self.addCleanup(fc.close)
        # a second bridge, to the fake console's port
        port = free_port()
        stop = threading.Event()
        th = threading.Thread(target=x7perf.serve_bridge, daemon=True,
                              args=(fc.port, 115200, "127.0.0.1:%d" % port, False, stop, TOKEN))
        th.start()
        self.addCleanup(th.join, 5)
        self.addCleanup(stop.set)
        wait_port(port)
        with x7perf.Console("socket://127.0.0.1:%d" % port, bridge_token=TOKEN) as con:
            self.assertEqual(con.run("echo through").output, "through")
            self.assertEqual(con.info()["system"]["nzclk_mhz"], 900)
            local = os.path.join(self.work, "f.bin")
            with open(local, "wb") as f:
                f.write(os.urandom(3000))
            self.assertEqual(con.push(local, "f.bin", net="off")["method"], "serial")
        # no token, or a wrong one: the client says so
        with self.assertRaises(x7perf.X7PerfError) as cm:
            x7perf.Console("socket://127.0.0.1:%d" % port, bridge_token="nope").open()
        self.assertIn("refused", str(cm.exception))
        os.environ.pop("X7PERF_BRIDGE_TOKEN", None)
        with self.assertRaises(x7perf.X7PerfError) as cm:
            x7perf.Console("socket://127.0.0.1:%d" % port,
                           bridge_token_file=os.path.join(self.work, "none")).open()
        self.assertIn("token", str(cm.exception))


class Startup(unittest.TestCase):
    def test_a_listen_address_that_is_not_loopback_is_refused(self):
        ser = Serial()
        self.addCleanup(ser.close)
        for addr in ("0.0.0.0:7777", "192.0.2.1:7777", "[::]:7777", "10.77.0.1:7777"):
            with self.assertRaises(x7perf.X7PerfError, msg=addr) as cm:
                x7perf.serve_bridge(ser.path, 115200, addr, token=TOKEN)
            self.assertIn("--unsafe-listen", str(cm.exception))
            self.assertIn("root shell", str(cm.exception))

    def test_loopback_names_are_accepted(self):
        for host in ("127.0.0.1", "localhost", "127.0.0.9"):
            self.assertTrue(x7perf._is_loopback(host), host)
        for host in ("0.0.0.0", "192.0.2.1", "10.0.0.1"):
            self.assertFalse(x7perf._is_loopback(host), host)

    def test_unsafe_listen_is_possible_on_purpose(self):
        ser = Serial()
        self.addCleanup(ser.close)
        stop = threading.Event()
        port = free_port()
        errs = []

        def run():
            try:
                x7perf.serve_bridge(ser.path, 115200, "0.0.0.0:%d" % port, stop=stop,
                                    token=TOKEN, unsafe_listen=True)
            except x7perf.X7PerfError as e:
                errs.append(e)

        th = threading.Thread(target=run, daemon=True)
        th.start()
        wait_port(port, errs)
        stop.set()
        th.join(5)
        self.assertEqual(errs, [])

    @unittest.skipIf(os.name == "nt", "POSIX permissions")
    def test_the_token_file_is_private(self):
        ser = Serial()
        self.addCleanup(ser.close)
        d = tempfile.mkdtemp(prefix="x7perf-token.")
        self.addCleanup(shutil.rmtree, d, True)
        path = os.path.join(d, "token")
        with open(path, "w") as f:
            f.write("old and world-readable\n")
        os.chmod(path, 0o666)
        stop = threading.Event()
        port = free_port()
        th = threading.Thread(target=x7perf.serve_bridge, daemon=True, kwargs=dict(
            serial_port=ser.path, baud=115200, listen="127.0.0.1:%d" % port,
            stop=stop, token_file=path))
        th.start()
        wait_port(port)
        stop.set()
        th.join(5)
        st = os.stat(path)
        self.assertEqual(stat.S_IMODE(st.st_mode) & 0o077, 0)
        with open(path) as f:
            tok = f.read().strip()
        self.assertRegex(tok, r"^[0-9a-f]{32}$")
        self.assertEqual(x7perf.bridge_token(token_file=path), tok)

    def test_the_port_cannot_be_shared(self):
        # a second bridge on the same port is refused, not stacked
        ser1, ser2 = Serial(), Serial()
        self.addCleanup(ser1.close)
        self.addCleanup(ser2.close)
        stop = threading.Event()
        port = free_port()
        th = threading.Thread(target=x7perf.serve_bridge, daemon=True,
                              args=(ser1.path, 115200, "127.0.0.1:%d" % port, False, stop, TOKEN))
        th.start()
        self.addCleanup(th.join, 5)
        self.addCleanup(stop.set)
        wait_port(port)
        with self.assertRaises(x7perf.X7PerfError):
            x7perf.serve_bridge(ser2.path, 115200, "127.0.0.1:%d" % port, token=TOKEN)


if __name__ == "__main__":
    unittest.main()
