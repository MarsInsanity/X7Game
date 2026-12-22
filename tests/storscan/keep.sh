#!/bin/bash
# keep - what a delete on the Storage pages must leave: the saves of a game
# deleted earlier from a folder that is one game now; child mode's saves of
# a category (its row has no panel, as on Games). Runs the frontend's test
# build (tests/frontend/common.sh) in a work directory of its own, as
# child.sh.
#
#   bash tests/storscan/keep.sh            (X7_SRC: another source tree)
HERE_KP=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO_KP=$(cd "$HERE_KP/../.." && pwd)
PGSHARE=/dev/shm/x7-keep-$$
export PGSHARE
if [ -n "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$X7TEST_WORK/storage-keep
	rm -rf "$X7TEST_WORK"
	mkdir -p "$X7TEST_WORK"
	export X7TEST_WORK
	trap 'rm -rf "$PGSHARE"; [ "${X7TEST_KEEP:-0}" = 1 ] || rm -rf "$X7TEST_WORK"' EXIT
fi
. "$REPO_KP/tests/frontend/common.sh"
mkdir -p "$OUT" "$LOG"
build_asan

mktree "$PGBASE"
chmod -R u+w "$PGBASE"
S=$PGBASE/share
# snes/RPG/ had a.sfc and b.sfc; a was deleted and its saves stayed. The
# biggest game, so the first row of Storage > Games
mkdir -p "$S/roms/snes/RPG" "$S/saves/.folders/snes/RPG" "$S/saves/RPG"
head -c 30000 /dev/zero >"$S/roms/snes/RPG/b.sfc"
for f in .folders/snes/RPG/a.srm .folders/snes/RPG/a.state \
	 .folders/snes/RPG/b.srm .folders/snes/RPG/b.state1 RPG/b.srm; do
	printf 'save' >"$S/saves/$f"
done
fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$PGBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
}
has() { [ -e "$PGSHARE/$1" ] && echo 1 || echo 0; }
STOR='R1,w500,R1,w600,D,A,w1200'

# Storage > Games, X on RPG: "Delete the game, saves and states", Delete
fresh
run kp_all "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,sKP-confirm,R,A,w1500,w1000,q"
ck "RPG deleted" test ! -e "$PGSHARE/roms/snes/RPG"
A=$(has saves/.folders/snes/RPG/a.srm)$(has saves/.folders/snes/RPG/a.state)
B=$(has saves/.folders/snes/RPG/b.srm)$(has saves/.folders/snes/RPG/b.state1)$(has saves/RPG/b.srm)
ck "the saves of the game deleted earlier stayed ($A)" test "$A" = 11
ck "the chosen game's saves went, the old copy too ($B)" test "$B" = 000
ck "the confirmation's dry run says what it leaves" \
   grep -q 'storage dry action=4 files=3 bytes=12 kept=2' "$LOG/kp_all.err"
ck "the panel counts and frees only what would go" \
   grep -q 'storage game panel saves=2 states=1 kept=2 frees=30000,4,30012$' \
	"$LOG/kp_all.err"

# a state's picture is no state of its own
printf 'png' >"$S/saves/.folders/snes/RPG/b.state1.png"
fresh
run kp_thumb "$PGROOT" "$STOR,A,w1500,X,w600,q"
ck "a state's picture is not counted as a state" \
   grep -q 'storage game panel saves=2 states=1 kept=2 frees=30000,7,30015$' \
	"$LOG/kp_thumb.err"
fresh
run kp_thumbc "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,A,w900,B,w300,q"
ck "nor in the confirmation of the states' delete" \
   grep -q 'storage says "RPG": its 1 save state goes' "$LOG/kp_thumbc.err"

# only the deleted game's saves: no state to offer, and the delete of the
# game with its saves says what it is - the game alone
mv "$S/saves" "$S/saves.all"
mkdir -p "$S/saves/.folders/snes/RPG"
printf 'save' >"$S/saves/.folders/snes/RPG/a.srm"
printf 'save' >"$S/saves/.folders/snes/RPG/a.state"
fresh
run kp_none "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,sKP-none,R,A,w1500,w1000,q"
ck "nothing of the game's own: no saves, no states, both said to stay" \
   grep -q 'storage game panel saves=0 states=0 kept=2 frees=30000,0,30000$' \
	"$LOG/kp_none.err"
