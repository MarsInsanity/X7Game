# Frontend handoff

For the team building the X7 Game frontend. This file covers how the OS is
built and tested, what the frontend runs on, how it fits into the rest of the
system, and what has already been decided. The README and `docs/` have the
full detail; this is the map.

The project owner is MarsInsanity (the repository owner). The frontend's
design is theirs.

## 1. Rules of this project

Follow these; they come from the owner.

- **Branch:** work on `main`, and only `main`, unless the owner says
  otherwise. Other work lands on `main` too, so pull before you push, keep
  commits small, and never rewrite pushed history.
- **Commit identity:** every commit is made under the owner's name
  (MarsInsanity), using the repository's git identity.
- **No attribution lines, anywhere:** no `Co-Authored-By`, `Claude-Session`,
  "Generated with ..." or similar, in commit messages, pull requests or files.
- **No tool files in the repository:** this repository holds only the
  project. Keep AI-tool configuration, settings and memory files out of it
  (`.claude/` and the like).
- **The owner has the final say on design.** Bring every design decision
  that matters to the owner: layout, look, behaviour, controls, what a
  screen shows. Also ask before major execution decisions, such as a new
  library or package, replacing a system component, or changing the boot
  flow, the card layout or the data partition.
- **Build with GitHub Actions.** A build on the owner's computer needs the
  owner's explicit written permission, and is only for quick prototypes,
  never for a published release.
- **Releases:** a release is published from a `v*` tag. Tag only when the
  owner asks.
- **Licence:** GPL-3.0-or-later. New code and libraries must be compatible
  with it. Kernel patches are GPL-2.0. X7 Game is never sold, so the
  non-commercial emulator cores are fine. Credit every new third-party
  component in the README's "Credits and licences".
- **`checklist.md`** is the owner's local to-do list. It is excluded from
  git, so it is not in your checkout.

## 2. What X7 Game is

A Buildroot Linux for the R36SX / R36S V2.6 / V2.7 handhelds (HiChip E3100).
It starts from the SD card, and never touches the console's flash.

- **Root file system:** a read-only squashfs. `/tmp` (24 MB: a 15-disk Amiga
  game is unpacked there) and `/run` (4 MB) are RAM.
- **Data partition:** X7DATA (exFAT) is mounted at `/share`. It holds ROMs,
  BIOS files, saves, music, videos and photos.
- **Done and working on the console:** the base OS (boot, screen, buttons,
  sound, data partition, updates, a USB serial shell), plus RetroArch with 15
  libretro cores and PCSX4All for the PlayStation.
- **Temporary:** the screen today is a text-mode test game list,
  `x7-browser`. **The frontend replaces it.**

## 3. Building

### With GitHub Actions (the normal way)

`.github/workflows/build.yml` runs `scripts/build.sh` on Ubuntu 24.04 with
Buildroot 2026.02.3. It caches downloads and ccache, so a rebuild is much
faster than the first build of about an hour. When it runs:
- On a pushed `v*` tag: it builds and publishes a release.
- By hand (`workflow_dispatch`): with no version, it makes a dev build named
  `dev-<commit>`; it publishes nothing.

```
gh workflow run build.yml --ref main        # dev build of main
gh run list --workflow build.yml -L 3       # find the run
gh run watch <run-id>
gh run download <run-id>                    # artifact x7game-dev-<commit>
```

The artifact contains:
- `x7game-r36sx-<ver>.img.zip`: the full SD card image.
- `x7game-r36sx-<ver>.x7update`: the update file, the quickest way to test
  (section 4).
- `boot-files.json` and `SHA256SUMS`.
- `build.log`: the full build output.

### Locally (only with the owner's written OK)

On Linux or WSL:
- **Packages:** `build-essential bc bison flex cpio rsync unzip file wget
  python3 git libssl-dev`.
