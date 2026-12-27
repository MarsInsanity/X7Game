# The on-device performance harness

Purpose: an agent (or a person) tunes emulation speed in a goal-based loop
with real measurements from the console, not guesses. The PC side
(`tools/perf/`, the SDL agent's) builds a core, pushes it over USB, runs
`x7-bench` on the console and reads JSON back. This file is the contract
between the two sides; the console side is described as built. Keep it
current: whoever changes a format or a command changes it here in the same
commit.

Status: the interface (sections 1-6) is fixed; "Device checks" (section 8)
lists what has not been seen on a console yet. The live view and remote
control over the same cable is docs/REMOTE.md.

## 1. The pieces

| Piece | Where | What it is |
| --- | --- | --- |
| `x7-perfstat` | `/usr/bin/x7-perfstat` (package `x7-hwmon`) | runs a command and reports MIPS 74K counters for it and its children, as JSON |
| `x7-bench` | `/usr/bin/x7-bench` (overlay script, BusyBox `sh`) | runs RetroArch headless, unthrottled, with a core, a ROM and optionally a state; prints JSON lines |
| USB network | `usb0`, console `10.77.0.2/24`, PC `10.77.0.1/24` | NCM (default), RNDIS or ECM next to the serial port; only while the USB debug shell is on |
| `/share/bench/` | X7DATA | cores, ROMs, states and results; `/tmp/x7-bench/` when X7DATA is missing (`/tmp` is a 24 MiB tmpfs: a core fits, a big ROM may not; lookups use only the folder in use) |

Nothing listens on the network by default. Every transfer starts from the
serial shell (section 4) and ends with its own process.

Why `x7-perfstat` is in `x7-hwmon` and not `x7-sandbox`: it is a small
host-side tool of the same kind as x7-fbspeed (read the hardware, print
numbers), it needs the same plain C toolchain flags and no sandbox code, and
x7-hwmon's package already installs such tools into `/usr/bin`. x7-sandbox
is the Ports jail and nothing here runs inside it.

## 2. Getting a shell and running commands from the PC

The console shows up as a serial port (a COM port on Windows) whenever
Settings > System > Developer options > USB debug shell is on. **It is off by
default** (a new console, a reset, a missing or invalid `usb_shell` line in
`x7game/devopts`): switch it on first (Developer options appears after
pressing A seven times on Build number in About), or put `usb_shell=on` in
`x7game/devopts` on the SD card from a PC. An update never turns it on (a
`usb_shell=on` already in the file stays, except an untouched one that
0.4.0-rc1 to 0.5.0-rc2 wrote by themselves). Setting a first Security
PIN, or turning child mode on, turns it off (and the shell scripts refuse it
while child mode is on), and turning it back on asks for the PIN. Open it with any speed, flow control none, press Enter:
a root `/bin/sh -l` answers. The network function appears on the same cable
at the same time (section 3), so one plug gives both.

Running a command and getting its output and exit status back over that
shell, robustly (the shell echoes what is typed): send one line and look
for the markers. This is the form the PC side should use:

```
stty -echo; echo X7B-BEGIN-<token>; <command>; echo X7B-END-<token> $?
```

where `<token>` is a fresh random word per command. Everything between the
two marker lines is the command's output (stdout and stderr together; the
tools below write their JSON to stdout and their notes to stderr, so use
`2>/dev/null` for a clean JSON stream and `2>&1` when you want the notes),
and the number after `X7B-END-<token>` is the exit status. `stty -echo` is
sent once per session; a PC that cannot rely on it must ignore the echoed
copy of its own line (it contains the marker text followed by `;`).

Exit statuses of the tools: 0 ok, 1 the work failed (see the JSON `error`),
2 bad usage, 3 refused (a game is running, a precondition is not met),
4 the counters are not available (x7-perfstat without `--best-effort`).

## 3. USB network

* `usb0` on the console is `10.77.0.2/24`; the PC takes `10.77.0.1/24`
  (a fixed address on the new network adapter; there is no DHCP).
* The function is NCM by default. It is chosen at boot and whenever
  `usb_shell` changes, by `/usr/sbin/x7-usb-gadget`, from the file
  **`/boot/x7game/usb-net`** on the SD card's boot partition (one word, put
  there from a PC): `ncm` (default), `rndis`, `ecm`, or `off` (serial only,
  as before this existed).

| OS | Use | Why |
| --- | --- | --- |
| Windows 11, Linux, macOS | `ncm` | in-box driver ("UsbNcm Host Device" on Windows 11) |
| Windows 10 | `rndis` | NCM is not in the box before Windows 11 (the driver has to be picked by hand in Device Manager, and it has a known zero-length-packet quirk); the RNDIS function carries the Microsoft OS descriptors, so Windows 10 binds its own "Remote NDIS" driver by itself. macOS has no RNDIS. |

* **Security gate:** the network function exists only while the USB debug
  shell is on (`usb_shell=on` in the developer options; anything else, and a
  missing file, means off). Turning the
  option off, or setting a Security PIN (which does), removes the function
  within seconds and the cable is a serial port again. With it off nothing
  is reachable: no address, no interface. The gate is the same file as the
  serial shell's (`/usr/libexec/x7-devopts usb_shell`).
* No service listens by default. `usb0`'s address is the only thing the
  cable adds. Listening programs bind to `10.77.0.2` only (so only `usb0`
  can reach them) and are started from the serial shell, for one transfer.
  That `nc -s ADDR` needs BusyBox's 1.10-compatible `nc`, which
  `busybox.fragment` switches on (`CONFIG_NC`, `NC_SERVER`, `NC_EXTRA`,
  `NC_110_COMPAT`); there is no `httpd` in the image and none is needed.
  One listener is always there instead once the gate is on: the remote
  view and control daemon, `x7-remoted` (TCP 5001, same gate, root-equivalent;
  docs/REMOTE-PLAN.md, docs/SECURITY.md 11).