ck "the confirmation is the game's alone, not of 0 save files" \
   grep -q 'x7fe: dialog title=\[Delete this game?\]' "$LOG/kp_none.err"
ck "and it is not the keep-the-saves confirmation: none is said to stay by choice" \
   grep -q 'storage says The folder "RPG" and everything in it are removed from X7DATA\.$' \
	"$LOG/kp_none.err"
ck "the game went, the other's saves stayed" \
   test ! -e "$PGSHARE/roms/snes/RPG" -a \
	-e "$PGSHARE/saves/.folders/snes/RPG/a.srm" -a \
	-e "$PGSHARE/saves/.folders/snes/RPG/a.state"
ck "and no saves are said to be deleted" \
   bash -c '! grep -q "toast .*its saves" "$0"' "$LOG/kp_none.err"
ck "the panel's text has no count of nothing" \
   bash -c 'grep -q "storage panel line \[\]" "$0" &&
	! grep -E "storage (panel line|says)" "$0" |
	  grep -qE "Saves: 0|Save states: 0| 0 save"' "$LOG/kp_none.err"
rm -rf "$S/saves"
mv "$S/saves.all" "$S/saves"
rm "$S/saves/.folders/snes/RPG/b.state1.png"

# a folder the delete would refuse (something below the depth limit): no
# delete of the game is offered
mkdir -p "$S/roms/snes/RPG/1/2/3/4/5"
printf 'x' >"$S/roms/snes/RPG/1/2/3/4/5/deep.sfc"
fresh
run kp_ref "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,R,A,w1500,q"
ck "a game the delete would refuse: said on its panel" \
   grep -q 'storage game panel refused' "$LOG/kp_ref.err"
ck "and no delete of it is offered or tried" \
   bash -c '! grep -qE "confirm action=[24] |Could not delete" "$0"' \
	"$LOG/kp_ref.err"
ck "it is all there" test -e "$PGSHARE/roms/snes/RPG/b.sfc" -a \
	-e "$PGSHARE/saves/.folders/snes/RPG/b.srm"
rm -r "$S/roms/snes/RPG/1"

# Saves > Child mode: a category's row (the biggest) has no panel
mkdir -p "$S/roms/snes/Cat" "$S/saves-child/.folders/snes/Cat"
printf 'x' >"$S/roms/snes/Cat/x.sfc"
printf 'y' >"$S/roms/snes/Cat/y.sfc"
head -c 9000 /dev/zero >"$S/saves-child/.folders/snes/Cat/x.srm"
head -c 9000 /dev/zero >"$S/saves-child/.folders/snes/Cat/y.srm"
CHILD="$STOR,R,w300,A,w1200,D,w200,D,w200,D,w200,D,w300,A,w1200"
fresh
run kp_cat "$PGROOT" "$CHILD,X,w400,A,w900,R,A,w1500,w1000,q"
C=$(has saves-child/.folders/snes/Cat/x.srm)$(has saves-child/.folders/snes/Cat/y.srm)
ck "child mode: a category's saves are all there ($C)" test "$C" = 11
ck "the child page was reached" grep -q 'storage child games=' "$LOG/kp_cat.err"
ck "child mode: a category's row opens no panel" \
   bash -c '! grep -q "storage confirm" "$0"' "$LOG/kp_cat.err"

# child mode's saves of the deleted game alone: nothing to take, the panel
# says why, and offers no delete
rm -rf "$S/saves-child" "$S/roms/snes/Cat"
mkdir -p "$S/saves-child/.folders/snes/RPG"
printf 'a' >"$S/saves-child/.folders/snes/RPG/a.srm"
fresh
run kp_child "$PGROOT" "$CHILD,X,w400,A,w900,B,w300,q"
ck "child mode: only another game's save: none counted, and said to stay" \
   grep -q 'storage child panel saves=0 states=0 kept=1 frees=0,0$' \
	"$LOG/kp_child.err"
