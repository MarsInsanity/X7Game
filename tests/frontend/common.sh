# common - shared by the frontend tests: paths, the ASan build, the fake
# tree (games, models, fake /proc /sys /etc files), and the scripted run.
# Sourced, never run alone.
#
# Everything a run makes lives under one work directory (mktemp, cleaned by
# a trap): the runner (tests/run.sh) exports X7TEST_WORK and owns it; a
# script run alone makes one of its own and removes it when it ends.
# X7TEST_KEEP=1 keeps the work directory instead (for looking at logs and
# snapshots after the run).
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
PG=$HERE		# this directory (the scripts and their igaux/)
# PSXD: the Downs a key script adds on a psx Game page for its Emulator
# row and the favourite row after Game info. The panel lists [Emulator]
# only for a system with more than one emulator (options.c, opt_rows);
# systems.txt gives psx two (PCSX4All, PCSX-ReMIPSed), so its rows are
# [Emulator] [Game info] [Add to favorites] [Rename] [Search this system]
# [Delete]. Empty again if psx goes back to one; the other tests add the
# favourite row's Down themselves.
PSXD=$(awk '$1 == "psx" { if ($2 ~ /,/) printf "D,D,"; exit }' \
	"$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/systems.txt")
PGDIR=$PG
X7_WORK_NO_TRAP=1	# the trap below removes the work directory
. "$REPO/tests/lib/common.sh"
# /share is a partition of its own on the console: here a folder on
# /dev/shm (another device than the work directory) behind a link. The name
# ends in the pid of the run that owns it: two runs never clash, and a
# folder whose run is gone (killed with -9, the machine stopped) can be told
# from one in use
PGSHARE=${PGSHARE:-/dev/shm/x7-pgshare-$$}
x7_work_init

# The folders of runs that are gone: nothing removes them any more. Only
# those whose owner (the pid at the end of the name) no longer runs.
for _d in /dev/shm/x7-pgshare-* /dev/shm/x7-reopen-*; do
	_p=${_d##*-}
	case $_p in
	'' | *[!0-9]*) continue ;;
	esac
	if [ -d "$_d" ] && [ ! -d "/proc/$_p" ]; then
		rm -rf "$_d" && echo "removed an abandoned $_d"
	fi
done
unset _d _p

# Every way out (the end, an error, Ctrl+C, a kill): the /share folder goes
# when this run owns it (its name ends in our pid; tests/run.sh names one for
# the suites it runs and removes it itself), and the work directory when this
# run made it. X7TEST_KEEP=1 keeps the work directory; the /share folder
# still leaves /dev/shm (memory, not disk) and moves into the kept tree,
# where its link was, so the last run's files can still be looked at. A
# script that holds more defines x7_cleanup_more before sourcing this.
x7_cleanup() {
	local rc=$?

	if [ "${PGSHARE##*-}" = "$$" ] && [ -e "$PGSHARE" ]; then
		if [ "${X7TEST_KEEP:-0}" = 1 ] && [ -L "$PGROOT/share" ] &&
		   [ "$(readlink "$PGROOT/share")" = "$PGSHARE" ]; then
			rm -f "$PGROOT/share" && mv "$PGSHARE" "$PGROOT/share"
		fi
		rm -rf "$PGSHARE"
	fi
	if type x7_cleanup_more >/dev/null 2>&1; then
		x7_cleanup_more
	fi
	if [ "$X7_MADE_WORK" = 1 ] && [ "${X7TEST_KEEP:-0}" != 1 ]; then
		rm -rf "$X7TEST_WORK"
	fi
	return $rc
}
trap x7_cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
# (a suite that runs the frontend beside these, like tests/arabic, names a
# directory of its own: the two never share a binary, tree or snapshot)
FE=$X7TEST_WORK/${X7FE_SUBDIR:-frontend}
BIN=$FE/x7-frontend
LOG=$FE/logs
OUT=$FE/shots
PGROOT=$FE/tree
PGBASE=$FE/base
PGFN=$FE/fn
SHOTS_WIN=$FE/png
fail=${fail:-0}

ck() {	# ck <msg> <command...>
	local m=$1
	shift
	if "$@" >/dev/null 2>&1; then
		echo "ok: $m"
	else
		echo "FAIL: $m"
		fail=1
	fi
}

# the Makefile's SOURCES (files in src/ that are not wired in - security.c
# today - are left out, as the Buildroot build leaves them out)
mk_sources() {
	make -s --no-print-directory -C "$1" -f Makefile \
	    -f <(printf 'print-sources:\n\t@echo $(SOURCES)\n') print-sources
}

