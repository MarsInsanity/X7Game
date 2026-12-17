# Right-to-left mirroring plan (Arabic)

Status: **done** (2026-12-11).  B0-B7 mirrored every page, and Arabic
is switched on (section 5): it is in every build and offered in System ›
Languages, the `X7_ARABIC` flag is gone.  The native review of `ar.tsv`
follows (D7).  The text below is the plan as written on 2026-12-10; the
text engine is `textshape.c`, `gfx.c`, `cjkfont.c`, the layout helpers
`mirror.h`/`mirror.c` (docs/I18N.md, "Layout helpers").

Line numbers are as of 2026-12-10.  Several files are being edited right now
(`storage.c` is being split into the new `usage.c`; `viewcards.c`,
`listview.c` and `views.c` are changing), so **find code by the function
name**; the line numbers only point you to the right area.

---

## 1. Rules

The model is Android's RTL support (`android:supportsRtl`, start/end instead
of left/right, `autoMirrored` drawables) and Material Design's
"Bidirectionality" guidance.  A page stays **designed left to right in
screen coordinates** and calls `mirror.h` wherever a position, an alignment,
an order, an arrow or a direction depends on the reading direction.  In a
left-to-right UI every helper is the identity.

### 1.1 One convention for every component

* **Shared components mirror themselves.**  They take design (LTR)
  coordinates and mirror inside: `hints.c` already does, and so must
  `listkit.c` (`lk_*_back`, `lk_*track`), `wlist.c` (`wl_draw`, `wl_key`),
  `usage.c` (`usage_list_row`, `usage_list_track`, legend, front),
  `themecards.c`, `toast.c` and `stars.c`.  A page that calls them passes LTR
  numbers and **never** wraps them in `rtl_*` (that would mirror twice).
* **Pages mirror what they draw themselves**, with `rtl_x`, `rtl_px`,
  `rtl_points`, `rtl_text_start`, `rtl_text_end`, `rtl_icon`, `rtl_key`.
* **Text alignment.**  Labels (row titles, values, subtitles, captions,
  crumbs, tab names, game names in rows) align to the **UI's** start side,
  whatever script they are in: a Latin game name in an Arabic list sits at
  the right, like Android's `textAlignment="viewStart"`.  Running paragraphs
  (`gfx_text_para`: dialogs, Game info, licence texts, Info pages) align by
  **their own** paragraph direction: `gfx_text_para()` already right-aligns
  an RTL paragraph inside its box, and only the box has to be mirrored.
  Most dialog boxes are symmetric about x = 320, so those paragraphs need no
  code.

### 1.2 What mirrors

