# Remote view and control over the USB cable (design)

Purpose: a PC sees the console's screen live and drives it - a person in a
desktop window, and AI agents in a tuning loop that need a scriptable API:
screenshot, press buttons, wait for the screen to change or settle, launch a
game, read logs and frame timing. One cable, already plugged in for the
perf harness (docs/PERF-HARNESS.md).

This file is the design; the contract with the PC side is sections 1-3 and
6, and whoever changes a format changes it here in the same commit.
Nothing here copies CyberOS's r36_live.py (no licence): our own protocol,
our own code.

Status: design only, nothing built. Every throughput and CPU number below
is an estimate from the code and USB 2.0 HS; section 8's device checks are
what turns them into facts.

## 1. Transport

The gadget (br2-external/board/r36sx/overlay/usr/sbin/x7-usb-gadget) gives
two transports on one cable, both gated by the USB debug shell switch:

| | Serial (CDC ACM, ttyGS0) | USB network (NCM/RNDIS/ECM, usb0 10.77.0.2/24) |
| --- | --- | --- |
| Ceiling | USB 2.0 HS bulk: several Mbit/s in the best case, but the port is owned by the root shell's line discipline; x7perf's base64 push over shell commands measures about **8 KB/s** | USB 2.0 HS bulk, NCM 16-packet NTBs: tens to low hundreds of Mbit/s on a PC; on this 900 MHz MIPS the TCP stack, the copies and the compression are the limit, not the wire: budget **2-5 MB/s sustained** until measured |
| Live view | **No.** The shell owns the port while the gate is on, and when it is off the gate is off. Streaming raw bytes through a shell is neither fast nor robust | **Yes** - the one transport for the stream and the input channel |
| What the PC does today | x7perf (Console), x7shot (a screenshot in 2-6 s) | x7-bench --receive/--send over TCP from 10.77.0.1 |

