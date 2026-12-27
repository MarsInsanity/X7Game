#!/bin/bash
# scenarios - the page scenarios; sourced by pages.sh after the old runs.
# Each run starts from a fresh copy of the fake tree (the settings file is
# written by some of them). A token "s<name>" writes <name>.ppm.
#
# Timing: a slide takes 0.3 s; w100 after the key is mid-move, w500 is
# settled. The virtual clock runs 16 ms per loop iteration.
# PGROOT/PGBASE/PGSHARE come from common.sh.

# /share is a partition of its own on the console: here a folder on
# /dev/shm (another device than the work directory) behind a link;
# PG_SEPARATE=0 leaves it a plain folder of the tree, as when X7DATA is
# not mounted
fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$PGBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" &&
			ln -s "$PGSHARE" "$PGROOT/share"
	fi
}

echo "== page scenarios: the tree =="
mktree "$PGBASE"
chmod -R u+w "$PGBASE"
if [ ! -d /dev/shm ]; then
	echo "FAIL: no /dev/shm (no second mount to stand for X7DATA)"
	fail=1
elif [ "$(stat -c %d "$X7TEST_WORK")" = "$(stat -c %d /dev/shm)" ]; then
	echo "FAIL: /dev/shm is on the same device as the work directory (no second mount to stand for X7DATA)"
	fail=1
fi

# ------------------------------------------------------ P1: the tabs
echo "== P1: L1/R1 between Games, Apps and Settings =="
fresh
run p1 "$PGROOT" 'w300,R,w500,stab00-home-psx,R1,w40,stab01-mid-a,w60,stab02-mid-b,w500,stab03-apps,R1,w50,stab04-mid-c,w500,stab05-settings,R1,w40,stab06a-wrap-mid1,w60,stab06b-wrap-mid2,w500,stab06-wrap-games,L1,w40,stab10a-wrap-mid1,w60,stab10b-wrap-mid2,w500,stab10-wrap-settings,L1,w50,stab07-mid-d,w500,stab08-apps2,L1,w500,stab09-games-back,A,w1300,stab11-game,R1,w500,stab12-apps-from-game,L1,w500,stab13-game-back,R2,w100,sbdg01-badge-up,R1,w40,sbdg02-badge-mid,w500,L1,w500,B,w1000,stab14-home-again,X,w300,stab15-panel,R1,w600,stab16-panel-after-r1,B,w300,ST,w100,stab17-search,R1,w600,stab18-search-after-r1,B,w300,stab19-home-end,q'

echo "== P1t: a toast up while the tabs slide, both ways =="
fresh
# three presses of A on Build number: the toast is up for 4 s; Settings ->
# Apps -> Games -> Settings take about 1.6 s of it
run p1t "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,D,D,D,D,D,D,w300,A,A,A,w200,sxt00-toast,L1,w50,sxt01-mid-s2a,w500,L1,w500,sxt02-games-with-toast,L1,w50,sxt03-mid-g2s,w100,sxt04-mid-g2s-later,w500,q'

# ----------------------------------------- P2: the list and the pages
echo "== P2: the Settings list: scroll, open, close, mid-transition =="
fresh
run p2 "$PGROOT" 'w100,R1,w500,R1,w800,sset01-list,D,w100,sset02-down-mid,w300,sset03-storage,D,D,D,D,D,D,D,w700,sset04-system,D,w100,sset05-scroll-mid,w500,sset06-about,U,U,U,U,U,U,U,U,U,w784,sset07-top,D,D,D,w300,A,w30,sset08-open-mid,w60,sset09-open-mid2,w60,sset09b-open-mid3,w500,sset10-display,B,w30,sset11-close-mid,w60,sset11b-close-mid2,w60,sset11c-close-mid3,w500,sset12-list-back,A,w50,B,w600,sset13-b-ignored,B,w500,sset14-closed,B,w100,sset15-to-games-mid,w500,sset16-games,q'

