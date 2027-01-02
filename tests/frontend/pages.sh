#!/bin/bash
# pages - the whole run: build (ASan/UBSan, strict warnings), the sysconf
# unit test, the existing regressions (regress.sh, the old scenario runs),
# then the page scenarios (scenarios.sh, scenarios2.sh). The work directory
# (and everything under it) is cleaned by common.sh or by tests/run.sh.
PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$PGDIR/common.sh"
mkdir -p "$OUT" "$LOG" "$SHOTS_WIN"
build_asan

echo "== sysconf unit test =="
SCT=$X7TEST_WORK/sctest
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wextra \
    -Wno-unused-parameter -I"$SRC" -o "$X7TEST_WORK/sctest-bin" \
    "$PGDIR/sysconftest.c" 2>"$LOG/sct.log"; then
	mkdir -p "$SCT/share/system"
	X7FE_ROOT="$SCT" ASAN_OPTIONS=detect_leaks=1 "$X7TEST_WORK/sctest-bin" \
	    >"$LOG/sct.out" 2>&1 || { echo "FAIL: sysconftest exit"; fail=1; }
	grep -c '^ok:' "$LOG/sct.out" | sed 's/^/sysconf checks ok: /'
	grep '^FAIL' "$LOG/sct.out" && fail=1
	grep -qE 'AddressSanitizer|runtime error' "$LOG/sct.out" && { echo "FAIL: sanitizer in sysconftest"; fail=1; }
	tail -1 "$LOG/sct.out"
else
	echo "FAIL: sysconftest build"; cat "$LOG/sct.log"; fail=1
fi

# the shared binary reader and config writer (G5c's refactor: binreader.c
# and cfgwrite.c, and what settings.c writes), also runs alone
if [ -f "$PGDIR/g5c.sh" ]; then
	. "$PGDIR/g5c.sh"
fi
# the Game Switcher's 3D picture frame: the model and frame3d.c (also runs
# alone)
if [ -f "$PGDIR/frame3d.sh" ]; then
	. "$PGDIR/frame3d.sh"
fi
# the folder model and what draws it: the model against its brief, the
# packing, the three sheets in r3d.c (also runs alone)
if [ -f "$PGDIR/foldermodel.sh" ]; then
	. "$PGDIR/foldermodel.sh"
fi
# the Game page's folders (docs/USER-GUIDE.md): one game or a category,
# moving in them, a game in one through what a game goes through, the
# folder's three sheets (also runs alone)
if [ -f "$PGDIR/subfolders.sh" ]; then
	. "$PGDIR/subfolders.sh"
fi
# sub-folders' pictures (a PICO-8 cart's own) and the open/close move
if [ -f "$PGDIR/folderanim.sh" ]; then
	. "$PGDIR/folderanim.sh"
fi
# the Game Switcher and Resume after power off switches of Settings >
# System (also runs alone)
if [ -f "$PGDIR/fix5_system.sh" ]; then
	. "$PGDIR/fix5_system.sh"
fi

echo "== hinge unit test (r3d.c hinge_xf, mkmodels.py, scene.c) =="
# a moving part's hinge about any axis (the Lynx's door turns about y):
# hinge_xf() against tools/models/scene.py, and a hinge packed by
# mkmodels.py read back by scene.c (hingetest.c, hingecheck.py)
HGT=$X7TEST_WORK/hingetest
HGFL="-O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS -Wall \
-Wextra -Wno-unused-parameter"
rm -rf "$HGT" && mkdir -p "$HGT/mut"
# shellcheck disable=SC2086 # the flags
if gcc $HGFL -I"$SRC" -o "$HGT/bin" "$PGDIR/hingetest.c" "$SRC/scene.c" \
    -lm 2>"$LOG/hinge.log"; then
	ASAN_OPTIONS=detect_leaks=1 python3 -B "$PGDIR/hingecheck.py" \
	    "$HGT/bin" "$REPO" "$HGT/work" >"$LOG/hinge.out" 2>&1 || fail=1
	grep -E '^FAIL' "$LOG/hinge.out"
	grep -qE 'AddressSanitizer|runtime error' "$LOG/hinge.out" &&
		{ echo "FAIL: sanitizer in hingetest"; fail=1; }
	tail -1 "$LOG/hinge.out"
	# the check itself: a hinge_xf() that mixes up the axis's x and y
	# must fail it (a copy of r3d.c, found before the real one)
	sed 's/float kx = axis\[0\], ky = axis\[1\], kz = axis\[2\];/float kx = axis[1], ky = axis[0], kz = axis[2];/' \
		"$SRC/r3d.c" >"$HGT/mut/r3d.c"
	if cmp -s "$SRC/r3d.c" "$HGT/mut/r3d.c"; then
		echo "FAIL: hinge unit test: the swapped-axis copy of hinge_xf() no longer applies (update pages.sh)"
		fail=1
	# shellcheck disable=SC2086
	elif gcc $HGFL -I"$HGT/mut" -I"$SRC" -o "$HGT/bin-mut" \
	    "$PGDIR/hingetest.c" "$SRC/scene.c" -lm 2>>"$LOG/hinge.log" &&
	    ! python3 -B "$PGDIR/hingecheck.py" "$HGT/bin-mut" "$REPO" \
	    "$HGT/work-mut" >"$LOG/hinge-mut.out" 2>&1; then
		echo "ok: a hinge_xf() with the axis's x and y swapped fails the check ($(grep -c '^FAIL' "$LOG/hinge-mut.out") failures)"
	else
		echo "FAIL: a hinge_xf() with the axis's x and y swapped passes the check"
		fail=1
	fi