- **Command:** `scripts/build.sh [OUTPUT_DIR]`.
- **On WSL:** clone into the Linux home directory (not `/mnt/c`), and use a
  `PATH` without the Windows entries.
- **Version strings:** `X7_VERSION` and `X7_COMMIT` may only contain
  `A-Z a-z 0-9 . _ -`.
- **Cross-compiler:** a local build is also the only way to get one (it ends
  up in `output/host/`). The CI artifact does not include it.

### Adding the frontend to the build

Follow `br2-external/package/x7-hwmon/`, a local `generic-package` built with
`$(TARGET_CC)`. The steps:
- **Package:** a new package under `br2-external/package/`, sourced through
  `br2-external/Config.in`.
- **Enable it:** turn the package on in
  `br2-external/configs/x7game_r36sx_defconfig`.
- **Start it:** change the `tty1::respawn:/usr/bin/x7-browser` line in
  `br2-external/board/r36sx/overlay/etc/inittab`. Whether `x7-browser` stays
  in the image, for example as a fallback, is the owner's call.
- **Libraries:** the image has glibc and a C++ toolchain, but **no SDL, no X
  and no GPU driver**. Another library (a PNG decoder, FreeType, an audio
  decoder, ...) must be a Buildroot package, with a compatible licence and
  the owner's OK. Every new package grows the image and the RAM it uses.
- **Compiler flags:** `-mtune=74kf2_1 -O2` comes from the defconfig. The CPU
  has a hardware FPU, so floating point is fine.

## 4. Testing on the console

The owner tests on their R36SX (V2.7 hardware running the V2.6 firmware).
They connect from a PC over the USB serial shell (switched on first: Settings >
System > Developer options > USB debug shell, off by default): PuTTY, Serial,
any speed, then press Enter for a root shell. You can't reach the console yourself.
So, for each change you want tested:
- give the owner the build (the run link, or the `.x7update` file);
- say exactly what to check;
- name the shell commands that show the result.

- **Installing a build:** copy the `.x7update` file into X7DATA and switch the
  console on. It installs into the second system slot, restarts into it, and
  keeps all data. `x7-update --rollback` then `reboot` goes back.
  Flashing the `.img` also works, and keeps X7DATA.
- **Useful commands over the shell:**
  - `x7-status`: the hardware state.
  - `x7-console`: hardware events, live.
  - `x7-launch <emu> <file>`: start a game.
  - `x7-fbspeed`: measures how fast the screen can be written.
- **Logs:**
  - `/run/x7-events.log`: hardware events (of the buttons only FN, VOL and
    POWER: never the others, which would give the PIN away).
  - `/share/system/logs/last-game.log`: the emulator's output.
  - `x7game/logs/boot.log` and `last-session.log`: on the card's boot
    partition.
- **The root file system is read-only.** A program you want to try without a
  new image can only run from `/share` or `/tmp`, and while `x7-browser`
  owns the screen and the buttons. A proper way to run development builds
  of the frontend would be a system change, so ask the owner first.

## 5. The hardware the frontend runs on

