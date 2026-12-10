# Battery page mockups: handoff

For the team building the X7 Game frontend. These are mockups of the
Settings › Battery page: the battery and its charge at the top, and under
them three views (Graph, Apps and Options) that the D-pad switches
between.
Today `setpages.c` gives Battery a "coming" page; these show what could go
there.

These are references, not decisions. The page's layout and behaviour are
the owner's (MarsInsanity's) design, and where the owner's own design files
differ from these mockups, the owner's version wins. The rules in
[FRONTEND-HANDOFF.md](FRONTEND-HANDOFF.md), section 1, apply here too.

All figures, app names and the 24-hour curve in the mockups are made up.

Read section 3 before building: the console reports much less about its
battery than these pages show.

## 1. What arrived

`docs/mockups/settings/`:

| File | Size | What it is |
|---|---|---|
| `battery_graph_page.png` | 640x480 | Settings › Battery, the Graph view |
| `battery_apps_page.png` | 640x480 | the Apps view, the top app picked |
| `battery_options_page.png` | 640x480 | the Options view, Standby mode picked |

`tools/mockups/batterypage.py`: the script that makes them (section 5).

## 2. The pages

Everything is drawn the way `gfx.c` draws it: Roboto from `font_roboto.h`
(sizes 12, 15, 16, 20 and 48), the colours of `app.h`, `gfx_round_rect()`
and `gfx_circle()` coverage, the whole screen in RGB565. The header and the
hint bar are `ui.c`'s `draw_header()` and `draw_hints()`, with the Settings
tab in the accent colour; the header's battery is `draw_battery()` as it is
today. The background is `#E6E8EE`, as on the Storage page.

Text in the pills and tabs is centred on its cap height (the height of "H"
at that size), not on the font's line box. Centring on the line box puts
it visibly low.

### The top half (all three views)

- **Breadcrumb**, top 50, size 16: "Settings" in `C_MGREY`, a chevron in
  `C_LGREY`, "Battery" in black. Right-aligned at 620: "On battery" or
  "Charging" in `C_MGREY`.
- **The battery:** `settings/battery.json` at the live charge (state
  `0.87`), turned 20° and tilted 20°, on its own: no shelf, transparent
  around it, its glow halo on the page. 156x91 at x 16, y 80. The halo's
  strength is 150 (`R3D_HALO_BASE` is 256), calmer because it sits next to
  text. At 20% and 10% the model's charge block turns amber and red by
  itself, at the same thresholds as the header's battery.
- **The charge:** "87%" at 48 in black, 18 px right of the battery (x 190).
  Under it a status line at 16 in `C_MGREY` after a `C_GREEN` dot of
  radius 4: "Discharging · about 4h 20m left", or "Charging · ...". The
  number's caps and the status line's caps, 14 px apart, are centred on the
  battery as one block.
