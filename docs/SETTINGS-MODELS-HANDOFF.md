# Settings-page models: handoff

For the team building the X7 Game frontend. This is new to you: commit
`a4490ef` on `main` ("Settings-page models: R36S, storage block, battery;
glass and glow") added 3D models for the frontend's settings page, two new
kinds of material, and changes to the model tools. Nothing in
`br2-external/package/x7-frontend/` changed, so the frontend doesn't use any
of it yet. This file covers what arrived, what the frontend needs before it
can show these models, and what is still the owner's to decide.

The owner (MarsInsanity) plans an elaborate settings page built around these
models. The page's layout and behaviour are the owner's design. The rules in
[FRONTEND-HANDOFF.md](FRONTEND-HANDOFF.md), section 1, apply here too.

## 1. What arrived

- `assets/models/settings/`: the models and their settings files. Each
  model has three files: `<id>.obj` (the mesh), `<id>.mtl` (its materials)
  and `<id>.json` (how it follows a live value).
  - `r36s`: the console itself.
  - `storage`: a storage block.
  - `battery`: a battery block.
- `assets/models/src/settings_*.py`: the scripts that build them. Each one
  writes the OBJ, MTL and JSON.
- `assets/models/previews/settings_*.png`: renders at 320x240, doubled, on a
  flat grey (`#404040`).
  - `settings_r36s`: the R36S from the front, the back and the side.
  - `settings_r36s_colors`: the R36S in all 11 colours.
  - `settings_storage`: the storage block in 3 states.
  - `settings_battery`: the battery at 100%, at 60% charging, at 18% and at
    7%.
- `tools/models/settings.py`: new. It is the reference for how each model
  follows its live value. It is not related to the frontend's `settings.c`
  (the per-game settings file).
- `tools/models/render.py`, `tools/models/x7model.py`: extended (section 6).
- `assets/models/README.md`: two new sections, "Glass and glow" and
  "Settings-page models", which are the full rules. This handoff summarises
  them and adds what matters for the frontend.

## 2. The models

### R36S (`r36s`, type `shell`)

The R36S at real size (8.2 x 12.8 x 2.1 cm), 558 triangles, 12 colours.
- **The shell is glass,** one material listed in `r36s.json` as `shell`.
- **The insides show through it:** the screen module, a light button
  membrane, the speaker and the battery.
- **Controls:** the shoulder buttons sit on the step at the back, as on the
  real console.
  - Right side: the volume buttons and the TF1 slot.
  - Left side: power, reset and the TF2 slot.
  - Bottom: two USB-C ports and the headphone jack.
- **The screen is a picture area** (material `image`, 4:3, the same rules as
  a cartridge label), so the frontend can show anything on it.
- **Shell colours:** `presets` lists 11 of the colours the R36S is sold in,
  each with an opacity:
  - 5 transparent: purple, black, white, orange, blue;
  - 6 solid: white, red, yellow, macaron pink, blue and green.
  - They are approximate, taken from retailer listings. The default is
    Transparent purple.
- **Applying a colour:** every shell triangle takes the colour as it is.
  - Below opacity 1, the shell stays glass, with the opacity rounded to
    eighths.
  - At opacity 1, the shell is an ordinary solid colour and hides the
    insides. Those triangles then belong in the solid pass, not the glass
    pass.

### Storage block (`storage`, type `segments`)

A 12 x 3 x 3 cm bar with rounded edges, filled from the left with one
coloured stretch per kind of file. It is a phone's storage cylinder laid on
its side. The free space is smoked glass, through which the end of the last
stretch shows.

The model holds only the pieces. The frontend builds the bar from them each
time the values change:

| Group | What it is | How it is drawn |
|---|---|---|
| `seg` | the bar's outside from x = -6 to 6, with no ends | once per stretch: x mapped from [-6, 6] onto the stretch [p, q] (`p + (x + 6) * (q - p) / 12`), the colour `material` replaced by the category's colour |
| `cap_l` | the left end, at x = -6 | in the first drawn stretch's colour |
| `cap_r` | the right end, modelled at x = 6 | moved to the end of the last stretch, in its colour |
| `free` | the glass outside, from -6 to 6 | x mapped onto [end of the last stretch, 6] |
| `free_cap` | the glass end at x = 6 | as it is |

- **Shares** are fractions of the whole card, laid out in the order of
  `categories`. A category with no share is skipped.
- **Cost:** 32 triangles per stretch, plus 74 for the ends and the glass.
  With all 9 categories that is 362.
- **Very small shares** come out as slivers. A minimum width is probably
  wanted.

### Battery (`battery`, type `level`)

A 6.6 x 3 x 2.4 cm clear glass block with a terminal nub, 157 triangles.

- **`level`:** the charge, a glowing block modelled full, from x = -2.92 to
  2.72. At charge f (0 to 1), each of its x becomes -2.92 + (x + 2.92) * f.
  Below 1% it isn't drawn.
- **`colors`:** recolours the charge (`materials`) by the first entry with
  f ≤ `upto`:
  - red up to 10%;
  - amber up to 20%;
  - green above that.
- **`bolt`:** a glowing lightning bolt, drawn only while charging
  (`charging`).

## 3. Glass and glow: what `r3d` needs

`r3d` draws neither material yet. `tools/models/render.py` draws both and is
the reference, as it already is for the rest of `r3d`.

**Glow, `e_RRGGBB`.** A solid colour drawn without shading: k = 1 instead of
`0.42 + 0.58 * d1 + 0.18 * d2`. Otherwise it is like any solid triangle
(culled, z-tested, z-written).

**Glass, `g_RRGGBB_N`.** N is the opacity in eighths (1 to 7). The MTL's
`d` says the same.
1. Draw all solid triangles first, glow included.
2. Then draw the glass triangles:
   - **Both sides:** a glass back face isn't culled. Shade it with its normal
     turned to face the viewer.
   - **Order:** sorted far to near by the mean distance of the three corners
     (`sd`). The R36S shell has 90 glass triangles, the storage block 46,
     and the battery 94.
   - **Depth:** test the z-buffer, but don't write it.
   - **Blending,** per channel, after shading:
     `out = (glass * N + behind * (8 - N)) / 8`.
     At N = 4 the RGB565 shortcut
     `((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1)` does it in one step.
3. **Order across models.** If two models can overlap on screen, draw every
   model's solid triangles before any model's glass. `r3d_draw` now draws
   one item completely, so this needs either a second pass, or a guarantee
   that the models never overlap.
4. **Each pixel must be blended once per triangle.**
   - `r3d`'s spans are half-open in x (`xe = ceil(xb - 0.5) - 1`), which is
     right.
   - Its rows are closed (`row = floor(ymax - 0.5) + 1`). A pixel centre
     exactly on a shared horizontal edge would be drawn by both triangles.
   - That is harmless for solid colours, but it shows as a line on glass.
   - For glass, end the rows at `ceil(ymax - 0.5)` instead.
5. **One glass colour per model.** Sorting is per triangle, so two
   different glass colours overlapping on screen blend in a different order
   on each side of a triangle edge, which shows as a seam.
   - This was seen and fixed while building the battery. It had a green
     haze of glass around the charge, which was removed.
   - The same glass seen through itself is fine.
   - Each model keeps one glass colour, and new models should too.
6. **Dirty rows.** Glass shows the background through it, so every dirty
   row under glass needs its background redrawn before the model.

**Flag bits.** One possibility: the packed triangle's `flags` byte has room.
- bit 2: glow;
- bit 3: glass;
- bits 4–6: N.

That keeps `struct x7_tri` the same size.

## 4. Packing

`tools/frontend/mkmodels.py` packs only `systems/*.json` into `.x7s` files.
The settings models need packing too, and the format is yours to choose. It
needs to carry:
- **the material kind per triangle:** solid, glow, or glass with its N;
- **the group of each triangle,** by name (`seg`, `cap_l`, `cap_r`, `free`,
  `free_cap`, `level`, `bolt`, `body`), or resolved at pack time into what
  the JSON asks for;
- **which triangles the JSON recolours.** It names materials (`shell`,
  `material`, `materials`). These can be resolved to flags at pack time, as
  the `# shell` line is for cartridges;
- **the JSON's numbers:** the view, the mapping ranges, the presets, the
  categories and the charge colours.

**A trap:** `mkmodels.py`'s `_color565()` unpacks a colour as `r, g, b`.
`load_model` now returns glass colours as `(r, g, b, 'g', N)` and glow
colours as `(r, g, b, 'e')`, so feeding a settings model to the current
packer stops with a `ValueError`. It fails loudly; it doesn't draw glass as
solid.

## 5. The live values

- **Battery:** `ui.c` already reads the charge
  (`/sys/class/power_supply/battery/capacity`) and the charger, for the
  header icon. The 3D battery can use the same values.
  - The thresholds differ. The header turns red at 15% on battery. The 3D
    battery is red up to 10% and amber up to 20%.
  - One rule should win; the owner decides (section 7).
- **Storage:** the frontend has to measure how much of the card each
  category uses.
  - Which folders count as which category is not decided.
  - Measuring means walking `/share`, which can take a while on one core
    with many files. It shouldn't run on every frame or block the page.
  - Card total and free space: `statvfs("/share")`. Whether the system
    partitions on the card count (the "X7 Game system" category) is the
    owner's call.
- **R36S colour:** a user setting. Where it is saved and how it is chosen
  are not decided.

## 6. Changes to the shared model tools

All 48 existing models (consoles and media) regenerate byte for byte as
before. `render.py` draws them pixel for pixel as before.
- **`x7model.py`:**
  - The new model kind `settings` writes to `assets/models/settings/`.
  - `glass(rgb, opacity)` and `glow(rgb)` go wherever a colour goes, and
    `material(color)` gives the stored form.
  - `save_json(path, obj)` writes a model's JSON file.
  - `load_model` returns glass and glow colours as longer tuples (section 4).
- **`render.py`:**
  - A glow and glass pass, as in section 3.
  - `--settings FILE --states "A;B;..."`: a settings model in several states.
  - `--bg RRGGBB`: a flat background instead of the blue gradient. Glass
    depends on what is behind it, so check on the frontend's grey.
- **`settings.py`:** `SettingsModel(json).scene(state)` gives a model as
  drawn in a state:
  - battery: `"0.6"` or `"0.6,charging"`;
  - storage: shares such as `"games:0.3,music:0.05"`;
  - R36S: a preset name, or `"#RRGGBB/0.5"`.
- **Unchanged, but worth knowing:** two cartridge-model changes were made
  by hand, so the scripts don't know about them. Regenerating the media
  models from `assets/models/src/` undoes both:
  - the `# shell` lines;
  - the black PlayStation disc colours (`a8c9402`, made in `media/psx.mtl`
    and `.obj`, not in `media_psx.py`).

  Restore them with `git checkout -- assets/models/media` afterwards, or
  move the changes into the scripts.

## 7. Ask the owner first

- **The settings page:** its layout, which models it shows and when, and how
  they move.
- **Storage categories:** the 9 in `storage.json` are a suggestion:
  - Games, Saves and states, Music, Video, Photos and screenshots, E-books,
    BIOS, Other files, X7 Game system;
  - also open: their colours, their folders, and what "system" covers.
- **Battery thresholds:** the 3D battery's red and amber, against the header
  icon's red at 15%.
- **The R36S:** where its colour choice is saved, and what its screen shows.
- **Performance trade-offs:** for example, a fixed opacity of 4/8 for speed,
  or drawing glass on only one side. These change the look.

## 8. Looking at them

From the repository root, with Python 3 and nothing else installed:

```
python tools/models/render.py --settings assets/models/settings/battery.json --states "1;0.6,charging;0.18;0.07" --bg 404040 -o battery.png
python tools/models/render.py --settings assets/models/settings/storage.json --states ";games:0.12,system:0.04" --bg 404040 -o storage.png
python tools/models/render.py --settings assets/models/settings/r36s.json --views "28,14;-150,14" --bg 404040 -o r36s.png
python tools/models/render.py --settings assets/models/settings/r36s.json --states "Transparent black;Red" --bg 404040 -o r36s_colours.png
```

An empty state (`""`) uses the JSON's own: `preview` for storage, `default`
for the R36S, and full and not charging for the battery.
