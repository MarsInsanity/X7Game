# Frontend 3D models

Low-poly models of each system's console and its cartridge (or disc, card,
disk or board) for the frontend game list. When a game is selected, its
media moves into the console, while lids, doors and trays open and close.

- `consoles/<id>.obj` + `.mtl`: the 65 consoles, and `favorites` for the
  Games page's own Favorites entry (a thick golden star, no hardware).
  Three are upright arcade
  cabinets: `arcade` (MAME) is a two-player multi-game cabinet in the look
  of MAME's branding (indigo space, a blue planet, chrome-blue strokes, no
  logo), `fbneo` a classic single-game one, and `openbor` a wide four-player
  one, for its beat 'em ups. `ports`, for games ported
  to the handheld itself, is the R36S in transparent purple: a glass shell
  over its insides (see "Glass and glow")
  - The home computers are the keyboard units: `msx1` a Philips VG-8020,
    `msx2` a red Panasonic FS-A1, `zxspectrum` the grey ZX Spectrum +2 and
    `amstradcpc` the CPC 464, the last two with their built-in cassette
    decks, whose lids open for the tape. `c64` and `vic20` share the
    breadbin case (`src/console_c64.py` writes both), `atari800` is the
    first Atari 800, `atarist` a 1040STF, `amiga600` an Amiga 500 (the folder
    is RecalBox's, for the A500's and the A600's games) and `thomson` a
    TO7/70
  - The computers with a separate keyboard have it in front of them: `x1` a
    rose red Sharp X1F, `pc88` a PC-8801mkIISR, `dos` the IBM PC 5150 with
    its monitor and `scummvm` a multimedia PC of about 1995. ScummVM is a
    program; that PC is what its adventures were sold for
  - `zx81` and `chip8` (an RCA COSMAC VIP, the computer CHIP-8 was written
    for) had no slot of their own: a cassette recorder stands beside them
    (`recorder()` in `src/console_zx81.py`)
  - `pocketstation` is a PS one: a PocketStation gets its programs through
    the memory card slot, so it is the medium. A second, clear one is docked
    beside the free slot
  - `nds` is the first DS, open, and `psp` the PSP-1000; `gw` is a Wide
    Screen Game & Watch on its wire stand, `supervision` the model with the
    bending neck, `j2me` a Sony Ericsson K750i
  - `vectrex` has its own vector screen (glowing lines), `virtualboy`
    stands on its bipod, and `pico` (the Japanese yellow-and-navy Sega
    Pico) is modelled open
  - Four are made up, because the system is a fantasy console with no
    hardware. `pico8` is a small home console in PICO-8 palette colours, its
    cartridge standing face-forward in a slot on top. `tic80` is a tiny blue
    all-in-one computer in the colours of TIC-80's palette. `lowresnx` is
    built to its manual's own words: a handheld with a pad, two buttons and
    a little rubber keyboard below a touchscreen that slides. `vaporspec` is
    a console of the 1980s with a striped sunset on it
- `media/<id>.obj` + `.mtl`: the 65 cartridges/media, and `favorites` (a
  small golden star; a favourite wears its own system's cartridge). The
  disc systems (segacd,
  pcenginecd, psx, pcfx, scummvm) are bare discs, `fds` is a disk card, and
  `ports` is a microSD card, which goes into the R36S's TF1 slot. `pico` is
  a Storyware book, and `pico8`'s cartridge is a `.p8.png` made solid (see
  "The game's picture"). `gw` is the LCD panel of a Game & Watch,
  `pocketstation` the PocketStation itself, `j2me` a Memory Stick, and
  `arduboy` the flash cartridge its community made. One script writes
  several where the medium is the same:
  - `media_arcade.py`: the game board of `arcade`, `fbneo` and `openbor`
  - `media_msx1.py`: the MSX cartridge of `msx1` and `msx2`
  - `media_zxspectrum.py`: the cassette of `zxspectrum`, `amstradcpc`,
    `zx81` and `chip8`
  - `media_pcenginecd.py`: the silver disc of `pcenginecd`, `pcfx` and
    `scummvm`
  - `media_atarist.py`: the 3.5" floppy of `atarist` and `amiga600`
  - `media_dos.py`: the 5.25" floppy of `dos`, `pc88` and `x1`
- `systems/<id>.json`: how that system's media goes into its console (see below)
- `settings/<id>.obj` + `.mtl` + `.json`: the settings-page models (the R36S,
  the storage block, the battery), drawn to follow live values (see
  "Settings-page models")
- `switcher/frame.obj` + `.mtl` + `.json`: the Game Switcher's picture frame,
  which stretches to each picture's width:height (see "The Game Switcher's
  picture frame")
- `folder/folder.obj` + `.mtl` + `.json`: the folder for a sub-folder of
  games, in the accent's colours, with the games' media peeking out of it
  (see "The folder")
- `src/<kind>_<id>.py`: the script that builds each model. Run it to rebuild
  the OBJ/MTL (`python assets/models/src/console_nes.py`). `console_segacd.py`
  and `console_sega32x.py` add the Genesis from `consoles/megadrive.obj` (under
  the 32X, on top of the Sega CD), so build that first
- `previews/`: renders at the frontend's 320x240 in RGB565, doubled to 640x480:
  - `console_*` and `media_*`, one per model
  - `system_*`, a four-frame insertion strip per system
  - contact sheets: `sheet_console`, `sheet_media`, and `sheet_system_1` to `_10`
    (`_3`, `_4`, `_6`, `_7` and `_8` have seven systems, the others six)
  - `settings_*`, the settings-page models in several states, on a flat grey
    (`404040`), because glass shows the background
  - `switcher_frame`, the picture frame at 4:3, 3:2, 10:9, 16:9, 1:2 and 2:1,
    face-on above and turned 30 degrees below; `switcher_frame_<W>x<H>`, one
    aspect each
  - `folder` (three SNES cartridges, purple), `folder_accents` (empty, as
    built and in the eight accents) and `folder_media` (one to three games
    of several systems)

Ids are the ROM folder names: nes, fds, snes, gb, gbc, gba, mastersystem,
megadrive, gamegear, sg1000, segacd, sega32x, pcengine, pcenginecd, ngp, ngpc,
wswan, wswanc, atari2600, atari7800, lynx, psx, neogeo, fbneo, arcade, ports,
colecovision, intellivision, vectrex, o2em, pokemini, virtualboy, atari5200,
pico, msx1, msx2, zxspectrum, amstradcpc, pico8, supergrafx, pcfx, c64, vic20,
atari800, atarist, amiga600, x1, pc88, dos, zx81, thomson, channelf,
supervision, gw, arduboy, pocketstation, j2me, nds, psp, chip8, scummvm,
openbor, tic80, lowresnx, vaporspec. They are RecalBox's names; it has none
for pocketstation, j2me, chip8 and vaporspec.

## Conventions

- Centimetres at real-world size. Y is up, the front faces +Z, and the origin
  is the bottom centre (the model stands on y = 0).
- Triangles only, wound counter-clockwise seen from outside, so back faces can
  be culled.
- Flat colours. Each material `c_RRGGBB` is an exact RGB565 colour, and each
  model uses at most 14 of them.
- Triangle limits: consoles and the arcade cabinets 600, handhelds 450, and
  cartridges/media 250. Moving parts count towards the limit. The one
  exception is `sega32x`, the 32X plugged into a Genesis: 850. Settings-page
  models: the R36S 600; the storage block and the battery are counted as
  drawn (see their section). The switcher's picture frame: 300 (it is drawn
  up to five times a frame). The folder: 250, besides the media it shows.
