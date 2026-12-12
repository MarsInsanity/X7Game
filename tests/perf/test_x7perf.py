# SPDX-License-Identifier: GPL-3.0-or-later
"""x7perf against a fake console: a real shell behind a pty (fakeconsole.py)
with a fake x7-bench that speaks docs/PERF-HARNESS.md."""
import hashlib
import os
import shutil
import socket
import sys
import tempfile
import time
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "..", "..", "tools", "perf"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fakeconsole  # noqa: E402
import x7perf  # noqa: E402

SHELLS = fakeconsole.available_shells()
BUSYBOX_PLAIN = fakeconsole.busybox_follows_path()


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class ConsoleCase(unittest.TestCase):
    """Every test method runs once for each shell (bash, dash, BusyBox)."""

    # False: what is tested does not depend on the shell much (the file push,
    # x7-bench's output, bench.py); dash adds nothing there that bash does not
    # show, so it is left out (BusyBox's line editor, where there is one, is in)
    all_shells = True

    def run(self, result=None):
        if not SHELLS:
            return unittest.TestCase.run(self, result)
        shells = SHELLS if self.all_shells else ([s for s in SHELLS if s[0] != "dash"] or SHELLS)
        for name, argv in shells:
            self.shell = name
            self.busybox_follows_path = name == "busybox" and BUSYBOX_PLAIN
            self.shell_argv = argv
            with self.subTest(shell=name):
                unittest.TestCase.run(self, result)
        return result

    def setUp(self):
        self.work = tempfile.mkdtemp(prefix="x7perf-test.")
        self.fc = fakeconsole.FakeConsole(self.work, self.shell_argv)
        self.logs = []
        self.con = x7perf.Console(self.fc.port, host="127.0.0.1", nc_port=free_port(),
                                  pc_host="127.0.0.1", log=self.logs.append)
        # generous bounds against a hang, not delays: nothing waits for them
        self.con.resync_timeout = 30
        self.con.connect_timeout = 10
        self.con.open()

    def tearDown(self):
        self.con.close()
        self.fc.close()
        shutil.rmtree(self.work, ignore_errors=True)

    def blob(self, n, name="blob.bin"):
        p = os.path.join(self.work, name)
        with open(p, "wb") as f:
            f.write(os.urandom(n))
        return p

    def text(self, content, name):
        p = os.path.join(self.work, name)
        with open(p, "w") as f:
            f.write(content)
        return p


