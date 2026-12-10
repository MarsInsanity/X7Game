# Storage page mockups: handoff

For the team building the X7 Game frontend. This is new to you: mockups of
the Settings › Storage page, of the list that A opens from it, and of the X
options there, plus renders of the settings-page models standing on a white
shelf. They show how the settings models
([SETTINGS-MODELS-HANDOFF.md](SETTINGS-MODELS-HANDOFF.md)) could be used on
a real page.

These are references, not decisions. The page's layout and behaviour are
the owner's (MarsInsanity's) design. The owner also lays pages out in their
own design files; where those differ from these mockups (the owner's
Storage page, for example, has the two halves of the bottom panel swapped),
the owner's version wins. The rules in
[FRONTEND-HANDOFF.md](FRONTEND-HANDOFF.md), section 1, apply here too.

All figures, game titles and the disc's cover art in the mockups are made
up. The art is an original placeholder.

## 1. What arrived

`docs/mockups/settings/`:

| File | Size | What it is |
|---|---|---|
| `storage_page.png` | 640x480 | Settings › Storage, with Games picked |
| `storage_games_page.png` | 640x480 | Storage › Games: what A opens |
| `storage_games_options.png` | 640x480 | Storage › Games with X pressed |
| `storage_scene_640.png` | 640x406 | the Storage page's shelf and bar alone, transparent above the shelf; it goes at y 74 |
| `games_scene.png` | 236x406 | the Games page's disc on its shelf alone; it goes at x 404, y 74 |
| `ledge_storage.png` | 480x398 | the storage bar on the shelf, labels on the shelf, 200 px front panel |
| `ledge_battery.png` | 480x420 | the battery on the shelf, 72% |
| `ledge_battery_charging.png` | 480x420 | the same, charging |

`tools/mockups/`: the scripts that make them (section 4).

## 2. The pages

Everything on these pages is drawn the way `gfx.c` draws it: Roboto from
`font_roboto.h`, the colours of `app.h`, `gfx_round_rect()` and
`gfx_circle()` coverage, the whole screen in RGB565. The header and the hint
bar are `ui.c`'s `draw_header()` and `draw_hints()` unchanged, with the
Settings tab in the accent colour. The 3D is the 320-wide frame doubled.

### Settings › Storage (`storage_page.png`)

- **Background:** `#E6E8EE`, a cool light grey (white today), so the white
  shelf reads as an object.
- **Breadcrumb**, top 50, size 16: "Settings" in `C_MGREY`, a chevron in
  `C_LGREY`, "Storage" in black. On the right, right-aligned at 630:
  "SD card · 64 GB" in `C_MGREY`.
- **The shelf**, from y 74 to the bottom of the screen
  (`storage_scene_640.png`):
  - the storage bar, about 56% of the width, on the shelf top;
  - a label for each category lying flat on the shelf in front of it
    (two rows of five: swatch, name at 20, size at 16; a language whose
    names do not fit takes 16 and 15, never smaller);
  - the shelf's front face, from y 327, is the panel the page's text goes
    on.
- **The panel:**
  - Left: the space used, "37.8" at size 48 and "GB used" at 20 on the same
    baseline; under it "of 64 GB · 26.2 GB free" at 16.
  - Right, right edge at 630: the picked category, a swatch and its name at
    20, then "19.2 GB · 30% of the card" and "412 games" at 16.
    (Built since: the owner's frame put the figure at the right and the
    picked category at the left, and the owner asked for it bigger: the
    name at 24, its capitals level with the digits' tops, its lines at 20
    right under it as one block, each line's capitals 8 px below the
    baseline above. A language whose name does not fit beside the figure
    takes 20 for it, whose lines do not 16 for them; only then is a text
    cut. "Not accounted for" as a fourth line is 16 px, the same 8 px
    under; the block ends above the hint row.)
  - Secondary text on the panel is `#5C5E66` (`C_MGREY` is too light on the
    grey panel).
- **Hints:** D-pad CATEGORY, X OPTIONS, B BACK, A OPEN.
- **Behaviour shown:**
  - Left and right pick a category. The picked stretch slides out of the
    bar like a drawer, 1.1 cm forward and 0.3 cm up, and casts its own
    shadow. Its label on the shelf gets a `C_TRIG` pill with its name in
    `C_ACCENT`, like the header's L and R.
  - With nothing picked, the right half of the panel would show the totals.
  - A opens the picked category's list. Suggested per category: Games,
    Music, Video, Books, Other: the files, biggest first; Saves: by game;
    Photos: newest first; BIOS and System: a short read-only explanation;
    Free: no A.

### Storage › Games (`storage_games_page.png`)

- **Breadcrumb:** "Settings › Storage › Games"; on the right "412 games ·
  19.2 GB".
