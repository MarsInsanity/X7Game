# R36SX / R36S V2.6 / V2.7 hardware notes

What X7 Game relies on, and where each fact comes from. "NZEUS" = NZEUS Deck
(`linux-port/`), measured on real consoles; "TreeFrogUI", "ShallotsOS" and
"LilSmokeOS" = those projects' docs; "stock DT" = the stock `Bubbles.scr`.

## SoC and memory

- HiChip E3100 (HC16xx family), board HC16E3100V20: MIPS 74Kc, little-endian,
  MIPS32r2 with FPU, one core. The FPU corrupts stores at the factory
  1188 MHz, so the kernel runs at 900 MHz (`nzclk=900`, NZEUS).
- 256 MB DDR3, but the upper 128 MiB mirror the lower half (NZEUS). Linux
  uses 0-0x02f91e50 plus, once the AVP is proven off, 0x030bf000-0x08000000
  (about 117 MiB total). 0x02f92000-0x030bf000 is the bootloader's boot
  framebuffer and logo.
- A second CPU, the "AVP", runs HiChip's RTOS on the stock system (display,
  sound, backlight). X7 Game replaces its firmware with a 5-instruction
  stand-in (NZEUS) and drives the hardware from Linux.

## Boot

- The factory bootloader (512 KB NOR flash) reads the first FAT32 partition
  of the card in TF1 and loads `cubegm/`: kernel (`advapi32.dll` /
  `vmlinux.uImage`), AVP firmware (`ApplicationFrame.dll` / `avp.uImage`),
  board file (`Bubbles.scr` / `dtb.bin`) and power-on picture
  (`xgame-logo.bmp`, 640x480 32-bit BMP). Stock V2.6 cards have both name
  sets (stock DT `external_files`; LilSmokeOS); `Bubbles.scr` is the one
  stock Linux used (TreeFrogUI).
- What it takes from the card's board file, read in the V2.7's code (flash
  dump in github.com/SiarheiVolkau/sf3k-hacking): it starts the panel, shows
  the power-on picture and lights the screen with a board file built into
  itself, and only then reads the card's. It copies 13 settings over the full
  board file in its flash (partition `dtb`, numbers for 256 MB): `/panel`
  `power-button` and `power-pin`; `reg` of `/memory`, `bootmem`, `sysmem`,
  `mmz0` and `mmz1`; `blocklog` of both mmz; `buffer-phy-static` and
  `buffer-header-size` of `boot-fb0` and `fb0`. All others are ignored. The
  SF3000's copies only the two of `/panel`. Without that partition (V2.6, by
  its stock DT; its code not read yet) the same code takes the card's file as
  a whole and hands it to the kernel. X7 Game's kernel ignores it.
- V2.6 firmware: plain legacy uImages (the stock V2.6 card's kernel and AVP
  files are unencrypted). V2.7 "protected": each file is
  `nonce(12) | length(4, LE) | ChaCha20(uImage)`, key derived from the
  bootloader (NZEUS `boot-analysis/image_codec.py`).
- Plain-MBR FAT32 cards boot (TreeFrogUI's install guide formats them on a
  PC); NZEUS's console card had sector 0 XOR-scrambled with `DEADBEEF`.
  A second partition is tolerated (LilSmokeOS).
- Our kernel: gzip uImage, load 0x80100000, DTB appended
  (`CONFIG_MIPS_RAW_APPENDED_DTB`), entry: a shim right behind the DTB (at
  0x81000000 until 0.5.0) that jumps to `kernel_entry`, all of it below the
  bootloader heap at 0x01da0000 (NZEUS).

## Buttons (NZEUS `input/README.md`)

- 12-bit shift register, clock L08, data L09: bit 0 L1, 1 X, 2 Y, 3 R1, 4 B,
  5 A, 6 SELECT, 7 START, 8 UP, 9 DOWN, 10 LEFT, 11 RIGHT. The left stick is
  wired to the D-pad, the right stick to X/A/B/Y (no analog input).
- Direct pins, active low: L2 = L07, R2 = L11, VOL+ = L13, VOL- = L12 (also
  UART0 TX: X7 Game keeps the UART off), FN = L02, POWER = L14.