class Framing(ConsoleCase):
    def test_output_and_status(self):
        r = self.con.run("echo hello")
        self.assertEqual((r.output, r.status), ("hello", 0))
        r = self.con.run("echo out; echo err >&2; false")
        self.assertEqual(r.status, 1)
        self.assertIn("out", r.output)
        self.assertIn("err", r.output)
        self.assertEqual(self.con.run("sh -c 'exit 7'").status, 7)

    def test_check_raises(self):
        with self.assertRaises(x7perf.CommandFailed) as cm:
            self.con.run("echo nope; sh -c 'exit 3'", check=True)
        self.assertEqual(cm.exception.status, 3)

    def test_exact_output(self):
        # no newline at the end, blank lines, an empty output
        self.assertEqual(self.con.run("printf abc").output, "abc")
        self.assertEqual(self.con.run("printf 'a\\n\\n'").output, "a\n")     # one newline off
        self.assertEqual(self.con.run("printf '\\n\\nx'").output, "\n\nx")
        self.assertEqual(self.con.run("true").output, "")
        self.assertEqual(self.con.run("printf '  lead and trail  '").output,
                         "  lead and trail  ")

    def test_markers_in_the_output_and_the_command(self):
        # output that looks like the framing is only output
        r = self.con.run("echo __X7E_00000000_0__; echo __X7B_00000000")
        self.assertEqual(r.output, "__X7E_00000000_0__\n__X7B_00000000")
        self.assertEqual(r.status, 0)
        # quotes, dollar signs and backslashes pass through
        r = self.con.run("echo \"a'b\" '$HOME' \\\\")
        self.assertEqual(r.output, "a'b $HOME \\")

    def test_several_commands_and_odd_endings(self):
        r = self.con.run("a=1; b=2; echo $((a+b)); false")
        self.assertEqual((r.output, r.status), ("3", 1))
        self.assertEqual(self.con.run("echo x;").output, "x")
        self.assertEqual(self.con.run("sleep 0 &").status, 0)
        with self.assertRaises(ValueError):
            self.con.run("echo a\necho b")

    def test_a_lot_of_output(self):
        r = self.con.run("i=0; while [ $i -lt 3000 ]; do echo line$i; i=$((i+1)); done",
                         timeout=60)
        lines = r.output.split("\n")
        self.assertEqual(len(lines), 3000)
        self.assertEqual(lines[0], "line0")
        self.assertEqual(lines[-1], "line2999")

    def test_long_line_refused(self):
        with self.assertRaises(ValueError):
            self.con.run("echo " + "x" * 5000)

    def test_quote(self):
        self.assertEqual(self.con.run("echo %s" % x7perf.q("it's a 'test' $x")).output,
                         "it's a 'test' $x")

    def test_timeout_interrupts_and_resyncs(self):
        t0 = time.monotonic()
        with self.assertRaises(x7perf.ConsoleTimeout):
            self.con.run("sleep 30", timeout=1)
        self.assertLess(time.monotonic() - t0, 90)
        # the console is usable and the sleep is gone
        self.assertEqual(self.con.run("echo after").output, "after")
        self.assertEqual(self.con.run("ps 2>/dev/null | grep -c '[s]leep 30' ; true").output
                         .strip() or "0", "0")

    def test_late_output_of_a_timed_out_command_is_not_taken_for_the_next(self):
        # a command that ignores Ctrl-C and prints later
        with self.assertRaises(x7perf.ConsoleTimeout):
            self.con.run("(trap '' INT; sleep 2; echo LATE)", timeout=1)
        self.assertEqual(self.con.run("echo fresh").output, "fresh")

    def test_a_program_that_ignores_ctrl_c_is_stopped_the_next_way(self):
        # SIGINT ignored all the way down (as a shell started by a script's
        # background job would pass on): Ctrl-\ does it
        with self.assertRaises(x7perf.ConsoleTimeout):
            self.con.run("(trap '' INT; sleep 300)", timeout=1)
        self.assertEqual(self.con.run("echo free").output, "free")

    def test_a_dead_console(self):
        self.fc.freeze()
        self.con.resync_timeout = 2
        t0 = time.monotonic()
        with self.assertRaises(x7perf.ConsoleTimeout) as cm:
            self.con.run("echo x", timeout=1)
        self.assertIn("did not come back", str(cm.exception))
        self.assertLess(time.monotonic() - t0, 90)
        # it comes back
        self.fc.freeze(False)
        self.con.sync(60)
        self.assertEqual(self.con.run("echo back").output, "back")

    def test_sync_clears_a_half_typed_line(self):
        # (the bytes go in order: the Ctrl-C comes after the half line)
        self.con.link.write(b"echo half-typed garbage")
        self.con.sync(60)
        self.assertEqual(self.con.run("echo clean").output, "clean")

    def test_start_wait_text_finish(self):
        p = self.con.start("echo first; sleep 4; echo second")
        self.assertTrue(self.con.wait_text(p, "first", 60))
        self.assertFalse(self.con.wait_text(p, "second", 0.2))
        r = self.con.finish(p, 90)
        self.assertEqual(r.output, "first\nsecond")