# build_fe <out> [-DFLAG...]: the frontend's test build (headless, ASan +
# UBSan, strict warnings at zero, the Makefile's float flags so the
# scenarios run the console's float code) with these extra flags, at <out>. The
# objects compile in parallel (X7TEST_JOBS); a flag set is built once per
# run and copied to every <out> that asks for it again (tests/run.sh shares
# the cache, X7TEST_BINCACHE, between its suites). Status 1 on failure.
build_fe() {
	local out=$1 key dir objs f
	shift
	key=$(printf '%s\n' "$SRC" "$@" | md5sum | cut -c1-12)
	dir=${X7TEST_BINCACHE:-$X7TEST_WORK/bincache}/fe-$key
	mkdir -p "$(dirname "$out")" "$dir/gen" "$LOG/gen"
	# suites running side by side (tests/run.sh) wait for each other's
	# build of the same flags instead of making it twice; the lock goes
	# with the subshell
	(
	flock 9
	if [ -x "$dir/x7-frontend" ]; then
		cp "$dir/x7-frontend" "$out"
		cp "$dir/gen/i18n_data.h" "$LOG/gen/"
		echo "ok: build ${*:-(no extra flags)}: the one made earlier in this run"
		exit 0
	fi
	# the translation tables, as the Makefile makes them
	if ! python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" \
	    "$dir/gen/i18n_data.h" --check 2>"$dir/gen.log"; then
		echo "FAIL: gen.py:"; cat "$dir/gen.log"
		exit 1
	fi
	cp "$dir/gen/i18n_data.h" "$LOG/gen/"
	objs=()
	for f in $(mk_sources "$SRC") x7pos.c x7emu.c; do
		objs+=("$dir/obj/${f%.c}.o")
	done
	if X7_OBJDIR=$dir/obj x7_pcompile "$dir/build.log" \
	    gcc -O1 -ffast-math -fno-finite-math-only -g \
	    -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS \
	    "$@" -Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes \
	    -Wmissing-declarations -I"$SRC" -I"$X7_COMMON_DIR" -I"$dir/gen" -- \
	    $(mk_sources "$SRC" | tr ' ' '\n' | sed "s|^|$SRC/|") \
	    "$X7_COMMON_DIR/x7pos.c" "$X7_COMMON_DIR/x7emu.c" &&
	   gcc -fsanitize=address,undefined -o "$dir/x7-frontend" "${objs[@]}" \
	    -lm 2>>"$dir/build.log"; then
		if [ -s "$dir/build.log" ]; then
			echo "FAIL: build ${*:-} warnings:"; cat "$dir/build.log"
			rm -f "$dir/x7-frontend"
			exit 1
		fi
		cp "$dir/x7-frontend" "$out"
		echo "ok: build ${*:-(no extra flags)}, zero warnings"
		exit 0
	fi
	echo "FAIL: build ${*:-}"; cat "$dir/build.log"
	exit 1
	) 9>"$dir.lock"
}

build_asan() {
	mkdir -p "$LOG" "$LOG/gen"
	echo "== build (ASan + UBSan, strict warnings) =="
	build_fe "$BIN" || fail=1
}

# short_systems <file>: systems.txt with one emulator for a system, but where
# the scenarios were written for more (psx, the arcade folders): each second
# one is a row in the options panel. emus.sh and systems12.sh have the real
# lists
short_systems() {
	awk '!/^#/ && $1 !~ /^(psx|mame|fbneo)$/ { sub(/,[^ \t]*/, "") } 1' \
		"$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/systems.txt" \
		>"$1"
}