* The function set changes at runtime by unplugging and re-plugging the
  gadget (the PC sees the cable pulled for a moment): `x7-usb-gadget
  net-sync` does it, called by `x7-usb-shell` whenever the frontend applies
  `usb_shell` and every 30 s as a backstop while the shell is off. After
  editing `/boot/x7game/usb-net` run `x7-usb-gadget net-sync` (this ends
  your serial session) or reboot. A function the controller refuses is
  remembered until the wish changes (`/run/x7-usb-net.failed`); the state is
  in `/run/x7-usb-net.state`. Syncs are serialized by a lock folder
  (`/run/x7-usb-net.lock`, a dead owner's is taken over); a sync that is
  killed between unplugging and plugging in (the frontend gives `apply` 5 s)
  is repaired by the next one, which plugs the gadget in again, and the ACM
  link is restored whenever the network function is dropped, so the serial
  shell cannot be lost until a reboot.
* The Ports/apps box refuses `perf_event_open` (EPERM, in its seccomp
  filter): only the root shell, outside the box, can use the counters.
* If the controller cannot carry both functions (too few endpoints), the
  console falls back to serial only and logs why (`x7-report`, kernel log:
  "x7-usb-gadget: ... network function refused"). The serial shell always
  comes up.
* The serial port **number on Windows can change once**: serial+network is a
  composite device (VID 1d6b, PID 0105) which Windows sees as a new device,
  so its serial function may get another COM number the first time (it is
  stable after that). To go back to exactly the old device, put `off` in
  `/boot/x7game/usb-net`. Linux: `/dev/ttyACM*` and `usb0`/`enx...`.

## 4. Moving files (serial command, then network)

The PC tells the console over the serial shell to receive, then connects:

```
x7-bench --receive NAME (--size BYTES | --sha256 HEX) [--port 5000] [--timeout SECS]
```

Console side: validates `NAME` (letters, digits, `. _ + -`, at most 64,
not starting with `.` or `-`, no `/`), listens with `nc -l -s 10.77.0.2 -p
PORT` for one connection (default timeout 60 s, `--size` stops after that
many bytes and refuses more, default cap 128 MiB or the free space minus 1
MiB; `--timeout` covers the whole transfer, not only the wait for the
connection, so raise it for a big file), writes
`/share/bench/NAME`, checks `--sha256` when given, and prints one JSON line
when done: `{"received":"NAME","bytes":N,"sha256":"...","seconds":t}` or
`{"error":"..."}`. Order for the PC: send the command, wait until the shell
prints `X7B-LISTENING` (stdout, once, before it blocks) then connect to
`10.77.0.2:PORT`, write the bytes and close; then wait for the JSON.

The other direction: `x7-bench --send NAME [--port 5000] [--timeout SECS]`
prints `X7B-LISTENING`, then serves `/share/bench/NAME` to the first
connection and ends: `{"sent":"NAME","bytes":N,"seconds":t}`.

Plain `nc` is also there (`nc -l -s 10.77.0.2 -p 5000 > file`), since the
shell is a root shell, but it has none of the checks above.

Ctrl-C (or SIGTERM/SIGHUP) on `--receive`/`--send` ends the listener and
removes the partial file at once; the listener runs in its own process
group, which x7-bench ends. A second `--receive` on a port that still has a
listener refuses ("port ... is already in use") instead of talking to it. A
cut-off transfer's `.recv.<pid>` file is removed at the next `--receive` or
`--list` once its owner is gone.

Files: `x7-bench --list` prints one JSON line `{"dir":"/share/bench",
"free_kb":N,"files":[{"name":"x.so","bytes":N}, ...],"partials":[...]}`
(`partials`: transfers in progress, hidden `.recv.*` files); `x7-bench --rm
NAME` deletes one; `x7-bench --info` prints the console's state (below).

## 5. `x7-bench`

```
x7-bench --core PATH.so --content ROM [--state FILE] [--frames N]
         [--repeat R] [--counters] [--present] [--no-pause-frontend]
         [--log FILE] [--verbose]
x7-bench --info | --list | --rm NAME | --receive NAME ... | --send NAME ...
```

`--log FILE` appends what RetroArch and the core said on stderr, per run (a
core's own messages, errors); `--verbose` adds RetroArch's `--verbose` log to
it (the entry-state lines `[State] Found entry state`, driver choices...).

* `--core` a libretro core (`.so`; a bare name without `/` is looked up in
  `/share/bench/` then `/usr/lib/libretro/`). `--content` the ROM (same
  lookup, then `/share/roms/...` paths are taken as given). `--state` a save
  state file made by the same core (copied into a scratch folder under the
  name RetroArch expects and loaded at start, slot 0). `--frames` default
  1800, at most 1000000. `--repeat` default 3, at most 20.
* RetroArch is started with the video and audio **null drivers**, no vsync,
  no audio sync, no fast-forward limit (`fastforward_ratio = 0`), the null
  input driver, no rewind, no saves written to the card (a scratch folder
  in `/tmp`: RAM), the user's current core options (a copy), and
  `--max-frames`. So the time is the core's own: `retro_run` plus RetroArch's
  per-frame bookkeeping, **without** scaling and scan-out. RetroArch's null
  audio driver switches its whole audio path off ("Failed to initialize
  audio driver. Will continue without audio" is expected in `--log`): the
  core still makes its samples (that cost is in the number), but RetroArch's
  own conversion, resampling and ALSA write are not. That part is small
  (a few hundred microseconds a frame at most on this CPU); a real in-game
  figure is a little lower in fps than this one.
* A `--state` file is not copied: it is linked into the scratch folder under
  the name RetroArch looks for (`<content name without extension>.state`,
  slot 0) and loaded with `--entryslot 0` before the first frame. Check with
  `--verbose --log` that `[State] Loading entry state ... succeeded` is
  there; a state from another core or version makes RetroArch ignore it
  and run from the start without telling x7-bench.
* `--present` instead uses the real `x7fb` video driver (scaling and the
  write to the framebuffer, with page flipping but **without waiting for the
  display's vsync**: `X7FB_NOSYNC=1`), still no audio, still unthrottled. This
  draws over whatever the frontend showed; the frontend repaints at its next
  button press. The difference between the two is the cost of the present.
* It **refuses** (exit 3, `{"error":"a game is running"}`) while RetroArch,
  PCSX4All or a user app/port runs (`pidof` and `/run/x7-app.pid`, as
  x7-launch checks), or another x7-bench. While it runs, x7-hwmon holds off
  Auto-sleep and standby ("a benchmark is running": a POWER tap says "Standby
  not now"; holding POWER still switches off), and the frontend is stopped
  with SIGSTOP so it does not draw while the core is timed (it is found by
  `/run/x7-frontend.pid`, which the frontend writes at start-up, and the pid
  must be a process whose `/proc/<pid>/exe` is `/usr/bin/x7-frontend`: never
  by name, so a look-alike or a test build is not touched; no file or no
  match means nothing is stopped), and continued at
  the end, on any signal and (by a watchdog process) even if x7-bench is
  killed with SIGKILL. `--no-pause-frontend` leaves it running. RetroArch
  runs in a process group of its own: on Ctrl-C/TERM x7-bench ends exactly
  that group, and after a SIGKILL of x7-bench the watchdog ends it, removes
  the scratch folder and the lock, and continues the frontend (within about
  a second). The game check comes after the lock and the frontend stop, so
  nothing can be started in between from the frontend.
* It pins nothing and changes no clock, no governor, no brightness.

### Output: one JSON line per run, then a summary line

```
{"run":1,"core":"/share/bench/x_libretro.so","content":"/share/bench/rom.gba","frames":1800,"seconds":9.8123,"fps":183.44,"cpu_seconds":9.7,"timing":"runloop","exit":0,"counters":{"cycles":5230000000,"instructions":4100000000,...}}
...
{"summary":true,"runs":3,"core":"...","content":"...","frames":1800,"state":true,"present":false,"fps":{"median":183.4,"min":181.9,"max":184.2,"stddev":0.9},"seconds":{"median":9.81,"min":9.77,"max":9.89,"stddev":0.05},"counters_per_frame":{"cycles":2905555,...},"system":{...}}
```

* `seconds` is measured by RetroArch itself from its second frame to its
  last (`X7_BENCH=1`, patch 0005: the line `[X7 bench] frames=F seconds=S
  cpu=C` on its stderr), so core loading, the state load and shutdown are
  not in it; `frames` is F (a frame or two fewer than asked). `"timing":
  "wall"` instead means the line was missing (an older RetroArch) and
  `seconds` is the process's wall time, start-up included; do not compare
  the two kinds.
* `fps` = `frames / seconds`. `cpu_seconds` is the process's CPU time over
  the same frames (equal to `seconds` when nothing else competes for the
  CPU; a large gap means interference).
* `counters` (only with `--counters`) are the totals for the whole process
  from `x7-perfstat`, flat, scaled when the counters were multiplexed
  (section 6). They include start-up. So the summary also has
  `counters_per_frame`: a first short run (`frames0 = 60`, not printed as a
  run, printed as `{"baseline":true,...}`) is subtracted from a full run and
  divided by the difference in frames, which removes core and state loading
  (only when `--frames` is at least 120; the baseline is the first line of
  the output, `{"baseline":true,...}`; `counters_per_frame` is the median of
  the runs, and `derived_per_frame` has `ipc`, `l1i_mpki`, `l1d_mpki` and
  `branch_miss_pct` from those per-frame numbers).
  Counters that could not be opened are absent and listed in
  `counters_missing`.
* `system` (in the summary and in `--info`): `nzclk_mhz` (the kernel's
  `nzclk=` command-line value, the CPU clock the board was started with),
  `cpufreq_khz` (null: this kernel has no cpufreq), `battery`
  (`percent`, `charging`, `charger` from x7-hwmon's state file),
  `temp_c` (null unless a hwmon temperature input exists; this kernel has no
  thermal zone), `mem_available_kb`, `loadavg`, `kernel`, `version` (the
  image's `X7_VERSION`), `fb_hwscale`, `pmu` (`"mips/74K"` or null).
* Errors: one line `{"error":"..."}` on stdout and exit status 1 or 3, no
  other output. A run that fails (RetroArch exits non-zero, no timing line
  and no frames) is `{"run":i,...,"exit":N,"error":"..."}`; the remaining
  runs still happen, and the summary counts only the good ones
  (`"runs"`, `"failed"`).
* Notes (the RetroArch command line used, the scratch folder) go to stderr.
* Stability: run the same arguments twice with nothing else going on:
  fps agree to a few tenths of a percent once the card's cache is warm; the
  first run after pushing a file is slower (page cache). Use `--repeat 3`
  and compare medians; the summary has the stddev.

## 6. `x7-perfstat`

```
x7-perfstat [-o FILE] [--events a,b,c] [--raw NAME=0xNN]... [--user]
            [--best-effort] [--no-derived] -- COMMAND [ARG]...
x7-perfstat --list
```

Runs COMMAND with counters on it and everything it starts (inherited), and
prints one JSON object (to `-o FILE` or stdout; COMMAND's own output is not
touched). Its exit status is COMMAND's (0-255), or 4 when no counter could
be opened and `--best-effort` is not given (COMMAND is not run), 2 bad usage.

Events (default: all of these that exist on the machine): `cycles`,
`instructions`, `branch_misses`, `branches`, `l1i_miss`, `l1i_access`,
`l1d_miss`, `l1d_access` (the last four are MIPS only). The MIPS 74K numbers
come from the kernel's own tables (`arch/mips/kernel/perf_event_mipsxx.c`,
PERF_TYPE_RAW, config = event | 0x80 for an odd-only counter):

| name | raw config | the 74K event | counter | confidence |
| --- | --- | --- | --- | --- |
| `cycles` | generic (event 0x00) | cycles | either | **reliable** |
| `instructions` | generic (0x01) | instructions completed | either | **reliable** |
| `branches` | generic (0x27) | branch instructions | even | reliable (kernel table) |
| `branch_misses` | generic (0x27, odd) | mispredicted branches | odd | reliable (kernel table) |
| `l1i_access` | `0x06` | I-cache accesses | even | kernel table; unverified on this SoC |
| `l1i_miss` | `0x86` | I-cache misses | odd | kernel table; unverified on this SoC |
| `l1d_access` | `0x97` | D-cache accesses (loads and stores) | odd | kernel table; unverified on this SoC |
| `l1d_miss` | `0x98` | D-cache misses | odd | kernel table; unverified on this SoC |

"Unverified" means: the numbers are the kernel's and the 74K manual's, and
the tool does what they say, but nobody has compared them with a known
workload on this SoC. A device check (section 8) does that. `--raw
NAME=0xNN` counts any other event by number (above 0x7f = odd counter), for
the 74K manual's other events; the name is yours.

The 74K has few counters (at most 4 in the kernel's driver; `dmesg | grep -i
perf` says how many this SoC has and whether the PMU has an interrupt), and
each event runs on even counters only, odd counters only, or both
(`branches`, `l1i_access` even; `branch_misses`, `l1i_miss`, `l1d_*` odd;
`cycles` and `instructions` either). So with more events than counters the
kernel **multiplexes**: each event runs for part of the time. x7-perfstat reads
`time_enabled` and `time_running` and scales: `value = raw * enabled /
running`. A counter that ran less than the command did is `scaled: true`.
For a steady workload (an emulator's frame loop) the scaled value is
close; for short or phase-changing commands it is an estimate. Ask for
fewer events (`--events cycles,instructions,l1d_miss`) to get exact counts.

The counters are 32 bits wide (cycles wrap every 4.7 s at 900 MHz), so
x7-perfstat reads every counter twice a second while the command runs; the
kernel adds up the wraps only when it is asked. A run whose cycles come out
far below `wall_s x clock` points at a missed wrap: say so.

Output:

```
{"tool":"x7-perfstat","version":1,"command":"retroarch ...","exit":0,
 "wall_s":12.3,"user_s":11.9,"sys_s":0.3,"maxrss_kb":58000,
 "minor_faults":1234,"major_faults":2,"ctx_voluntary":50,"ctx_involuntary":300,
 "pmu":"mips/74K",
 "counters":{"cycles":5230000000,"instructions":4100000000,"l1d_miss":1.2e7},
 "counter_detail":{"cycles":{"value":..,"raw":..,"enabled_ns":..,"running_ns":..,"scaled":false}, ...},
 "counters_missing":{"l1i_miss":"EINVAL: ..."},
 "derived":{"ipc":0.78,"l1i_mpki":..,"l1d_mpki":..,"branch_miss_pct":..},
 "notes":[]}
```

`counters` is flat (integers; `x7-bench` splices it into its own lines).
`derived` appears when its inputs exist. If the kernel refuses everything,
the output is `{"tool":"x7-perfstat","error":"...","errno":N}` with the
reason in words: `ENOSYS` "this kernel has no perf_event_open
(CONFIG_PERF_EVENTS)", `EACCES`/`EPERM` "perf_event_paranoid is N: run as
root or lower it", `ENOENT`/`ENODEV`/`EOPNOTSUPP` "this CPU has no
hardware performance counters or not this event".

## 7. What the PC side needs, in order

1. Plug in; the serial port and the network adapter appear (section 3).
   Set the adapter's IPv4 to `10.77.0.1/24`, no gateway.
2. Over serial: `x7-bench --info` (the console is alive, clock and battery).
3. Over serial `x7-bench --receive x_libretro.so --size N --sha256 H`, then
   TCP to `10.77.0.2:5000`; same for the ROM and a state.
4. Over serial: `x7-bench --core x_libretro.so --content rom.gba --frames
   1800 --repeat 3 --counters`; read the JSON lines.
5. Change the code, rebuild the core for MIPS, push it again, repeat.

Do not leave a game running (the console refuses) and keep the charger
connected for long runs: the battery state is in the summary because a
discharging console may clock differently from a charging one (it should
not; the summary lets you check). The OTG cable to the PC does not charge
the console; a charger in the DC port at the same time can, though not every
one does (HARDWARE.md, USB), and the serial shell keeps working. Compare runs
made in the same charger state.

## 8. Device checks (not seen on a console yet)

Done on a PC: the C and shell code builds clean for MIPS, x7-perfstat's
error paths and its counting on a machine with a PMU, x7-bench's JSON and
refusals with a stub RetroArch, the gadget scripts against a fake configfs.

Needs the console:

0. `dmesg | grep -i perf`: "Performance counters: mips/74K PMU enabled, N
   32-bit counters available to each CPU, irq M". No irq means counting only
   (fine for x7-perfstat, which polls); no line at all means no PMU and every
   hardware counter will be reported missing.
1. `x7-perfstat --list` then `x7-perfstat --best-effort -- sh -c 'i=0; while
   [ $i -lt 100000 ]; do i=$((i+1)); done'`: cycles and instructions
   non-zero and instructions/cycles plausible (an ash loop: IPC 0.4-0.9). If
   `l1i_miss`/`l1d_miss` come back as `EINVAL`, the raw numbers are wrong for
   this SoC: read the 74K manual's event table and fix `x7-perfstat.c`'s
   table (one line each).
2. A cache check: a program that walks 8 MiB with a 64-byte stride should
   show `l1d_miss` about equal to `l1d_access` and a tiny loop none.
3. The USB gadget: plug into Windows 11, 10 (`rndis`) and Linux: the serial
   port still opens, `ping 10.77.0.2` answers, and **PuTTY does not hang on
   open** (an earlier composite descriptor made it hang; this one is a
   different PID, `0105`). If it does, `off` in `/boot/x7game/usb-net`.
   Check that turning USB debug shell off removes the adapter, and that
   with it off `ping` fails.
4. `x7-bench` with a real core and ROM, 3 runs: the spread (stddev) is small
   and `seconds` agrees with a stopwatch; the frontend comes back after the
   run; `--present` is slower than without it by a plausible amount.
5. The sustained run: 5 minutes of `--repeat 20` on battery and on the
   charger give the same fps.
6. `x7-bench --receive` and `--send` over `usb0`, with a core of several MB:
   the speed (NCM should reach well above the serial port's), and
   `netstat -ltn` shows the listener on `10.77.0.2:5000` only.
7. With `x7-bench` running, a POWER tap says "Standby not now: a benchmark
   is running" and Auto-sleep does not switch off; with `--info` running
   neither is held.
8. RetroArch with `--verbose --state`: `[State] Loading entry state ...
   succeeded` (done on a PC with a stub core and the patched RetroArch; the
   console build is the same source).

Verified on a PC with the real patched RetroArch built for the host and a
stub libretro core (`tests/bench/stubcore.c`, `X7_TEST_RETROARCH`): no
throttle (thousands of fps for an empty core), the timing line, the entry
state loading, and the config keys all being accepted.

## 9. The PC side: `tools/perf/`

Python 3.8+ with **pyserial** and nothing else (`python -m pip install
pyserial`; TOML scenes need Python 3.11+, or write them as JSON). Everything
is a plain script run from `tools/perf/`; the tests are `tests/perf/` (a fake
console, no hardware).

| File | What it is |
| --- | --- |
| `x7perf.py` | the library (`Console`) and a CLI: `ports`, `info`, `run`, `push`, `bench`, `bridge` |
| `scenes.example.toml` | the format of a benchmark set; placeholders only |
| `bench.py` | runs a scenes file on the console (pushing candidate cores), writes `results.json` |
| `compare.py` | two results files in, a per-scene verdict and an exit status out |
| `x7stats.py` | the statistics (median, stddev, exact Mann-Whitney U) and the derived metrics |
| `x7shot.py` | screenshots of the console's screen as PNGs (section 10) |
| `qemu_count.py` | optional: instructions per frame under qemu-user's plugin, a pre-filter |

### 9.1 Connecting

* **Windows (what works, and what this was written for):** run it in Windows
  Python with the console's COM port: `x7perf.py --port COM5 info`
  (`x7perf.py ports` lists them; set `X7PERF_PORT=COM5` once). The composite
  serial+network device may get a new COM number the first time (section 3).
  Give the new network adapter `10.77.0.1/24` (Windows 10: `rndis` in
  `/boot/x7game/usb-net`). Nothing but the framing needs the speed set.
* **Linux:** `/dev/ttyACM0`, in the `dialout` group (or `sudo`), the `usb0`
  / `enx...` interface set to `10.77.0.1/24`. Close PuTTY/minicom first: two
  programs on one port split the console's answers between them.
* **WSL:** WSL cannot open a Windows COM port. Two ways, neither tried on a
  console yet: (1) **a bridge**, which needs nothing from WSL's kernel: on
  Windows `py x7perf.py bridge COM5`, then in WSL
  `x7perf.py --port socket://127.0.0.1:7777 --bridge-token-file F ...` (with
  WSL's *mirrored* networking, `networkingMode=mirrored` in `.wslconfig`,
  `127.0.0.1` is the same machine). **The bridge is a root shell on a TCP
  port, so it is locked:** it listens on loopback only (another `--listen`
  address is refused unless you add `--unsafe-listen`, which you should only
  do on a network you trust completely: with NAT WSL the Windows
  vEthernet address is that kind of address, so prefer mirrored mode or
  `usbipd`); each run makes a random token, written to a user-only file
  (`~/.x7perf-bridge-token`, `--token-file`; `--print-token` prints it as
  well; on Windows the user profile's own permissions are what keeps it
  private) and the client must send it as its **first line**, before
  anything goes to the serial port: copy the file (or the token) to where
  the client runs (`--bridge-token`, `$X7PERF_BRIDGE_TOKEN`, or
  `--bridge-token-file`; the default file is per-OS home, so Windows' and
  WSL's differ). A web page cannot use it (a browser can POST to localhost,
  but it cannot know the token, and anything that starts like a web request
  or a TLS handshake is dropped at once); a wrong or missing token is
  dropped (within 5 s) with nothing sent on; only one client at a time; on
  Windows the port is taken exclusively (`SO_EXCLUSIVEADDRUSE`), not
  shared. (2) **usbipd-win**
  passthrough of the USB device into WSL, which needs a WSL kernel built with
  `cdc_acm` (the stock one may lack it): then it is `/dev/ttyACM0`.
  The network transfer needs WSL to reach `10.77.0.2`, which a NAT'd WSL 2
  may not; `--net off` uses serial only (slow, below). Simplest for an agent
  that lives in WSL: call Windows Python from it (`py.exe`/`python.exe`) for
  `bench.py`/`x7perf.py`, and keep the builds in WSL (`\\wsl.localhost\...`
  paths work as file arguments).

### 9.2 `x7perf.py`

`Console` talks to the root shell over serial. Each command goes out as **one
line**, `printf` marker, the command, `printf` marker with `$?`, each marker
with a fresh nonce: the exit status is exact, the output is exactly what the
command printed (stdout and stderr; the final newline removed), a line editor's
or the tty's echo and the prompt cannot get between the markers (the line
is echoed before it runs), a marker-looking line in the output is just
output, and a late answer of an interrupted command is never taken for the next
one's. A command that exceeds its timeout gets Ctrl-C and a resync (a
prompt, then a proven round trip) and raises `ConsoleTimeout`; if the prompt
does not come back, `ConsoleLost`. This framing is what the doc's section 2
suggests, with `printf` markers (so the echoed copy of the line cannot be
mistaken for them) and no assumption that `stty -echo` worked (BusyBox's line
editor echoes on its own; tested under bash, dash and BusyBox ash).

```python
import x7perf
with x7perf.Console("COM5") as con:              # or Console("/dev/ttyACM0", host="10.77.0.2")
    con.info()                                    # x7-bench --info as a dict
    r = con.run("uname -a")                       # r.output, r.status
    con.push("build/gpsp_libretro.so", "cand.so") # -> /share/bench/cand.so, sha256 checked
    res = con.bench("/share/bench/cand.so", "/share/roms/gba/G.gba",
                    state=None, frames=1800, repeat=5, counters=True)
    res.runs, res.baseline, res.summary, res.failed
```

* **Push** (`push LOCAL [--name NAME]`): over the USB network with
  `x7-bench --receive NAME --size N --sha256 H` (section 4: it prints
  `X7B-LISTENING`, then the PC connects to `10.77.0.2:5000`) **from the PC's
  own address on that network, `10.77.0.1`** (`--pc-host`; the connection is
  bound to it, so it can never go out the default route to an unrelated host
  if the adapter is not set up: with no local interface having that address
  the network is not tried at all, the console is not asked to listen, and
  the push says why and goes to serial; with `--net on` it fails with that
  message). If the console says usb0 is down or the PC cannot connect within
  5 s, Ctrl-C is sent (x7-bench traps it and kills its listener, so the port
  is free again) and the file goes **as base64 over the serial line** (about
  8 KB/s: a 1 MB core takes two minutes), written to
  `/share/bench/NAME.part`, verified with `sha256sum` on the console, then
  renamed. `--net off` forces serial, `--net on` forbids the fallback. A
  file already there with the same sha256 is not sent again (`"cached"`).
  Names are x7-bench's: letters, digits, `. _ + -`, at most 64. The serial
  fallback needs `base64` and `sha256sum` on the console (BusyBox has them).
* **Bench**: `x7-bench`'s JSON read as in section 5: `baseline` (the short
  first run of `--counters`), the good runs (`fps`), the failed ones
  (`error`), the summary, an `{"error": ...}` refusal (raised as `BenchError`
  with the message). The timeout is generous (120 s + a quarter of a second
  per frame and repeat); a core slower than 4 fps needs `--timeout`.
* A game or an app running makes `x7-bench` refuse with exit 3; the harness
  reports that and does not wait.

### 9.3 Scenes (`scenes.example.toml`)

TOML (or JSON, same keys): `[defaults]` and `[[scene]]` tables. A scene has a
`name`, a `system` (free text), a `core` (name: `/usr/lib/libretro/<core>_libretro.so`)
or `core_path`, a `content` (the ROM **on the console**: an absolute path
such as `/share/roms/...`, or a bare name in `/share/bench`), an optional
`state`, `frames` (10 to 1000000; counters need 120+), `repeat` (1 to 20; use
5 or more: the U test cannot reach p < 0.05 with fewer than 4 a side), `counters`,
`present`. **The ROMs are the owner's: they stay on the console and in the
owner's own, git-ignored copy of the file (`tools/perf/my-scenes*.toml`); the
repo has the placeholder example only, and `tests/perf` checks it names
nothing real.** Windows-style or `..` paths are refused when the file is read.

### 9.4 `bench.py`

```
bench.py --scenes my-scenes.toml --out base.json [--only REGEX] [--label TEXT]
bench.py --scenes my-scenes.toml --core-override gpsp=build/gpsp_libretro.so --out cand.json
bench.py --scenes my-scenes.toml --dry-run          # check the file, no console
```

`--core-override NAME=PATH.so` (repeatable) replaces the console's core in every
scene whose **name, core or system** is NAME (in that order of precedence).
Each distinct file is pushed once, as `<sha256 first 8>-<file name>` in
`/share/bench`, so every build of a candidate has a file of its own and
nothing is sent twice. Per scene it checks that a core and ROM given as paths
exist (a missing one fails that scene only), runs `x7-bench`, and records it.
Exit status 0, 1 when some scene failed (the results are written anyway), 3
when it could not start. Its results file:

```
{"schema":1, "created", "label", "overrides":[...], "device":{clock, charger, charging, temp},
 "scenes":{ NAME:{ "ok", "error"?, "system", "core", "core_file", "candidate"?{file, sha256, remote, method},
   "content","state","frames","repeat","counters","present",
   "runs":[x7-bench run lines], "failed_runs", "baseline", "summary" (the device's own),
   "device":{...}, "wall_seconds",
   "metrics":{ fps, instr, cycles, ipc, bmiss, imiss, dmiss : {n, median, mean, min, max, stddev} } }}}
```

`fps` is `frames/seconds` of each run as x7-bench reports it. The counter
metrics are computed **per run, per frame, with the start-up subtracted**:
`(run counters - baseline counters) / (run frames - baseline frames)` (what
x7-bench does for its own `counters_per_frame`, but per run so that the spread
is known): `instr` instructions per frame, `cycles`, `ipc` (instructions /
cycles), and per 1000 instructions `bmiss` (branch misses), `imiss`
(`l1i_miss`), `dmiss` (`l1d_miss`). The cache events are marked unverified
on this SoC in section 6: trust `instr`, `cycles` and `ipc` first.

### 9.5 `compare.py`

```
compare.py base.json cand.json --goal fps:+10% --max-regress 2%
```

| Exit | Meaning |
| --- | --- |
| 0 | the goal is met (or none was given) and nothing regressed |
| 1 | the goal is not met |
| 2 | a regression: a scene got significantly slower by more than `--max-regress` (always judged on fps), or a scene that worked in the baseline failed in the candidate |
| 3 | unusable input (a bad file, no common scene, a bad `--goal`) |

A change is **significant** only if the medians differ by more than 2 times
the larger standard deviation **and** a two-sided Mann-Whitney U test of the
repeats gives p < 0.05 (exact for up to 20 runs a side, no ties; normal
approximation with tie correction otherwise); with fewer than 4 repeats on a side
that test cannot reach 0.05, so only the 2-sigma rule is used and the
output says so; with fewer than 2, the verdict is `inconclusive`. Changes
under 0.5% are `same` (`--noise-floor`). Verdicts: `better`, `worse`, `same`,
`inconclusive`, in the metric's own direction (more fps is better, fewer
instructions are better). `--method both|mwu|sigma`, `--sigma`, `--alpha`.

`--goal METRIC:[+|-]N[%]`: `fps:+10%` (at least 10% more), `instr:-20%`, `ipc:+5%`,
`dmiss:-30%`, or absolute (`fps:+5`). With `--goal-mode mean` (default) the
geometric mean over the scenes must meet it **and** at least one scene must have
changed significantly the right way (noise alone cannot meet a goal);
`--goal-mode all` wants every scene to meet it, significantly. `--scene REGEX`
restricts the scenes; `--json FILE` writes the whole analysis; the last line is
`RESULT: goal met | goal not met | REGRESSION | no regression`. It also warns when
the two runs differ in CPU clock, charger state or temperature (more than 10): such
numbers are not comparable. Scenes only in the baseline are skipped with a note.

### 9.6 The tuning loop

```
bench.py --scenes my-scenes.toml --out base.json                  # once, same session
# edit the core, build it (9.7), then:
bench.py --scenes my-scenes.toml --core-override gpsp=out/gpsp_libretro.so --out cand.json
compare.py base.json cand.json --goal fps:+10% --max-regress 2%   # exit 0/1/2
```

* Measure the baseline **in the same session as the candidate** (the card's
  cache, the temperature and the battery drift): re-run `base.json` when
  the console was off or the charger changed; `compare.py` warns.
* Run the candidate twice if a verdict is borderline; one scene showing
  `better` among ten `same` is a hint, not a result.
* `--counters` costs a short extra run and a little speed; leave it on for
  the scenes you tune (the counters say *why*), off for a pure speed check.

### 9.7 Building a candidate core

Use the Buildroot toolchain: it is the image's own (glibc, MIPS32r2, hard
float FPXX, `-mtune=74kf2_1`), so the `.so` loads on the console. Debian's
`mipsel-linux-gnu-gcc` builds code the tests compile-check, but its ABI
defaults may differ: do not benchmark with it.

* In a Buildroot output (`make -C buildroot BR2_EXTERNAL=$PWD/br2-external
  O=$OUT x7game_r36sx_defconfig`, then `make -C $OUT`), after the first
  full build: `make -C $OUT libretro-gpsp-rebuild`. The `.so` is
  `$OUT/build/libretro-gpsp-<version>/gpsp_libretro.so` and, after the
  package's install step, `$OUT/target/usr/lib/libretro/gpsp_libretro.so`.
  For quick iteration put the core's sources in a folder of yours and use
  Buildroot's `local.mk` (`BR2_PACKAGE_OVERRIDE_FILE`, a line
  `LIBRETRO_GPSP_OVERRIDE_SRCDIR = /path/to/gpsp`): `make libretro-gpsp-rebuild`
  then rsyncs and rebuilds only what changed.
* By hand: `$OUT/host/bin/mipsel-buildroot-linux-gnu-gcc` (and `-g++`) with the
  core's own libretro makefile and the flags of `br2-external/external.mk`
  (`X7_LIBRETRO_CC_FLAGS`, `platform=unix`), as `libretro-*.mk` do.
* **The Buildroot output of the SDL work (`/home/amarey/x7sdl.N6yqcd/out`,
  9.6 GB) has the toolchain and the SDL libraries built, but no RetroArch
  and no libretro core.** It can be used as is for the compiler
  (`out/host/bin`) and, for a core, `make -C out libretro-<core>` builds it there
  (it downloads that core's source and builds; nothing else is needed); it is
  not a full firmware build, so there is no `x7-bench`/RetroArch for
  `qemu_count.py` either (`make -C out retroarch` builds that). Delete it
  when a proper output exists.

### 9.8 `qemu_count.py` (optional pre-filter)

Instructions per frame under qemu-mipsel with the TCG plugin `libinsn`, with the
image's own MIPS RetroArch (null drivers) and a sysroot (`output/target`): two
runs of different length, the difference divided by the frames, so start-up is
removed. **It is a filter, not the score:** it counts instructions, not cycles,
cache or branch misses; use it to drop a change that does not reduce the
instruction count before spending a console run, never to claim a speed-up.
It needs a qemu **with plugin support**: Ubuntu 24.04's `qemu-user-static` 8.2.2,
which this PC has, has **none** (`-plugin` is rejected), so it was only tested
with a stand-in qemu, and the tool says so when asked. The dynamic `qemu-user`
package, or qemu built with `--enable-plugins` (libinsn is in its `tests/plugin/`),
will do.

### 9.9 Not seen on a console yet

All of section 9 was tested against a fake console (a real shell behind a pty,
the perf section of `tests/README.md`) and against the overlay's real `x7-bench`
script with a stub RetroArch; none of it against a console. To check, in order:
(1) `x7perf.py info` over the real COM port (the serial framing under PuTTY-free
Windows, the prompt pattern, Ctrl-C reaching the foreground program: if the
shell has no job control, a timed-out `x7-bench` keeps running and the next
command waits for it; then `x7-bench` must be stopped by hand); (2) `push` with
`--net on` over the real NCM link, and `--net off` for the serial speed; (3) a
real `bench.py` of two scenes; (4) that `x7-bench --receive`'s `X7B-LISTENING` and
JSON arrive through the real tty without being cut by the line editor.

## 10. Screenshots: `tools/perf/x7shot.py`

PNGs of what the console's screen shows, over the same serial shell: for the
README, posters, bug reports. Nothing is installed on the console and no
network is needed; it uses `x7perf.py`'s `Console` (section 9.2), so it
connects the same way (section 9.1: `--port`, `$X7PERF_PORT`, the bridge's
token options for WSL).

```
python x7shot.py storage carousel      storage.png, then carousel.png
python x7shot.py -i                    Enter takes a shot (type a name first, or not), q quits
python x7shot.py --every 2 --count 10 menu    menu-01.png ... menu-10.png, one every 2 s
python x7shot.py --every 1 --count 600 --changes walk   10 minutes; only new screens are kept
```

A burst goes on past a shot that fails (it says which); with `--changes` it
keeps only the shots that differ from the last one kept, so a walk through
the menus, holding each screen a second or two, leaves one PNG per screen
(and one per frame of whatever moved).

`--out DIR` puts them elsewhere; an existing PNG is never overwritten
(`name-2.png` comes instead) unless `--force`. The USB debug shell must be on
and no other program (PuTTY) on the port; child mode closes the shell, so
nothing can be taken while it is on (by design: section 2).

**How it reads the screen.** One command line, in a subshell, with only
`cat`, `dd`, `gzip` and `base64`:

1. `/sys/class/graphics/fb0/` gives `bits_per_pixel` (16 while the frontend
   or a game runs, 32 for the text console at start-up), `stride` and `pan`.
   The panel is 640x480 in every mode (the GMA driver's `WIDTH`, `HEIGHT`).
2. With two pages (`virtual_size` 640,960), `pan`'s y is the page on screen:
   `dd bs=<stride> skip=<y> count=480` reads that page and nothing of the one
   being drawn. `pan` is read again afterwards; if it moved, the page is read
   again (up to 5 times, then the PNG is kept with a warning that it may be
   torn).
3. With the GMA's hardware scaling on (`scale` reads
   `src_w src_h out_w out_h out_x out_y sharp|smooth`, patch 0019), only the
   frame's `src_h` rows are read; the PNG shows it as the screen does,
   stretched to its window with black around it (`sharp` is pixel
   duplication; the polyphase filter of `smooth` is approximated as
   bilinear). `--raw` keeps the game's own frame instead (320x240, say).
4. It goes gzip'd and base64'd between x7perf's markers and is checked for
   its length on the PC. RGB565 is decoded as fb.c's `write_ppm` does (the
   top bits repeated into the low ones); 32 bits as B, G, R, X.

A screen of flat colours gzips small; how many KB go over the line and how
long a shot takes are printed with each one. On the R36SX, at 640x480 RGB565
over the USB serial shell, a still screen takes 0.3 to 0.4 s and 0 to 36 KB
(a black screen rounds to 0);
a shot taken while the screen moves is read again and takes 0.5 to 0.8 s.
The frontend redraws nothing while nothing moves, so the page does not flip
during a still shot.
The temp file is `/tmp/x7shot.raw` (tmpfs), removed after each shot; a burst
stopped in the middle of a shot can leave it until the next restart, or
`x7perf.py run 'rm -f /tmp/x7shot.raw'`.

Tested against the fake console (`tests/perf/test_x7shot.py`: both pages, the
32-bit console, a scaled frame and a window, errors, the command line), and
on a console: more than 300 shots kept with `--every 1 --changes` while the
menus, the About page, the storage page, the security pages and the start-up
PIN were walked through, and RetroArch's quick menu over a game. RGB565's
channel order is right (the accents and shell colours match the screen).