class TerminalQueries(unittest.TestCase):
    """BusyBox's line editor follows each prompt with ESC[6n (where is the
    cursor?) and nothing answers it; the prompt must still be found."""

    def test_prompt_detection_ignores_control_sequences(self):
        c = x7perf.Console(link=object())
        for tail in (b"", b"\x1b[6n", b"\x1b[?2004h", b"\x1b[0m", b"\x1b]0;title\x07",
                     b"\x1b[6n\x1b[?2004h", b"\x1b[1;1R"):
            self.assertTrue(c._prompt_here(b"output\r\nx7game:~# " + tail), tail)
            self.assertTrue(c._prompt_here(b"\x1b[1;32mx7game:~# \x1b[0m" + tail), tail)
        for no in (b"", b"x7game:~#", b"x7game:~# echo", b"x7game:~# \x1b[6necho",
                   b"a\r\nx7game:~# \r\nrunning"):
            self.assertFalse(c._prompt_here(no), no)
        self.assertEqual(x7perf.strip_ansi(b"a\x1b[6nb\x1b[?2004hc\x1b]0;t\x07d"), b"abcd")

    @unittest.skipUnless(SHELLS, "no shell to be the console")
    def test_a_console_that_asks_where_the_cursor_is_after_every_prompt(self):
        work = tempfile.mkdtemp(prefix="x7perf-query.")
        fc = fakeconsole.FakeConsole(work, SHELLS[0][1], ps1="x7game:~# \x1b[6n")
        try:
            with x7perf.Console(fc.port) as con:
                for i in range(10):
                    self.assertEqual(con.run("echo %d" % i).output, str(i))
                    con.sync(60)         # a prompt with the query behind it
                self.assertEqual(con.run("echo after").output, "after")
        finally:
            fc.close()
            shutil.rmtree(work, ignore_errors=True)


class Info(ConsoleCase):
    all_shells = False

    def test_info_and_dir(self):
        info = self.con.info()
        self.assertTrue(info["info"])
        self.assertEqual(info["system"]["nzclk_mhz"], 900)
        self.assertEqual(self.con.remote_dir, self.fc.bench_dir)