- How X7 Game reads them: the shift register is sampled every 16 ms (8 ms
  while a game started from the game list runs; it can't raise interrupts).
  The direct pins and the headphone detect pin L15 use the GPIO controller's
  edge interrupts (gpio-hc16xx; the SF3000 device tree does the same for
  L07/L11/L13): gpio-keys for L2/R2/VOL+/VOL-/FN, and an interrupt that
  starts the power button and headphone checks (patch 0017), so an idle
  console no longer samples them on a timer. Interrupts on L02, L12, L14 and
  L15 were first used by X7 Game (to be confirmed on hardware).

## Power

- Battery and charger: SAR ADC left running by the bootloader, sample bytes
  at 0x188184d0; level = 241 * raw[ch] / raw[ch0]; ch1 battery (about
  128 empty .. 175 full; the bootloader treats <= 127 as low), ch5 charger
  (0 unplugged, about 138 plugged; threshold 64) (NZEUS; TreeFrogUI reads the
  same through `/dev/check_adc1`/`5`).
- The kernel's `battery` power supply has only `status`, `present`,
  `technology`, `capacity` and `capacity_level`; there is no
  `voltage_now`, and no capacity or health reading, so the console cannot
  report volts or battery wear. `capacity` is the straight line
  `(level - 128) * 100 / 47` on the stock ADC scale, not a measurement in
  volts (kernel patch 0005).
- x7-hwmon publishes the battery for the Settings pages in
  `/run/x7-battery.state` (one `key=value` per line, replaced with a
  temporary file and rename): `percent` (the header icon's number: the
  16-sample average of the ADC level on the same straight line the kernel
  uses, published with a phone-like 1 % step every 20 s, down on battery and
  up on a charger that carries the console; a change between the two keeps
  the shown value and only switches the allowed direction, so the cable's
  voltage step cannot move it; `-1` unknown), `percent_raw` (the kernel's
  single-sample capacity, diagnostics only), `charging` (0/1: the charger
  carries the console, see USB below, and `percent` is under 100),
  `charger` (0/1: a cable is in),
  `minutes_left` while discharging and `minutes_to_full` while charging
  (a linear fit over the last 10-30 minutes of averaged readings, `-1`
  until there is enough data, after a charger change, or more than a day
  away), `cycles` (full-equivalent discharges counted from the lowest
  average since the last charger change, so ADC noise does not count; one
  decimal), `full_at` (wall clock of the last full charge, 0 if the clock
  was never set), `on_since_full_s` (seconds with the backlight on since
  then, `-1` if none) and `health=unknown` (there is nothing to read; see
  above). It is written only when a value changes, and the estimates at
  most every 10 s.
- The running cycle count, the last full time and the backlight-on time are
  kept in `/boot/x7game/battery`, written through a temporary file and
  rename; that FAT write is delayed a few seconds, limited to one scheduled
  write per 10 minutes, and happens when a whole cycle is completed, when
  the battery reaches full after dropping below 95 % (or being off the
  charger for 10 minutes), and at a clean SIGTERM. POWER and the
  low-battery cutoff start the shutdown first and save on that SIGTERM, so
  a slow card cannot delay them.
- For the Battery page x7-hwmon also keeps a 24 h charge log
  (`/run/x7-battery.log`, a sample every 5 min) and an estimate of what used
  the battery (`/run/x7-battery.apps`: the X7 Game menus, each emulator and
  user app, standby), both over the last 24 h of ON time: with no RTC the
  time a console spent off is never known, so every start is a new segment
  and the graph shows a gap. They are saved to `/boot/x7game/battlog` at the
  clean shutdown only. The low-battery warning (`low_warn_pct`, default
  15 %) counts up `warn_seq` in the battery state (next to `warn_armed`, so a
  restarted x7-hwmon does not warn twice) and sends a running game
  `X7_OSD battery <percent>`, which RetroArch and PCSX4All draw as an amber
  (red at 10 % or below) pill for 4 s. The formats are in x7-hwmon's
  sources: the battery state in hwmon-batstate.c, the log and the use per
  app in hwmon-battlog.c, the `X7_OSD` lines in hwmon-osd.c
  (`overlay_flush()`, `warn_flush()`).
- POWER button L14 only senses the button; the power-off line is L01 (drive
  low = off) (NZEUS). Holding POWER about 7 s cuts power in hardware.
- No suspend: the kernel has no suspend-to-RAM for this SoC, and without an
  RTC the clock would stop in one. X7 Game's standby (x7-hwmon; opt-in,
  "Use standby" in Settings > Battery, `use_standby=0|1` in the display
  request and state, kept in `/boot/x7game/display`) keeps the system up:
  backlight 0, mixer 0 (the speaker amp goes off with it), the
  emulator or user app stopped with SIGSTOP, input devices grabbed until the
  waking key is released. `/run/x7-display.state` has `standby=0|1`;
  `standby=1|0` in `/run/x7-display.req` enters or leaves it. What it paused
  is kept in `/run/x7-standby.paused` so a restarted x7-hwmon resumes it.
