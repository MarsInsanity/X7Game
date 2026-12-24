#!/bin/bash
# run-tests.sh - differential tests for the small formats and rules that more
# than one program reads, each with its own copy of the parser or the rule:
# one corpus of inputs per family, every reader's answer for each, and a
# check that they agree - or differ only as written down (lib.sh).
#
#   f_settings.sh  x7-settings.cfg and the boot copies theme/language/accent
#   f_devopts.sh   /boot/x7game/devopts
#   f_apps.sh      app.conf, <id>.perms and the folder fingerprint
#   f_uptime.sh    up_cs()
#   f_apppid.sh    "is the pid in x7-app.pid the running app?"
#   f_helpers.sh   the sourced helpers missing or cut short
# (the charge-unplug rule: tests/remote/test_gate.sh)
#
# The C readers are the product's sources built for this PC; the shell
# readers are the product's text taken out of its scripts, run under sh,
# dash and BusyBox ash (X7_BUSYBOX).
#
#   tests/parsers/run-tests.sh [family file...]
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
OVL=${X7_OVL:-$REPO/br2-external/board/r36sx/overlay}
HWMON=${X7_HWMON_SRC:-$REPO/br2-external/package/x7-hwmon/src}
REMOTE=$REPO/br2-external/package/x7-remote/src
. "$REPO/tests/lib/common.sh"
X7_WORK_NO_TRAP=1
x7_work_init
HELD=()	# processes the families start: none may outlive the run
cleanup() {
	[ ${#HELD[@]} = 0 ] || kill -9 "${HELD[@]}" 2>/dev/null
	[ "$X7_MADE_WORK" = 1 ] && [ "${X7TEST_KEEP:-0}" != 1 ] && rm -rf "$X7TEST_WORK"
}
trap cleanup EXIT
W=$X7TEST_WORK/parsers
BIN=$W/bin
rm -rf "$W"
mkdir -p "$BIN" "$W/gen"
. "$HERE/lib.sh"

echo "== host builds of the C readers =="
python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" \
	"$W/gen/i18n_data.h" --check >"$W/gen.log" 2>&1 || {
	cat "$W/gen.log"
	echo "FAIL: gen.py"
	exit 1
}
SAN="-g -fsanitize=address,undefined -fno-sanitize-recover=all"
export ASAN_OPTIONS=detect_leaks=0
# a whole program source in one helper: only what main() reaches is linked
# (asan-globals=0: ASan's table of globals would keep every page of the file)
ONLY="-ffunction-sections -fdata-sections -Wl,--gc-sections --param asan-globals=0"
CC="gcc -std=gnu11 -O1 -DX7_HEADLESS $SAN"
LIBSRC=$(make -s --no-print-directory -C "$SRC" -f Makefile \
	-f <(printf 'p:\n\t@echo $(X7UI_LIB_SOURCES)\n') p | tr ' ' '\n' |
	grep -v '^x7ui_core\.c$' | sed "s|^|$SRC/|")
# x7-hwmon's pid reader (hwmon-standby.c, with hwmon-util.c's reading): the
# two files and their header, copied with APP_PID redirected
cp "$HWMON/hwmon-standby.c" "$HWMON/hwmon-util.c" "$W/gen/"
sed "s|^#define APP_PID[[:space:]].*|#define APP_PID getenv(\"X7T_APP_PID\")|" \
	"$HWMON/hwmon.h" >"$W/gen/hwmon.h"
grep -q 'getenv("X7T_APP_PID")' "$W/gen/hwmon.h" || {
	echo "FAIL: x7-hwmon's APP_PID is not where the test redirects it"
	exit 1
}
PIDS_CC=()
build() {	# build <name> <gcc words...>
	local name=$1

	shift
	(
		"$@" -o "$BIN/$name" >"$W/$name.cc.log" 2>&1 || {
			cat "$W/$name.cc.log"
			echo "FAIL: the build of $name"
			exit 1
		}
	) &
	PIDS_CC+=("$!")
}
# shellcheck disable=SC2086
{
	build look $CC -I"$SRC" -I"$W/gen" "$HERE/h_look.c" $LIBSRC -lm
	build devopts $CC -I"$SRC" "$HERE/h_devopts.c" "$SRC/devopts.c" \
		"$SRC/bootfile.c"
	build apps $CC $ONLY -I"$SRC" "$HERE/h_apps.c"
	build perm $CC $ONLY -I"$SRC" "$HERE/h_perm.c" "$SRC/security.c" \
		"$SRC/bootfile.c"
	build batname $CC $ONLY -I"$SRC" "$HERE/h_batname.c" -lm
	build pid_fe $CC $ONLY -I"$SRC" -I"$X7_COMMON_DIR" "$HERE/h_pid_fe.c"
	build pid_hw $CC $ONLY -I"$W/gen" -I"$X7_COMMON_DIR" "$HERE/h_pid_hw.c" \
		"$W/gen/hwmon-standby.c" "$W/gen/hwmon-util.c"
	build remoted gcc -std=gnu11 -O0 $SAN "$REMOTE/x7-remoted.c" "$REMOTE/inject.c"
	build uptime gcc -std=gnu11 -O1 $SAN $ONLY -I"$REMOTE" "$HERE/h_uptime.c" \
		"$REMOTE/inject.c"
	build pauser gcc -std=gnu11 -O1 "$HERE/pauser.c"
}
built=0
for p in "${PIDS_CC[@]}"; do
	wait "$p" || built=1
done
[ "$built" = 0 ] || exit 1

bb_toolbox
[ "$(id -u)" != 0 ] ||
	x7_skip "the unreadable-file cases: as root every file is readable"
[ -n "${X7_BUSYBOX:-}" ] || x7_no_busybox "the shell readers under BusyBox ash"

if [ $# -gt 0 ]; then
	FILES=("$@")
else
	FILES=(f_settings.sh f_devopts.sh f_apps.sh f_uptime.sh f_apppid.sh
		f_helpers.sh)
fi
for f in "${FILES[@]}"; do
	# shellcheck source=/dev/null
	. "$HERE/$f" || fail "$f: not read to its end, or its last command failed"
done

# the findings these inputs pin: differences with no reason in the code
echo
echo "== findings pinned (the readers differ; nothing in the code says why) =="
printf '%s\n' "${!USED[@]}" | grep '^F' | sort -V | while read -r t; do
	echo "  $t: ${REASON[$t]}"
done
echo "== parsers: $CASES cases, $CHECKS answers checked, $FAILS failed =="
[ "$CASES" -gt 0 ] && [ "$FAILS" -eq 0 ]
