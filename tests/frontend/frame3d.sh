#!/bin/bash
# frame3d - the Game Switcher's 3D picture frame:
#   FM  the model (assets/models/switcher/frame.*) against the models'
#       conventions at every aspect it takes, and its generator
#       (framecheck.py);
#   F3  frame3d.c drawing it from what mkmodels.py packs: loading and
#       refusing, stretching (the corners keep their shape, the rails
#       lengthen), the projection and the picture in its opening
#       (frame3dtest.c, ASan/UBSan, strict warnings); then the check
#       itself: a frame3d.c that moves every vertex right with the
#       opening must fail it.
# Sourced by pages.sh, or run alone (it then makes its own work directory).
if [ -z "${PGDIR:-}" ] || ! type x7_work_init >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	F3_ALONE=1
fi

F3T=$X7TEST_WORK/frame3d
F3FL="-O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS -Wall \
-Wextra -Wno-unused-parameter -Werror"
rm -rf "$F3T" && mkdir -p "$F3T/models" "$F3T/scratch" "$F3T/mut"

echo "== FM: the picture frame model (framecheck.py) =="
python3 -B "$PGDIR/framecheck.py" "$REPO" "$F3T/scratch" >"$LOG/framecheck.out" 2>&1 ||
	fail=1
grep -E '^FAIL' "$LOG/framecheck.out"
tail -1 "$LOG/framecheck.out"

echo "== F3: frame3d.c (frame3dtest.c) =="
python3 -B "$REPO/tools/frontend/mkmodels.py" "$REPO/assets/models" \
	"$F3T/models" >"$LOG/f3-mkmodels.log" 2>&1 ||
	{ echo "FAIL: mkmodels for frame3d"; cat "$LOG/f3-mkmodels.log"; fail=1; }

# f3_run <binary> <out>: 0 when every check passed, clean
f3_run() {
	ASAN_OPTIONS=detect_leaks=1 "$1" "$F3T/models" "$F3T/scratch" >"$2" 2>&1 &&
		! grep -qE '^FAIL|AddressSanitizer|UndefinedBehaviorSanitizer|runtime error' "$2"
}

# shellcheck disable=SC2086 # the flags
if gcc $F3FL -I"$SRC" -o "$F3T/bin" "$PGDIR/frame3dtest.c" -lm \
    2>"$LOG/frame3d.build"; then
	f3_run "$F3T/bin" "$LOG/frame3d.out" || fail=1
	grep -E '^FAIL|AddressSanitizer|runtime error' "$LOG/frame3d.out"
	tail -1 "$LOG/frame3d.out"
	# the check itself: every corner moving right (no -dx) must fail it
	cp "$SRC/frame3d.c" "$F3T/mut/frame3d.c"
	sed -i 's/((v->part & Q_XPOS) ? dx : -dx)/dx/' "$F3T/mut/frame3d.c"
	if cmp -s "$SRC/frame3d.c" "$F3T/mut/frame3d.c"; then
		echo "FAIL: frame3d: the broken copy of the stretch no longer applies (update frame3d.sh)"
		fail=1
	# shellcheck disable=SC2086
	elif gcc $F3FL -I"$F3T/mut" -I"$SRC" -o "$F3T/bin-mut" \
	    "$PGDIR/frame3dtest.c" -lm 2>>"$LOG/frame3d.build" &&
	    ! f3_run "$F3T/bin-mut" "$LOG/frame3d-mut.out"; then
		echo "ok: a stretch that moves every corner right fails the check ($(grep -c '^FAIL' "$LOG/frame3d-mut.out") failures)"
	else
		echo "FAIL: a stretch that moves every corner right passes the check"
		fail=1
	fi
else
	echo "FAIL: frame3dtest build"; cat "$LOG/frame3d.build"; fail=1
fi

unset F3T F3FL
if [ -n "${F3_ALONE:-}" ]; then
	echo "== frame3d: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi
