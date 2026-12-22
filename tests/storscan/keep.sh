#!/bin/bash
# keep - what a delete on the Storage pages must leave: child mode's saves
# of a category (its row has no panel, as on Games). Runs the frontend's test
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
fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$PGBASE" "$PGROOT"
	mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
}
has() { [ -e "$PGSHARE/$1" ] && echo 1 || echo 0; }
STOR='R1,w500,R1,w600,D,A,w1200'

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

echo "== storage keep: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
exit "$fail"