- Restart: watchdog at 0x18818500 (NZEUS).

## Display

- 640x480 MIPI-DSI panel, set up by the bootloader from the
  `panel-init-sequence` of the board file built into it (the V2.6 and V2.7
  cards' files have different ones). The kernel framebuffer points
  the GMA0 layer at its own ARGB8888 or RGB565 buffer (NZEUS
  `display/hc16xx-gma-fb.c`).
- The layer is described by a 640-byte descriptor in memory (GMA_DMBA
  0x1883a304 points at it); layout from HiChip's hcRTOS SDK (`hcfb.h`,
  `gma_header_t`, public copy in github.com/bnister/sf2000_hcrtos):
  dword0 flags (bit 2 scale on, bit 3 edge preserve, bits 7:4 format),
  dword2/3 the window on the screen (start | inclusive end << 16), dword4 the
  source size, dword5 alpha and pitch (bits 29:16), dword7 the pixel
  address, dword8 bit 0 scale mode (0 filter, 1 duplicate), dword9 the scale
  steps (4.12 fixed point, 4096 x source / output, horizontal low half),
  dwords 16-143 the polyphase filter table (4/3 taps, 16 phases).
  Registers: 0x300 control, 0x304 descriptor address, 0x308 alpha, 0x350 bit 0
  holds updates until released (they take effect at the next frame).
- Hardware upscaling of that layer (kernel patch 0019,
  `/sys/bus/platform/devices/1883a000.framebuffer/scale`) uses HiChip's
  upscale filter table, the one the sf3k-hacking project ran on an SF3000
  (github.com/SiarheiVolkau/sf3k-hacking). Confirmed on the R36SX (X7 Game
  dev-46883ac): by hand and with RetroArch. The mode is dword8 bit 0: the
  filter table (blurry) or `duplicate` (nearest). The GMA powers up in
  filter mode, so patch 0019 now starts in `duplicate` and a `W H [OW OH]`
  line with no mode word keeps the current mode instead of resetting it.
  x7fb writes the mode with the size, at init and on every reconfiguration:
  a same-size write still goes to sysfs, because the frontend's FN menu
  turns the scaler off and restores the line it read, and the layer can
  come back in its default mode without any video setting changing.
- `duplicate` is nearest-neighbour: dword9 holds the 4.12 fixed-point steps
  `4096 x source / output`. At a whole-number scale (2x) every source pixel
  is exactly 2x2. At a fractional scale (256x224 into 640x480) the steps
  are 1638/1911 and successive source pixels repeat 2 or 3 times: still
  hard-edged, but with uneven pixel widths. The console keeps whole-number
  steps for the systems that fill the screen with them: NES 256x240 ->
  512x480, SNES 256x224 -> 512x448, Mega Drive / Neo Geo 320x224 ->
  640x448, all exact integer steps with borders, all in the hardware
  scaler (no CPU work).