| | |
|---|---|
| CPU | MIPS 74Kc, **one core**, 900 MHz, hardware FPU (MIPS32r2, little-endian) |
| RAM | about **114 MiB** for programs, plus zram (128 MiB by default). **In the first seconds after power-on only about 38 MiB exist** (in the first 15-20 without X7 Game's stand-in on the AVP): the rest is released later (`/run/x7-ram.state` says `pending` until then, or is not there yet). The frontend starts in that window, so it must start small |
| GPU | **none**: all drawing is done by the CPU |
| Screen | 640x480 framebuffer, `/dev/fb0` (driver `hc16xx-gma-fb`). The text console runs at 32 bpp |
| Buttons | D-pad, A, B, X, Y, L1, L2, R1, R2, SELECT, START, FN, VOL+, VOL-, POWER. No analog input: the sticks are wired to the D-pad and the face buttons |
| Sound | ALSA, one card (speaker and headphone jack, switched automatically) |
| Clock | **no RTC**: the time is not real after power-on |

### Screen

`docs/HARDWARE.md` ("Display") has the details. The working reference code
is RetroArch's `x7fb` driver, in
`br2-external/package/retroarch/0001-x7fb-video-driver-and-Makefile.r36sx.patch`.
- **Taking the screen:** open `/dev/tty0` and set `KDSETMODE KD_GRAPHICS`,
  then switch the framebuffer to **16 bpp (RGB565)** with `yres_virtual =
  960`. That gives two pages, for page flipping with `FBIOPAN_DISPLAY`
  (tear-free).
- **Giving it back:** on exit, put back the original depth, `yoffset 0` and
  `KD_TEXT`.
- **Write-combined mapping:** the framebuffer is mapped write-combined (on by
  default, `fb_writecombine`). Writing a full 640x480 16-bit frame takes 0.9
  ms, against 4.2 ms uncached.
- **Hardware scaler:**
  `/sys/bus/platform/devices/1883a000.framebuffer/scale` takes `"W H [OW OH]
  [sharp]"` or `off`, as root. It stretches the top-left W x H of the page to
  the screen. A 320x240 frame therefore costs a quarter of the writes, and
  `sharp` keeps pixels crisp. RetroArch uses it only when `/run/x7-hwscale`
  exists (`fb_hwscale`, on by default). Do the same.
- **Measured** (`docs/BENCHMARKS.md`): software 3D at 320x240 (2x), 16-bit,
  textured, z-buffered, ran at 73 fps with about 1,000 triangles drawn. A
  full 640x480 frame in 3D runs at 35-42 fps.

### Buttons

- **Read the virtual gamepad.** Read the evdev device named **"X7 Game
  Gamepad"** (`x7-padd`), as `x7-browser` does (see its `scan_inputs()`).
- **Codes:**
  - B = `BTN_SOUTH`, A = `BTN_EAST`, X = `BTN_NORTH`, Y = `BTN_WEST`.
  - L1/R1 = `BTN_TL`/`BTN_TR`, L2/R2 = `BTN_TL2`/`BTN_TR2`.
  - SELECT, START, and FN = `BTN_MODE`.
  - The D-pad arrives only as a hat: `ABS_HAT0X` / `ABS_HAT0Y` (-1, 0, 1).
    `ABS_X` / `ABS_Y` exist but always read centre.
  - If the virtual pad is missing, `x7-browser` falls back to the raw input
    devices, where the D-pad is `BTN_DPAD_*` buttons. Handle both, as it
    does in `handle()`.
- **The system already handles these:** VOL+/VOL- (volume), FN + VOL
  (brightness), POWER (clean power-off) and idle dimming, all in `x7-hwmon`.
  The frontend doesn't do them.
- **Sampling rate:** the main pad is sampled every 16 ms. Change it while a
  game runs, as `x7-browser`'s `launch()` and `pad_poll()` do: 8 ms during
  the game, 16 ms after it.

## 6. How the frontend fits with the rest

- **Systems:** `/usr/share/x7game/systems.txt` lists, for each system, its ROM
  folder, its emulators (the first is the default) and its name. A system is
  shown when one of its emulators is installed. Use this file; don't copy
  its contents into the frontend.
- **Games:** they are in `/share/roms/<folder>/`. The folder names are
  RecalBox's; `data-folders.txt` has the full list. Zipped cartridge games
  work.
- **Starting a game:** fork and exec `/usr/bin/x7-launch <emulator> <file>`,
  then wait. It handles a lot already:
  - one game at a time (exit code 4 when one is already running);
  - waiting for the late RAM;
  - the log;
  - a RetroArch config that is safe to start with.
  Before it, close your input devices and set the pad poll to 8 ms. After it:
  - `sync()`;
  - poll at 16 ms again;
  - take the screen back (the emulators switch the framebuffer mode);
  - reopen the inputs;
  - report a crash or failure: say where the log is.
  `x7-browser`'s `launch()` is the reference.
- **Memory while a game runs:** before starting a game, give back almost all
  of the frontend's memory: free the caches, or exit and come back. The
  emulators need nearly all of the 114 MiB.
- **Already running:** a game started from the USB shell owns the screen.
  Check before launching (`x7-browser`'s `game_running()`).
- **Startup checks the frontend must keep:**
  - If `/run/x7-data.dirty` exists, X7DATA was not closed cleanly. Ask
    before showing any games whether to check and repair it, and run
    `/usr/sbin/x7-datarepair`. See `repair_prompt()`.
  - Warn when `/share` is read-only or almost full, because saves would fail
    (`share_problem()`).
- **Settings:** at start-up, `S00x7boot` writes `/run/x7game.conf`: the
  defaults from `/etc/x7game.conf`, then the `KEY=VALUE` lines of
  `x7game/x7game.cfg` on the boot partition (mounted at `/boot`). Read
  settings from `/run/x7game.conf`. New frontend settings need the owner's
  OK.
- **Saves and screenshots** go to `/share/saves/<system>/<the core's name>/`
  and `/share/screenshots/`. RetroArch's settings are in
  `/share/system/retroarch/retroarch.cfg`.

## 7. Decided so far (by the owner)

- **The look:** a 3D frontend in low resolution and 16-bit colour, drawn at
  320x240 and doubled to the 640x480 screen.
- **At most 4 models on screen:**
  - console view: 3 consoles;
  - cartridge view: the console and 3 cartridges;
  - choosing a game: 2 cartridges slide out of view, and the chosen one goes
    into the console (its insertion animation, below).
- **Accent colour:** `#A596E7`, a light SNES-like purple, exact in RGB565.
  The background is a shade of grey that the owner hasn't fixed yet. The
  purple reads well on grey up to about `#505050`.
- **Apps beside the games:** RetroArch, PCSX4All (its settings), Music,
  Video, E-Book and Photos. Their icons exist (below).
- **The owner is making a mockup.** A review-and-refine session with the
  owner comes before the final design is built.

### Assets ready to use

**`assets/models/`**: 38 consoles and 38 cartridges or other media, plus a
system file per system. `assets/models/README.md` has all the conventions.
- **Format:** OBJ + MTL. Centimetres, Y up, the front faces +Z,
  counter-clockwise triangles, and flat RGB565 colours.
- **Picture area:** each media model has one, the material `image`, with UVs
  and an `# image_aspect` comment, for the game's picture.
- **Moving parts:** lids, doors, flaps and trays are OBJ groups, modelled
  closed.
- **System files:** `systems/<id>.json` gives the parts' hinges and slides,
  the media's insertion path and the timed steps. `tools/models/scene.py` is
  the reference implementation of their meaning (poses, easing, parts).
  `check.py` proves that nothing passes through anything.
- **Ids:** they are the ROM folder names, with one exception: the `mame`
  folder (the "Arcade" system) uses the `arcade` model, a two-player
  multi-game cabinet in MAME's space-and-chrome look. `fbneo` ("FB Alpha
  (CPS-1, CPS-2, Neo Geo)") has the classic single-game cabinet; both take
  the same game board, in the same way. `games.c`'s `model_id()` does the
  mapping. `neogeo` has its own models.
- **Ports:** `ports`, for games ported to the handheld itself, is the R36S
  in transparent purple, and its media is a microSD card that slides into
  the TF1 slot on the right side, label towards the screen.
  - The folder name is the model id, so `model_id()` needs no change.
    `systems.txt` has no ports system yet; adding it, and how a port is
    started, are the frontend's and the owner's to decide.
  - Its shell is glass. `mkmodels.py` now packs the glass and glow bits into
    `.x7s` files as well (they were only in `.x7m`), so `r3d` draws the
    shell see-through in the game list, as on the settings page; `shelf.c`
    already calls `r3d_flush_glass()`. The other systems pack byte for byte
    as before. Not yet seen on the device.
  - It is 450 triangles, the handheld limit.
- **The 12 newer systems:** `colecovision`, `intellivision`, `vectrex`,
  `o2em`, `pokemini`, `virtualboy`, `atari5200`, `pico`, `msx1`, `msx2`,
  `zxspectrum` and `amstradcpc` (folder names as RecalBox's). Their cores
  are packages (`libretro-gearcoleco`, `-freeintv`, `-vecx`, `-o2em`,
  `-pokemini`, `-beetle-vb`, `-a5200`, `-bluemsx`, `-fuse`, `-cap32`; Pico
  runs on PicoDrive), they have `systems.txt` lines and models, and the
  folder name is the model id for all of them. In the models, the
  Spectrum +2 and CPC 464 open their tape-deck lids for the cassette, the
  MSX machines and ColecoVision open slot lids or flaps, and the Virtual
  Boy's Game Pak slides into the bottom back of the unit. The MSX1's slot
  lid and the two decks' windows are glass and the Vectrex screen glows,
  which `mkmodels.py` packs as for `ports`. Left for the frontend:
  - **Pico games are `.md` files** (or `.bin`): `games.c`'s `md_roms()`
    shows `.md` only in `megadrive`, so it should also say yes to `pico`
    (and x7-browser's copy of `hidden()`, if it stays).
  - **`legal.c`** needs the new cores' licences; the README's core table
    has them (blueMSX's C-BIOS ROMs and the Amstrad ROMs in Fuse and
    Caprice32 included).
  - **Keyboards and keypads, not yet tried on the console:** blueMSX and
    Fuse show their own on-screen keyboard with SELECT (Fuse: L1 is
    RETURN, R1 SPACE); FreeIntv puts the Intellivision keypad on the right
    stick, L2, R2, L3 and R3; Caprice32, Gearcoleco, O2EM and a5200 map
    their keypads or keyboards in their own ways. Whether SELECT reaches
    them past the FN menu needs a look on the device.
  - **Speed, not yet measured:** Beetle VB (set to its fast CPU core in
    `retroarch-core-options.cfg`) and blueMSX are the heaviest of the 12.
  - **MSX:** `x7-launch` copies blueMSX's `Machines` and `Databases`
    (C-BIOS only) from `/usr/share/bluemsx` into `/share/bios` at the first
    MSX start, when they aren't there.
- **Combined models:** `segacd` carries a Genesis on top, and `sega32x` is
  the 32X plugged into a Genesis. Both reuse `consoles/megadrive.obj`.
- **Triangle limits:** consoles 600, handhelds 450, media 250; `sega32x` is
  allowed 850. A worst-case screen is about 2,000 triangles, of which about
  half face the camera. That is within the measured 73 fps.
- **Previews:** `tools/models/render.py` draws a model the way the frontend
  will, with perspective-correct depth and picture areas, at 320x240 in
  RGB565. Use it to check against.

**`assets/models/settings/`**: models for the settings page, each with a JSON
file saying how it follows a live value.
- **The models:**
  - the R36S, with a recolourable see-through shell and 11 colour presets;
  - a storage bar filled with one coloured stretch per kind of file;
  - a glass battery with a glowing charge block.
- **Two new materials:** glass (see-through) and glow (unshaded, with a
  halo). `r3d` draws both the way `render.py` does.
- **The rules:** `assets/models/README.md` ("Glass and glow",
  "Settings-page models"). `tools/models/settings.py` and `render.py
  --settings` are the reference.
- **What the frontend needs for them:**
  [SETTINGS-MODELS-HANDOFF.md](SETTINGS-MODELS-HANDOFF.md).
- **Mockups of the Storage page** built around them (the models on a white
  shelf, the list A opens, the X options):
  [STORAGE-PAGE-HANDOFF.md](STORAGE-PAGE-HANDOFF.md), images in
  `docs/mockups/settings/`.
- **Mockups of the Battery page** (the battery and its charge, then Graph,
  Apps and Options views switched with the D-pad), with what the console
  can and can't report about its battery:
  [BATTERY-PAGE-HANDOFF.md](BATTERY-PAGE-HANDOFF.md), images in
  `docs/mockups/settings/`.
- **Mockups of the boot screen** (the power-on picture: the R36S in four
  colourways in slanted bands; then a BIOS-style text page on the Linux
  console until the menu starts):
  [BOOT-SCREEN-HANDOFF.md](BOOT-SCREEN-HANDOFF.md), images in
  `docs/mockups/boot/`.

**`assets/icons/`**: the six app icons as one-colour SVGs on a 48x48 grid,
in the accent colour.
- Each is a single path with holes, so it is easy to rasterise.
- `mkicons.py` regenerates them in any colour.
- The image has no SVG library, so convert them to bitmaps when building,
  not on the console.

**Hidden for now (the owner's call, 2026-12-12):** the five greyed "Coming
soon" rows of the Settings pages are not shown. They are still in the code,
behind one compile-time switch, **`X7_SOON`** (off by default; build with
`-DX7_SOON`, e.g. `CFLAGS=-DX7_SOON`, to bring them back, nothing else
changes):
- Settings > Display (`dispage.c`): **Blue light care**, **Reading mode**,
  **Color profiles** (between Auto-sleep and Reduce motion);
- Settings > System (`syspage.c`): **Buttons**, **System profiles** (between
  Languages and Time & date).

Their ids (`D_BLUE`, `D_READ`, `D_COLOR`, `Y_BUTTONS`, `Y_PROFILES`) and
their strings stay; `tools/i18n/extract.py` reads both sides of an
`#ifdef`, so the translation keys stay in the TSVs. The test walks assume
the rows are hidden (Display: Reduce motion is the fifth row; System:
Time & date the second): with `X7_SOON` they need their step counts back
(tests/frontend: scenarios*.sh, g4pages.sh, bios.sh, colors.sh, views.sh,
hide.sh, rtlwalks.sh, pgcheck*.py). The test demo row in `widgetdemo.c` is
unaffected.

## 8. Ask the owner first

None of these has been decided:

- **Game pictures:** box art or labels for the picture areas. Where they
  come from, where they live in X7DATA, and their format.
- **The background grey**, and anything else the mockup review settles.
- **Fonts and text rendering**, which needs a library or a bitmap font.
- **What the media apps do:** Music, Video, E-Book and Photos. Video on this
  CPU in particular needs a decision.
- **What becomes of `x7-browser`**, and how development builds of the
  frontend get onto the console.
- **New libraries or packages** in the image.

## 9. Suggestions (not decisions)

From what has been measured. Check them with the owner before relying on
them.

- **Where to draw:**
  - Draw into a 320x240 RGB565 buffer in normal, cached memory, with a 16-bit
    z-buffer. Copy it to the hidden page and flip.
  - Use the scaler (`320 240 sharp`) when `/run/x7-hwscale` exists;
    otherwise double the pixels when copying.
  - Overdraw in uncached screen memory is slow.
- **Game pictures:** on one core, decoding a PNG or JPEG while the list
  animates causes stutters. Convert each picture once, when the games are
  scanned, to a small ready-to-draw RGB565 file (about 128x128, 32 KB). Load
  ahead of the scrolling.
- **Memory:** the frontend's own footprint can stay around 5-10 MB: the
  models are well under 1 MB in total, the drawing buffers 300 KB, a picture
  cache about 0.5 MB, and the game list about 1 MB.
- **Development on a PC:** keep the drawing and the logic separate from the
  device layer (framebuffer, evdev, ALSA). Then most of the frontend can be
  developed and checked on a PC, and the owner tests on the console less
  often.
