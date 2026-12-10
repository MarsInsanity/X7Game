# Boot screen mockups: handoff

For the team building X7 Game. These are mockups of what the screen shows
while the console starts, in two parts:

1. **The power-on picture**: the bootloader's still image
   (`cubegm/xgame-logo.bmp`), on screen from power-on until Linux takes the
   screen over. Today `mklogo.py` draws pixel letters and a colour test strip.
2. **The Linux text page**: a page in the style of a PC BIOS start-up
   screen, on the framebuffer console (tty1) from the time Linux has the
   screen until the menu draws its first frame. Today that time is black.

The menu's own first frame ("Loading games...") follows, unchanged.

These are references, not decisions. The design is the owner's
(MarsInsanity's), and where the owner's own design files differ from these
mockups, the owner's version wins.

All values on the text page (version, card, sizes, game count, battery)
are made up. Read section 4 before building it: a few of them are not
known yet when the page is drawn.

## 1. What arrived

`docs/mockups/boot/`:

| File | Size | What it is |
|---|---|---|
| `boot_picture.png` | 640x480 | the power-on picture |
| `boot_post.png` | 640x480 | the Linux text page, every line printed |

`tools/mockups/bootscreen.py`: the script that makes them (section 6).

## 2. The power-on picture (`boot_picture.png`)

"X7" on the left on black; on the right the R36S in four colourways, each
standing in a slanted band of its own colour, a face from the Easter egg
on each screen. The last band runs off the right edge.

- **The file:** the stock format `mklogo.py` already writes: the 54-byte
  header, 640x480, 32 bits, top row first, pixels blue, green, red,
  alpha=255, 1,228,856 bytes in all. `post-image.sh` copies it to the card
  and `mkupdate.py` into updates, as today.
- **The black field:** black, lifting towards the first band's edge like a
  lit rim: within 260 px of that edge the grey is `30 * t^2.2` (blue x1.08),
  `t` going from 0 at 260 px away to 1 at the edge.
- **The X7 mark:** white `#F0F0F4` X, lavender `#B3ACFF` 7, 92 px high,
  centred on x 118, its top at y 196. It is two polygons for the X and one
  for the 7 (`X_BARS` and `SEVEN` in the script, 100 units high, the 7's
  stem parallel to the X's rising bar), so `mklogo.py` can fill it the way
  it fills its letters today.
- **The bands:** four, 136 px wide along a row. Band k's left edge is at
  `196 + 136k + 120 * (1 - y / 479)`: each edge moves 120 px right from the
  bottom row to the top. Each band is its colour times `1.06 - 0.12 * y / 480`
  (a little lighter at the top).

  | Band | Colourway (`handheld.c`) | Shell, opacity | Band colour | Face |
  |---|---|---|---|---|
  | 1 | Transparent purple | `#8C7BD6`, 4/8 | `#443A94` | smile (^‿^) |
  | 2 | Transparent orange | `#F08A4B`, 4/8 | `#E08246` | worried (>_<) |
  | 3 | Transparent green | `#26907E`, 4/8 | `#158474` | neutral (-_-) |
  | 4 | Transparent blue | `#2F4FC0`, 4/8 | `#2A4CC4` | smile (^‿^) |

- **The handhelds:** `assets/models/settings/r36s.obj`, its one glass
  material (the shell, `g_7359DE_4`) swapped for the colourway's colour and
  opacity, as `r3d` does. Each is leaned 20° (its top towards the right,
  around the middle of its height), rendered with `tools/models/render.py`
  at yaw -16, pitch 6, fitted to 214x262, and centred in its band on row
  246. Pixels outside the band are dropped.
- **Their colours:** `render.py` lights a face turned to the viewer at
  0.718 of its colour, so the rendered handheld is multiplied by 1/0.718
  (clamped) to bring the shells back to their colours. The picture is made
  on the PC, so this costs nothing on the console.
- **Their shadows:** the handheld's coverage blurred twice with a 15-pixel
  box, moved 9 px right and 12 px down, black at 30%, on its own band only.
- **The screens:** `egg.c`'s `face_paint()` at full size: 128x96, the pale
  screen `#E4F3EE`, strokes 4.5 px wide in `#2A2F3A`. The script has a
  Python port (`face_picture()`).

### Building it

The picture is made when the firmware is built, so `mklogo.py` can draw it
exactly like this. Everything it needs is plain Python (no image
libraries): the model loader (`tools/models/x7model.py`), the renderer
(`render.py`), the polygon fill and the face strokes. Either move those
parts into `mklogo.py` or import them from `tools/`; the build machine needs
no new packages. One render takes a few seconds per handheld.

## 3. The Linux text page (`boot_post.png`)

The console's own text, nothing drawn: the kernel's 8x16 font
(`CONFIG_FONT_8x16`, `linux-x7.fragment`) gives 80 columns by 30 rows on the
640x480 screen. The page is the BIOS idea: a logo across the top, then one
line per thing found, printed as the start scripts find it.

### The palette

The Linux console's 16 colours can be set with `ESC ] P n rrggbb` (n one
hex digit). The page uses 14:

| Use | Colour |
|---|---|
| background (palette 0) | `#0B0E1E` |
| labels | `#B8BDCC` |
| values, the ASCII "X7", the face | `#FFFFFF` |
| "G A M E" | `#B3ACFF` |
| the handheld, top to bottom in six steps | `#D6D2FF` `#C2BCFF` `#AAA2FA` `#9389F2` `#7D72E8` `#6A5EE0` |
| X, Y, A, B | `#4682F0` `#50C85A` `#EB4646` `#F5D23C` |

On the Linux console, colours 8 to 15 are picked with bold
(`ESC [ 1 ; 3n m`).

### The logo (rows 0 to 14)

The R36S in ASCII, 23 columns, at row 0, column 1. It follows
`settings_r36s.py`'s layout: the wide screen over the top half, the D-pad,
the speaker's slots (2, 3, 2) and X/Y/A/B in a row, FN then SELECT and
START under the speaker, the two sticks under the D-pad and the buttons.
Its rows take the six handheld colours top to bottom (rows 0-2, 3-4, 5-7,
8-9, 10-12, 13-14); the `^_^` on its screen is white, and the four `o` of
X, Y, A and B (rows 7 to 9) take their letter colours.

```
.---------------------.
|.-------------------.|
||                   ||
||        ^_^        ||
||                   ||
||                   ||
|'-------------------'|
|    _    = =    o    |
|  _| |_ = = = o   o  |
| |_   _| = =    o    |
|   |_|    o          |
|   .-.  o   o  .-.   |
|  ( @ )       ( @ )  |
|   '-'         '-'   |
'---------------------'
```

"X7" in ASCII letters, white, rows 3 to 10, from column 27:

```
 ____      ____    ______________
 \   \    /   /   |_________    /
  \   \  /   /             /   /
   \   \/   /             /   /
    >      <             /   /
   /   /\   \           /   /
  /   /  \   \         /   /
 /___/    \___\       /___/
```

`G     A     M     E` in lavender on row 12, centred under the letters
(from column 34).

### The lines (rows 16 to 29)

From column 1; labels in the label colour, values in white:

| Row | Line |
|---|---|
| 16 | `X7 Game 1.0  (C) 2026, GPL-3.0` |
| 18 | `R36SX Handheld  HiChip E3100  Board HC16E3100V20` |
| 19 | `CPU: MIPS 74Kc @ 900MHz` |
| 20 | ` Speed: 900MHz` |
| 21 | `Total Memory: 117MB (DDR3)` |
| 23 | `Devices total: 1 Card, 1 Gamepad, 2 Sticks, 1 Battery` |
| 24 | `Card TF1: SD64G  59.5GB` |
| 25 | ` BOOT:   FAT32   1.0GB` |
| 26 | ` X7DATA: exFAT  58.5GB  1,284 games` |
| 27 | `Battery: 87% (on battery)` |
| 29 | `Starting X7 Game...` and the cursor after it |

Each line goes up when its step is done, so the page fills in as the
console starts, as a BIOS does. The page must never make the start slower:
nothing waits for it.

## 4. Where the values come from

| Value | Where, and when it is known |
|---|---|
| version | the build's version (`VERSION.txt`, `post-image.sh`) |
| board, CPU | fixed text; the clock from the kernel command line (`nzclk=`) |
| memory | `MemTotal` in `/proc/meminfo` |
| devices | fixed text, or what the start scripts found |
| card | `/sys/block/mmcblk0/device/name` and its size; after `S00x7boot` |
| BOOT, X7DATA | the two partitions' file systems and sizes; X7DATA after `S05x7data` |
| game count | **not known yet**: the menu reads the games after the page. Show the count from the last start, or leave it out |
| battery | **no percent yet**: `x7-hwmon`, which gives the percent, starts only after the start scripts (`inittab`). `S01x7power` has the raw level (`x7-battery`) and whether a charger is plugged in. Convert the level the way `x7-hwmon` does, show only "charging"/"on battery", or leave it out |

## 5. What the boot doesn't have yet

- **A writer for the page:** `rcS` runs the start scripts; something has
  to set the palette, clear tty1, print the logo, then add each line as its
  script finishes, and print `Starting X7 Game...` at the end of `rcS`.
  The menu (`inittab`, tty1) then takes the screen.
- **The `boot_console` developer option** (default off) copies the start
  scripts' output to tty1, onto this page. Decide whether the page is shown
  only with the option off, or the messages go under it.
- **`x7-say` messages** (battery too low, the card could not be mounted,
  the first X7DATA format, update progress) are written to tty1 whatever
  the option says, and must stay readable: under the page, or after
  clearing it.
- **The background change:** at probe the display driver fills the screen
  with opaque black; setting palette 0 to navy repaints the console in navy
  once. Palette 0 black avoids that change.
- **V2.7 cards:** on "protected" firmware the kernel and AVP files are
  encrypted (`docs/HARDWARE.md`). Whether the picture must be too is not
  checked.

## 6. Making the images again

```
python3 tools/mockups/bootscreen.py               # both
python3 tools/mockups/bootscreen.py picture       # just the picture
python3 tools/mockups/bootscreen.py post          # just the text page
```

- Python 3 only, no Pillow. It writes to `tools/mockups/out/` (ignored by
  git); copy what you want into `docs/mockups/boot/`.
- The picture uses `tools/models/render.py`, `x7model.py` and the R36S
  model, so the handhelds match the reference renderer.
- The picture is drawn by `br2-external/board/r36sx/mklogo.py` (the mark,
  colourways, faces and layout are there); the firmware build runs it for
  `xgame-logo.bmp` and `bootscreen.py picture` saves the same pixels as a
  PNG. `tests/bootlogo` compares them with `boot_picture.png`.
- The text page needs an 8x16 VGA font as a PSF1 file at
  `tools/mockups/out/vga16.psf` (the same design as the kernel's
  `font_8x16`, for example console-setup's `Lat15-VGA16.psf`, unzipped). It
  is not in git.
- The colourways, faces, palette, ASCII art and mock lines are at the top
  of their sections in the script.

## 7. Ask the owner first

- The game count and the battery line (section 4).
- With `boot_console` on: the page, the messages, or both.
- Navy or black behind the text page.
- Whether the X7 mark (the polygons above) is the project's mark from now
  on, for other places too.