- **The tab bar**, 23 px under the battery (y 194), 40 high:
  - The bar: x 20 (the page's margin), 277 wide, radius 12, solid
    `C_TRIG`. One cell per tab, the label's width plus 22 px on each side
    (87, 81 and 99 px). Labels at 16 in `C_ACCENT`.
  - The current view's tab: a solid round rect inset 5 px on every side
    (30 high, radius 7, concentric with the bar). With the focus on the bar
    it is `C_ACCENT` with its label in white (the Graph mockup). With the
    focus down in the list it is white with its label in `C_ACCENT` (the
    Apps and Options mockups): it still says which view this is without
    competing with the list's picked row.
  - Right-aligned at 620, at 16 in `C_MGREY`, level with the bar: what the
    view shows, "Last 24 hours" or "Most battery used". Nothing on Options.
- **Moving around:** the tab bar is a focus stop above the list.
  - On the bar, Left and Right switch the view and Down goes into the list,
    to its first row. The top half stays as it is.
  - In the list, Up and Down move between rows; Up on the first row goes to
    the bar. Left and Right keep `wl_key()`'s meaning: on a choice row they
    cycle the value, on a switch they turn it off and on.
  - Graph has no list, so there the bar always has the focus.
  - Switching views leaves the focus on the bar; no row is picked until
    Down.

### Graph (`battery_graph_page.png`)

- No card: the graph is on the page. The plot runs from x 50 to 620, and
  from 12 px under the tab bar (y 258) to y 426.
- Gridlines at 0, 50 and 100%, 1 px `#D0D3DB`; their labels at 12 in
  `C_LGREY`, right-aligned at x 42.
- The charge for each hour of the last 24: a 3 px `C_GREEN` line, filled
  down to 0 with `#C6E9D4`.
- Stretches spent charging: bands of `#DAECE3` behind the fill.
- Now: a `C_GREEN` dot of radius 5 with a page-coloured centre of radius
  2, at the right end of the line.
- Under the plot at 12 in `C_LGREY`: "24h ago", "12h", "now".
- As built, these labels (and the gridline labels) are 15 px: on the 3.5" screen
  nothing secondary is drawn below 15 px (the owner's legibility rule).
- Hints: ◄► VIEW, B BACK. The bar has the focus; there is nothing else to
  pick on this view.

### Apps (`battery_apps_page.png`)

- A `wlist` from y 246 (`view_top`). Each app is a row with a descriptor:
  68 px, the name at 20 at y+10, and under it at 15 at y+36 how long the
  app ran ("Active 2h 40m"; for Standby, "Screen off 9h 12m").
- Right-aligned at 620, on the name's line: the app's share at 20. Under it,
  on the descriptor's line: a 180x6 bar (radius 3, at y+42) in `C_GREEN` on
  `#D9DBE2`, as long as the share is next to the biggest one. On the picked
  row the bar's track is white.
- The picked row is `wlist`'s full-width `C_TRIG`, its text in `C_ACCENT`.
- Biggest first. Standby is a row of its own: what the battery lost while
  the screen was off.
- Hints: ▲▼ MOVE, A DETAILS, B BACK. What A opens isn't designed yet.

### Options (`battery_options_page.png`)

`wlist` rows exactly as `setpages.c`'s pages draw them: 68 px with a
descriptor, the picked row full-width `C_TRIG`.

- **Battery percentage**, "Show the charge in the status bar": a switch
  (`W_TOGGLE`). It would show or hide the number `status_text()` draws in
  the header, beside the battery.
- **Standby mode**, "Dim and sleep when idle": a choice row, "After 5 min"
  (`W_CHOICE`). The frontend team is building standby.
- **Low-battery warning**, "Warn before the battery runs out": "At 15%"
  (`W_CHOICE`).
- **Battery health**, "Estimated capacity vs new": "Good". The console
  can't measure this; see section 3.
- Hints: ▲▼ MOVE, A CHANGE, B BACK.

### Scrolling

At this row height three rows fit between y 246 and `WL_BOTTOM` (450), so
the Apps and Options lists scroll the way `wl_draw()` scrolls a page:
clipped at 450, with `draw_scrollbar()`'s 3 px `C_LGREY` bar at x 635 (153
px long for the four options, 122 px for five apps). The mockups show the
top of each list. The owner kept the rows at full height rather than
shrinking the top half to fit every row.

## 3. Where the numbers come from

`sysinfo_battery()` reads `/sys/class/power_supply/battery/capacity` (the
percent) and `/sys/class/power_supply/charger/online`. That is all the
kernel gives: no voltage (only an uncalibrated ADC level), no current, no
charge counter, no full or design capacity.

- **The charge, and Charging or On battery:** available today.
- **The graph:** needs a log. Nothing records the charge over time yet.
  Something that runs whenever the console is on (the frontend, or a small
  daemon) would write the percent and the charger's state every few
  minutes and keep 24 hours of it. Sleep and power-off leave gaps; draw
  them as gaps. The percent will move in steps and jitter, so smooth it
  before drawing.
- **"about 4h 20m left":** worked out from that log, from how fast the
  percent fell over the last stretch on battery. Show nothing until there
  is enough of it.
- **The Apps view:** the kernel can't say what used the power. An
  estimate: the frontend knows which app is in front and when the screen is
  off, so give each app the percent that fell while it was in front, and
  give Standby what fell while the screen was off. With 1% steps, short
  sessions don't get a fair share. Label the view as an estimate, or show
  only the time each app was in front.
- **Battery health:** can't be measured without a capacity reading. Drop
  the row, or replace it with something the console does know (for
  example, charge cycles counted from the log).

## 4. What the frontend doesn't have yet

- **The battery at full resolution.** `r3d` draws in its 320x240 frame and
  `gfx_double_rows()` doubles it. The glow halo, including the 2x2 ordered
  dither of its hot centre, is drawn before the doubling. So on the device
  the battery's edges and the dither in its charge block are twice as
  coarse as in these images, which render the battery straight at 640x480.
  The choices: accept that look (render the battery at 94x50 and double it
  with `L.doubled()` in `batterypage.py` to see it), draw this icon without
  the hot-centre dither, or let `r3d` render a small item at full
  resolution.
- **The battery without a shelf:** transparent around it, so its glass
  blends over the page colour (`r3d`'s clear colour must be `#E6E8EE`) and
  its halo lands on the page.
- **Views inside a page, with the tab bar as a focus stop.** `wlist` has no
  focus above its first row: `wl_key()` returns `WL_NONE` for Up there. The
  page takes that Up to move the focus to the bar, handles Left, Right and
  Down itself while the bar has the focus, and draws the list with no
  picked row meanwhile. L2 and R2 keep `wl_key()`'s meaning (5 rows).
- **D-pad hints.** `draw_hints()` draws only letters and words. These
  mockups use a 34x20 `C_GREY` pill with two triangles: left and right for
  VIEW on Graph (as in the Storage mockups), up and down for MOVE on the
  lists.
- **Colours:** `#E6E8EE` (as on Storage); `C_GREEN` `#1FB063` (the line,
  the bars, the dot); `#C6E9D4` (the graph's fill); `#DAECE3` (charging
  bands); `#D0D3DB` (gridlines); `#D9DBE2` (the bars' track). The header's
  `C_BAT_CHG` (`#3AA652`) could stand in for the green.
- **The settings behind the Options rows:** showing or hiding the percent,
  standby (being built), and the low-battery warning (nothing warns
  today), plus the log behind section 3.
- **Characters:** "·" (U+00B7) is in the font. The hint's triangles are
  drawn as shapes.

## 5. Making the images again

```
python3 tools/mockups/batterypage.py              # all three
python3 tools/mockups/batterypage.py graph apps   # just these
```

- Python 3 only, no Pillow. It writes to `tools/mockups/out/` (ignored by
  git); copy what you want into `docs/mockups/settings/`.
- It uses `storagepage.py` for the header, hints and drawing, and
  `ledgerender.py`, `tools/models/render.py` and `settings.py` for the
  battery, so the battery matches the reference renderer.
- The battery takes a few seconds. Its render is cached in `out/`;
  `BATT_REUSE=1` reuses the cache while you change only the 2D layout.
- The mock state (87%, on battery, the time left, the curve, the apps, the
  options and the picked rows) is at the top of the script.

## 6. Ask the owner first

- Whether the battery's coarser look on the device is acceptable, or which
  fix to use (section 4).
- Battery health: drop it, or what to show instead.
- Whether the Apps view shows an estimated share, or only time in front.
- What A opens on an app.
- The choices for standby and the low-battery warning.
- How long the log is kept, and where it lives.