**Decision: TCP over usb0, port 5001** (5000 is x7-bench's). The daemon
listens while the gate is on, so agents need no arming step: connect and
talk. Serial stays what it is today - control commands (logs) and
x7shot for a still picture; the PC library keeps using x7perf's Console for
those, so nothing about the serial side changes.

### Frames: what the stream can reach

A full screen is 640x480 RGB565 = **600 KB** (a scaled game's own frame:
320x240, 150 KB; the scale attribute names the window, as x7shot reads it).
Costs per full frame on the device, all estimates:

- read or copy the visible page through the page-flip retry (x7shot's
  method): 1-3 ms;
- compare against the last sent frame (the delta's basis): 1-3 ms;
- send raw over TCP: bounded by the 2-5 MB/s budget, 120-250 ms at 600 KB -
  i.e. **raw full frames: 3-5 fps, 30-50% of the CPU**. Not a mode for live
  use while a game runs.

Real content is mostly still, so the stream works on **dirty tiles** (64x64,
RLE-compressed, no zlib - zlib on this core is 1-3 MB/s and would cost more
CPU than the pixels are worth):

- typical emulator and frontend content changes 2-10% of tiles per frame:
  12-60 KB per frame, 30 fps costs about 1-3 MB/s and **5-10% of the CPU**;
- a full-screen wipe (a scene change) is a burst: the daemon sends at most
  N tiles per tick and the rest next tick, so one heavy frame never stalls
  the game for more than one budgeted slice.

So: **10-15 fps default cap, 30 fps when the tiles allow, RLE tiles, no
zlib**, numbers to be checked by the section 8 measurement.

### Staying out of the benchmarks

The stream must not distort the numbers the agents measure. Four rules:

1. **Nice + batch.** The daemon runs itself at nice 19 (SCHED_BATCH). An
   emulator core at normal priority always wins the CPU; the stream's
   latency grows before the game's fps moves.
2. **Frame on demand.** Streaming is off unless the PC asks (STREAM on).
   The agent loop that benchmarks a core uses SHOT and FRAME_STATS, not the
   stream; the viewer user turns STREAM on.
3. **Pause under x7-bench.** The daemon watches /run/x7-bench.lock (the
   same lock docs/PERF-HARNESS.md 5 uses) and stops sending frames while a
   benchmark holds it; the PC is told (`{"event":"paused"}`) and its wait
   calls switch to polling SHOT. Nothing of the stream runs against a
   timed run.
4. **Idle skip.** Nothing changed: no frame, no CPU. With the stream on and
   the screen still, the daemon costs one hash of the page per tick.

## 2. Device side

**Package `br2-external/package/x7-remote`**, like x7-hwmon (local site,
GPL-3.0-or-later, plain C, no new library): installs one binary,
`/usr/sbin/x7-remoted`, and one init hook.

**Started how:** init respawns it (inittab, like x7-usb-shell) and it
**gates itself**. Every 30 s and on SIGUSR1 (x7-usb-shell's `apply` sends
it, the same wake the waiting shell gets) it re-reads the gate (section 4);
gate off: it stops listening, destroys its uinput device, writes
`off` to /run/x7-remote.state and sleeps - the process stays so a switch
takes effect without a reboot. Gate on: listen on **10.77.0.2:5001 bound to
usb0 only** (nothing reachable from any other interface, the rule
PERF-HARNESS 3 already sets), create the input device (section 3). The
state file holds exactly `off`, `listening` or `connected` (no address).

**The screen it reads** is x7shot's logic in C (tools/perf/x7shot.py
`capture_command` is the reference): stride, bpp and the visible page from
/sys/class/graphics/fb0/pan, read again when the page flipped under the
read; the scale attribute at
/sys/bus/platform/devices/1883a000.framebuffer/scale names the window a
scaled game uses, so only those rows are read and the tiles are of the
frame, not the letterboxed screen. The daemon holds the last frame in RAM
(~1.2 MB for both pages' worth, fine next to 114 MB).

**The protocol.** One TCP connection at a time (a second connect is
refused, the same one-client rule the perf bridge uses). After connect the
daemon sends one ASCII banner line:

    X7R/1\n

and from then on every message is **4-byte big-endian length + payload**;
the payload's first byte is a tag:

- `J` a JSON object, one line (control both ways; unknown command answers
  `{"id":n,"error":"unknown","v":1}`);
- `F` a frame block: the 16-byte header is the field list below in
  order, big-endian like the length prefix, then two zero pad bytes so
  the tiles start at a 16-byte offset every reader agrees on; then the
  tiles, each `u16 x, u16 y, u16 w, u16 h, u16 rlelen, rle bytes`
  (tile headers big-endian; RLE: runs of `u16 count, u16 pixel`
  little-endian, the fb's own byte order; count 1..65535; codec 1).
  The PC composes tiles over its own copy of the frame. A stream that
  starts (STREAM on) opens with the whole frame, so a PC that joins
  mid-session needs no earlier SHOT.

Control commands (JSON, all with `"v":1`; successes
`{"id":n,"ok":true,...}`): `HELLO`, `SHOT {raw}`, `STREAM {on,fps}`,
`INPUT {op:down|up|tap, btn, ms?}`, `STATE`, `LOG {n}`, `LAUNCH
{system, rom}`, `FRAME_STATS`, `BYE`. SHOT's reply carries `frame` (the
block's frame id), `w`, `h`, `scale` (the six scale numbers, or
`"none"`) and `retries`, and is followed by one full-frame block.
FRAME_STATS replies `cps` (ticks with a change per second over its
window), `retries`, `fps`, `bytes` and `dirty`, the tiles changed since
the last SHOT or FRAME_STATS reply, whichever came later - wait_change
and wait_stable read that count. Unknown command answers
`{"id":n,"error":"unknown","v":1}`; a byte-count mismatch or a bad tag
closes the connection (the client resyncs by reconnecting; the state
was already in the last SHOT).

## 3. Input injection

The constraint that decides this: the **frontend reads devices, not the
pad** - input.c opens the virtual pad "X7 Game Gamepad" when it exists
(prefer pad mode) and otherwise every raw event device with game buttons;
its FN detection and the child-mode press accounting (`sec_press`) live in
the raw-device watch path. x7-padd, meanwhile, opens every event device
that has forwarded buttons and is not named PAD_NAME, and merges each
source's held bits into its one uinput pad, which emulators read.

So one injected device feeds both worlds, the same way a USB pad plugged
into the console's host port already does:

**The daemon creates a second uinput device, "X7 Remote Pad"** (name not
PAD_NAME, so x7-padd opens it as a source and the frontend's raw scan
excludes only PAD_NAME): all forwarded buttons (B, A, X, Y, L1, L2, R1,
R2, START, SELECT), **BTN_MODE (FN)** and ABS_HAT0X/Y - the FN key and
D-pad matter, see below. Events the PC sends are written there with the
usual EV_SYN.

What each consumer then sees:

- **Emulators, and the frontend in pad mode:** x7-padd reads the Remote
  Pad as one more source and its merge rules put the remote's buttons into
  the virtual pad. A running emulator keeps the virtual pad, so injection
  reaches a game launched before the connection was made. Ports inside the
  sandbox read the virtual pad too (the box passes it), so injected input
  reaches them without the daemon ever being inside the box.
- **The frontend in raw-fallback mode** (pad missing): its scan takes every
  device with BTN_SOUTH or BTN_DPAD_UP except the virtual pad - the Remote
  Pad qualifies - so it reads the injection directly.
- **FN combos and play-time accounting:** these live on raw devices, and
  the Remote Pad is a raw device: the frontend's watch sees FN press and
  release with the event's own timestamps, the combos work (FN + volume,
  FN + X for the menu, the child-mode SELECT panel), and every injected
  press feeds `sec_press` exactly as a physical one does.
- **x7-hwmon** keeps reading its raw devices; the Remote Pad forwards no
  VOL or POWER keys, so volume, brightness, idle timers and power-off are
  untouched by injection. An injected FN tap is the frontend's, as on the
  console.

One honest gap: while the in-game menu has the raw buttons grabbed
(EVIOCGRAB, input.c `watch_grab`), the Remote Pad's BTN_MODE press is
queued by the grab like any raw device's, so FN still works; the game's own
pad reading (the virtual pad) is not grabbed. No change needed there.

The device is destroyed when the connection ends, when the gate turns off,
or when the daemon is killed - the kernel drops it, x7-padd sees the source
go away and releases only what it held (its existing `drop_source` path),
so no button sticks.

## 4. Security

**Remote control is root-equivalent.** It presses every button: START on
the play-time lock screen, the PIN wheel's digits, the child-mode exit
panel - whoever drives the pad drives the console. Treat it as the shell's
equal everywhere below.

- **Gate: the same switch as the shell.** No new developer option in v1;
  the daemon runs exactly while `x7-devopts usb_shell` says on and child
  mode says off. That is off by default (a missing or invalid devopts line
  is off), turning it on asks for the PIN (security.c already closes
  usb_shell on a first PIN or child mode, and turning it back on asks), it
  is closed when a first PIN is set or child mode turns on, and the network
  function the stream needs is already removed with the switch
  (x7-usb-gadget). One knob, one document (SECURITY.md gains a section);
  a separate `usb_remote` switch would add UI for no real separation,
  because remote control is not less than root. Revisit in v2 only if the
  owner wants streaming without the shell.
- **Fail closed, twice.** The daemon keeps x7-usb-shell's `child_mode()`
  reading in C: any child= other than empty or 0, an unparsable or
  unreadable security file (or a security.tmp a crash left in its place)
  counts as child mode, and a devopts check that fails for any reason
  counts as off. The gate is re-checked every 30 s and on SIGUSR1 - a
  switch change closes an open listener within seconds, dropping its
  client. The PC scripts fail closed the same way: no banner line, no
  session; an unexpected close ends the viewer's injection first (release
  all), then the stream.