else
	echo "FAIL: hingetest build"; cat "$LOG/hinge.log"; fail=1
fi

echo "== the existing regressions (regress.sh) =="
bash "$PGDIR/regress.sh" 2>&1 | tee "$LOG/regress.out" | grep -E '^(FAIL|== result|== run|-- run)'
grep -q '== result: PASS ==' "$LOG/regress.out" || fail=1

if [ -f "$PGDIR/scenarios.sh" ]; then
	. "$PGDIR/scenarios.sh"
fi
if [ -f "$PGDIR/scenarios2.sh" ]; then
	. "$PGDIR/scenarios2.sh"
fi
if [ -f "$PGDIR/views.sh" ]; then
	. "$PGDIR/views.sh"
fi
# the Shelf views (also runs alone)
if [ -f "$PGDIR/shelf.sh" ]; then
	. "$PGDIR/shelf.sh"
fi
if [ -f "$PGDIR/battery.sh" ]; then
	. "$PGDIR/battery.sh"
fi
if [ -f "$PGDIR/colors.sh" ]; then
	. "$PGDIR/colors.sh"
fi
if [ -f "$PGDIR/about.sh" ]; then
	. "$PGDIR/about.sh"
fi
if [ -f "$PGDIR/hide.sh" ]; then
	. "$PGDIR/hide.sh"
fi
if [ -f "$PGDIR/counts.sh" ]; then
	. "$PGDIR/counts.sh"
fi
if [ -f "$PGDIR/favorites.sh" ]; then
	. "$PGDIR/favorites.sh"
fi
# the remote control's corner dot (also runs alone)
if [ -f "$PGDIR/remote.sh" ]; then
	. "$PGDIR/remote.sh"
fi
# G4's page fixes (reset and the USB shell, settings bursts, ...)
if [ -f "$PGDIR/g4pages.sh" ]; then
	. "$PGDIR/g4pages.sh"
fi
# G3's core fixes (also runs alone)
if [ -f "$PGDIR/g3core.sh" ]; then
	. "$PGDIR/g3core.sh"
fi
# Arabic: the pages mirrored right to left (docs/RTL-PLAN.md 4.6; also runs alone)
if [ -f "$PGDIR/rtl.sh" ]; then
	. "$PGDIR/rtl.sh"
fi
# the UI sounds and Settings > Sound (also runs alone)
if [ -f "$PGDIR/sound.sh" ]; then
	. "$PGDIR/sound.sh"
fi
# Settings > Memory (also runs alone)
if [ -f "$PGDIR/memory.sh" ]; then
	. "$PGDIR/memory.sh"
fi
# Settings > System > BIOS Checklist (also runs alone)
if [ -f "$PGDIR/bios.sh" ]; then
	. "$PGDIR/bios.sh"
fi
# the Ports system (also runs alone)
if [ -f "$PGDIR/ports.sh" ]; then
	. "$PGDIR/ports.sh"
fi
# more emulators and systems: the limits, the choice between emulators and
# what is a game in the new systems' folders (also runs alone)
if [ -f "$PGDIR/emus.sh" ]; then
	. "$PGDIR/emus.sh"
