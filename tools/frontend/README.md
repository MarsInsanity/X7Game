# tools/frontend

Build-time helpers for the x7-frontend package
(`br2-external/package/x7-frontend`); neither is needed at run time.

## mkmodels.py

Packs the 3D models into the frontend's `.x7s` files: for every
`assets/models/systems/<id>.json` it reads the console and media OBJ
(via `tools/models/x7model.py`, like `tools/models/scene.py`) and writes
`<out>/<id>.x7s`. It also packs every `assets/models/settings/<id>.json`
into `<out>/settings/<id>.x7m`, and the Game Switcher's picture frame into
`<out>/switcher/frame.x7p`, and the folder into `<out>/folder/folder.x7f`
(see below). The Buildroot package runs it
while building (`x7-frontend.mk`); the files are installed to
`/usr/share/x7game/frontend/models/`,
`/usr/share/x7game/frontend/models/settings/`,
`/usr/share/x7game/frontend/models/switcher/` and
`/usr/share/x7game/frontend/models/folder/`.

    python3 tools/frontend/mkmodels.py assets/models OUT_DIR

Stdlib only (host python3); the output is deterministic.

### `# shell` header line

A media OBJ may carry one header comment listing the materials that make up
the cartridge's plastic shell (the body colour plus its darker/lighter
variants for grooves, recesses and edges), for example
`# shell c_ADAAB5 c_C6C3CE c_5A5D6B`; they must be `c_RRGGBB` material
names that the model uses. The packer sets flag bit1 on those triangles so
the frontend can recolour the shell without touching labels, contacts,
screws or windows. The line is optional (no line means no shell, which is
correct for optical discs and the arcade PCB); an empty line, an unknown
material, or a material whose MTL `Kd` does not match its name is an error.

### Glass and glow in `.x7s`

A console or media model may use the glass (`g_RRGGBB_N`) and glow
(`e_RRGGBB`) materials of `assets/models/README.md`, "Glass and glow"; the
`ports` R36S has a glass shell. Their triangles get the same flag bits as in
the settings models (scene.h's `X7_TRI_GLOW`, `X7_TRI_GLASS` and the opacity
in bits 4-6), so `r3d` draws them the same way. A model without them packs
exactly as before.

### Settings-page models (`.x7m`)