ck "child mode: no delete is offered, no failure claimed" \
   bash -c '! grep -qE "storage confirm|Could not delete" "$0"' \
	"$LOG/kp_child.err"
ck "the save is there" test -e "$PGSHARE/saves-child/.folders/snes/RPG/a.srm"
# a delete that fails part-way (a folder that lets nothing go): said, and only
# what went is counted
mkdir -p "$S/roms/snes/RPG/notes"
printf 'x' >"$S/roms/snes/RPG/notes/a.txt"
fresh
chmod a-w "$PGSHARE/roms/snes/RPG/notes"
run kp_part "$PGROOT" "$STOR,A,w1500,X,w300,A,w900,R,A,w1500,w1000,q"
ck "part-way: the game could not all go, and it is said" \
   grep -q 'x7fe: toast Could not delete everything of RPG' "$LOG/kp_part.err"
ck "part-way: nothing of it is counted as freed" \
   grep -q 'storage freed action=2 bytes=0 files=0' "$LOG/kp_part.err"
ck "part-way: the file that starts the game is still there" \
   test -e "$PGSHARE/roms/snes/RPG/b.sfc"
chmod -R u+w "$PGSHARE"
run kp_part2 "$PGROOT" "$STOR,A,w1500,X,w300,A,w900,R,A,w1500,w1000,q"
ck "part-way: and a second delete finishes the job" \
   test ! -e "$PGSHARE/roms/snes/RPG"
rm -r "$S/roms/snes/RPG/notes"
fresh
chmod a-w "$PGSHARE/saves/.folders/snes/RPG"
run kp_parts "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,R,A,w1500,w1000,q"
ck "part-way: saves that stay are said" \
   grep -q 'x7fe: toast Deleted RPG, but not every save could be deleted' \
	"$LOG/kp_parts.err"
ck "part-way: and only the game and the save that went are counted" \
   grep -q 'storage freed action=4 bytes=30004 files=2' "$LOG/kp_parts.err"
chmod -R u+w "$PGSHARE"

# saves that cannot be read: no confirmation, which would count too few
fresh
chmod 000 "$PGSHARE/saves/.folders/snes/RPG"
run kp_unread "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,R,A,w1500,w1000,q"
chmod u+rwx "$PGSHARE/saves/.folders/snes/RPG"
ck "unreadable saves: refused, and said" \
   grep -q 'x7fe: toast Could not delete RPG' "$LOG/kp_unread.err"
ck "unreadable saves: nothing was deleted" \
   test -e "$PGSHARE/roms/snes/RPG/b.sfc"

# a track another sheet names too stays when the game goes, and is still no
# game: what the confirmation counted is what goes
mkdir -p "$S/roms/psx" "$S/saves/psx"
printf 'FILE "Shr.bin" BINARY\nFILE "big.bin" BINARY\n' >"$S/roms/psx/Shr.cue"
printf 'FILE "Shr.bin" BINARY\n' >"$S/roms/psx/Oth.cue"
head -c 60000 /dev/zero >"$S/roms/psx/big.bin"
printf 'track' >"$S/roms/psx/Shr.bin"
printf 'save' >"$S/saves/psx/Shr.srm"
fresh
run kp_shared "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,R,A,w1500,w1000,q"
ck "shared track: the confirmation counts the game's save" \
   grep -q 'storage dry action=4 files=1 bytes=4 kept=0' "$LOG/kp_shared.err"
ck "shared track: and the delete takes it" \
   grep -q 'storage freed action=4 bytes=60048 files=2' "$LOG/kp_shared.err"
ck "shared track: the other sheet keeps its track, the save went" \
   test -e "$PGSHARE/roms/psx/Shr.bin" -a ! -e "$PGSHARE/saves/psx/Shr.srm"