fi
# every system of systems.txt (also runs alone)
if [ -f "$PGDIR/systems12.sh" ]; then
	. "$PGDIR/systems12.sh"
fi
# "Use USB to" and Transfer files on the OTG cable (also runs alone)
if [ -f "$PGDIR/usbxfer.sh" ]; then
	. "$PGDIR/usbxfer.sh"
fi
# a console whose shell is glass: the Ports R36S, its Handheld color
# (also runs alone)
if [ -f "$PGDIR/glassshell.sh" ]; then
	. "$PGDIR/glassshell.sh"
fi
# a port's box art fitted to its microSD label, and the decoder's
# transparency (also runs alone)
if [ -f "$PGDIR/labelfit.sh" ]; then
	. "$PGDIR/labelfit.sh"
fi
# bug round 3: the text/i18n fixes (wlist, dialog uppercase, apps name,
# decimals, clock) and the UI-page fixes (mempage, setpages, syspage,
# viewcards, appspage), also run alone
if [ -f "$PGDIR/fix3_text.sh" ]; then
	. "$PGDIR/fix3_text.sh"
fi
if [ -f "$PGDIR/fix3_ui.sh" ]; then
	. "$PGDIR/fix3_ui.sh"
fi
# bug round 3: the app-permission grant and PIN fixes (appperm.c), also
# runs alone
if [ -f "$PGDIR/fix3_appperm.sh" ]; then
	. "$PGDIR/fix3_appperm.sh"
fi
# review round 4: the app-security fixes (child mode's Uninstall, the
# Settings Open prompt, Force stop, the gate, the fingerprint limits,
# uninstall's child-mode rule and removal), also runs alone
if [ -f "$PGDIR/fix4_apps.sh" ]; then
	. "$PGDIR/fix4_apps.sh"
fi
# review round 4: the Settings > Apps fixes (the app page's stale index,
# the list sizes after a re-sort, Clear data's size and failure, the child
# mode toggle's save, built-ins' Storage row, the UTF-8 fallback glyph)
if [ -f "$PGDIR/fix4_appspage.sh" ]; then
	. "$PGDIR/fix4_appspage.sh"
fi
# feature 5: the Game Switcher / power resume in launch.c (the FN hold,
# /run/x7-power-resume, the position launch, Exit Game's clear)
if [ -f "$PGDIR/feat_launch.sh" ]; then
	. "$PGDIR/feat_launch.sh"
fi
# a saved place goes on in the emulator it was saved in (launch_emu.c);
# also runs alone
if [ -f "$PGDIR/placeemu.sh" ]; then
	. "$PGDIR/placeemu.sh"
fi
# the launch frame's line for a Neo Geo game with a ROM cache (launch.c
# rom_cache_game()); also runs alone
if [ -f "$PGDIR/romcache.sh" ]; then
	. "$PGDIR/romcache.sh"
fi
# feature 5: the Game Switcher's UI (switcher.c, positions.c, FN on Home),
# also runs alone
if [ -f "$PGDIR/switcher.sh" ]; then
	. "$PGDIR/switcher.sh"
fi
# feature 5: the same feature checked from docs/GAME-SWITCHER.md alone (the
# spec, not the builders' code); also runs alone
if [ -f "$PGDIR/switcher_accept.sh" ]; then
	. "$PGDIR/switcher_accept.sh"
fi
# the in-game Cheats page: an emulator that cannot use cheats says so
# (ingame.c); also runs alone
if [ -f "$PGDIR/cheats.sh" ]; then
	. "$PGDIR/cheats.sh"
fi
# Developer Options' gamepad tester and the system/file visibility inspector
# (also runs alone)
if [ -f "$PGDIR/devdiag.sh" ]; then
	. "$PGDIR/devdiag.sh"
fi
# the phase 1 baseline comparison is optional: the snapshots it compares
# against are not committed (3.7 MB); run it when the baseline is there
if [ -d "$PGDIR/base-phase1" ] && png_available; then
	echo "== light mode against the phase 1 snapshots =="
	python3 "$PGDIR/cmpbase.py" "$PGDIR/base-phase1" "$SHOTS_WIN" || fail=1
else
	echo "SKIP: the phase 1 baseline comparison (no base-phase1/ or no Pillow)"
fi
echo "== overall: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"
