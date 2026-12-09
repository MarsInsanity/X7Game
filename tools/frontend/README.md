# tools/frontend

Build-time helpers for the x7-frontend package
(`br2-external/package/x7-frontend`); neither is needed at run time.

## mkmodels.py

Packs the 3D models into the frontend's `.x7s` files: for every
`assets/models/systems/<id>.json` it reads the console and media OBJ
(via `tools/models/x7model.py`, like `tools/models/scene.py`) and writes
`<out>/<id>.x7s`. It also packs every `assets/models/settings/<id>.json`
into `<out>/settings/<id>.x7m` (see below). The Buildroot package runs it
while building (`x7-frontend.mk`); the files are installed to
`/usr/share/x7game/frontend/models/` and
`/usr/share/x7game/frontend/models/settings/`.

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
one is loaded per frame).

.x7l format (little-endian):

    char magic[4]      "X7L1"
    u16   width        (1..256)
    u16   height       (1..256)
    u16   pixels       RGB565, width*height, row by row from the top

## mkfont.py

Generates `br2-external/package/x7-frontend/src/font_roboto.h` (generated,
committed; the build needs neither Pillow nor the TTF) from a Roboto TTF:
Latin-1 (code points 32..255, 127..159 empty) at pixel sizes 12, 15, 16,
20, 24 and 48, 8-bit coverage bitmaps, advances in 1/64 px. Needs Pillow;
selects the Regular instance of the variable font.

    python3 tools/frontend/mkfont.py Roboto.ttf \
        br2-external/package/x7-frontend/src/font_roboto.h

Roboto: Copyright 2011 The Roboto Project Authors,
https://github.com/google/fonts/tree/main/ofl/roboto,
SIL Open Font License 1.1.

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