- **Sharp-bilinear scaling** for the small, non-4:3 screens: GBA 240x160,
  GB/GBC and Game Gear 160x144, NGP 160x152, WonderSwan 224x144, Lynx
  160x102, PICO-8 128x128, LowRes NX 160x128, TIC-80 240x136. And for the
  ones a little too wide to fit twice, where the factor is 1 and the GMA does
  all of it: Virtual Boy 384x224, Intellivision 352x224, Videopac 340x250,
  Amstrad CPC 384x272, VIC-20 352x184, and the CPS-1, CPS-2 and MAME 2000
  cores. The list is `ra_sharp_system()` in `x7-launch-retroarch.sh`.
  x7fb's `video_scale_integer = "false"` with
  `video_smooth = "true"` (x7-launch appends `/run/x7-scale.cfg` with
  those two keys for those systems) prescales the core's frame in
  software by the largest whole factor that fits, nearest neighbour (each
  source pixel becomes an s x s block in the top-left of the buffer), and
  the GMA's polyphase filter (the same HiChip table as `smooth`) does the
  small remaining step up to the aspect-correct window: GBA 2x -> 480x320
  filtered to 640x426; GB/GBC/Game Gear 3x -> 480x432 to 532x480; NGP 3x
  -> 480x456 to 504x480; WonderSwan 2x -> 448x288 to 640x410; PICO-8 3x
  -> 384x384 to 480x480. Lynx's 4x is 640x408, already the window, so it
  stays an exact integer (duplicate, no prescale). When the prescaled size
  equals the window on both axes (also RGUI's 320x240 at 2x), x7fb keeps
  the GMA's duplicate mode. The GMA has one filter/duplicate mode for both
  axes, and its filter's phase 0 still blends neighbours (it is not the
  identity at 1:1): if the largest factor would match one axis exactly and
  the other not (e.g. 256x240 at 8:7 PAR, 2x = 512x480 in a 548x480
  window), x7fb lowers the factor by one (at 1 it filters the native frame
  on both axes), so it never filters an axis at 1:1; when no factor of 2
  or more is left and an axis already equals the window, it uses duplicate
  mode (the other axis then repeats unevenly, but neither is filtered).
  The kernel centres the window with (WIDTH - ow) / 2; x7fb uses the same
  `out_x` and takes the GMA's even width and height for its own window, so
  the pill/timer mapping and viewport info match the picture. `out_x` may
  be odd there (a 506-wide window starts at 67): the GMA writes the screen,
  not the CPU. Only the CPU path rounds out_w down to a multiple of 4, so
  that its 32-bit stores stay aligned. The CPU only writes the prescaled
  frame: GBA 307 KB per frame (4x the native 77 KB), GB 415 KB (9x). The
  driver's `x7fb_blit` measured on the host (x86-64 3.3 GHz, cached
  buffer, -O2) takes 0.02-0.03 ms/frame for 240x160 2x (RGB565) and
  0.07 ms for 160x144 3x (XRGB8888, gambatte's format), against
  0.006-0.007 / 0.022-0.023 ms for the 1:1 copy. Compiled with the MIPS
  toolchain the same code is about 425k / 1.0M instructions a frame; at
  900 MHz and one instruction per cycle that is 0.47 / 1.1 ms, plus the
  write-combined stores (0.45 / 0.60 ms from the 0.89 ms per 614 KB
  measured) = about 0.9 ms and 1.7 ms a frame if they do not overlap (the
  74K is dual-issue, so the instruction part may be lower). With
  `fb_writecombine=0` the stores are 2.1 / 2.8 ms (4.19 ms per 614 KB,
  uncached), about 2.6 ms and 3.9 ms a frame. The GMA filter step itself
  is free. These are host measurements and instruction-count estimates,
  not timings on a console. The GMA has no integer pre-scale stage of its
  own, so the prescale is the one CPU part; the alternative, a software
  bilinear pass over the whole 640x480 window (18 million interpolated
  pixels a second at 60 frames/s on this CPU), was not used.
- **Filter type.** RetroArch's Video > Scaling menu has a **Filter Type**
  row next to Bilinear Filtering: `x7fb_filter_type = "0"` (the default,
  also what a missing key means) is the sharp-bilinear path above —
  `video_smooth = "true"` then means a whole-number prescale followed by
  the GMA filter. `x7fb_filter_type = "1"` (**Bilinear**) keeps the same
  window and aspect but uses no prescale (factor 1), so the GMA filter
  does all the scaling; the CPU then writes the native frame instead of
  the prescaled one. With Integer Scale on or Bilinear Filtering off the
  key has no effect, and RGUI always keeps the sharp path so its text
  stays readable. Only the GMA path uses the key; with no GMA scale
  attribute the CPU scales to the same window either way.

- The CPU writes the buffer uncached; the 74K's "uncached accelerated"
  attribute (write gathering) can be switched on for programs' mappings
  (patch 0018). Measured on the R36SX with x7-fbspeed: a full 640x480 16-bit
  frame takes 4.19 ms uncached, 0.89 ms write-combined, all pixels correct.
  But **never `memcpy` into a write-combined mapping**: glibc's MIPS memcpy
  leaves runs of words holding the data of the word before them (the
  frontend's anti-aliased text came out smeared; read back, about 2% of a
  text-heavy frame was wrong). Plain sequential 32-bit stores, with or
  without a `sync`, are correct, and also the fastest: one 640-pixel row
  from cached memory took 9.1 us with 32-bit stores, 18.7 us with memcpy
  (wrong) and 24.8 us uncached with memcpy (measured on the R36SX,
  2026-12-08). The emulators and the frontend write the screen with 32-bit
  stores; memcpy is fine into ordinary memory such as a line buffer.
- Page flipping (kernel patch 0020): in RGB565 the buffer holds two
  640x480 pages; a flip builds the new page's descriptor in a second block
  and points GMA_DMBA at it under the hold bit, so it takes effect between
  two frames (HiChip's driver flips the same way). 0x1883ab04 is taken to
  show the latched descriptor address (to be confirmed: if it never matches,
  the driver stops waiting for flips and logs it).
- Backlight and the AVP's memory: `nzeus-ram` looks what the AVP was started
  with (the bootloader puts it at 0x01100000, and the device tree keeps that
  page). With X7 Game's stand-in it registers `r36s-pwm` at once and releases
  the memory when it is asked to, about a second after the kernel's start: the
  areas HiChip's firmware writes to all the time (SYSMEM and KSHM) only have
  to be the same after a quarter of a second (patch 0032).
  With anything else on the AVP the brightness comes after a one-second quiet
  check of those two (only to avoid fighting a running AVP over PWM0), and the
  memory after the full check: every page of it the same after at least 10 s.
  All readings are made in a thread beside the start (patch 0029).

## Sound

- I2S block SND0 (0x1880a000) -> TM8211 DAC -> 8002D speaker amp; amp
  enable L19 (low = on); headphone detect L15 (polarity unconfirmed)
  (NZEUS `audio/`, stock DT `panel` node).
- The kernel driver (patch 0008) switches the amp on at the stream's start
  and off at its stop (and at an underrun, which stops the stream). The amp
  takes a while to come up: sounds of 25-30 ms played on a freshly started
  stream were not heard at all (dev 5eea404). The frontend (sfx.c) keeps
  its stream running, silent, for 3 s after a sound and plays 150 ms of
  silence first whenever it starts (`sfx_preroll_ms` in x7-settings.cfg to
  try another value; the log's `sfx:` lines say what was used).

## USB

- OTG USB-C port = MUSB controller at 0x18844000 (TreeFrogUI, ShallotsOS).
  The second MUSB (0x18850000) is unused. The DC USB-C port only charges.
- **OTG and DC at the same time work** (seen on a console, X7 Game
  0.5.0-rc1, 2026-12-17): with the OTG port connected to a PC (USB debug
  shell, serial port open) and a charger plugged into DC, the serial shell
  keeps working; the kernel logged no USB disconnect or reset when the
  charger went in. The USB network was not tested that way.
- **The OTG port does not charge the console.** Connected to the PC alone,
  the console runs on its battery (`charger=0`, status `Discharging`) and
  drains as usual. For long sessions over USB (benchmarks, the remote
  screen), plug a charger into DC as well.
- **Not every charger in DC charges a running console**, and none we tried
  does it fast. Measured on a V2.6 on 2026-12-26 with the menu on the
  screen (`stock_levels`; 1 level = 2.1 % of the display):

  | In the DC port | Level | `charger=` |
  |---|---|---|
  | a weak charger | -8.8 an hour, as on battery alone, and no step when it goes in or out | 137 |
  | a power bank (5 V 2.8 A), plugged in while the console ran | no step, so nothing arrived; why is not known | 137 |
  | the same power bank for 20 min, the console off | 144 before, 166 after | |
  | the same power bank, in since before the start | +3 to +7 an hour at level 169, +1 at 171 (over 69 min); 4 lower at once when pulled out, 4 higher at once when put back | 129 to 135 |

  Full load on the processor changed nothing in the last case. The charging
  chip on a V2.7 board is an ETA9740: one pin takes the 5 V in and gives
  5.1 V out, and the stock DT has no pin that controls it, so there is
  probably nothing to set from Linux.
- **How x7-hwmon tells** (`dc_feeds` in `hwmon-battery.c`): the kernel says
  `Charging` for any cable, so it looks at the level. A step up of at least
  1.5 levels when the cable goes in means that power arrives; later a clear
  fall or rise over 15 to 60 minutes decides. A level that only holds
  proves nothing: between 60 and 80 % it falls by as little as 1.4 an hour
  on battery alone. Without power from the cable the state file says
  `charging=0` with `charger=1`, `percent` falls and the low-battery warning
  comes as on battery. Up to 0.6.0 any cable counted as charging: a console
  once ran flat during hours of benchmarks while the file said
  `percent=36 charging=1`.

## TF2

- Not found in software: one DesignWare SD controller (0x1884c000, pins
  T00-T05), no second controller, no USB card reader; `num-slots = <2>` in
  the stock DT stopped the stock kernel booting (TreeFrogUI
  `docs/dev/sd2-investigation.md`, ShallotsOS). X7 Game has given up on
  TF2 and uses TF1 only.

## No RTC

- The console has no real-time clock (TreeFrogUI), so the time is 1970 after
  every start until it is set. `S00x7boot` keeps the wall clock as
  `YYYY-MM-DD HH:MM:SS` in `/boot/x7game/clock`: written when the console is
  switched off (the boot partition is still mounted then) and set with
  `date -s` at the next start if the clock is still unset. The frontend
  writes the same file when the user sets the time, so it also survives a
  power cut. After a power cut the restored time is the last time that was
  saved (when it was set or at the last clean switch-off), so it is behind by
  however long the console was off.