| element | right to left |
|---|---|
| **List rows** (`wlist.c`) | icon / title / subtitle at the right (start); value, chevron, switch, check and `‹ value ›` at the left (end); the focus band is full width (symmetric).  The chevron **turns round** (`rtl_icon(…, 1)`); the check mark only moves (`flip = 0`, Android's `ic_check` is not auto-mirrored). |
| **Toggles** | the switch at the left of the row; the track mirrored: **on = knob at the left** (Android's `Switch` in RTL). |
| **Sliders** | the track mirrored: **min at the right**, the fill grows leftwards; the icon at the right end. |
| **Brightness bar** (`W_BAR`) | fill from the right; the sun icon in the right-hand round end. |
| **Choice rows `‹ Value ›`** | the group at the left; the two triangles mirror with the row (`rtl_points`).  They are a symmetric pair, so the shapes look the same; only the meaning of the keys changes (1.4). |
| **Theme cards / view cards** | card order mirrored (Light at the right); the mock UI inside a card is mirrored too, because it is a picture of the (now mirrored) UI.  Device photos and the handheld picture are not. |
| **Tab bar** (`ui.c` header) | the tab group at the right: Games at the far right, then Apps, then Settings.  The **L and R badges stay physical**: the badge on the left end of the group reads "L" and the one on the right end reads "R" (the geometry mirrors, the letters do not). |
| **Status bar** | the clock, % and battery at the left edge (Android's RTL status bar puts the system icons on the left).  The battery **glyph** does not mirror (1.3). |
| **Breadcrumb** | starts at the right; the separator chevrons flipped (point left). |
| **Home carousel / Game carousel** | the order mirrors: the next item comes in from the **left** (Android's horizontal `RecyclerView` in RTL).  Only the slot positions change (`x = 320 − step·o`).  The models, the cameras (yaw 35/18) and the lighting stay as they are. |
| **Systems counter** (Home, hint row: the `%d/%d` of the system) | moves to the right, like the Game page's. |
| **Home and Games list view** | the master/detail layout mirrors: the list at the right, the 3D column (shelf + model) at the left.  See decision D2. |
| **Scroll tracks** | at the left edge (Android puts the vertical scrollbar on the left in RTL). |
| **Progress and usage bars** | fill from the right: the `x7ui_progress` bar and its indeterminate sweep, the usage bars in Storage, Memory and Battery rows, Storage's 3D bar (segment order from the right), and Memory's segmented bar (already done). |
| **Page transitions** | a page that opens comes in from the **left**, and one that closes leaves to the left; a tab switch slides in the screen direction of the badge pressed. |
| **Dialogs** (panels with option rows) | title and row labels at the start (right); paragraphs right-aligned by the engine; the panels are symmetric already.  The buttons are the hint line, which `hints.c` already mirrors. |
| **Toasts** | centred, so nothing moves; the text shapes and orders by itself. |
| **Apps grid** | the first tile at the top right; the sort label and its icon at the left. |
| **FN menu** (`ingame.c`) | the 300 px panel docks at the right; its rows, title, counters and hand-made hints mirror.  The dimmed game picture behind it does not. |
| **Date picker** | field order mirrored (Year at the right, read first). |
| **Battery graph** (`batpage.c`) | time axis mirrored: "now" at the left, the past to the right.  See decision D5. |
| **Star rating** | the stars fill from the right (Android's `RatingBar` is a progress bar and mirrors). |

### 1.3 What does not mirror

| element | why |
|---|---|
| 3D scenes: console and cartridge models, Storage's bar *model*, Battery's 3D battery, the Easter egg and Charge Hop | they are pictures of physical objects (Material: don't mirror real-world objects).  Their *place* on the page may move (list view column, Battery picture); the pixels are never flipped. |
| Game art, box art, thumbnails, photos, cartridge labels (`labels.c`, `thumb.c`) | content, not layout |
| Numbers, clocks, percentages, sizes, versions | digits stay 0-9 and left to right (the bidi engine does this).  The **time picker** keeps `hh : mm [AM/PM]` left to right, as Android's time picker does.  The **PIN wheel** stays left to right (a PIN is a number typed left to right). |
| The battery icon (status bar, Charge Hop's HUD) | an object picture; only its place moves |
| The volume / brightness pill (`overlay.c`) | it sits next to the hardware and matches the emulators' own pill, which is drawn at the same place in game; see decision D6 |
| The emulators' in-game pills and banners (RetroArch OSD, `osd/`) | not the frontend's UI, and drawn by the emulators |
| The D-pad glyphs in hints (`hints.c`: `draw_dpad_lr`, `draw_dpad_pill`) | ◄► is its own mirror image, ▲▼ name directions that don't turn, and the cross is symmetric; `hints.c` moves only their place (hints.c:43-48, 161-168).  Button letters (A, B, L, R, START, SELECT) name physical buttons. |
| The on-screen keyboard (`kbd.c`) | it is a Latin QWERTY layout for game names, and Gboard keeps a Latin layout unmirrored in an Arabic UI (backspace at the right).  An Arabic letter layout is out of scope (decision D4). |
| The Easter egg's game area (Charge Hop: stacks, player, bolts, HUD, bubble) | game art; only its game-over dialog mirrors |
| The empty-Home illustration (`emptyhome.c`, the PC file window being dragged into) | an illustration of a desktop; see decision D3 |
| Licence texts (`legal.c`) | English in every language: they stay left-aligned (paragraph direction); only the scroll track moves |

### 1.4 D-pad and shoulder semantics (decided: Android's)

**Rule: Left, Right, L1 and R1 are screen directions.**  A press moves the
focus, the knob, the selection or the page toward the side of the screen
the button names.  Whether that means "next" or "previous", "more" or
"less", follows from the mirrored layout.  Practically, a page that mirrors
its layout passes its key through `rtl_key()` (and a shoulder through the
same idea); a page whose layout stays LTR (the PIN wheel, the time picker,
the keyboard) does not.

* **Slider in RTL: Right decreases.**  The knob moves right, toward the min
  end.  This is exactly Android's `AbsSeekBar.onKeyDown()`: for
  `DPAD_LEFT`/`DPAD_RIGHT` it negates the step when `isLayoutRtl()`.  The
  brightness bar, toggles (Right = knob right = **off** in RTL), the theme
  cards and choice rows follow the same rule: Right on `‹ Value ›` steps
  toward the right arrow, which in RTL is the *previous* option.
  Implementation: one `switch (rtl_key(k))` in `wl_key()` (wlist.c:398-435)
  covers all of them.
* **L1/R1 in RTL: the logical direction swaps.**  The tab group mirrors
  with the physical L badge still on its left end and R on its right end,
  so **R1 goes to the tab on the right (Games-ward, the previous tab) and
  L1 to the tab on the left (the next one)**.  The tab slides in from the
  side of the button pressed.  This matches Android's `TabLayout`/`ViewPager`
  in RTL, where swipes and arrow keys follow the screen and the content
  order reverses.  From Home: L1 → Apps, R1 → Settings (round).  B on a
  root page still returns to Games, sliding from the right (Games' side).
* **L2/R2** follow the same physical rule where they move horizontally (the
  Home carousel's ±5 jump, the Game carousel's letter jump), and are
  unchanged where they move vertically (list page jumps in `wl_key`, the
  list views).
* **Up/Down** never change.

Why Android's way: the hint line keeps the ◄► glyph and every button glyph
unmirrored, so the only reading that stays true without relabelling is
"the button moves things toward its side".  Android's geometric focus
search, `SeekBar`, `Switch` and pagers all behave that way, so an Arabic
Android user's habits carry over.  The other option ("Right always means
more/next") would make the knob move away from the pressed side and the
L/R badges point the wrong way.

---

## 2. Inventory

Size: **S** = under ~50 changed lines, mechanical; **M** = 50-200 lines or
a few judgement calls; **L** = geometry work, 3D placement or more than 200
lines.  "Inherits" = it draws only through `wl_*`/`listkit`/`hints`/`usage`
and is done once those are.

### 2.1 Shared components

| file | what places things in x | helper | special cases | size |
|---|---|---|---|---|
| `listkit.c` | `lk_var_track` 185-202, `lk_var_back` 204-212, `lk_track_g` 228-241, `lk_row_back_g` 243-249 | `rtl_x(x, 4)` for the track; `rtl_x(x0, x1 - x0)` for the band, **inside** the helpers | `mempage.c:247` already passes LTR coordinates to `lk_row_back_g` and relies on this; its own track (`draw_track` 269-281) mirrors itself and must not move to `lk_track_g` with an `rtl_x` | S |
| `wlist.c` | `draw_switch` 464-473, `draw_slider` 475-494, `draw_bar` 499-516, `draw_entry` 518-529, `draw_choice` 545-569, `draw_row` 571-673, `draw_scrollbar` 676-693; `wl_key` 398-435 | `rtl_x`/`rtl_px` for the switch, track and knob; `rtl_points` for the choice triangles; `rtl_text_start(PAD …)` for titles, sections and subs; `rtl_text_end(right …)` for values; `rtl_icon(ICON_CHEVRON, …, 1)`, `rtl_icon(ICON_CHECK, …, 0)`; `rtl_key` in `wl_key` | the knob's on side swaps (`x + (on ? 12 : 32)` in RTL); slider and bar fill from the right: compute in LTR, then mirror the filled rect as a box; the `right` cursor logic stays LTR and only the draw calls mirror; `wl_focus_box` (695-711) and the clip (719) are full width (no change); `W_TEXT` is centred (no change) | M |
| `themecards.c` | `mock` 35-68, `card` 73-92, `themecards_draw` 95-114 | `rtl_x_in(…, x, x + w)` for every mock rect (header tabs, clock and battery spots, rows, hint dots); `rtl_x` for the card order; `rtl_icon(ICON_CHECK, …, 0)` + `rtl_text_start` for the label | the mock's battery spot moves left but is not flipped | S |
| `stars.c` (used by `listview.c:895`, `ginfo.c`) | `stars_draw` | `rtl_x` for each star; the partial star clips from the right | callers pass LTR x | S |
| `toast.c` | `layout` 60-81, `draw_box` 96-104 | none: centred box, `gfx_text_center` per line | verify only: two-line toasts stay centred, and the cut `...` goes to the left of Arabic (engine) | S (verify) |
| `hints.c` | done (`M()` macro, 146-188) | (none) | `options.c` and `ingame.c` draw hand-made hint groups that bypass it (below) | — |
| `ripple.c`, `layer.c`, `lift.c` | boxes come from callers | (none) | callers with asymmetric boxes must pass mirrored boxes: `kbd.c:283` (keyboard unmirrored → no change); `nav.c:625`/`viewcards.c` (full width); `apps.c:699`, `options.c:751/795`, `reset.c:144` (symmetric 100..540) | — |
| `usage.c` (new: Storage's and Memory's bar, shelf, legend, front, list rows) | `usage_swatch` 438, `legend_draw` 660-692, `legend_layout` 694-720, `scene_setup` 726-760 (`shelf_setup(…, 0, SCENE_Y, 320 …)`), `bar_shape`/`bar_build`/`add_cap` 295-603, `usage_crumb_info` 836, `usage_figure` 847-888, `usage_front_left` 895-945, `usage_key` 1340-1360, `usage_list_track` 1439, `usage_list_row` 1446-1477 | `rtl_text_end(633 …)` for the figure and unit, `rtl_text_start` for the front-left lines, `rtl_x` for swatches, legend chips and the usage mini-bars (fill from the right), `rtl_key` in `usage_key`; the 3D bar: negate the segments' x when building (`bar_build`) so the categories run from the right | the legend is painted onto the shelf's front canvas (frontal, yaw 0): mirror its layout within the canvas, never the canvas pixels; the bar's light (`bar_light`) stays where it is (it is a lit object); the grow-in animation's direction follows the segment order | L |

### 2.2 Chrome and navigation

| file | what places things in x | helper | special cases | size |
|---|---|---|---|---|
| `ui.c` | `draw_battery` 180-203, `draw_header` 207-240, `draw_ui` 359-385 (the `%d/%d` counter at 385, and the same one for the system on Home) | header: `rtl_x` for the badges, `rtl_text_start` for each tab, `rtl_text_end(590 …)` for the status text, `rtl_x` for the battery body and nub; counters (the Game page's and Home's): `rtl_text_start(10 …)` (it moves to the right, out of the RTL hint line's way) | the badges keep their letters by physical side (1.4): the left badge says "L"; the R-distance rule (`x += 262 - en`) is computed in LTR and then mirrored; the battery's inner fill (anchored away from the nub) is the glyph and is not flipped; `draw_letter_badge` 266-272 and the system name/count (359-366) are centred (no change); `draw_repair` 283-298: panel 90..550 and paragraphs 110..530 are symmetric, so the engine right-aligns them (verify only) | M |
| `nav.c` | `draw_breadcrumb` 202-226, `switch_tab` 366-425, `nav_push`/`nav_pop` 454-498 (`start_move(1, ±1)`), `nav_slide_frame` 510-537, `nav_key` 643-669 | crumb: `rtl_text_start`, `rtl_icon(ICON_CHEVRON, …, 1)`; keys: the logical tab step for a shoulder = `rtl_dir(k == K_R1)`; slides: negate `tr.dir` and the two `slide_layers` offsets when `rtl_on()` | `switch_tab` steps over hidden tabs in the *logical* direction (374-379), so keep `dir` logical there and convert to a screen direction only for `start_move`; the Settings→Games wrap (`to >= TAB_COUNT`) now happens on L1 in RTL; `crumb_width` (183-196) needs no change | M |
| `slide.c` | `slide_full` 75-98, `slide_layers` 122-140 | (none): `nav.c` passes screen directions | | — |
| `frame.c` / `frametime.c` | `frame.c` 617-621 (the frame-time corner's clip and fill at `FRAMETIME_X0..640`); `frametime_draw` 85-92 (`gfx_text_right(634, 36 …)`) | `rtl_text_end(634 …)`, `rtl_x(FRAMETIME_X0, 640 - FRAMETIME_X0)` for the clip and fill | a developer option; it follows the status bar to the left | S |
| `main.c` | `handle_key` 424-431 (Home: L/R ±1, L2/R2 ±5), 450-471 (Game: L/R, L2/R2 letter jump) | `rtl_key(k)`; for L2/R2 on the carousels, swap them like L1/R1 | `main.c:706-708` "Loading games..." is centred (no change) | S |

### 2.3 Home and Games (carousels, list views, shelf)

| file | what places things in x | helper | special cases | size |
|---|---|---|---|---|
| `scenes.c` | `home_slot` 201-214 (`x = (320 + 340·o)/2`), `game_slot` 216-229 (`261·o`), the launch fly-out `it->x += (o > 0 ? OUT_X : -OUT_X)` ~788 and ~869 | negate `o` in the slot functions when `rtl_on()` (a lo-px point: `rtl_px` on the 320-wide frame, i.e. `x = (320 − 340·o)/2`); the fly-out sign follows | cameras (117, 142: yaw 35 and 18), models, tilt and bob are unchanged: the scene is not flipped, only the slots | M |
| `views.c` | `views_place` launch 234-273: `rows_dx = -LAUNCH_ROWS·k` (rows leave left), `ledge_dx = +LAUNCH_LEDGE·k` | negate both in RTL | the rows leave to the right, the ledge to the left | S |
| `listview.c` | `COL_X` 42 and `shelf_setup(…, COL_X, SCENE_Y, 320 - COL_X …)` 177-191; `row_x0`/`row_x1` 569-576; `rows_draw` 581-617 (clip to `TRACK_X + 6` 597, `lk_var_track` 611, the counter at 617); `front_box` 627-632 (`info_x`); `front_name` 652-666; `sys_row` 680-693; `sys_draw` 707-728; `sys_key` 742-745; `game_row` 822-856; `games_info` 873-915; `games_key` 940-944 | column swap (D2): the shelf column at `rtl` lo-x `0`, width `320 - COL_X`, and the rows in `rtl_x(LIST_X0 …)`; text through `rtl_text_start_in`/`rtl_text_end`; the clip mirrored; `rtl_key` for paging | the counter at 617 moves right like `ui.c`'s; the shelf's front text (`info_x`, `face_x0`) comes from `shelf.c` and must follow the mirrored end; `lk_var_back`/`lk_var_track` mirror themselves (pass LTR) | L |
| `shelf.c` | `end_left` 175-188, `end_setup` 195-253 (the ledge's visible end at the left, `sh->ex = cx - wid`, slant, `face_x0/face_x1`), `legend_alloc` 1047-1067 (`leg_x0`), `shelf_draw_lo_at` 1502 | a mirrored end: `ex = cx + wid`, slant sign reversed, `face_x0`/`face_x1` swapped (the front box left of the end) | the camera is frontal (`r3d_fit(&sh->cam, 0, pitch …)` 291), so mirroring the end is a geometry change, not a picture flip; models on the shelf are not flipped; also used by `usage.c` (no end there, legend only) | M |
| `viewcards.c` | `m_box` 78-89 (the one transform of every mock primitive), `ledge` 188-215, `rows` 220, the `viewcards_mock_*` functions 244-322, `view_cards` ~475-509 (label + check), `swatches` ~758-768, `clip_in` 433, `row_act` ~934 (`k == K_LEFT ? -1 : 1`), `viewcards_page_key` ~908-948 | mirror inside the mock frame once in `m_box` (`rtl_x_in`); `rtl_text_start` + `rtl_icon(ICON_CHECK, …, 0)` for labels; `rtl_x` for card and swatch order; `rtl_key` in `row_act` | the mocks must match the mirrored Home: list right, ledge with its end on the right (D2); `mock_handheld`/`blit` (device picture) are not flipped, only placed | M |
| `emptyhome.c` | `draw_bar`, `draw_toolbar`, `draw_pane`, `draw_details`, `draw_window` 471-602, `draw_drag` 611-640, `draw_pointer` 432-455; `draw_busy` 644-650 and `draw_subtitle` 661-682 are centred | if mirrored: `rtl_x` everywhere plus the pointer path `way()` 144 through `rtl_points` | D3: recommended **not** mirrored (an illustration of a PC); the title and subtitle are centred and need nothing | S (D3 no) / L (D3 yes) |

### 2.4 Games-side panels, search, Apps

| file | what places things in x | helper | special cases | size |
|---|---|---|---|---|
| `options.c` | `draw_options` 219-287, `draw_delete` 295-331 (text at 110, rows 100..540), `col_hint` 645-656 (hand-made hint group), `draw_color_page` 663-678 (swatch at 190, name centred at 335), `panel_key` 709-711 (colour L/R), 785-789 (`emu_cycle`) | `rtl_text_start(110 …)`; replace `col_hint` with `draw_hints()` (or mirror it like `hints.c`); `rtl_x(190, 20)` and `rtl_px(200)`/`rtl_px(335)` for the swatch line; `rtl_key` for both L/R uses | the panels are symmetric; the cartridge behind the colour page is a 3D model (not flipped) | M |
| `ginfo.c` | `ginfo_draw_line` 63-90 (stars + rating/year/genre line under the name), `ginfo_draw` 336-384 (title 345, lines 357, key/value rows 362-368, track 382) | `rtl_text_start(TEXT_X …)`, `rtl_text_end(TEXT_X + TEXT_W …)`, `rtl_x(628, 4)`; the composite stars+text line mirrored as a group | the description lines come from `wrap()` 151: they are paragraph text, so align them by their direction (`gfx_text_is_rtl`) inside the mirrored box | M |
| `search.c` | `draw_search` 513-607: title 541, field 547-565 (text, caret, clip, the horizontal scroll `off`), placeholder 565, result rows 587-600, count 605 | title `rtl_text_start(40 …)`, count `rtl_text_end(600 …)`; rows `rtl_text_start(52 …)`/`rtl_text_end(588 …)`; field: see special cases | the field (40..600) is symmetric; the typed text is Latin, so it stays left-aligned with the caret after it (paragraph direction, like Android's `EditText` with `textDirection=firstStrong`); the Arabic placeholder "Type a name" aligns right; the keyboard below is unmirrored (D4) | M |
| `apps.c` | `drawer_mark` 379-387, `draw_sort` 389-396 (right-aligned at 620), `draw_tile` 399-435, `apps_draw` 452-482 (title at 52, grid `GRID_X + COL_W/2 + (i % COLS)·COL_W` 473), `draw_panel` 565-613, `apps_key` 742-770 | `rtl_px` on each tile's `cx`, i.e. the column index mirrored; `rtl_text_end` for the sort label and `rtl_x` for its bars; `rtl_text_start(52 …)` for the title; panel text `rtl_text_start(110 …)`; `rtl_key` in `apps_key` | `focus_fix`/`follow` (487-500) are row-based (no change); the tile lift and ripple are centred on the tile | M |
| `about.c` | `rename_draw` 252-267 (label at 40, field, caret) | as `search.c`'s field | the device name stays as typed | S |
| `egg.c` | the game-over panel in `game_draw` 758-773 | `rtl_text_start(110 …)` | everything else is game art (1.3): `stack_draw`, `player_draw`, `bolt_draw`, the HUD battery 741-748, `bubble` 401-443 (tied to the scene; its paragraph right-aligns itself); `title_draw` rules are a symmetric box (140..500) | S |
| `kbd.c` | `key_box` 146, `draw_one` 335, `kbd_draw` 394; keys 177-179, 266 | (none) | D4: not mirrored; leave its K_LEFT/K_RIGHT alone and mark the file `/* rtl: same */` for the lint | — |

### 2.5 Settings pages and pickers

| file | what places things in x | helper | special cases | size |
|---|---|---|---|---|
| `setpages.c`, `syspage.c`, `dispage.c`, `sndpage.c`, `devopts.c`, `radio.c`, `widgetdemo.c`, `custpage.c` (lists) | rows only (`wl_*`) | inherits | Languages (`syspage.c` 38-72): each language name in its own script at the UI's start | S (verify) |
| `custpage.c` | `reset_draw` 393-422 (panel, title at `TEXT_X`, rows) | `rtl_text_start(TEXT_X …)` | paragraphs: symmetric box | S |
| `reset.c` | `wrap` 82-95 (hanging indent `x + indent`), `reset_draw` 102-130 | `rtl_text_start_in(x + indent, …)` within the panel; titles and rows `rtl_text_start` | the bullet indent is on the start side | S |
| `secpage.c` | `wl_para` 193-206 (wl rows), `rm_draw` 293-338 (dialog), `draw_switch` 678-682, `sg_draw` 693-734 (rows at `SG_X0 + inset`, switch at the end, `lk_track_g(SR, …, SG_X1 + 4)` 731, info line 734), `sg_key` 737-795 | `rtl_text_start`, `rtl_x`/`rtl_px` for the switch (on = knob left), `rtl_key` for the toggle keys | `lk_row_back_g`/`lk_track_g` mirror themselves; the PIN pages are `pinpick.c` | M |
| `pinpick.c` | `pp_draw` 412-421 (title at 10), `draw_wheel` 193-224, `draw_length_cards` 226-249, `pp_key` 358-410, `wheel_move` 98-117, `pinpick_lock_draw` 625-668 | title `rtl_text_start(10 …)`; the length cards: `rtl_x` + `rtl_key` for picking a card | the digit wheel stays LTR (1.3) and `wheel_move` keeps raw keys; the lock screen is centred (no change) | S |
| `clockpick.c` | `pick_draw` 100-157 (title 117, "Step 1 of 2" 121, fields from `x = 320 - total/2`), `pick_key` 208-230 | `rtl_text_start(10 …)`, `rtl_text_end(630 …)`; **date** fields: mirrored order (`rtl_x(x, bw[f])`) + `rtl_key`; **time** fields: unchanged | the two-step flow (date, then time) has different field orders on purpose (the time is a clock) | S |
| `legal.c` | `draw_text` 381-417 (lines at `TEXT_X`/`BULLET_X`, track at 635) | `rtl_x(635, 3)` for the track | the licence text is English: it stays left-aligned (1.3); a translated Attribution heading, if any, aligns by its own direction | S |
| `batpage.c` | `text_cap` 138-148 (left/centre/right modes), `draw_number` 531-546 (`NUM_X`), `blit_battery` 499-513 (`PIC_X0`), `draw_top` 588-621 (crumb info 599, the status dot 621), `draw_tabs` 629-659 (**already mirrored**), `px_of_age` 665 + `draw_graph` 683-781 (grid, bands, stroke, end dot), `draw_apps` 894-943 (rows, usage bars at 440..620, track 941), `draw_app_panel` 947-971 (label/value pairs), `bat_key` 1182-1186 | `text_cap` gets an RTL-aware alignment, so every caller is fixed at once; `rtl_text_end(630 …)`; the 3D battery picture's place `rtl_x(PIC_X0, PIC_W)` (pixels not flipped); graph: mirror `px_of_age` and the `gfx_stroke` points (`rtl_points`); bars fill from the right; `rtl_key` | the battery model is rendered, not mirrored; the dirty rows (`batpage_float_take`) are rows only (no change) | L |
| `storage.c` (after the split: the sub-pages) | `panel_row` ~490-502, `draw_file_panel` ~606-624, `draw_clean` ~664-670, `draw_game_panel` ~689-720, `draw_cgame_panel` ~741-763, `draw_confirm` ~922-931, `draw_busy` (centred), `draw_game_column` and `draw_photo_column` (3D game model or photo column at `GAME_X`, text at `tx`/`tr`), `info_draw` (text at 20, paragraphs 600 wide), the `list_row(10, 620 …)`/`list_track(625)` callers (now `usage_list_*`) | panels: `rtl_text_start(PANEL_X + 20 …)`, `rtl_text_end(PANEL_X + PANEL_W - 20 …)`; columns: swap like the list view (the model or photo on the left, the text on the right), the photo is not flipped | list rows and tracks inherit from `usage.c`; the category picker's keys inherit from `usage_key` | L |
| `mempage.c` | now drawn by `usage.c` (main page and Processes) | none of its own (B4) | done: mirrored through `usage.c`, checked by the walk `b4` | — |

### 2.6 In-game menu, x7ui library, boot and lock

| file | what places things in x | helper | special cases | size |
|---|---|---|---|---|
| `ingame.c` | `draw_background` 547-595 (`x < PANEL_W` tints the panel side, 588), `draw_wrapped` 619-648, `draw_row` 651-662, `draw_title` 664-675, `draw_top` 731-746 (`">"` at the end 742), `draw_slots` 777-829, `draw_overwrite` 831-846, `draw_no_cheats` 856-884, `draw_cheats` 886-912, `draw_controls` 914-970, `draw_hint` 972-980 (hand-made hints from the right), `draw_menu` 982-1008 | `x >= 640 - PANEL_W` in RTL; `rtl_x(0, PANEL_W)` for rows; `rtl_text_start(20 …)`, `rtl_text_end(PANEL_W - 15 …)`; `">"` → `rtl_arrow(1)` drawn with `rtl_text_end`; `draw_hint` mirrored like `hints.c` (or replaced by it) | the game picture is not flipped; save dates (`%d %b`) stay as they are (open item in I18N.md); the volume pill over the menu (`overlay_menu_draw`) does not move (D6) | M |
| `x7ui_core.c` | `page_bg` 409-418 (title at PAD), `line_draw` 509-518, `row_draw` 708-740 (as `wlist.c`'s row), `scrollbar` 745-760, `rows_draw` 763-779, `panel_draw` 815-838, `input_draw` 1025-1068, `slider_draw` 1129-1147 (wl, inherits), `x7ui_progress` 1191-1231 (fill and sweep), `pick_draw` 1486-1499 (crumb line), `text_draw` 1764-1789, `img_draw`/`wait_draw`/`x7ui_toast` (centred) | as `wlist.c`; progress `rtl_x` (fill from the right, sweep reversed); text view lines by paragraph direction | **public API**: add `int x7ui_rtl(void)` (and document `mirror.h`-style use) in `x7ui.h` + docs/MAKING-APPS.md, because apps that draw with `x7ui_text(x, …)` place their own text; x7ui's own dialogs mirror themselves | M |
| boot and lock | `main.c:706-708` (Loading, centred), `ui.c` `draw_repair` (symmetric), `pinpick_lock_draw` (centred), `frame.c:463-466` (centred) | (none) | the boot partition's copy (`/boot/x7game/language`) makes these Arabic before X7DATA is read; verify in the harness with `printf 'ar\n' > boot/x7game/language` | S (verify) |
| `overlay.c` | `draw_pill` 196-218 (`OV_X = 640 - 16 - OV_W`) | (none) | D6 | — |

---

## 3. Batches

Disjoint files in each batch; shared components first.  B0 must land
first; B1 and B2 next (they can run together); B3-B7 after that.

| batch | files | size | depends on |
|---|---|---|---|
| **B0 Harness and lint** | `gfx.c` (headless draw log), `i18n.c` (headless `X7FE_FORCE_RTL`), `fb.c` (write the log beside the `.ppm`), new `tests/frontend/rtl.sh` + `tests/frontend/rtlcheck.py`, new `tools/i18n/rtl-lint.py`, `tests/run.sh` hook; `mirror.h`/`mirror.c` only if a helper proves missing | M | (none) |
| **B1 Shared widgets** | `listkit.c`, `wlist.c`, `themecards.c`, `stars.c`, `toast.c` (verify) | M | B0 |
| **B2 Chrome and navigation** | `ui.c`, `nav.c`, `frame.c`, `frametime.c` (`slide.c` unchanged) | M | B0 |
| **B3 Home** | `scenes.c`, `views.c`, `main.c`, `listview.c`, `shelf.c`, `viewcards.c`, `emptyhome.c` (per D3) | L | B1 (`stars`, `listkit`), B2 (header in the snapshots), D2 |
| **B4 Usage pages** | `usage.c`, `storage.c`, `mempage.c` (verify), `batpage.c` | L | B1, B3 (`shelf.c`); after the `storage.c` → `usage.c` split lands |
| **B5 Games-side pages and Apps** | `options.c`, `ginfo.c`, `search.c`, `apps.c`, `about.c`, `egg.c` (`kbd.c` stays as is) | M | B1, B2 |
| **B6 Settings pages and pickers** | `custpage.c`, `reset.c`, `secpage.c`, `pinpick.c`, `clockpick.c`, `legal.c` (+ verify `setpages.c`, `syspage.c`, `dispage.c`, `sndpage.c`, `devopts.c`, `radio.c`, `widgetdemo.c`) | M | B1, B2 |
| **B7 In-game menu and x7ui** | `ingame.c`, `x7ui_core.c`, `x7ui.h`, `docs/MAKING-APPS.md` | M | B1 (x7ui's slider is `wl_*`; it links `wlist.c`, `listkit` is not in the library) |

Each batch ends with: `rtl-lint.py` clean for its files (each marked
`/* rtl: mirrored */`), its pages passing `rtl.sh`, the existing suites
unchanged in English (pixel-identical LTR snapshots: every helper is the
identity there), and the Arabic snapshots looked at.

Then **B8: turning it on** (section 5), only after B0-B7 and the native
review.

---

## 4. Testing

### 4.1 Pseudo-RTL: English laid out right to left

This is Android's "Force RTL layout direction" developer option (and the
`ar-XB` pseudolocale).  In the `X7_HEADLESS` build, `X7FE_FORCE_RTL=1`
makes `i18n_rtl()` return 1 (and calls `gfx_text_set_rtl(1)`) while the
strings stay English.  Every string is then identical in both runs, so a
mirrored page must be **the horizontal mirror image of the English one**,
apart from text, which still reads left to right inside its mirrored box.

### 4.2 The draw log

In the headless build, `X7FE_DRAWLOG=1` makes `gfx.c` record every text
draw (`gfx_text`, `_right`, `_center`, `_para` per line: the final box x, top,
width (`gfx_text_drawn_width()`), size, string) and every icon draw (id,
box, flipped or not).  The `s<name>` script token (`fb_snapshot`) writes
them to `$X7FE_OUT/<name>.draw` beside `<name>.ppm`.  This costs nothing
outside test builds.

### 4.3 `tests/frontend/rtl.sh` and `rtlcheck.py`

The script runs the existing tours (`TOUR_GAMES`, `TOUR_SET` and the
`lgmore` line from `scenarios2.sh:39-40, 641`, plus a line per page each
batch adds) twice: in English, and with `X7FE_FORCE_RTL=1` using the
**mirrored script** (tokens `L`↔`R`, `L1`↔`R1`, and `L2`↔`R2` on carousel
segments, per 1.4).  For each snapshot pair it checks:

1. **Behaviour.**  The trace lines (`x7fe: hints …`, `pick date …`,
   `ripple at x,y wxh`, page pushes, focus ids) are the same in both runs,
   except that each `ripple at` x must be `640 − x − w`.  This proves the
   D-pad and shoulder mapping: the mirrored keys reach the same states.
2. **Geometry.**  Every text and icon record in the English `.draw` has a
   partner in the RTL one (same string or id, same top and size, in order)
   with `x' = 640 − x − w` (±1).  Flipped icons must carry the flipped flag.
   Paragraph lines (`_para`) are checked by their *box*, since English
   paragraphs stay left-aligned in a mirrored box.  Exempt are the records
   inside a page's declared stay-LTR rectangles (below).
3. **Pixels.**  Flip the English `.ppm` horizontally and compare it with
   the RTL one, after masking: every text box and unflipped-icon box from
   both logs (mirrored as needed), and the page's stay-LTR rectangles (3D
   scene rows, from the same row ranges `frame.c` and the pages already
   report for repaints, plus the status battery glyph, the volume pill, the
   time picker fields, the PIN wheel, the keyboard, the Easter egg's game
   area, emptyhome's window if D3 stays "no").  What remains must match:
   at most ~0.1 % of the pixels may differ by more than a small channel
   delta (anti-aliasing of triangles and strokes at mirrored float
   coordinates).  Symmetric regions (panels, bands, dividers, toasts,
   rings, switches, tracks) are then proven pixel for pixel.

The stay-LTR rectangles live in one table in `rtlcheck.py`, one entry per
snapshot name, with a comment saying why, so an exemption is visible in
review.

### 4.4 Real Arabic

`tests/arabic/run-tests.sh` already snapshots Settings, System, Languages
and Home in Arabic in both themes (with the `X7_ARABIC` build).  Extend it
to the whole tour: run `scenarios2.sh`'s LG tour (`lgtour-$lang`,
`lgmore-$lang`, 631-642) with `ar` as well, and extend `pgcheck2.py`'s LG
checks (1256-1370):

* no character drawn as `?` (`missing=0`);
* nothing runs off **either** edge (today 1332 checks the left only);
* the hint line and the RTL counter (Game page) do not overlap;
* the boot screens in Arabic (`LG-boot-ar` with the copy set to `ar`).

These pictures also go to the native reviewer.

### 4.5 Lint: `tools/i18n/rtl-lint.py`

This is feasible because the drawing code is regular.  A file opts in with
`/* rtl: mirrored */` near its top (`mempage.c`, `hints.c`, then each batch's
files).  In such a file, the script joins each call to `gfx_text`,
`gfx_text_right`, `gfx_text_center`, `gfx_text_para`, `gfx_fill`,
`gfx_round_rect`, `gfx_circle`, `gfx_ring`, `gfx_mask`, `gfx_set_clip`,
`icon_draw` and `icon_draw_flipped` over its lines (balanced parentheses).
Each call's x argument must be one of:

* a call to `rtl_*` (or `hints.c`'s `M(`);
* a local variable assigned from an `rtl_*` call in the same function;
* centred: `320`, `SCREEN_W / 2`, `rtl_px(…)`;
* full width: x `0` with w `640`/`SCREEN_W`, or a pair listed as symmetric
  (`PANEL_X`/`PANEL_W` and the like);
* or the line carries `/* rtl: same — <reason> */`.

The lint also flags:

* `gfx_triangle`/`gfx_stroke` whose point array is not passed through
  `rtl_points` in the function;
* `K_LEFT`/`K_RIGHT` in a function that has no `rtl_key` (unless marked
  `/* rtl: screen */`, as in `kbd.c` and the PIN wheel);
* `rtl_` inside the arguments of a self-mirroring component (`lk_*`,
  `wl_*`, `usage_list_*`, `draw_hints`, `themecards_draw`), which would
  mirror twice.

It runs in `tests/arabic/run-tests.sh` and `tests/run.sh`.

### 4.6 The harness as built (B0)

What exists, and how a batch uses it.

* **Forced RTL** (`i18n.c`, test build only): `X7FE_FORCE_RTL=1` makes
  `i18n_rtl()` return 1 and sets the text engine's base direction, so every
  `mirror.h` helper and `hints.c` mirror whatever the language is.  Console
  builds compile it out.
* **The draw log** (`gfx.c`, `icons.c`, `fb.c`, test build only):
  `X7FE_DRAWLOG=1` records each text line (`T`; a `gfx_text_para` line is
  `P` with its paragraph's box), icon (`I`, flipped `F`), rect (`R`),
  circle or ring (`C`) and triangle or stroke (`V`, its bounds) drawn in
  the last whole frame, with its box, clip and tag (the text, `icon<id>`,
  the colour).  Run it with `X7FE_FULLDIRTY=1` so that every frame is
  whole; `s<name>` writes `<name>.draw` beside `<name>.ppm`.
* **The walks** (`tests/frontend/rtlwalks.sh`): `home` (carousel, its
  options, Search, a Game page and its options), `tabs` (Apps, Settings),
  `lists` (both list views), `settings` (the root and every Settings page,
  found by name in `setpages.c`, so the walk follows its order).  In the
  mirrored script `L`/`R` and `L1`/`R1` swap; write a sideways shoulder
  jump `~L2`/`~R2` (a carousel) to swap it too.
* **`tests/frontend/rtl.sh`** runs every walk twice (left to right, and
  forced RTL with the keys swapped, snapshots `RTLL-<walk>-<name>` and
  `RTLR-…`) and **`rtlcheck.py`** checks each pair as 4.3 says:
  behaviour (the trace lines up to the snapshot), geometry (each record's
  partner at `640 − x − w`, ±1; the chevron flipped, other icons not),
  pixels (flipped against the mirrored picture with text, unflipped icons
  and the stay-LTR regions masked: at most 0.1 % differ by more than 48 per
  channel).  It first proves itself on Settings: a page mirrored by hand
  must pass and the page unmirrored must not.  About 10 s for all of it.
  Run alone: `bash tests/frontend/rtl.sh`; in `pages.sh` it is sourced
  after `g3core.sh` (`if [ -f "$PGDIR/rtl.sh" ]; then . "$PGDIR/rtl.sh"; fi`).
* **`tools/i18n/rtl-lint.py`** (4.5) with `--selftest`; it runs in
  `tests/run.sh`'s i18n suite and in `tests/arabic`.  Besides
  `/* rtl: same — why */` and `/* rtl: screen */`, a helper that draws at
  a place its caller has already mirrored (hints.c's glyphs at `M(x)`)
  carries `/* rtl: placed */` in its body.
* **The Arabic tour** (`tests/arabic/run-tests.sh` + `artour.py`): the same
  walks with `language=ar` (the left-to-right keys until `nav.c` follows
  the direction, then the mirrored ones): no `?` glyph, no text off either
  edge, no overlap on the hint row; and the boot screen from the boot copy
  alone (`AR-boot`).  What it finds that a later batch fixes is listed in
  `artour.py`'s `KNOWN` with that batch (reported, not failed; the line
  goes once it passes).  At B0: the `1/3` counter over the Arabic hints on
  the Game page (B2, `ui.c`) and in both list views (B3).

**Flipping a page to "mirrored"** (each batch, for each page it lands):

1. Mark the file `/* rtl: mirrored */` near its top and make
   `rtl-lint.py --src …` clean for it.
2. Make sure a walk reaches the page with a snapshot (add one to
   `rtlwalks.sh` if none does: a name, its settings lines, its script).
3. If the page has parts that stay left to right (1.3), add them to
   `ALLOW` in `rtlcheck.py`, keyed `<walk>-<snapshot>`, with the reason.
4. Run `bash tests/frontend/rtl.sh`: the page's line says `… - passes: can
   be marked mirrored`.  Add `'<walk>-<snapshot>': 'mirrored'` to `EXPECT`
   in `rtlcheck.py`.  From then on any regression fails the suite.
5. The English suites stay pixel-identical (every helper is the identity
   there); look at the Arabic snapshots of the tour.

**B1 (shared widgets), 2026-12-10.**  `listkit.c`, `wlist.c`,
`themecards.c`, `stars.c` and `hints.c` (`draw_hints`, and
`draw_panel_chrome`, which now mirrors its box: every panel today is
symmetric) mirror themselves and are marked `/* rtl: mirrored */`;
`toast.c` needed nothing (a centred box and centred lines).  In
`wl_key()` one `rtl_key()` makes Left/Right screen directions for every
widget: right to left, Right moves a slider's knob right, toward the min
(the value goes down), turns a switch off (off is the right end), picks
the right-hand theme card (Light), and steps a choice row to the option
behind its right-hand arrow.  The `‹ value ›` arrows are triangles laid
out in the design and mirrored as points (`rtl_points`): the design's
right arrow becomes the left one, pointing left, and the other way round,
so the right-hand arrow always means "Right goes there" - the next option
left to right, the previous one right to left (Android's mirrored
pickers).  Nothing is swapped by hand.  The walk `widgets` presses
Left/Right on the brightness bar, Auto-dim, the UI sounds slider, Move's
choice and a Hide Games switch: the mirrored run reaches the same values
at the mirrored places.  With B1 and B2 (G3's, in progress) together, 19
of 25 snapshots pass and can be marked mirrored once B2 lands: `home-home`,
`home-home-opt`, `home-game`, `home-game-opt`, `tabs-apps`,
`tabs-settings`, `settings-root`, `settings-set-about`,
`-customization`, `-display`, `-security`, `-sound`, `-system`, and every
`widgets-*`.  Still not: `home-search` (B5), `lists-*` (B3: the rows'
text, the counter), `settings-set-battery`, `-memory`, `-storage` (B4).

**B4 (usage pages), 2026-12-10.**  `usage.c`, `storage.c`, `mempage.c`
and `batpage.c` are marked `/* rtl: mirrored */`.  `usage.c` mirrors
itself (2.1), so Storage's and Memory's main pages need nothing of their
own: the 3D bar's geometry is mirrored about the model's middle (which
`shelf.c` puts at the screen's middle), each triangle turned round to keep
facing out, before the light pass, so the categories run from the right
and the grow-in goes leftwards from the right end with the same plan and
stagger; the light and the model are not flipped.  The legend is laid out
mirrored inside its canvas (`rtl_*_in`), the first label at the right;
the figure group is mirrored as a whole ("GB used 37.8" in forced
English, the number first in Arabic); `usage_list_row` mirrors its text
and fills its size bar from the right; `usage_key` takes the screen's
Left/Right.  Memory moved onto `usage.c` (no `rtl_*` of its own left).
Storage › Games and Photos swap their columns (D2) with
`shelf_look_end_side(…, rtl_on())`; their front text is placed in the
mirrored ledge's box as `listview.c` does.  Battery: `text_cap()` mirrors
itself (so `draw_tabs()` now passes the design's centre); the battery's
picture is placed at the right, not flipped; the graph mirrors its boxes
and `rtl_points` its line (D5: now at the left, the percent axis at the
right); the apps' bars fill from the right; `bat_key` uses `rtl_key`.
The walk `b4` (`rtlwalks.sh`, `rtl_prep_b4`: x7-hwmon's battery files, a
card with every category, memory.sh's `/proc`) covers 23 snapshots, all
expected mirrored, with `settings-set-battery`, `-memory`, `-storage`.
`ALLOW` keeps the 3D battery's box, the usage shelf from `SCENE_Y` to the
front's edge (lit and lettered as it is) and the Games/Photos column;
`b4-bat-apps-row` also exempts the hint line's ▲▼ pill, which `hints.c`
moves but keeps in order (1.3), so its two triangles are not each
other's mirror (the first walk to show that hint).
`tests/storscan/grow.sh` checks the forced-RTL growth: the same plan, the
coloured stretches starting at the bar's right end mid-way, and at rest at
the mirrored place to the pixel.  Left to right Storage's 41 reference
snapshots stay byte-identical.

**B6 (Settings pages and pickers), 2026-12-10.**  `custpage.c`, `reset.c`,
`secpage.c`, `pinpick.c`, `clockpick.c` and `legal.c` are marked
`/* rtl: mirrored */`.  The dialogs (Customization's and Security's
confirmations, Reset all settings) keep their symmetric panels and bands;
their titles and rows start at the start side, the paragraph box is
mirrored (`rtl_x(TEXT_X, TEXT_W)`), and Reset's bullets hang their
following lines on the start side.  Security's games page puts the names
at the start and its own switch at the end (on = the knob at the left, as
`wlist.c`'s).  Pickers, as Android's: the **date** picker mirrors its
fields (Year at the right, read first) and its Left/Right
(`rtl_key`); the **time** picker keeps hour : minute [AM/PM] left to
right, as a clock reads and as Android's TimePicker keeps it in an RTL
locale, so its fields stay put and Left/Right stay the screen's (which
they are on an unmirrored row).  The **PIN wheel** stays left to right
(1.3: a number), its keys raw (`/* rtl: screen */`); the PIN's **length
cards** (4, 5, 6) are a choice, so their order mirrors (4 at the right)
with `rtl_key`.  The licence texts stay left-aligned (English), only their
track moves.  The list-only pages (`setpages.c`, `syspage.c`, `dispage.c`,
`sndpage.c`, `devopts.c`, `radio.c`, `widgetdemo.c`) draw only through
`wl_*` and inherit B1.  The walk `b6` (`rtl_walks_b6`) covers 28
snapshots, all expected mirrored: Customization's pages (their previews
are `viewcards.c`'s, B3, including the Colors handheld carousel's D1
Right), the reset dialogs, the PIN cards and wheel, Security's review,
removal dialog and games, Languages, both pickers, Developer options and
both licence texts.  A key on a part that stays left to right is written
`^L`/`^R` in a walk: the same press in both runs.  `ALLOW` keeps the PIN
wheel, the time fields, the licence text and the R36S pictures; LTR
snapshots of the walk are byte-identical to HEAD's.

The baseline (B0, 2026-12-10): 19 snapshots, all "not yet".  The hint line
is already mirrored everywhere (`hints.c`); everything else is left to
right, and the walks that use L1/R1 (Apps, Settings and its pages)
diverge until `nav.c` mirrors the tabs (B2).

---

## 5. Turning it on

**Done (2026-12-11).**  As built, against the table below:

* The flag is gone everywhere (`gen.py`, `i18n.c`, the Makefile,
  `x7-frontend.mk`, the tests); CI never referred to it.  Arabic is the
  tenth language on the Languages page, in its own name.
* **Memory:** six slots on every entry measured +59 KB of pointers alone
  (MIPS `-Os`: `.data.rel.ro` of `i18n.o` 78,936 → 155,808 B with Arabic's
  own entries), over the ~50 KB bar.  So the plural forms went out of
  line, as offered below: `struct i18n_entry` is `{ key, value }`, and a
  second table per language holds the 18 plural keys with six slots
  (`struct i18n_plural`).  Against the shipped build without Arabic,
  text + data: `x7-frontend` 1,537,266 → 1,537,740 B (+474), `x7ui`
  945,152 → 943,000 B (−2,152), `libx7ui.a` 921,232 → 919,416 B.
* `x7-sandbox`'s language list and `x7-launch`'s (the look a boxed app
  gets) have `ar`.  The app docs (`MAKING-APPS.md`, `APP-PLATFORM.md`)
  still list the nine languages without it: left for their owner.
* Defaults: a first start stays English; the clock and the decimal
  separator are unchanged for every other language.  Arabic keeps the
  existing rule until the native review: 24-hour (every language but
  English) and a decimal point (CLDR `ar`/`latn`, not in
  `decimal_comma()`'s list).
* Tests: the Arabic suite builds the normal frontend once and adds
  "Arabic picked on the Languages page of an English UI"; the LG tour
  (`scenarios2.sh`, `pgcheck2.py`) and Empty Home take `ar` too (the tour
  with mirrored keys), `battery.sh` uses the normal build, x7ui's language
  loop and the sandbox's look checks have `ar`.

What changes when the flag goes (batch B8, small), as planned:

| where | change |
|---|---|
| `tools/i18n/gen.py:60` | `GATED = {}`: Arabic's table and list entry lose their `#ifdef X7_ARABIC` (today two, `i18n_data.h` 4583 and 5188) |
| `br2-external/package/x7-frontend/src/i18n.c:25-32` | `I18N_FORMS` 6 always; drop the comment "until the pages are mirrored" |
| `src/Makefile:63-67, 142-144` | drop `X7_ARABIC` (both `CFLAGS` and `HOSTFLAGS`) |
| `x7-frontend.mk:21-23, 31` | drop `X7_FRONTEND_ARABIC` and `X7_ARABIC=…` from the make options |
| `x7-sandbox/src/x7-sandbox.c:172-174` | add `"ar"` to `langs[]`, or an app started in Arabic gets no `X7_LANG=ar` (it falls back); extend `tests/sandbox/run-tests.sh` 480-514 with `ar` |
| `syspage.c` (Languages) | nothing: it lists `i18n_count()` languages, so Arabic shows as the tenth, in its own name; verify the radio list scrolls to it and saves (`sysconf_set` 46) |
| `sysinfo.c:269-281` `decimal_comma()` | decide Arabic's separator with Latin digits (CLDR `ar`/`latn` uses `.`, so leave it out); a translator question, not layout |
| the clock default | `sysclock_24h()` gives 24-hour for every non-English language; Arabic usage is mostly 12-hour (ص/م): decide with the reviewer |
| `tests/arabic/run-tests.sh` | 33-34 (expects two `#ifdef`s) → none; 74-101 builds "with and without" → one; 104-150: drop "not mirrored yet"; the "without the flag `language=ar` is English" check becomes "Arabic is offered and used"; `tests/arabic/pltest.c:58` message |
| `tests/frontend/battery.sh:223-234` | the separate `x7fe-ar` build goes; use the normal one |
| `tests/frontend/scenarios2.sh:631` + `pgcheck2.py` LG | `ar` joins `de ru ja zh-CN`; `rtl.sh` joins `tests/run.sh` |
| docs | `docs/I18N.md` status (lines 3-12), §2 (84-87), §5 "Building with Arabic" (347-354, removed), §6 item 5; `tests/README.md` (188-207); `docs/MAKING-APPS.md` (`X7_LANG` values, `x7ui_rtl()`); README language list |

**Risks**

* **A page missed.**  The tours cover the main pages, not every panel.
  Mitigations: the lint is per file, not per tour; each batch adds a tour
  line per page it touches; `rtl.sh` should fail on any snapshot name in
  the English run without an RTL partner.
* **Double mirroring.**  A page wraps coordinates it passes to a component
  that mirrors itself.  The lint's third rule catches it, and the geometry
  check shows it (the box lands back at its LTR place).
* **Muscle memory.**  Right decreasing a slider, and L1 meaning "next"
  surprise left-to-right users who switch to Arabic for a look.  That is
  Android's behaviour and the hint glyphs stay unmirrored; accept it.
* **The 3D seams.**  The list view's mirrored shelf end (D2) and Storage's
  bar order are new geometry, not flips.  The ledge's slant and shading
  must be checked by eye in both themes.
* **Memory.**  Six plural slots for every entry of every language: about
  590 keys × 10 languages × 3 more pointers × 4 B ≈ 70 KB of `.rodata`
  (more with relocations) in the frontend and in every app linking
  `libx7ui.a`.  Measure with the MIPS size line `tests/arabic` already
  prints.  If it matters, keep the plural forms out of line (a separate
  table for plural keys) rather than widening every entry.
* **Third-party apps.**  They draw at their own x; x7ui's dialogs will be
  mirrored, but an app's own screens stay LTR until it uses `x7ui_rtl()`.
  Document it; it isn't a blocker.
* **Translation quality.**  `ar.tsv` is a draft (I18N.md §6 item 5).  The
  native review is a gate for turning it on, not just for polish: it also
  decides the clock default and the wording of D-pad hints.
* **Concurrent refactors.**  The `storage.c` → `usage.c` split and the
  `viewcards`/`listview` edits under way move code the plan names.  Start
  B3 and B4 only after those land, and re-take the line numbers then.

---

## 6. Decisions for the owner

* **D1. D-pad and shoulder semantics** (1.4): screen directions, as
  Android does.  Right on a slider decreases in RTL; L1 goes to the next
  tab.  *Recommended.*
* **D2. List views and Storage columns:** swap the columns (list at the
  right, the 3D shelf column at the left, with the ledge's end mirrored in
  `shelf.c`; models not flipped), as Android mirrors master/detail.
  *Recommended*, at the cost of the L in B3.  The alternative keeps the 3D
  column on the right and mirrors only the rows' insides: cheaper (M), but
  half-mirrored.
* **D3. Empty-Home illustration:** keep it unmirrored (it pictures a PC's
  file window; the title and subtitle are centred anyway).  *Recommended.*
  Mirroring it is an L.
* **D4. Keyboard:** stays the Latin QWERTY layout, unmirrored.  An Arabic
  letter layout (for Arabic game names) would be a separate feature.
* **D5. Battery graph:** mirror the time axis ("now" at the left).
  *Recommended*, for consistency with every other mirrored bar.  The
  alternative is keeping the graph LTR like a media timeline.
* **D6. Volume / brightness pill:** stays at the right edge, next to the
  hardware and in the emulators' place.  *Recommended.*
* **D7.** Turn Arabic on only after B0-B7 pass **and** the native review
  of `ar.tsv` is done (it also settles the 12/24-hour default and
  `decimal_comma`).

### 6.1 Decided (the owner, 2026-12-10)

* **D1:** screen directions (Android): Right on a slider decreases in RTL,
  L1 goes to the next tab, the L/R badges stay on their physical sides.
* **D2:** swap the columns: list at the right, the 3D shelf at the left.
* **D3, D4, D6:** as recommended (the Empty-Home illustration, the
  keyboard and the volume/brightness pill stay unmirrored).
* **D5:** mirror the battery graph's time axis ("now" at the left).
* **D7:** Arabic is switched on as soon as B0-B7 pass; the native review
  of `ar.tsv` (with the 12/24-hour default and `decimal_comma`) follows
  afterwards and does not gate it.