- Faces that point straight down may be left out (`faces={'bottom': None}`,
  or the Lynx's `drop_undersides()`): every frontend camera looks from
  above, at a pitch of 8 to 30 degrees.
- No text, logos or trademarks.
- The shapes and proportions are taken from photos of the real hardware, on
  Wikimedia Commons but for `x1` and `pc88` (each script names its photos).
  The exceptions are the four with no hardware: `pico8`, `tic80`, `lowresnx`
  and `vaporspec` (see their scripts).

## The game's picture

Every media model has one picture area, where the frontend draws the game's
box art or label:
- **Cartridges and cards:** the label.
- **Discs:** the printed side, as a ring around the hole.
- **The arcade board:** a sticker.
- **The PICO-8 cartridge:** its whole face. A PICO-8 game is itself a picture
  of a cartridge (every `.p8.png` is 160 x 205 pixels), so the cartridge has
  the picture's outline and the frontend draws the game file there,
  uncropped (`image_aspect` 0.7805 is 160/205). A `.p8` text cart has no
  picture and shows the fallback, the picture's grey.

- **TIC-80, LowRes NX and VaporSpec cartridges:** a label in the shape of the
  system's own screen (240 x 136, 160 x 128 and 768 x 576), so a cover or a
  screenshot shows uncropped.
- **The Game & Watch and the PocketStation:** the LCD.
- **5.25" floppies:** a label at the top edge. These disks go in with that
  edge towards the player, so in the insertion the picture is upside down,
  as on a real one.

How the picture area is defined:
- Its triangles use the material `image`, and they carry texture coordinates
  (`vt`, `f v/t`).
- u runs from left to right, and v from bottom to top (the OBJ convention), so
  the picture appears upright as the media stands facing +Z.
- The comment `# image_aspect W/H` in the OBJ gives the area's shape, so the
  frontend can crop the picture to fit.
- The MTL gives `image` a fallback colour (`Kd`) for when there is no picture,
  and a placeholder `map_Kd image.png`.

## Moving parts

Lids, doors, dust flaps, trays and switches are OBJ groups (`g lid`, `g tray`,
...), modelled in their closed position. Everything else is the group `body`.
The system file says how each part moves.

## System files (`systems/<id>.json`)

```json
{
  "console": "../consoles/psx.obj",
  "media": "../media/psx.obj",
  "view": [28, 34],
  "parts": {"lid": {"hinge": {"pivot": [0, 5.5, -7.95], "axis": [1, 0, 0], "angle": -90}}},
  "path": [
    {"pos": [0, 11.5, 5.0], "rot": [-30, 0, 0]},
    {"pos": [0, 9.0, 5.0], "rot": [-90, 0, 0]},
    {"pos": [0, 3.76, 5.0], "rot": [-90, 0, 0]}
  ],
  "steps": [
    {"time": 0.35, "open": ["lid"]},
    {"time": 0.75, "media": [0, 2]},
    {"time": 0.3, "close": ["lid"]}
  ]
}
```

- **`view`:** the camera yaw and pitch, in degrees, that show the insertion well.
- **`parts`:** how each moving part opens:
  - `hinge`: turns the part by `angle` degrees about `axis`, through `pivot`.
  - `slide`: moves the part by the vector given.
- **`path`:** poses of the media in the console's space.
  - Waypoint 0 is the ready pose, outside the console and lined up with the slot.
  - The last waypoint is seated.
  - A pose turns the media by `rot` (degrees: about X, then Y, then Z), then
    moves it to `pos`.
- **`steps`:** played in order.
  - The actions in one step run together over its `time`, in seconds, with
    smoothstep easing.
  - `media: [a, b]` moves the media along the path from waypoint a to waypoint b.
  - Poses in between are linear in position and angles.

The media and the moving parts are checked so that nothing passes through
anything at any moment.

## Glass and glow

The settings-page models, the `ports` R36S and a few consoles use two more
kinds of material: glass for the MSX1's slot lid and the Spectrum's and
CPC's deck windows, glow for the Vectrex's vector screen. The frontend's renderer (`r3d`) draws them as
`tools/models/render.py` does, pixel for pixel; `render.py` is the reference.
In a console, glass is drawn from both sides, so its faces that point down
stay: they show through the rest of the shell (the `ports` R36S's
`drop_undersides()` leaves out only solid ones).

- **Glass, `g_RRGGBB_N`:** a see-through colour. N is the opacity in eighths
  (1 to 7); the MTL says the same as `d` (N/8).
  - Drawn after all other triangles, both sides, sorted far to near by the
    mean distance of the corners.
  - Tested against the depth buffer, but doesn't write it.
  - Shaded like any colour, with the normal turned towards the viewer for the
    far side.
  - Blended per channel: `out = (glass * N + behind * (8 - N)) / 8`.
  - Sorting is per triangle, so two different glass colours that overlap on
    screen can show seams. Each model's glass is one colour, and should stay
    so. The same glass seen through itself is fine.
- **Glow, `e_RRGGBB`:** a colour lit from within (MTL `Ke`). Drawn like any
  solid colour, but without shading: always at full brightness. Then it gets a
  halo (the "radioactive" look), in integers, the same in `render.py` and in
  `r3d` (`glow_halo()` and `r3d_glow_halo()`):
  - The pixels the glow drew and that are still visible (glass over them
    doesn't hide them) are blurred, a standard deviation of about 10 px, and
    screened onto every pixel that isn't glow, times 1.8, in the glow's own
    hue. The halo spills out into the glass around the glowing part, 24 px
    at most, and the glow keeps its saturated colour.
  - Inside the glow, a little way from its edge, a lighter tint of its own
    colour is screened on (a hotter centre).
  - Models without glow aren't touched.
  - The strength is in 1/256: 256 is the look (`render.py --glow N`, default
    256; 0 is no halo). In the frontend it pulses with a period of 2 s,
    `256 + 64 * sin(2 * pi * t / 2 s)`, so 256 is also its mean.

## Settings-page models (`settings/`)

Each model has a JSON file of type `shell`, `level` or `segments`, which says
how it follows a live value. `tools/models/settings.py` is the reference for
what the frontend does with them (`SettingsModel(json).scene(state)`).

- **`r36s`**, type `shell`: the R36S, 8.2 x 12.8 x 2.1 cm, 558 triangles.
  - A glass shell over the insides: the screen module, button membrane,
    speaker and battery. The shoulder buttons sit on the step at the back.
  - The screen is a picture area (`image`, 4:3), so the frontend can show
    anything on it.
  - `shell` names the shell material. Every shell material becomes the chosen
    colour. Below opacity 1 it stays glass, with the opacity rounded to
    eighths; at 1 it's an ordinary solid colour, which hides the insides.
  - `presets` are 11 colours the R36S is sold in: 5 transparent and 6 solid.
    They are approximate, from retailer listings.
- **`storage`**, type `segments`: a 12 x 3 x 3 cm bar with rounded edges, like
  a phone's storage cylinder laid on its side.
  - Filled from the left, one stretch per kind of file. Each share is a
    fraction of the whole card, in the order of `categories`. The rest is
    smoked glass, through which the end of the last stretch shows.
  - Groups:
    - `seg`: the bar's outside from x = -6 to 6, with no ends. Drawn once per
      stretch, mapped from [-6, 6] onto the stretch and recoloured
      (`material`).
    - `cap_l`: the left end, in the first stretch's colour.
    - `cap_r`: moved to the end of the last stretch, in its colour.
    - `free`, `free_cap`: the glass rest, and its end at x = 6.
  - Drawn: 32 triangles a stretch, plus 74. With all 9 categories that is 362.
  - Very small shares come out as slivers. The frontend may want a minimum
    width.
  - The category list and colours are a suggestion, for the owner's review.
- **`battery`**, type `level`: a 6.6 x 3 x 2.4 cm clear glass block with a nub,
  157 triangles.
  - Inside it, the charge is a glowing block (`level`), modelled full from
    x = -2.92 to 2.72. At charge f, x becomes -2.92 + (x + 2.92) * f. Below
    1% it isn't drawn.
  - `colors` recolours it by charge: red up to 10%, amber up to 20%, green
    above.
  - `bolt` is a glowing lightning bolt, drawn only while charging.

## The Game Switcher's picture frame (`switcher/`)

`frame`, type `stretch`, 100 triangles, 8 colours: a classic wall frame in
dark walnut, 16.2 x 13.2 x 1.85 cm round a 12 x 9 cm (4:3) opening.

- **The moulding:** one profile swept round the opening, with mitred
  corners. From the picture outwards: a light inner lip (the fillet), a
  dark step, a narrow flat, a broad face sloping up and out, a raised outer
  bead with a lighter top, a chamfer and the outer side. The back is the
  moulding's raw wood round a kraft-paper backing board.
- **The picture:** the material `image` (4:3), filling the opening at
  `picture_z` = 0, 1.65 cm behind the front of the moulding. The frontend
  draws it unshaded, in the picture's own colours (`render.py` draws it the
  same way).
- **The origin** is the opening's centre, not the bottom: the frame hangs.
- **Stretching** (`frame.json`, `"stretch": "corners"`): a picture of
  width:height a, clamped to `"aspect"` (1:2 to 2:1; a picture outside is
  cropped, centred), gets an opening of that shape fitted inside 12 x 9 (the
  larger side reaches it), W x H. Every vertex belongs to one corner of the
  frame (none has x = 0 or y = 0), and moves with it:
  `(x + sign(x) * dx, y + sign(y) * dy, z)`, with `dx = W/2 - 6` and
  `dy = H/2 - 4.5`. So each corner moves as a whole and keeps its mitred
  shape, and the four rails lengthen or shorten.
- **`frame.json`** gives the built opening (`width`, `height`, and its
  `corners`: bottom left, bottom right, top right, top left), `picture_z`,
  `front_z` and `back_z`.
- `tools/models/stretch.py` is the reference for the stretch
  (`StretchModel(json).scene(aspect)`), and
  `br2-external/package/x7-frontend/src/frame3d.c` does the same.

## The folder (`folder/`)

A sub-folder of a system's games, as the game list shows it: a file folder
in the look of the familiar flat folder icon. `src/folder.py` builds it;
`tools/models/folder.py` is the reference for what the frontend does with
it and renders its previews (`python tools/models/folder.py --previews`).

- **The model:** 15 x 13.6 cm (the back), 194 triangles, 4 colours.
  - The back, with its tab on the left, and the front flap: a slanted
    panel, open 6 degrees, with a step up to its own tab on the right.
    Leaning further makes the flap face the floor, and the light makes it
    darker than the back.
  - Between them a pocket, 1.8 cm deep at the bottom, where the games
    stand.
  - `papers`: two paper sheets, drawn only when the folder shows no games.
  - As built it is the icon's yellow (#FFCE01 flap, #EDAF01 back).
- **The accent** (`accent`): each listed material becomes the accent's hue
  at lightness `l`, with the accent's saturation times `s` (at most 1),
  snapped to RGB565. The flap is lighter (`l` 0.56) than the back (0.4).
  Every accent then gives an equally light folder, on the dark and the
  light theme's background, and graphite a grey one. The frontend's
  `theme.c` already has the HLS helpers (`to_hls()`, `hls()`).
- **The games** (`slots`, `box`, `depth_max`, `back`, `gap`, `sink`): the
  folder shows its first games, up to three. Slot i of the list for that
  number holds game i. Each is the system's media model with the game's
  picture on its label, placed in four steps:
  1. Stood up: a model deeper than it is tall (the Intellivision cartridge
     lies flat) is stood on its far end, its near end up and its top to the
     front: (x, y, z) -> (-x, z, y).
  2. Fitted: scaled by s = min(box width / width, box height / height) in x
     and y, and by min(s, depth_max / depth) in z. A thick cartridge is
     flattened, so three fit in the pocket.
  3. Placed: its bottom centre at the slot's x, at height
     min(top - height, sink), so a short one does not float above the
     pocket. In depth the last slot's item stands at the back (z = `back`),
     and each slot before it `gap` in front of the one after it. Game 0 is
     the front-most.
  4. Rolled by the slot's `roll`, in degrees (+ leans left), about its
     bottom centre.
- **In the frontend:** `tools/frontend/mkmodels.py` packs it into
  `folder/folder.x7f` (the json's numbers, the accent materials and the
  `empty` group travel in the file), `foldermodel.c` places the media as
  `place()` above does, and `r3d` draws them with the folder. A folder in a
  carousel's side slot shows its front game only (the whole costs a medium
  three times over); the one in the middle and the list view's show all of
  them. `tests/frontend/foldermodel.sh` compares every triangle of every
  system's medium, for one, two and three games, with `folder.py`.

