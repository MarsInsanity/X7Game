# Remote view and control over the USB cable

Purpose: a PC sees the console's screen live in a window and drives it —
a person playing or clicking through the frontend from a desktop, and AI
agents that need a scriptable API (screenshot, press buttons, wait for
the screen to settle, launch a game, read logs). One cable, the one that
is already plugged in for the performance harness
(docs/PERF-HARNESS.md). The design is docs/REMOTE-PLAN.md.

Status: built in v1 shape; the throughput numbers are estimates until the
device checks run. No audio in v1.

## 1. Turning it on (the gate)

Remote control is root-equivalent — whoever presses the buttons drives
the console — so it lives behind the same switch as the USB debug shell,
and nothing else:

- Settings > System > Developer options > **USB debug shell** on (or
  `usb_shell=on` in `x7game/devopts` on the SD card). Turning it on asks
  for the security PIN; **child mode closes it**. The gate is never open
  while child mode is on, so a remote session cannot run inside a child's
  counted time at all: injected presses never reach the play allowance
  (SECURITY.md 5.1), and neither does a `launch` from here - it is not the
  frontend that starts that game.
- With the switch on, the daemon (`x7-remoted`) listens on the USB
  network at `10.77.0.2:5001`, bound to the cable's interface only. It
  re-reads the gate every 30 s and at once when the switch is changed
  (x7-usb-shell wakes it): switch it off (or turn child mode on) and an
  open session drops at the next check - within 30 s, or at once.
- While a PC is connected, the frontend draws a small **corner dot** —
  a person holding the console can see the cable is watching. It is the
  only indicator over games in v1.

One TCP connection at a time; a second is refused.

## 2. Connecting

The PC side is `tools/remote/x7remote.py` (the library and the one-shot
verbs) and `tools/remote/x7view.py` (the window). The USB network gives
the PC `10.77.0.1` on the same adapter, so:

- **Windows and Linux:** nothing extra. `python x7remote.py view` (or
  `python x7view.py`) opens the window. The shell's extras (`log`'s
  fallback, `state`'s battery and load, `push`, the benchmark calls) work
  over the COM port / `/dev/ttyACM0` as x7perf does (`--port`, or
  `$X7PERF_PORT`). `launch` does not need a serial port: the daemon
  starts the game over the same TCP connection.
- **WSL, mirrored networking:** the adapter is shared, so
  `10.77.0.1:5001` is reachable as-is.
- **WSL over NAT:** run `python x7remote.py relay COM5 --listen
  127.0.0.1:7778` on Windows; it tunnels the TCP side over the same
  socket:// bridge WSL already uses for serial (the token rule applies).
  The viewer takes `--relay 127.0.0.1:7778` and picks the path.
- **No console yet?** `python x7view.py --demo` plays a fake stream so
  the window, the keys and the tests can be tried without hardware.

pygame (`pip install pygame`) is the recommended install — it adds a PC
gamepad; without it the viewer falls back to tkinter (stdlib): keyboard
only, same keys, good enough to see and click through the frontend.

## 3. The window

The console's screen, 640x480, scaled 1x/2x or to fit (`--scale`). A
status line at the bottom shows fps, the age of the newest frame and the
connection state; when a benchmark holds the lock, it says **paused** —
the stream stops by itself and resumes after the run.

| Keys | Buttons |
| --- | --- |
| Arrow keys | D-pad |
| Z / X | B / A |
| A / S | Y / X |
| Q / W | L1 / R1 |
| 1 / 2 | L2 / R2 |
| Enter | START |
| Right-Shift | SELECT |
| F | FN (hold for a combo) |
| **F10** | **panic: releases everything at once** |

`--map "z=b,x=y"` overrides; `--list-keys` prints the map. A PC gamepad
works through pygame's joystick API (the obvious mapping: A/B/X/Y, LB/RB,
triggers L2/R2, Start/Select, the hat is the D-pad). A lost connection
releases every button before it tries to reconnect (fail closed), and so
does closing the window. A still screen is not a lost connection: the
daemon sends nothing while nothing changes, so the viewer pings it now and
then and keeps the one session.

Injection reaches the console as a second pad ("X7 Remote Pad"): a game
launched before the connection was made still sees it, FN combos and the
in-game menu work, and volume, brightness and power-off are untouched by
it.

## 4. The agent API (short)

`Remote` in `tools/remote/x7remote.py` wraps the serial shell and the
TCP protocol; times are seconds, buttons use the console's names
(`up down left right a b x y l1 l2 r1 r2 start select fn`):

```
r.shot(raw=False)         one frame now (the stream need not be on);
                          `raw` is advisory - the frame is always the
                          game's own window, never the letterbox
r.press("start", ms=120)  down, sleep, up
r.hold(btn) / r.release(btn) / r.release_all()
r.tap_seq(["down", "down", "a"])
r.wait_change(timeout)    seconds until the screen changed (None: it did not)
r.wait_stable(ms, timeout)   true when the screen has not moved for ms
r.launch("gba", "sport.gba")  the daemon starts it; not counted toward playtime
r.log_tail(50)            the emulator's stderr
r.frame_stats(10)         changes/s, flip retries, stream fps and bytes
r.state()                 gate, child mode, client, stream, game, battery
```

The benchmark loop keeps the stream off: SHOT and the waits cost the
device one page hash per tick, and x7-bench pauses the daemon anyway —
the waits then poll SHOT (the device counts nothing under the pause) —
see PERF-HARNESS 5 for the timed runs. `r.frame_stats()` is the cheap
live signal between runs.

## 5. What v1 does not do

No audio. No indicator over games (the frontend's corner dot only).
One client at a time. The gate is the USB debug shell's switch — remote
control is not less than root, so it gets no weaker switch.