A settings-page model follows a live value (the battery's charge, the card's
usage, the R36S's colour). `mkmodels.py` packs each one into
`settings/<id>.x7m`; `br2-external/package/x7-frontend/src/setmodel.c` loads
it and builds the mesh for a state. The format is documented in the
`mkmodels.py` docstring; it carries:

- the mesh in exactly scene.c's record layout, so the same code reads it:
  vertices, triangles with RGB565 colours, UVs, the picture aspect and
  fallback, and a group index byte;
- the OBJ group names (index 1..N; 0 means none);
- the json's numbers: the view, the level fill range/axis and its charge
  colours, the charging groups, the storage categories (id, name, colour,
  preview share) and mapping, the R36S presets and default;
- the `SHELL` flag on the R36S shell triangles, and the pack-only `TINT`
  flag (bit 7) on the triangles the live value recolours (`materials` for the
  battery; the `segment` group's `material` triangles for storage). A colour
  alone cannot say which material it came from, so this is resolved here.

The state output gives every output triangle its own three vertices, like
`tools/models/settings.py`'s `scene()`; the battery and R36S pass their
triangles through once, while the storage `seg` group is emitted once per
drawn stretch. The buffers are allocated once at load. The 0.25 cm minimum
stretch for the storage bar is
`X7M_MIN_STRETCH_CM` in `setmodel.h`: a narrower positive share is widened
to it, taken from the free space; if the shares already fill the bar, all
stretches are scaled down together. The reference `settings.py` has no such
floor, so a comparison must apply the same rule before calling it.

### The folder (`.x7f`)

`assets/models/folder/folder.json` (type `folder`) is the folder the Games
page shows for a sub-folder of games. It is packed into
`folder/folder.x7f`, installed to
`/usr/share/x7game/frontend/models/folder/` and read by
`br2-external/package/x7-frontend/src/foldermodel.c`;
`tools/models/folder.py` is the reference for what the frontend does with it.
The format is in the `mkmodels.py` docstring: the view, the numbers of the
json (`box`, `depth_max`, `back`, `gap`, `sink`, the accent materials' `l` and
`s`, the slots for one, two and three games) and scene.c's mesh record, whose
group byte says which triangles are an accent material (1.., sorted by name)
and which belong to an `empty` group (bit 7: the papers, packed last and drawn
only for a folder with no games). The packer refuses a model that is not RGB565
or has glass, glow or a picture area, more than 250 triangles or 14 colours,
an accent or `empty` name the model does not have, and slots, a box or a
`depth_max` that cannot be drawn.

The frontend draws a folder as its mesh plus up to three more meshes, the
system's medium for each of the folder's first games (`r3d_item.sub[]`): each
is stood up, fitted into `box`, placed and rolled by `x7f_place()`, which is
`folder.py`'s `place()` as a transform of the medium's own points
(`r3d_pre`); the game's box art (`.x7l`, below) is on its label, as on a
cartridge in the carousel, and the built-in label when there is none. The
accent's colours come from `theme_shade()` (`theme.c`): the preset's primary
at the json's lightness. All the media and the folder tilt about the folder's
own bottom centre. A folder beside the middle one of the carousel draws its
front game only (`scenes.c`, `FOLDER_FULL_O`): a screen of folders with
three games each costs about twice a screen of games, and this takes it to
about one and a half (`tests/frontend/foldertest.c perf`).
### The Game Switcher's picture frame (`.x7p`)

`assets/models/switcher/<id>.json` (type `stretch`) is packed into
`switcher/<id>.x7p`, installed to
`/usr/share/x7game/frontend/models/switcher/` and read by
`br2-external/package/x7-frontend/src/frame3d.c`. The format is in the
`mkmodels.py` docstring: the built opening's half-size, the picture plane,
front and back depths and the aspect range, then scene.c's mesh record, in
which each vertex's part byte names the corner it moves with (+x or -x,
+y or -y) and the picture's triangles carry `IMAGE | GLOW` (drawn unshaded).
The packer refuses a vertex on an axis, a picture that is not the opening,
a json that disagrees with the model, and more than 300 triangles.

## mklabel.py

Converts a picture into the frontend's cartridge label file (`.x7l`):
composited on white, centre-cropped to the system's label area aspect,
scaled (Lanczos) so the long side is 128 px, packed as RGB565 with
rounding. `--system ID` reads the aspect from the `# image_aspect` line
of `assets/models/media/<ID>.obj`; `--aspect` takes the aspect as a
float or as `W/H`. `--show IN.x7l OUT.png` unpacks an `.x7l` back to a
PNG (scaled x2, nearest) for checking.

    python3 tools/frontend/mklabel.py IMAGE OUT.x7l --system snes
    python3 tools/frontend/mklabel.py --show OUT.x7l OUT.png

Needs Pillow (host python3). The X7 Game scraper app (coming) writes
these files to `X7DATA/roms/<system>/media/x7/<key>.x7l`, where `<key>`
is the rom file name with its extension, or the sub-folder's name for a
CD game; the frontend draws them on the cartridges as they are (at most
one is loaded per frame). A game inside a folder that only sorts games
(USER-GUIDE.md, "Sorting games into folders") has its path below the
system's folder as the key, so its label is
`media/x7/<Folder>/<file>.x7l` (`media/x7/Platformers/Rayman.chd.x7l`;
`media/x7/Platformers/Tomb Raider.x7l` for a game that is a folder); the
key of a game at the top level is unchanged. The same files, of a
folder's first three games, are the three pictures of its 3D folder.

.x7l format (little-endian):

    char magic[4]      "X7L1"
    u16   width        (1..256)
    u16   height       (1..256)
    u16   pixels       RGB565, width*height, row by row from the top

## mkfont.py

Generates `br2-external/package/x7-frontend/src/font_roboto.h` (generated,
committed; the build needs neither Pillow nor the TTF) from a Roboto TTF:
Latin-1 (code points 32..255, 127..159 empty) at pixel sizes 12, 15, 16,
20, 24, 25 and 48, 8-bit coverage bitmaps, advances in 1/64 px; plus, at
every size but 48, a sparse table (sorted code points beside the glyphs)
with the Cyrillic block U+0400..U+045F and the typographic marks of
`EXTRA_CPS` (Œ œ, dashes, curly quotes, bullet, ellipsis, single
guillemets, €, №, ™); and at 75 px a sparse table alone with the digits,
`.`, `,` and the space (`DIGIT_CPS`, the Storage page's used figure). Needs Pillow; selects the Regular instance of the
variable font. `ttfcmap.py` (stdlib) reads the font's `cmap`, so only
characters the font has are baked.

    python3 tools/frontend/mkfont.py Roboto.ttf \
        br2-external/package/x7-frontend/src/font_roboto.h

Roboto: Copyright 2011 The Roboto Project Authors, SIL Open Font License
1.1. The committed header was baked from
https://github.com/google/fonts/raw/6183fc0d26361f6ddfd6f6b7a736e1467c6d8a43/ofl/roboto/Roboto%5Bwdth,wght%5D.ttf
(version 3.015, 488,584 B, sha256
`d7598e12c5dbef095ff8272cfc55da0250bd07fbdecbac8a530b9b277872a134`) with
Python 3.12.3, Pillow 10.2.0 and FreeType 2.13.2, and the command above
reproduces it byte for byte.

### The CJK tables (`tools/i18n/mkfont_cjk.py`)

Chinese and Japanese glyphs are not in the header: they are two files,
`assets/i18n/fonts/NotoSansSC.x7f` and `NotoSansJP.x7f` (committed),
installed to `/usr/share/x7game/frontend/fonts/` and mapped read-only by
the frontend. `tools/i18n/mkfont_cjk.py` bakes them with the same
rasteriser (the format is in its docstring): the characters of the zh-CN
or ja translation and the language names at 12, 15, 16, 20 and 24 px, plus
GB2312 level 1 or JIS X 0208 level 1 (with their symbol, full-width and
kana rows) at 16 and 20 px, the sizes game names are drawn at.

Sources (google/fonts, SIL Open Font License 1.1; Version 2.004-H2):

| font | file | sha256 |
|---|---|---|
| Noto Sans SC | https://github.com/google/fonts/raw/2894aab31764f10f29c421bdfd2340d3b382d384/ofl/notosanssc/NotoSansSC%5Bwght%5D.ttf (17,772,300 B) | `a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da` |
| Noto Sans JP | https://github.com/google/fonts/raw/295d98a7a0c17c68f1341eaeea354e7960ea70d3/ofl/notosansjp/NotoSansJP%5Bwght%5D.ttf (9,589,900 B) | `c2f3b4d463500a2ddcd3849cded1fceeb9fd6d1c32e6cbecd568453ba50fc68f` |

From the repository root, with the files saved as `NotoSansSC.ttf` and
`NotoSansJP.ttf` (Python 3.12.3, Pillow 10.2.0, FreeType 2.13.2):

    python3 tools/i18n/mkfont_cjk.py --font NotoSansSC.ttf \
        --translations assets/i18n --langs zh-CN --gb2312-1 \
        --out assets/i18n/fonts/NotoSansSC.x7f
    python3 tools/i18n/mkfont_cjk.py --font NotoSansJP.ttf \
        --translations assets/i18n --langs ja --jis1 \
        --out assets/i18n/fonts/NotoSansJP.x7f

With today's translations this reproduces the committed files byte for
byte (SC sha256 `2f28222a2c495f9fded733c93e028b1a203f61b5a19c72255d4f5f1c76a5e08c`,
JP sha256 `ead76b51cc024cd84a7014e4eb87be16c2ebfd732895b9bd5f1f1afebfbd7939`;
docs/I18N.md keeps the current list).
Re-bake both whenever a zh-CN or ja translation gains a character;
`tools/i18n/check.py` reports such a character as an error. The OFL texts
are `OFL-NotoSansSC.txt` and `OFL-NotoSansJP.txt` in the package's `src/`.
See `docs/I18N.md`.

## mkicons.py

Generates `br2-external/package/x7-frontend/src/icons_data.h` (generated,
committed; the build needs neither this script nor the design file) from
the design document. It finds the "Settings" frame's "Settings Entry"
groups, flattens each row's vector (vertices, cubic Bezier segments) and
fills its regions with their winding rule. The icons the design does not
draw (the About "i", the chevron, the tick and the sun) are defined in
the script in the same weight. Every icon is rasterised at 12, 16, 24 and
46 px (8x8 supersampling, 8-bit coverage, aspect kept and centred in a
pixel-aligned box), so the console only blends a mask in a colour, like
a glyph.

    python3 tools/frontend/mkicons.py document.json \
        br2-external/package/x7-frontend/src/icons_data.h

Python 3 (Pillow is not needed for the masks; the design file is the Figma
export the owner supplied).