## Tools (`tools/models/`)

- **`x7model.py`:** the modelling library the generators use.
  - It provides boxes, prisms, extrusions, cylinders and decals; picture areas
    (`image_xy`, `image_rect`, `image_ring`, `image_polygon`); and moving parts
    (`with m.part('lid'):`).
  - It snaps colours to RGB565 and writes OBJ/MTL. `load_model` reads OBJ/MTL
    back.
  - A media model declares its plastic shell materials as `shell=[...]` on
    `Model`; saving writes the `# shell` header line (see
    `tools/frontend/README.md`).
  - `glass(rgb, opacity)` and `glow(rgb)` go wherever a colour goes.
- **`x7shapes.py`:** shapes several scripts share, on top of `x7model`: work
  on a plane at any slope (`Plane`: panels with openings, raised blocks, wells,
  rows of keys), a side profile run across a console (`body`), a skin
  between two outlines (`loft`), a 5.25" drive, desk keyboards, and
  `save_system()`, which writes `systems/<id>.json`.
- **`settings.py`:** loads a settings-page JSON file, and gives the model as
  drawn in a state (`SettingsModel(path).scene(state)`): a charge such as
  `"0.6,charging"`, shares such as `"games:0.3,music:0.05"`, or a shell preset
  name or `"#RRGGBB/0.5"`.