rm "$S/roms/psx/Shr.cue" "$S/roms/psx/Oth.cue" "$S/roms/psx/big.bin" \
	"$S/roms/psx/Shr.bin" "$S/saves/psx/Shr.srm"
# a playlist's row adds up its discs, which its delete leaves. (The playlist
# is made last: tmpfs lists it first, so the row is its)
printf 'FILE "Set1.bin" BINARY\n' >"$S/roms/psx/Set1.cue"
head -c 70000 /dev/zero >"$S/roms/psx/Set1.bin"
printf 'Set1.cue\n' >"$S/roms/psx/Set.m3u"
fresh
run kp_m3u "$PGROOT" "$STOR,A,w1500,X,w300,A,w900,R,A,w1500,w1000,q"
ck "playlist: the panel offers no more than the playlist" \
   grep -q 'storage game panel saves=0 states=0 kept=0 frees=9,0,9$' \
	"$LOG/kp_m3u.err"
ck "playlist: what is freed is the playlist alone" \
   grep -q 'storage freed action=2 bytes=9 files=1' "$LOG/kp_m3u.err"
rm "$S/roms/psx/Set.m3u" "$S/roms/psx/Set1.cue" "$S/roms/psx/Set1.bin"

# the emptied folder itself will not go (the one above it lets nothing go):
# the game is gone all the same, so the rest of its delete is done
fresh
chmod a-w "$PGSHARE/roms/snes"
run kp_dir "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,R,A,w1500,w1000,q"
chmod u+w "$PGSHARE/roms/snes"
ck "folder left: the game's files went" test ! -e "$PGSHARE/roms/snes/RPG/b.sfc"
ck "folder left: and its saves, as confirmed" \
   test ! -e "$PGSHARE/saves/.folders/snes/RPG/b.srm" -a \
	! -e "$PGSHARE/saves/.folders/snes/RPG/b.state1"
ck "folder left: no failure part-way is claimed" \
   bash -c '! grep -qE "Could not delete|but not every" "$0"' "$LOG/kp_dir.err"
ck "folder left: the log says so" \
   grep -q 'x7fe: games: .*emptied folder could not be removed' "$LOG/kp_dir.err"

# the computer gets X7DATA while a delete's confirmation is up: the panel is
# let go with the card, and no button reaches a delete
mkdir -p "$PGBASE/sys/class/udc/fake.usb"
printf 'not attached\n' >"$PGBASE/sys/class/udc/fake.usb/state"
printf 'usb_connect=files\n' >>"$S/system/x7-settings.cfg"
cat >"$PGBASE.xfer" <<'EOF'
#!/bin/sh
S=$X7FE_ROOT/share
echo "$1" >>"$X7FE_ROOT/run/usbxfer.log"
case "$1" in
start)	mv "$S" "$S.mounted" && mkdir "$S" &&
	echo on >"$X7FE_ROOT/run/x7-fake-usbxfer.status" ;;
status)	cat "$X7FE_ROOT/run/x7-fake-usbxfer.status" 2>/dev/null || echo off ;;
esac
exit 0
EOF
chmod +x "$PGBASE.xfer"
fresh
mkdir -p "$PGROOT/run"
run kp_usb "$PGROOT" "$STOR,A,w1500,X,w300,D,w200,D,w200,A,w900,Wudc=configured,w2500,R,w200,A,w900,q" \
	X7FE_FAKE_USBXFER="$PGBASE.xfer"
ck "usb: the confirmation was up, and X7DATA went to the computer" \
   bash -c 'grep -q "storage confirm action=4" "$0" &&
	grep -qx start "$1"' "$LOG/kp_usb.err" "$PGROOT/run/usbxfer.log"
ck "usb: nothing was deleted" \
   bash -c '! grep -qE "storage freed|Deleted " "$0"' "$LOG/kp_usb.err"
ck "usb: the game and its save are there" \
   test -e "$PGSHARE/roms/snes/RPG/b.sfc" -a \
	-e "$PGSHARE/saves/.folders/snes/RPG/b.srm"
rm -f "$PGBASE.xfer"

echo "== storage keep: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"