- **The list**, biggest first, x 10 to 390, rows 48 px from y 78 (the
  list views' roomy rows, `lk_rows48`: seven on the screen):
  - the title at 16, the system under it at 15 (the names of
    `systems.txt`), the size at 16 right-aligned;
  - under the size, a 72x5 bar in the Games colour (`#F7CB31`) on
    `C_GREY`, as long as the game is next to the biggest one;
  - the picked row: a `C_TRIG` round rect (radius 10) with its text in
    `C_ACCENT`, the same as the options panel's rows;
  - a 4 px scroll track at x 395 shows where the list is.
- **The right column**, x 404 to 640 (`games_scene.png`): the picked game's
  media model (here the PlayStation disc) standing on the shelf, leaning
  back 9° and turned 24°. On the shelf's front, from y 266: the title at 20,
  the system at 15, then Game files, Saves and Save states with their
  sizes at 15. That split is what a player needs before deleting.
- **Hints:** X OPTIONS, B BACK, A OPEN (A goes to the game on the Games
  page).

### The game's options (`storage_games_options.png`)

- `options.c`'s panel exactly: `draw_panel_chrome()` at x 90, 460 wide,
  centred; the title at 20; info lines at 15 every 22 px; rows 30 high
  every 34 px.
- Info: System, File, and the saves and save states with their sizes.
- Three rows, each with what it frees right-aligned at 530 in `C_MGREY`
  (`C_ACCENT` on the picked row):
  - Delete the game, keep its saves (picked first: the safest choice that
    frees the most);
  - Delete its save states;
  - Delete the game, saves and states.
- Each row leads to the delete confirmation (`draw_delete()`, Cancel
  picked first). Its text has to match the choice: today it always says
  saves and save states are kept.
- Hints: B CLOSE, A SELECT, as the options panel has them.
- The page behind is darkened (30% towards `#282A34`) so the panel stands
  out from the list's text around it. The frontend's panels don't do this
  today.

## 3. What the frontend doesn't have yet

- **Roboto 48** for the space used. `font_roboto.h` has 12, 15, 16 and 20;
  add 48 to `SIZES` in `tools/frontend/mkfont.py`.
- **Two colours:** the page background `#E6E8EE` and the panel's secondary
  text `#5C5E66`.
- **A D-pad hint:** a 34x20 `C_GREY` pill with a left and a right triangle.
  `draw_hints()` draws only letters and words.
- **The shelf:** a top, a rounded front edge and a front face that reaches
  the bottom of the screen, under the model. Its light, shadows and glow:
  - a soft shadow from the key light (`render.py`'s `LIGHT`), and a darker
    contact shadow where the model touches the shelf;
  - glass throws a lighter shadow than solid parts, glow none;
  - glow lights the shelf in its own colour (the battery's charge block);
  - the shadows only change when the bar or the picked category does, so
    they can be worked out once per change, not every frame.
  `tools/mockups/ledgerender.py` documents the method (`shadows()`,
  `spill()`, `make_sampler()`).
- **Text lying on the shelf:** a flat canvas of text laid on the shelf top in
  perspective and drawn at 640x480, not in the 320x240 3D frame, so it
  stays sharp. It is drawn 1.4 times longer front to back than true flat
  text so it reads at this angle. See `tools/mockups/shelftext.py`
  (`overlay()`).
- **The picked stretch sliding out:** move that stretch's triangles and cap
  the two ends it leaves open (`pull_out()` in `ledgerender.py`).
  `x7m_segments()` builds the bar today.
- **Darkening behind panels**, if the owner wants it for every panel.
- **Characters:** the font is Latin-1 only. "·" (U+00B7) is in it; "•"
  (U+2022) and "›" (U+203A) are not. The mockups draw the breadcrumb's
  chevron as a shape.

## 4. Making the images again

Python 3 only, no Pillow. Each script writes to `tools/mockups/out/`
(ignored by git); copy what you want into `docs/mockups/settings/`.

```
python3 tools/mockups/ledgerender.py            # the 480-wide shelf renders
python3 tools/mockups/ledgerender.py --ledge 5C657E --panel 160 storage
python3 tools/mockups/storagepage.py            # the Storage page
python3 tools/mockups/gamespage.py              # Storage > Games
python3 tools/mockups/optionspage.py            # with X pressed
```

- `--ledge RRGGBB` is the shelf's colour (the top as it looks in the
  light; the front and the edge follow from it). `--panel PX` is the height
  of the front face.
- They use `tools/models/render.py` and `settings.py`, so the 3D matches the
  reference renderer, glow halo included.
- The "37.8" comes from `hero_37_8.png` and its metrics in
  `hero_37_8.txt`, made by `bigtext.ps1` (Windows only, it uses
  System.Drawing) from a Roboto Regular TTF:
  `powershell -File tools/mockups/bigtext.ps1 -Font <Roboto-Regular.ttf> -Size 48 -Text 37.8 -Out tools/mockups/hero_37_8.png`;
  it prints the metrics for `hero_37_8.txt`.

## 5. Ask the owner first

- The page background (light grey, white, or dark).
- The shelf's colour: the owner wants it to be colourable.
- What A opens for each category, and what BIOS and System show.
- Whether the darkening behind panels applies to every panel.
- Which clean-up actions the Storage pages offer beyond delete.