- **A visible indicator while a PC is connected.** The daemon writes
  /run/x7-remote.state holding exactly `off`, `listening` or `connected`
  (no address); the frontend draws a small corner dot while the state is
  `connected` (a hook read from that file, the same way it already reads
  /run/x7-display.state and the battery state). A person holding the
  console can see the cable is watching. Whether the dot should also be
  drawn by emulators (an `X7_OSD remote` line on the command FIFO, like
  the volume pill) is an open question.
- **Never reachable from apps or ports.** The sandbox gives its tenants an
  empty /run (no daemon socket - there is no socket, only TCP anyway), a
  network namespace of their own (no route to 10.77.0.2), and only the
  device nodes its permissions list (the framebuffer, the sound card, the
  virtual pad - not the Remote Pad's node, which they do not need: its
  state reaches them through the virtual pad). The daemon binds
  10.77.0.2 only, so nothing but the cable's network reaches it, and the
  connection must come from the PC's 10.77.0.1 (checked, as x7perf's push
  checks its own source address).
- **What it still does not stop** (the same honesty as SECURITY.md 1):
  the cable's owner is a parent's PC; the gate's threat model is a child
  or a guest with the console, and the card remains the master key.

## 5. The PC side

**`tools/remote/x7remote.py`** - a library first, like x7perf.py:

- `class Remote` wraps two things: x7perf's `Console` (serial: STATE's
  shell bits, LOG, push, bench) and one TCP socket
  to 10.77.0.2:5001 (SHOT, STREAM, INPUT, FRAME_STATS, LAUNCH). It reuses
  add_connection_args' options and the bridge's token handling as-is.
- CLI: `x7remote.py shot|press|hold|release|wait|launch|log|stream|state`
  (one-shot verbs for scripts and agents), `x7remote.py view` opens the
  window.
