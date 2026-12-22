#!/bin/bash
# child - Saves > Child mode over the frontend's test build: child mode's
# saves (saves-child/, docs/SECURITY.md 6.2) by game, a game's files (its
# saves, its states newest first), one file deleted, a game's child states
# deleted, "Delete all child mode saves" with its confirmation; the
# "Time's up" resume record cleared when its state goes (and kept when it
# does not); a game deleted with its saves keeps the child's; links never
# followed; every delete refused while child mode is on. Runs in a work
# directory and a /share of its own.
#
#   bash tests/storscan/child.sh          (X7_SRC: another source tree)
#   SNAP_PNG=dir bash tests/storscan/child.sh   (the snapshots as PNGs)
HERE_CM=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO_CM=$(cd "$HERE_CM/../.." && pwd)
PGSHARE=/dev/shm/x7-child-$$
export PGSHARE
if [ -n "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$X7TEST_WORK/storage-child
	rm -rf "$X7TEST_WORK"
	mkdir -p "$X7TEST_WORK"
	export X7TEST_WORK
	trap 'rm -rf "$PGSHARE"; [ "${X7TEST_KEEP:-0}" = 1 ] || rm -rf "$X7TEST_WORK"' EXIT
fi
. "$REPO_CM/tests/frontend/common.sh"
mkdir -p "$OUT" "$LOG"
# security.c's files in the work directory (the console's are on the boot
# partition): no security file (no PIN, child mode off), a playtime file
# with a resume record
SEC=$FE/sec
mkdir -p "$SEC"
echo "== build (ASan + UBSan, strict warnings, the security files here) =="
build_fe "$BIN" "-DSEC_FILE=\"$SEC/security\"" \
	"-DSEC_USAGE_FILE=\"$SEC/playtime\"" || fail=1

mktree "$PGBASE"
chmod -R u+w "$PGBASE"
S=$PGBASE/share
mkdir -p "$S/saves/snes" "$S/saves-child/snes" "$S/saves-child/screenshots"
# the parent's save of mario; the child's: mario's save and three states
# (state10 the "Time's up" one, the newest), a state's picture, zelda's
# save, a screenshot (no game's), and a link to the parent's save
head -c 8192 /dev/zero >"$S/saves/snes/mario.srm"
head -c 8192 /dev/zero >"$S/saves-child/snes/mario.srm"
head -c 30000 /dev/zero >"$S/saves-child/snes/mario.state1"
head -c 2000 /dev/zero >"$S/saves-child/snes/mario.state1.png"
head -c 40000 /dev/zero >"$S/saves-child/snes/mario.state2"
head -c 50000 /dev/zero >"$S/saves-child/snes/mario.state10"
head -c 8192 /dev/zero >"$S/saves-child/snes/zelda.srm"
head -c 12000 /dev/zero >"$S/saves-child/screenshots/mario-260101-101010.png"
touch -d '2026-03-01 10:00' "$S/saves-child/snes/mario.state1" \
	"$S/saves-child/snes/mario.state1.png"
touch -d '2026-03-02 10:00' "$S/saves-child/snes/mario.state2"
touch -d '2026-03-03 10:00' "$S/saves-child/snes/mario.state10"
ln -s ../../saves/snes/mario.srm "$S/saves-child/snes/link.srm"
RESUME=/share/saves-child/snes/mario.state10
fresh() {
	rm -rf "$PGROOT" "$PGSHARE" "$SEC"
	mkdir -p "$SEC"
	cp -a "$PGBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	printf 'played_s=0\nrest_s=0\nrest_need_s=0\nresume_folder=snes\nresume_entry=mario.smc\nresume_state=%s\n' \
		"$RESUME" >"$SEC/playtime"
}
has() { [ -e "$PGSHARE/$1" ] || [ -L "$PGSHARE/$1" ] && echo 1 || echo 0; }
STOR='R1,w500,R1,w600,D,A,w1200'
# Saves (the second category); its rows: mario (the parent's save), then
# Child mode
SAVES="$STOR,R,w300,A,w1200"
CHILD="$SAVES,D,w300,A,w1200"
# the child page's rows: mario, zelda, the screenshot (no game's), Delete
# all; mario's files: its save, state10, state2, state1
FILES="$CHILD,A,w1200"

# the pages: Saves with the Child mode row, the child page, mario's
# files, a file's panel, mario's panel, the Delete all confirmation
fresh
run cm_view "$PGROOT" "$SAVES,D,w300,sCM-saves,A,w1200,sCM-child,X,w400,sCM-game-panel,B,w300,A,w1200,sCM-files,D,w300,X,w400,sCM-file-panel,B,w300,B,w900,D,w200,D,w200,D,w300,sCM-all-row,A,w900,sCM-all-confirm,B,w300,q"
# one file: the child's save of mario (the record stays: its state is
# still there), then state10, the "Time's up" state (the record goes)
fresh
run cm_one "$PGROOT" "$FILES,X,w300,A,w600,R,A,w1500,w2000,X,w300,A,w600,R,A,w1500,w1000,q"
ONE="$(has saves-child/snes/mario.srm)$(has saves-child/snes/mario.state10)$(has saves-child/snes/mario.state2)$(has saves/snes/mario.srm)"
cp "$SEC/playtime" "$LOG/cm_one.playtime"
# mario's child states, from its panel (X; Down to "Delete its save
# states"; the confirmation's Delete)
fresh
run cm_game "$PGROOT" "$CHILD,X,w300,D,w200,A,w600,R,A,w1500,w1000,q"
GAME="$(has saves-child/snes/mario.state1)$(has saves-child/snes/mario.state1.png)$(has saves-child/snes/mario.state2)$(has saves-child/snes/mario.state10)$(has saves-child/snes/mario.srm)$(has saves/snes/mario.srm)"
cp "$SEC/playtime" "$LOG/cm_game.playtime"
# all of it
fresh
run cm_all "$PGROOT" "$CHILD,D,w200,D,w200,D,w300,A,w900,R,A,w1500,w1500,sCM-all-done,q"
ALL="$(has saves-child)$(has saves-child/snes/mario.srm)$(has saves-child/snes/zelda.srm)$(has saves-child/screenshots)$(has saves-child/snes/link.srm)$(has saves/snes/mario.srm)$(has roms/snes/mario.smc)"
cp "$SEC/playtime" "$LOG/cm_all.playtime"
# all of it, with a folder that lets nothing go: the page must not show
# none
fresh
chmod a-w "$PGSHARE/saves-child/screenshots"
run cm_allfail "$PGROOT" "$CHILD,D,w200,D,w200,D,w300,A,w900,R,A,w1500,w1500,q"
chmod u+w "$PGSHARE/saves-child/screenshots"
# child mode on (the test build's switch): Delete all, a game's states and
# a file are all refused
fresh
run cm_refuse "$PGROOT" "$CHILD,D,w200,D,w200,D,w300,A,w900,U,w200,U,w200,U,w300,X,w300,D,w200,A,w600,A,w900,X,w300,A,w600,q" X7FE_STOR_CHILDMODE=1
REF="$(has saves-child/snes/mario.srm)$(has saves-child/snes/mario.state10)$(has saves-child/snes/zelda.srm)"
# a game deleted with its saves and states (Storage > Games, mario the
# biggest): the parent's go, the child's stay
fresh
run cm_gdel "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,R,A,w1500,w1000,q"
GDEL="$(has roms/snes/mario.smc)$(has saves/snes/mario.srm)$(has saves-child/snes/mario.srm)$(has saves-child/snes/mario.state10)"

python3 - "$LOG" "$ONE" "$GAME" "$ALL" "$REF" "$GDEL" <<'EOF' || fail=1
import os, re, sys
log = sys.argv[1]
one, game, all_, ref, gdel = sys.argv[2:7]
bad = 0

def ck(msg, ok):
    global bad
    print(("ok: " if ok else "FAIL: ") + msg)
    if not ok:
        bad = 1

def err(tag):
    return open(os.path.join(log, tag + ".err"), errors="replace").read()

def txt(name):
    return open(os.path.join(log, name), errors="replace").read()

e = err("cm_view")
ck("the Saves page lists child mode's row (%s)"
   % re.findall(r"storage list saves .*", e)[-1:],
   re.search(r"storage list saves rows rows=2", e) is not None)
child = re.findall(r"storage child (.*)", e)
ck("the child page: mario 1 save 3 states, zelda 1 save, the screenshot "
   "of no game, all 7 files, the link none of them (%s)" % child[:1],
   any(re.match(r"games=2 none=12000 all=7/150384: mario\.smc=1/3 "
                r"zelda\.smc=1/0$", c) for c in child))
cg = re.findall(r"storage cgame (.*)", e)
ck("mario's files: its save, then its states newest first (%s)" % cg[:1],
   any(c.endswith("rows=4: mario.srm S:mario.state10 S:mario.state2 "
                  "S:mario.state1") for c in cg))
ck("a file's panel: its Delete on",
   "storage file panel ok=1 saves-child/snes/mario.state10" in e)
ck("Delete all: the confirmation names the count and size from a dry run "
   "(%s)" % re.findall(r"storage child dry .*", e),
   "storage child dry action=8 rc=0 files=7 bytes=150384" in e)
ck("nothing was deleted by looking", "storage freed" not in e)

e = err("cm_one")
ck("one file: the child's save of mario, then state10, deleted; state2 "
   "and the parent's save stay (%s)" % one, one == "0011")
# the save's delete leaves the record (its state is still there): the
# only word about it is the state's
ck("the state's delete, and only it, clears the Time's up record (%s)"
   % re.findall(r"storage resume .*", e),
   re.findall(r"storage resume .*", e) ==
   ["storage resume cleared saves-child/snes/mario.state10"])
p = txt("cm_one.playtime")
ck("the playtime file has no resume record now", "resume_" not in p and
   "played_s=" in p)
ck("the freed bytes: the save, then the state",
   "storage freed action=5 bytes=8192 files=1" in e and
   "storage freed action=5 bytes=50000 files=1" in e)

e = err("cm_game")
ck("mario's child states, from its panel: all three and the picture go, "
   "its child save and the parent's stay (%s)" % game, game == "000011")
ck("the confirmation counted them first",
   "storage child dry action=7 rc=0 files=4 bytes=122000" in e)
ck("the record cleared (state10 was among them)",
   "storage resume cleared saves-child/snes/mario.state10" in e and
   "resume_" not in txt("cm_game.playtime"))

e = err("cm_all")
ck("Delete all: every file gone, the folder kept, the emptied screenshots "
   "folder gone, the link and the parent's save kept, the game kept (%s)"
   % all_, all_ == "1000111")
ck("Delete all freed what the confirmation said",
   "storage freed action=8 bytes=150384 files=7" in e)
ck("Delete all clears the record", "storage resume cleared "
   "saves-child/snes/mario.state10" in e and
   "resume_" not in txt("cm_all.playtime"))
ck("the toast says so",
   re.search(r"x7fe: toast Child mode saves deleted: .+ freed", e)
   is not None)
ck("the page then shows none (%s)"
   % re.findall(r"storage list child .*", e)[-1:],
   re.search(r"storage list child empty rows=0", e) is not None)

e = err("cm_allfail")
left = re.findall(r"storage child all left=(\d+)", e)
ck("Delete all that fails is not shown as all gone (%s)" % left,
   len(left) == 1 and int(left[0]) > 0)

e = err("cm_refuse")
ck("child mode on: every delete refused, nothing touched (%s)" % ref,
   ref == "111" and "storage freed" not in e and
   e.count("storage refused in child mode") >= 3 and
   "x7fe: toast Not available in child mode" in e)

e = err("cm_gdel")
ck("a game deleted with its saves and states keeps the child's (%s)" % gdel,
   gdel == "0011")
sys.exit(bad)
EOF
if [ -n "${SNAP_PNG:-}" ] && png_available; then
	mkdir -p "$SNAP_PNG"
	python3 - "$OUT" "$SNAP_PNG" <<'EOF'
import os, sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
for f in sorted(os.listdir(src)):
    if f.endswith(".ppm") and f.startswith("CM-"):
        Image.open(os.path.join(src, f)).save(os.path.join(dst, f[:-4] + ".png"))
EOF
fi
echo "== storage child mode: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"