- **`scene.py`:** loads a system file, and gives the media pose and part states
  at any moment (`System.state(t)`), or the whole scene as one model
  (`System.scene(t)`).
- **`render.py`:** a software preview drawn the way the frontend will draw it,
  with perspective-correct depth and texture.
  - `--system FILE --frames 0,0.35,0.7,1`: an insertion strip.
  - `--settings FILE --states "1;0.6,charging"`: a settings-page model in
    several states.
  - `--stretch FILE --aspects "4:3;16:9;1:2"`: a model that stretches to its
    picture (the switcher's frame) at several aspects. `--bg 404040` draws on a flat colour instead of the blue
    gradient.
  - Glass and glow are drawn as described above.
  - `--image PNG`: a picture for the image areas. Without it, a test card is
    drawn: red top-left, green top-right, blue bottom-left, yellow
    bottom-right, and a white arrow pointing up.
  - `--nocull`: paints back faces magenta, to find wrongly wound triangles.
  - `--cut "x>0"`: cuts the model open, to look into slots.
- **`check.py SYSTEM.json`:** checks the whole insertion at 41 moments for
  media crossing the console, and for moving parts crossing the body or each
  other. Faces that only touch don't count.
- **`sheet.py [--tile WxH] OUT COLS LABEL=png ...`:** a contact sheet of
  previews with names.