class Push(ConsoleCase):
    all_shells = False

    def check_pushed(self, local, name):
        remote = os.path.join(self.fc.bench_dir, name)
        with open(local, "rb") as f:
            want = hashlib.sha256(f.read()).hexdigest()
        self.assertTrue(os.path.isfile(remote))
        with open(remote, "rb") as f:
            self.assertEqual(hashlib.sha256(f.read()).hexdigest(), want)
        self.assertEqual([n for n in os.listdir(self.fc.bench_dir)
                          if n.startswith(".") or n.endswith((".part", ".b64"))], [])

    def test_serial(self):
        local = self.blob(40000)
        r = self.con.push(local, "core.so", net="off")
        self.assertEqual(r["method"], "serial")
        self.assertEqual(r["path"], os.path.join(self.fc.bench_dir, "core.so"))
        self.check_pushed(local, "core.so")
        # the same file again is not sent
        self.assertEqual(self.con.push(local, "core.so", net="off")["method"], "cached")

    def test_empty_and_tiny(self):
        for n in (0, 1, 2, 3, 449, 450, 451):
            local = self.blob(n, "f%d" % n)
            self.con.push(local, "f%d" % n, net="off")
            self.check_pushed(local, "f%d" % n)

    def test_network(self):
        local = self.blob(300000)
        r = self.con.push(local, "net.so")
        self.assertEqual(r["method"], "net")
        self.check_pushed(local, "net.so")

    def test_the_name_defaults_to_the_files(self):
        local = self.blob(100, "my core (1).so")
        r = self.con.push(local)
        self.assertEqual(r["name"], "my_core__1_.so")
        self.check_pushed(local, "my_core__1_.so")

    def test_bad_names(self):
        local = self.blob(10)
        for bad in ("../x", "a/b", ".hidden", "-x", "x" * 65, "a b"):
            with self.assertRaises(x7perf.PushError, msg=bad):
                self.con.push(local, bad)

    def test_network_down_falls_back_to_serial(self):
        self.fc.flag("nc-down")
        local = self.blob(20000)
        r = self.con.push(local, "fb.so")
        self.assertEqual(r["method"], "serial")
        self.check_pushed(local, "fb.so")

    def test_network_forced_does_not_fall_back(self):
        self.fc.flag("nc-down")
        with self.assertRaises(x7perf.PushError) as cm:
            self.con.push(self.blob(1000), "x.so", net="on")
        self.assertIn("usb0 is not up", str(cm.exception))

    def test_a_pc_that_cannot_reach_the_console_falls_back(self):
        # the console listens on 127.0.0.1; the PC tries 127.0.0.2: refused
        self.con.host = "127.0.0.2"
        self.con.connect_timeout = 1      # (refused at once: retrying longer proves nothing)
        local = self.blob(5000)
        r = self.con.push(local, "unreach.so")
        self.assertEqual(r["method"], "serial")
        self.check_pushed(local, "unreach.so")
        # and the receiver the PC gave up on is gone: the port is free again
        self.con.host = "127.0.0.1"
        self.assertEqual(self.con.push(self.blob(300), "again.so")["method"], "net")

    def test_the_connection_is_made_from_the_usb_address(self):
        # (any 127.x address is this PC's: the receiver sees which one was used)
        self.con.pc_host = "127.0.0.5"
        self.assertEqual(self.con.push(self.blob(500), "src.so")["method"], "net")
        with open(os.path.join(self.work, "peer")) as f:
            self.assertEqual(f.read(), "127.0.0.5")

    def test_no_interface_with_the_usb_address_means_no_network_push(self):
        # 192.0.2.0/24 is documentation space: no interface here has it. The
        # file must not be offered to whatever the default route reaches, and
        # the console is not even asked to listen.
        self.con.pc_host = "192.0.2.123"
        local = self.blob(3000)
        r = self.con.push(local, "nolan.so")
        self.assertEqual(r["method"], "serial")
        self.check_pushed(local, "nolan.so")
        self.assertFalse(os.path.exists(os.path.join(self.work, "peer")))
        self.assertTrue(any("no network interface with the address 192.0.2.123" in m
                            for m in self.logs), self.logs)
        self.assertTrue(any("serial line" in m for m in self.logs))
        # forced network: an error that says why
        with self.assertRaises(x7perf.PushError) as cm:
            self.con.push(self.blob(100), "nolan2.so", net="on")
        self.assertIn("not sending the file over any other network", str(cm.exception))
        self.assertFalse(os.path.exists(os.path.join(self.work, "peer")))

    def test_pc_host_any_turns_the_binding_off(self):
        self.con.pc_host = "any"
        self.assertEqual(self.con.push(self.blob(500), "any.so")["method"], "net")

    def test_a_corrupted_serial_transfer_is_caught(self):
        if self.shell == "busybox" and not self.busybox_follows_path:
            self.skipTest("this BusyBox runs its own base64 before the PATH: the "
                          "corrupting stand-in is never called")
        self.fc.flag("b64-corrupt")
        # whatever the first byte is: the corruption appends one, so the data
        # always differs (an earlier one replaced the first byte with an X,
        # which changed nothing in 1 file of 256: a test that failed by luck)
        for first in (b"", b"X", b"\x00", b"Y"):
            local = self.blob(5000, "bad.bin")
            with open(local, "r+b") as f:
                f.write(first)
            with self.assertRaises(x7perf.PushError, msg=first):
                self.con.push(local, "bad.so", net="off")
            self.assertFalse(os.path.exists(os.path.join(self.fc.bench_dir, "bad.so")))
            self.assertEqual(os.listdir(self.fc.bench_dir), [])

    def test_a_console_that_stores_other_bytes_than_it_reports_is_caught(self):
        # x7-bench --receive says the sha256 is right, the file on the card is not
        self.fc.flag("recv-corrupt")
        local = self.blob(3000)
        r = self.con.push(local, "liar.so")       # net, caught, then the serial line
        self.assertEqual(r["method"], "serial")
        self.check_pushed(local, "liar.so")
        self.assertTrue(any("stored on the console has sha256" in m for m in self.logs),
                        self.logs)
        with self.assertRaises(x7perf.PushMismatch):
            self.con.push(self.blob(3000, "b2.bin"), "liar2.so", net="on")
        self.assertFalse(os.path.exists(os.path.join(self.fc.bench_dir, "liar2.so")))