# mktree <dir>: games, models and the fake system files
mktree() {
	local R=$1
	rm -rf "$R"
	mkdir -p "$R/share/roms/snes/media/x7" "$R/share/roms/psx/Chrono Cross" \
		 "$R/share/roms/psx/media/x7" "$R/share/roms/fbneo" \
		 "$R/share/saves" "$R/share/system" "$R/run" "$R/etc" \
		 "$R/proc" "$R/sys/class/power_supply/battery" \
		 "$R/sys/class/power_supply/charger" \
		 "$R/sys/block/mmcblk0/device" \
		 "$R/usr/share/x7game/frontend/models"
	short_systems "$R/usr/share/x7game/systems.txt"
	python3 -B "$REPO/tools/frontend/mkmodels.py" "$REPO/assets/models" \
		"$R/usr/share/x7game/frontend/models" >"$LOG/mkmodels.log" 2>&1 \
		|| { echo "FAIL: mkmodels"; cat "$LOG/mkmodels.log"; fail=1; }
	printf 'mario' >"$R/share/roms/snes/mario.smc"
	printf 'sonic' >"$R/share/roms/snes/sonic.smc"
	printf 'zelda' >"$R/share/roms/snes/zelda.smc"
	printf 'cue'   >"$R/share/roms/psx/Chrono Cross/game.cue"
	# arcade sets the cores run: a name no core knows is "not
	# supported" and never starts
	printf 'zip1'  >"$R/share/roms/fbneo/mslug.zip"
	printf 'zip2'  >"$R/share/roms/fbneo/sf2ce.zip"
	# the fake system: 1:23:45 up, 109 MiB of RAM of which 69 free, the
	# battery at 86 % on the charger at 3.92 V, a 64 GB SanDisk card
	mkdir -p "$R/usr/share/x7game/licenses" \
		 "$R/usr/share/x7game/frontend/fonts"
	# the BIOS checklist's data (checksums only, no BIOS files)
	cp "$REPO/assets/bios/bios.tsv" \
	   "$R/usr/share/x7game/frontend/bios.tsv"
	cp "$SRC/OFL-Roboto.txt" "$SRC/OFL-NotoSansSC.txt" \
	   "$SRC/OFL-NotoSansJP.txt" "$SRC/OFL-NotoSansArabic.txt" \
	   "$SRC/OFL-NotoSansThai.txt" \
	   "$R/usr/share/x7game/licenses/"
	# the UI sounds, as x7-frontend.mk installs them
	mkdir -p "$R/usr/share/x7game/frontend/sfx"
	cp "$REPO"/assets/sfx/*.wav "$R/usr/share/x7game/frontend/sfx/"
	# the CJK, Arabic and Thai glyph tables, as x7-frontend.mk installs them
	cp "$REPO/assets/i18n/fonts/NotoSansSC.x7f" \
	   "$REPO/assets/i18n/fonts/NotoSansJP.x7f" \
	   "$REPO/assets/i18n/fonts/NotoSansArabic.x7f" \
	   "$REPO/assets/i18n/fonts/NotoSansThai.x7f" \
	   "$R/usr/share/x7game/frontend/fonts/"
	printf '5025.37 1000.00\n' >"$R/proc/uptime"
	printf 'MemTotal:         111616 kB\nMemFree:           30000 kB\nMemAvailable:      70912 kB\n' \
		>"$R/proc/meminfo"
	printf '86\n' >"$R/sys/class/power_supply/battery/capacity"
	# the kernel shows no voltage; a file like this must not be shown
	printf '3920000\n' >"$R/sys/class/power_supply/battery/voltage_now"
	mkdir -p "$R/boot/cubegm"
	printf '\x27\x05\x19\x56uImage' >"$R/boot/cubegm/advapi32.dll"
	printf '1\n' >"$R/sys/class/power_supply/charger/online"
	printf '124735488\n' >"$R/sys/block/mmcblk0/size"
	printf 'SD64G\n' >"$R/sys/block/mmcblk0/device/name"
	printf '0x000003\n' >"$R/sys/block/mmcblk0/device/manfid"
	printf 'X7_VERSION=1.2.3\nX7_BOARD=r36sx\nX7_COMMIT=abc1234\nBUILDROOT=2024.02\n' \
		>"$R/etc/x7game-release"
	printf '# my settings\nfoo=bar\n' >"$R/share/system/x7-settings.cfg"
}

# run <tag> <root> <tokens> [ENV=VALUE...]: one scripted process
run() {
	local tag=$1 R=$2 toks=$3 rc
	shift 3
	env X7FE_ROOT="$R" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=0 \
	    X7FE_SCRIPT="$toks" "$@" "$BIN" \
	    >"$LOG/$tag.out" 2>"$LOG/$tag.err"
	rc=$?
	echo "-- run $tag: exit $rc"
	if [ "$rc" -ne 0 ]; then
		echo "FAIL: run $tag exited $rc"; fail=1
	fi
	if grep -qE 'AddressSanitizer|UndefinedBehaviorSanitizer|runtime error' \
	    "$LOG/$tag.err"; then
		echo "FAIL: sanitizer report in run $tag:"
		grep -nE 'AddressSanitizer|UndefinedBehaviorSanitizer|runtime error' \
		     "$LOG/$tag.err" | head -5
		fail=1
	fi
}

# png_available: the snapshots as PNGs are a convenience (a human look at
# them), never a check; the conversion steps skip themselves without Pillow
png_available() {
	python3 -c 'import PIL' >/dev/null 2>&1
}