echo "== P2b: every page the list opens =="
fresh
run p2b "$PGROOT" 'w100,R1,w500,R1,w800,A,w500,spg-battery,B,w500,D,A,w500,spg-storage,B,w500,D,A,w500,spg-memory,B,w500,D,A,w500,spg-display,B,w500,D,A,w500,spg-sound,B,w500,D,A,w500,sCU-L-from-list,B,w500,D,D,A,w500,spg-security,B,w500,D,A,w500,spg-system,B,w500,D,A,w500,spg-about,B,w500,spg-back-at-about,q'

# --------------------------------------------------------- P3: About
# the card the sizes come from (About's X7DATA rows, Settings' Storage
# line): frozen; the test tree's /share is a folder of the PC's /dev/shm,
# whose free space moves with whatever else runs there
SZCARD=X7FE_STOR_CARD=64000000000,26200000000
echo "== P3: About handheld: the readings, scrolling, the live up time =="
fresh
run p3 "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,sabt01-top,w1100,sabt02-uptime-later,D,D,D,D,D,D,w400,sabt03-build-focus,w1100,sabt03b-build-later,D,D,D,D,D,D,D,D,D,D,D,D,w600,sabt04-bottom,U,w300,sabt05-legal-focus,A,w100,sabt06-legal-mid,w500,sabt07-licenses,D,D,D,w400,sabt08-licenses-scrolled,R2,w600,sabt09-licenses-page,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,w900,sabt09b-licenses-end,B,w600,sabt10-about-again,D,A,w600,sabt11-attribution,B,w600,q' $SZCARD
grep '^x7fe: about ' "$LOG/p3.err" >"$LOG/p3.about"

echo "== P3m: the Model row: plain boot files, the V2.7 wrapper, no boot files =="
for v in plain prot none; do
	fresh
	case $v in
	prot) printf 'WRAPPED-V27-BOOT' >"$PGROOT/boot/cubegm/advapi32.dll" ;;
	none) rm -rf "$PGROOT/boot" ;;
	esac
	run p3m_$v "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w300,q'
	grep '^x7fe: about Model=' "$LOG/p3m_$v.err" >"$LOG/p3m_$v.model"
done

echo "== P3n: X7DATA is not a partition of its own: not available =="
PG_SEPARATE=0 fresh
run p3n "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w300,q'
grep '^x7fe: about X7DATA' "$LOG/p3n.err" >"$LOG/p3n.data"
grep '^x7fe: settings ' "$LOG/p3n.err" >"$LOG/p3n.settings"

echo "== P3o: the font licence file is missing =="
fresh
rm -f "$PGROOT"/usr/share/x7game/licenses/OFL-*.txt
run p3o "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,U,A,w600,sabt20-no-ofl,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,R2,w900,sabt21-no-ofl-end,q'

echo "== P3b: the Build number: three presses unlock the Developer options =="
fresh
run p3b "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,D,D,D,D,D,D,w300,A,A,w200,sdev01-two-taps,A,w200,sdev01b-countdown,A,A,A,A,w200,sdev02-three-taps,w4500,sdev02b-toast-gone,A,w200,sdev03-already,w100,B,w600,U,A,w600,sdev04-system-with-dev,q'
cp "$PGROOT/share/system/x7-settings.cfg" "$LOG/p3b.cfg"
ls -A "$PGROOT/share/system" >"$LOG/p3b.ls"

# ------------------------------------------------------ P4: the rename
echo "== P4: the device name: keyboard, save, cancel, empty =="
fresh
run p4 "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,D,w600,sren00-name-row,A,w600,sren01-keyboard,B,B,B,B,B,w100,sren02-empty,D,A,U,A,w100,sren03-typed,R1,w600,sren04-r1-ignored,ST,w600,sren05-saved,B,w600,sren06-list-name,q' $SZCARD
cp "$PGROOT/share/system/x7-settings.cfg" "$LOG/p4.cfg"
ls -A "$PGROOT/share/system" >"$LOG/p4.ls"
grep '^x7fe: settings ' "$LOG/p4.err" >"$LOG/p4.settings"