class BenchParse(unittest.TestCase):
    TEXT = ('x7-bench: retroarch ...\n'
            '{"baseline":true,"frames":59,"seconds":1.0,"counters":{"cycles":9,"instructions":4}}\n'
            '{"run":1,"core":"c","content":"r","frames":599,"seconds":10.0,"fps":59.9,'
            '"cpu_seconds":10.0,"timing":"runloop","exit":0,"counters":{"cycles":9}}\n'
            'a stray line\n'
            '{"run":2,"core":"c","content":"r","frames":600,"exit":139,'
            '"error":"retroarch failed: x"}\n'
            '{not json}\n'
            '{"run":3,"core":"c","content":"r","frames":599,"seconds":10.2,"fps":58.7}\n'
            '{"summary":true,"runs":2,"failed":1,"fps":{"median":59.3},"system":{"nzclk_mhz":900}}\n')

    def test_parse(self):
        r = x7perf.parse_bench_output(self.TEXT)
        self.assertEqual([x["run"] for x in r.runs], [1, 3])
        self.assertEqual([x["run"] for x in r.failed], [2])
        self.assertEqual(r.baseline["frames"], 59)
        self.assertEqual(r.summary["system"]["nzclk_mhz"], 900)
        self.assertIsNone(r.error)
        self.assertIn("a stray line", r.log)
        self.assertIn("{not json}", r.log)

    def test_error_line(self):
        r = x7perf.parse_bench_output('{"error":"a game is running"}\n')
        self.assertEqual((r.runs, r.error), ([], "a game is running"))

    def test_empty(self):
        r = x7perf.parse_bench_output("")
        self.assertEqual((r.runs, r.summary, r.error), ([], None, None))

    def test_last_json_and_safe_name(self):
        self.assertEqual(x7perf.last_json('x\n{"a":1}\n{"b":2}\nend'), {"b": 2})
        self.assertIsNone(x7perf.last_json("nothing"))
        self.assertEqual(x7perf.safe_name("a b/c.so"), "a_b_c.so")
        self.assertEqual(x7perf.safe_name(".x"), "x")
        self.assertEqual(len(x7perf.safe_name("y" * 100)), 64)


class Bench(ConsoleCase):
    all_shells = False

    def core(self, text, name="core.so"):
        return self.text(text, name)

    def rom(self):
        return self.text("", "rom.bin")

    def test_bench_runs_and_counters(self):
        r = self.con.bench(self.core("FPS=50\n"), self.rom(), frames=300, repeat=4,
                           counters=True)
        self.assertEqual(len(r.runs), 4)
        self.assertEqual(r.runs[0]["frames"], 299)
        self.assertIn("instructions", r.runs[0]["counters"])
        self.assertEqual(r.baseline["frames"], 59)
        self.assertEqual(r.summary["system"]["nzclk_mhz"], 900)

    def test_without_counters(self):
        r = self.con.bench(self.core("FPS=50\n"), self.rom(), repeat=2, frames=100)
        self.assertNotIn("counters", r.runs[0])
        self.assertIsNone(r.baseline)

    def test_a_bare_name_is_looked_up_in_the_bench_folder(self):
        shutil.copy(self.core("FPS=50\n"), os.path.join(self.fc.bench_dir, "c.so"))
        r = self.con.bench("c.so", self.rom(), repeat=1, frames=100)
        self.assertEqual(len(r.runs), 1)

    def test_a_crashing_core(self):
        with self.assertRaises(x7perf.BenchError) as cm:
            self.con.bench(self.core("FAIL=1\n"), self.rom(), repeat=2)
        self.assertIn("core crashed", str(cm.exception))

    def test_one_failed_run_among_good_ones(self):
        r = self.con.bench(self.core("FPS=50\nFAILRUN=2\n"), self.rom(), repeat=3, frames=100)
        self.assertEqual([x["run"] for x in r.runs], [1, 3])
        self.assertEqual([x["run"] for x in r.failed], [2])

    def test_a_missing_core(self):
        with self.assertRaises(x7perf.BenchError) as cm:
            self.con.bench(os.path.join(self.work, "nope.so"), self.rom())
        self.assertIn("core not found", str(cm.exception))

    def test_a_long_run_times_out(self):
        with self.assertRaises(x7perf.ConsoleTimeout):
            self.con.bench(self.core("SLEEP=20\n"), self.rom(), timeout=1)
        self.assertEqual(self.con.run("echo ok").output, "ok")


if __name__ == "__main__":
    unittest.main()
