# tools/frontend

Build-time helpers for the x7-frontend package
(`br2-external/package/x7-frontend`); neither is needed at run time.

## mkmodels.py

Packs the 3D models into the frontend's `.x7s` files: for every
`assets/models/systems/<id>.json` it reads the console and media OBJ
(via `tools/models/x7model.py`, like `tools/models/scene.py`) and writes
`<out>/<id>.x7s`. The Buildroot package runs it while building
(`x7-frontend.mk`); the files are installed to
`/usr/share/x7game/frontend/models/`.

    python3 tools/frontend/mkmodels.py assets/models OUT_DIR

Stdlib only (host python3); the output is deterministic.

## mkfont.py

Generates `br2-external/package/x7-frontend/src/font_roboto.h` (generated,
committed; the build needs neither Pillow nor the TTF) from a Roboto TTF:
Latin-1 (code points 32..255, 127..159 empty) at pixel sizes 12, 15, 16 and
20, 8-bit coverage bitmaps, advances in 1/64 px. Needs Pillow; selects the
Regular instance of the variable font.

    python3 tools/frontend/mkfont.py Roboto.ttf \
        br2-external/package/x7-frontend/src/font_roboto.h

Roboto: Copyright 2011 The Roboto Project Authors,
https://github.com/google/fonts/tree/main/ofl/roboto,
SIL Open Font License 1.1.