echo "== P4b: cancel with SELECT, then an empty name gives the default back =="
fresh
printf '# my settings\nfoo=bar\ndevice_name=Keep\n' >"$PGROOT/share/system/x7-settings.cfg"
run p4b "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,sren09-about-start,D,w600,sren09b-name-row,A,w600,B,SE,w600,sren10-cancelled,A,w600,B,B,B,B,ST,w600,sren11-default,q' $SZCARD
cp "$PGROOT/share/system/x7-settings.cfg" "$LOG/p4b.cfg"
ls -A "$PGROOT/share/system" >"$LOG/p4b.ls"
grep '^x7fe: about ' "$LOG/p4b.err" >"$LOG/p4b.about"

# ------------------------------------------------------ P5: Home wrap
echo "== P5: the Home carousel is endless; the Game page is not =="
fresh
run p5 "$PGROOT" 'w300,shom01-start,L,w100,shom02-wrap-mid,w700,shom03-left-wrap,R,w700,shom04-back,R,R,w700,shom05-last,R,w100,shom06-wrap-mid,w700,shom07-right-wrap,L2,w900,shom08-l2,R2,w900,shom09-r2,A,w1300,shom10-game-first,R,R,w500,shom11-game-third,R,R,R,w700,shom12-game-no-wrap,L,w500,shom13-game-second,q'
grep '^x7fe: home ' "$LOG/p5.err" >"$LOG/p5.home"

# ---------------------------------------------------- P6: the widgets
echo "== P6: the widgets (the test build's demo page) =="
fresh
run p6 "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,A,w600,D,D,D,D,D,D,D,D,D,w200,sdem00-system,A,w600,sdem01-top,A,w200,sdem02-toggle-on,D,R,w200,sdem03-choice-mild,R,w200,A,w100,sdem04-radio-mid,w500,sdem05-radio,U,A,w600,sdem06-back-mild,D,R,R,R,L,w200,sdem07-slider,D,D,D,D,D,w300,sdem08-rows,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,w700,sdem09-bottom,B,w600,q' X7FE_DEMO=1

# ------------------------------------------- P7: static pages, no redraw
echo "== P8: no memory for the pictures: the pages change without the move =="
fresh
run p8 "$PGROOT" 'w300,R1,w100,snm01-apps,R1,w100,snm02-settings,D,D,D,A,w100,snm03-display,B,w100,snm04-list,L1,L1,w100,snm05-games,q' X7FE_NOSLIDE=1

echo "== P7: a page that does not change is not redrawn =="
fresh
run p7 "$PGROOT" 'R1,w500,R1,w6000,q'
fresh
run p7b "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w6000,q'
fresh
# a page under another page is not up: the About page does not tick then
run p7c "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,D,A,w600,w6000,q'
fresh
# nor does it tick on another tab
run p7d "$PGROOT" 'R1,w500,R1,w600,D,D,D,D,D,D,D,D,D,A,w600,L1,w600,w6000,q'

# -------------------------------------------------------- the checks
echo "== P9: a test script that does not fit stops the run =="
big=$(python3 -c "print(','.join(['w16']*600))")
fresh
X7FE_ROOT="$PGROOT" X7FE_SCRIPT="$big" "$BIN" >/dev/null 2>"$LOG/p9a.err"
echo "$?" >"$LOG/p9a.rc"
big=$(python3 -c "print(','.join(['sx'+'y'*90]*100))")
X7FE_ROOT="$PGROOT" X7FE_SCRIPT="$big" "$BIN" >/dev/null 2>"$LOG/p9b.err"
echo "$?" >"$LOG/p9b.rc"

echo "== page checks (files) =="
python3 "$PGDIR/pgcheck.py" "$OUT" "$LOG" "$PGROOT" || fail=1

# the snapshots as PNGs; a convenience, it skips itself without Pillow
if png_available; then
	python3 - "$OUT" "$SHOTS_WIN" <<'EOF'
import glob, os, sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
for f in glob.glob(os.path.join(dst, "*.png")):
    os.remove(f)
n = 0
for p in sorted(glob.glob(os.path.join(src, "*.ppm"))):
    name = os.path.basename(p)[:-4]
    if name.startswith(("tab", "set", "pg-", "abt", "dev", "ren", "hom", "bdg", "xt", "nm",
                        "dem")):
        Image.open(p).save(os.path.join(dst, name + ".png"))
        n += 1
print("png: %d page snapshots written" % n)
EOF
else
	echo "SKIP: PNG conversion (no Pillow)"
fi