- **Windows, Linux, WSL.** Control over serial works everywhere x7perf
  does (COMx, /dev/ttyACM0, socket:// through the bridge). The TCP side
  needs this PC to hold 10.77.0.1 on the USB adapter: native Windows and
  Linux have it from the NCM adapter. WSL: mirrored networking shares the
  adapter and its addresses, so 10.77.0.1:5001 is reachable as-is; on NAT
  WSL there is `x7remote.py relay COM5 --listen 127.0.0.1:7778` - run on
  Windows, it holds the TCP side and tunnels it over the same socket://
  bridge WSL already uses for serial (the bridge's token rule applies
  unchanged). The library takes `--host`/`--relay` and picks the path.

**`tools/remote/x7view.py`** - the viewer window:

- **pygame** (`pip install pygame`) when present: a 640x480 (scaled to the
  window) window at the stream's fps, keyboard and a PC gamepad (pygame's
  joystick API) mapped to the console's buttons (the default map is the
  obvious one: arrows, Z/X = B/A, A/S = Y/X, Q/W = L1/R1, 1/2 = L2/R2,
  Enter = START, Right-Shift = SELECT, F = FN; `--map` overrides), FN held
  for a combo, F10 releases all (the panic key).
- **tkinter** as the no-install fallback (stdlib everywhere): same window
  at the stream's fps via PhotoImage; keyboard only, no gamepad. Good
  enough to see and click through the frontend; pygame is the recommended
  install for play.
- Both windows draw the connection state and the paused-under-bench
  banner.

## 6. The agent API

All on `Remote`; times are seconds, buttons use the console's names
(`up down left right a b x y l1 l2 r1 r2 start select fn`):

| Call | Semantics |
| --- | --- |
| `shot(raw=False) -> Frame` | one frame now (STREAM off is fine): pixels, w, h, the scale it came from, and the flip-retry count. `raw` changes nothing: the daemon already reads the game's own frame (the scale window), so `raw=False` returns the same thing. This is the truth the PC composes its stream view from too. |
| `press(btn, ms=120)` | down, sleep ms, up; returns after the up is sent. |
| `hold(btn)` / `release(btn)` / `release_all()` | explicit half-presses for agent logic; `release_all` is also what a lost connection runs (fail closed). |
| `tap_seq(btns, ms=120)` | press in order, for menus and PIN wheels. |
| `wait_change(timeout, thr=1) -> float` | returns when the screen differs from the last SHOT (device-side tile count above `thr` tiles), with the seconds it took; None on timeout. Uses the daemon's change detection (it hashes the page every tick anyway), so no pixels move for this - except while a bench pause is on, when it polls SHOT instead. |
| `wait_stable(ms, timeout) -> bool` | true when the screen has not changed for `ms` (polling SHOT while a bench pause is on, as `wait_change` does). |
| `launch(system, rom)` | sends LAUNCH over TCP; the daemon execs `x7-launch <core> <path>` (`/share/roms/<system>/<rom>`), the core being the system's first installed emulator from `/usr/share/x7game/systems.txt`, as the frontend picks it. It returns when the emulator's `/run/x7-emu.info` exists (or the launcher refused), and is never retried - a second LAUNCH would start the game twice. It no longer goes over the serial shell. Not counted toward the play allowance, because the frontend does not start it (SECURITY.md 5.1). |
| `log_tail(n=100) -> str` | the last n lines of the emulator's stderr (x7-bench `--log`'s source when it was launched that way, else /run/x7-emu.log when present). |
| `frame_stats(window=10) -> dict` | the daemon's own view: changes per second in the last window (a proxy for fps that needs no emulator cooperation), the flip-retry count, the stream's fps and bytes. For a real timing number the agent still uses x7-bench (docs/PERF-HARNESS.md 5); this is the cheap signal between runs. |
| `state() -> dict` | gate, child mode, client, stream on/off, fps, the last launch's game, battery and load (from x7-bench --info over the shell). |

**The loop** (benchmark a core, then try a change):

```python
r = Remote(port=args.port)
r.launch("gba", "sport.gba");  r.wait_stable(1.5, timeout=30)
for variant in cores:                     # or option sets
    r.push(variant);  r.press("start")    # re-enter, or restart the game
    res = r.con.bench(variant, rom, frames=1800, repeat=3)   # stream paused
    if not r.wait_change(20):  r.log_tail(50)                # frozen? why
r.frame_stats()                           # the live picture between runs
```

The stream stays off; SHOT/wait_* cost one page hash per tick and a few KB
of JSON, and x7-bench's own pause keeps even that out of the timed runs.

## 7. Tests

**Host tests (`tests/remote/`, the existing suites' way: fakes, no root,
no console):**

- `fake_fb`: the fb0 sysfs files (stride, bits_per_pixel, pan, virtual_size)
  and the scale attribute as files, the page as a file the daemon is built
  to read (`X7R_FAKE_FB`); a test flips `pan` mid-read to exercise the
  retry. Tile extraction and RLE round-trip are checked against known
  pages.
- `fake_uinput`: the daemon's writes are read back from a file/socket
  stand-in (`X7R_FAKE_UINPUT`); a test sends INPUT ops and checks the
  event stream (down, SYN, up; FN/BTN_MODE present).
- **Gate tests**: fake devopts and security files in every fail shape
  (missing, child=1, child=7, unparsable, unreadable, security.tmp only)
  - the listener must refuse or close in each, exactly x7-usb-shell's
  truth table.
- **Protocol tests**: banner, framing, unknown command, a truncated frame,
  a second client refused, the x7-bench pause event.
- **PC-side unit tests**: Remote against a fake daemon (a Python socket
  server that replays recorded frames); the tile composer; the release_all
  on disconnect; the relay's hello/token framing.

**Needs the console (section 8-style list, added to PERF-HARNESS 8's
 successors):**

1. `nice` and the fps cap under a running game: game fps within noise with
   STREAM on at 10 fps (compare with it off).
2. STREAM on with x7-bench running: the daemon pauses, the run's fps
   matches an unstreamed run.
3. NCM throughput and the real CPU share at 10 and 30 fps - the numbers
   that replace section 1's estimates.
4. Injection end to end: emulator sees INPUT; the frontend navigates
   (pad mode and, by stopping x7-padd, raw mode); FN+X opens the menu;
   SELECT opens the child-mode panel; `sec_press` counts (playtime ticks
   in child mode with the console untouched).
5. The gate: switch off mid-session closes the client and the device;
   child mode on with the cable plugged refuses; the corner dot shows and
   hides.
6. Windows 11/10/WSL: COM port and the viewer; WSL mirrored and relay.

## 8. Phases

Disjoint files, parallel-friendly; nothing here touches the files the
other agents are editing (x7-hwmon.c, S90x7games, patch 0020,
x7-datarepair, input.c, storage.c, apps.c) except phase E's one-line
frontend hook, which waits for input.c to settle.

- **A. Device daemon, stream and protocol** - new:
  `br2-external/package/x7-remote/*` (src/x7-remoted.c: gate, fb reader,
  tiles, RLE, TCP, /run/x7-remote.state - exactly `off`, `listening` or
  `connected`), its .mk and Config.in, one line
  in the target's Config.in. Depends on nothing else here.
- **B. PC library and CLI** - new: `tools/remote/x7remote.py` (Remote,
  verbs, relay). Needs only section 2's protocol table; builds against
  today's x7perf.
- **C. Injection** - the same package's second module
  (src/inject.c with inject.h: the uinput device, linked into the
  daemon, called per button by name; X7R_FAKE_UINPUT is its test
  stand-in). Its contract is "create the pad on inject_open(), write
  these events to /dev/uinput, die quietly when inject_close() says
  so".
- **D. Viewer** - new: `tools/remote/x7view.py` (pygame + tkinter), on B's
  Remote. No device work.
- **E. Wiring and docs** - small, touches existing files:
  inittab's respawn line, x7-usb-shell's apply sending SIGUSR1 to the
  daemon, the frontend's corner-dot hook (frame.c or main.c - one read of
  one file per tick), SECURITY.md's new section, a pointer from
  PERF-HARNESS. Coordinate: inittab/x7-usb-shell are quiet files, frame.c
  is not on the busy list.
- **F. Tests** - `tests/remote/*` and the suite's runner line, against
  A-C's X7R_FAKE_* hooks as they land.

A, B, D can go today; C and E land on A's package; F lands last per module.

## 9. Open questions for the owner

1. **Gate: the same usb_shell switch, or its own usb_remote?**
   Recommended: the same switch for v1 (one knob; remote control is
   root-equivalent, so a second switch buys no separation); add a separate
   streaming-only switch in v2 only if a use case asks for it.
2. **Do injected presses count toward the play allowance?** They are
   indistinguishable from real ones once they are events (`sec_press` is
   fed either way). Recommended: yes, they count - an agent's tuning loop
   in child mode would otherwise burn the allowance silently, which is the
   honest reading of "time in a game counts"; document it.
3. **Indicator in games too?** The frontend dot covers the launcher; a
   game covers the screen. Recommended: v1 frontend-only, and an
   `X7_OSD remote` line for emulators in v2 if the owner wants it visible
   over games (it rides the FIFO the timer banner already uses).
4. **Audio?** Out of scope for v1 (no design here carries sound; ALSA over
   the same TCP would be a separate small phase if anyone asks).
