#!/bin/bash
# run.sh - every test suite, then a summary; the exit status is non-zero
# when anything failed.
#
# The suites that measure real time (hwmon, sandbox, storscan: waits,
# timeouts, a step budget) run first, one after another, with nothing else
# going on. The others only count virtual time or compile: they then run
# side by side (X7TEST_PARALLEL=0: one after another), each compiling in
# parallel itself (X7TEST_JOBS, default: the CPUs). A suite's log is shown
# whole when it ends.
#
# Everything a run makes lives under one work directory (mktemp, removed by
# a trap at the end). Run a suite alone instead - they each make and clean
# their own - or set X7TEST_WORK to reuse one.
#
#   tests/run.sh                 run everything
#   X7TEST_KEEP=1 tests/run.sh   keep the work directory, print its path
#
# Environment:
#   X7_SRC          the frontend sources (default: the repo's own)
#   X7TEST_WORK     reuse an existing work directory
#   X7TEST_KEEP     1: keep the work directory instead of removing it
#   X7TEST_JOBS     parallel compiles in each suite (default: the CPUs)
#   X7TEST_PARALLEL 0: the suites one after another
#   X7TEST_STRICT   1: a SKIP the allow list does not name fails the run
#                   (CI); every skip is listed in the summary either way
#   X7TEST_SKIP_OK  more skips to allow (an extended regex on the line)
#   X7_FONT_DIR     the pinned fonts (tools/i18n/fetch-fonts.sh): the
#                   glyph tables are re-baked and compared
#   X7_DL_DIR       the emulators' and arcade cores' source archives
#   X7_BR_OUT       a Buildroot output directory the firmware was built in:
#                   the ports' libraries in its target/ are checked
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/.." && pwd)
FE_SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
X7_WORK_NO_TRAP=1	# cleanup() below
. "$HERE/lib/common.sh"

# the fake /share partition (another device than the work directory)
PGSHARE=${PGSHARE:-/dev/shm/x7-pgshare-$$}
export PGSHARE

# the work directory, shared by all the suites
x7_work_init
# the tmp root the C tests put their fake trees under (storscan): inside
# the work directory, so a test that dies leaves nothing behind
X7TEST_TMP=${X7TEST_TMP:-$X7TEST_WORK}
# one frontend test build per set of flags for the whole run
X7TEST_BINCACHE=${X7TEST_BINCACHE:-$X7TEST_WORK/bincache}
X7TEST_JOBS=$X7_JOBS
export X7TEST_TMP X7TEST_BINCACHE X7TEST_JOBS
# Every way out: the /share folder goes when it is ours (its name ends in
# our pid; the suites' common.sh leaves it to us), X7TEST_KEEP=1 or not -
# it is memory, not disk; kept, its files move into the work directory. The
# work directory goes when we made it, unless it is to be kept.
cleanup() {
	local rc=$?

	# suites still running (Ctrl+C in the parallel part) go first
	jobs -p | xargs -r kill 2>/dev/null
	wait 2>/dev/null
	if [ "${PGSHARE##*-}" = "$$" ] && [ -e "$PGSHARE" ]; then
		if [ "${X7TEST_KEEP:-0}" = 1 ]; then
			rm -rf "$X7TEST_WORK/pgshare"
			mv "$PGSHARE" "$X7TEST_WORK/pgshare" &&
				echo "the last /share kept: $X7TEST_WORK/pgshare"
		fi
		rm -rf "$PGSHARE"
	fi
	if [ "$X7_MADE_WORK" = 1 ]; then
		if [ "${X7TEST_KEEP:-0}" = 1 ]; then
			echo "work dir kept: $X7TEST_WORK"
		else
			rm -rf "$X7TEST_WORK"
		fi
	fi
	return $rc
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

names=() results=() times=() pending=()
t0_all=$(date +%s)

logof() { echo "$X7TEST_WORK/${1//\//_}.log"; }

record() {	# record <name> <rc> <seconds>
	names+=("$1")
	results+=("$2")
	times+=("$3")
	if [ "$2" -eq 0 ]; then
		echo "######## $1: PASS ($3 s) ########"
	else
		echo "######## $1: FAIL ($3 s) ########"
	fi
}

suite() {	# suite <name> <command...>: now, its output as it comes
	local name=$1 t0 rc
	shift
	printf '\n######## %s ########\n' "$name"
	t0=$(date +%s)
	"$@" 2>&1 | tee "$(logof "$name")"
	rc=${PIPESTATUS[0]}
	record "$name" "$rc" "$(($(date +%s) - t0))"
	return 0
}

suite_bg() {	# suite_bg <name> <command...>: started now, shown by suite_join
	local name=$1 log
	shift
	if [ "${X7TEST_PARALLEL:-1}" = 0 ]; then
		suite "$name" "$@"
		return 0
	fi
	log=$(logof "$name")
	(
		t0=$(date +%s)
		"$@" >"$log" 2>&1
		echo "$? $(($(date +%s) - t0))" >"$log.rc"
	) &
	pending+=("$name")
}

suite_join() {	# wait for the suite_bg ones; their logs, in the order started
	local name log rc t
	wait
	for name in "${pending[@]}"; do
		log=$(logof "$name")
		printf '\n######## %s ########\n' "$name"
		cat "$log"
		read -r rc t <"$log.rc" 2>/dev/null || { rc=1; t=0; }
		rm -f "$log.rc"
		record "$name" "$rc" "$t"
	done
	pending=()
}

skipped() {	# skipped <name> <why>
	names+=("$1")
	results+=(skip)
	times+=(0)
	echo "######## $1: SKIP - $2 ########"
	echo "SKIP: $2" >"$(logof "$1")"
}

# --- i18n: the generator's own tests, the drafts against the strings, and
# --- the tables the frontend build uses must be up to date
i18n() {
	rc=0
	echo "== test_gen.py =="
	python3 "$REPO/tools/i18n/test_gen.py" || rc=1
	echo "== check.py (the drafts against the extracted strings) =="
	python3 "$REPO/tools/i18n/check.py" || rc=1
	echo "== gen.py --check (nothing left out of the tables) =="
	python3 "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" \
		"$X7TEST_WORK/i18n_data.h" --check || rc=1
	# strings.tsv is written by hand (extract.py): a T() string nobody
	# extracted would have no translation anywhere, and nothing else says so
	echo "== extract.py --check-keys (strings.tsv has the sources' keys) =="
	python3 -B "$REPO/tools/i18n/extract.py" --src "$FE_SRC" \
		--out "$REPO/assets/i18n/strings.tsv" --check-keys || rc=1
	echo "== extract.py --check (no user-visible literal left unmarked) =="
	python3 -B "$REPO/tools/i18n/extract.py" --src "$FE_SRC" --check || rc=1
	# the files marked /* rtl: mirrored */ place every x the right-to-
	# left way, and nothing mirrors twice (docs/RTL-PLAN.md 4.5)
	echo "== rtl-lint.py (its self-test, then the sources) =="
	python3 -B "$REPO/tools/i18n/rtl-lint.py" --selftest || rc=1
	python3 -B "$REPO/tools/i18n/rtl-lint.py" --src "$FE_SRC" || rc=1
	# the glyph tables, baked again from the pinned fonts (X7_FONT_DIR:
	# tools/i18n/fetch-fonts.sh fills it; CI does)
	echo "== the glyph tables re-baked =="
	if [ -n "${X7_FONT_DIR:-}" ] && [ -d "$X7_FONT_DIR" ]; then
		X7_SRC=$FE_SRC bash "$REPO/tools/i18n/rebake-check.sh" \
			"$X7_FONT_DIR" "$X7TEST_WORK/rebake"
		case $? in
		0) ;;
		# (no library named here: the allow list's "Pillow" is for the
		# PNG copies, and this check must not pass under it)
		2) echo "SKIP: the glyph tables re-bake (other font library versions)" ;;
		*) rc=1 ;;
		esac
	else
		echo "SKIP: the glyph tables re-bake (no X7_FONT_DIR: tools/i18n/fetch-fonts.sh DIR)"
	fi
	return $rc
}

# --- nothing generated left in the source tree (an i18n_data.h there
# --- would shadow the fresh one the suites make, as it did once)
clean_tree() {
	local left
	left=$(ls "$FE_SRC"/i18n_data.h* "$FE_SRC"/*.o "$FE_SRC"/*.d "$FE_SRC"/x7-frontend \
		"$FE_SRC"/x7-frontend-host 2>/dev/null)
	if [ -n "$left" ]; then
		echo "FAIL: generated files in the source tree:"
		echo "$left"
		return 1
	fi
	echo "ok: no generated files in $FE_SRC"
}

# --- the suites that measure real time, alone
suite hwmon bash "$HERE/hwmon/run-tests.sh"
suite sandbox bash "$HERE/sandbox/run-tests.sh"
# the boot, update and storage scripts (every overlay script parsed by
# sh, dash and BusyBox, the update round trip): once the suite is there
if [ -f "$HERE/boot/run-tests.sh" ]; then
	suite boot bash "$HERE/boot/run-tests.sh"
fi
# x7-launch's versioned RetroArch config migration (v1 -> v2 in place)
if [ -f "$HERE/boot/ra-defaults.sh" ]; then
	suite ra-defaults bash "$HERE/boot/ra-defaults.sh"
fi
if [ -f "$FE_SRC/storscan.c" ]; then
	# build and run in the work directory: no artifacts in the repository
	rm -rf "$X7TEST_WORK/storscan-build"
	cp -a "$HERE/storscan" "$X7TEST_WORK/storscan-build"
	# (REPO: the Makefile would derive it from SRC, wrong when X7_SRC
	# points outside the repository)
	suite storscan make -C "$X7TEST_WORK/storscan-build" SRC="$FE_SRC" \
		REPO="$REPO" run
else
	skipped storscan "no $FE_SRC/storscan.c"
fi

# --- the rest, side by side (the longest first)
suite_bg frontend/pages bash "$HERE/frontend/pages.sh"
suite_bg frontend/builds bash "$HERE/frontend/builds.sh"
suite_bg x7ui bash "$HERE/x7ui/run-tests.sh"
suite_bg arabic bash "$HERE/arabic/run-tests.sh"
suite_bg thai bash "$HERE/thai/run-tests.sh"
suite_bg i18n i18n
suite_bg hints bash "$HERE/hints/run-tests.sh"
# RetroArch's patches and PCSX4All's fork on their pinned sources
# (needs the archives)
if bash "$HERE/osd/run-tests.sh" --check; then
	suite_bg osd bash "$HERE/osd/run-tests.sh"
else
	skipped osd "no pinned RetroArch/PCSX4All archives (set X7_DL_DIR)"
fi
# the built-in arcade names (its generator check needs the cores' archives)
suite_bg arcade bash "$HERE/arcade/run-tests.sh"
# x7disks: a tiny .ipf and zip files made by the test itself
suite_bg disks bash "$HERE/disks/run-tests.sh"
suite_bg security bash "$HERE/security/run-tests.sh"
suite_bg parsers bash "$HERE/parsers/run-tests.sh"
suite_bg files bash "$HERE/files/run-tests.sh"
# the in-game menu's way to the buttons (input.c's watch_*) over fake devices
suite_bg input bash "$HERE/input/run-tests.sh"
# the ports' driver interface (x7-tfdriver.so), cubevol (the launcher
# scripts' button daemon) and, with X7_BR_OUT, the libraries a built image
# gives them
suite_bg ports bash "$HERE/ports/run-tests.sh"
# the PC side of the performance harness (tools/perf/): a fake console, no hardware
suite_bg perf bash "$HERE/perf/run-tests.sh"
# the remote view and control (docs/REMOTE-PLAN.md): the gate's truth
# table and, as the phases land, the daemon, the PC library and the
# injection, all against fakes
suite_bg remote bash "$HERE/remote/run-tests.sh"
# the console side of the performance harness: x7-perfstat and x7-bench
# against a stub RetroArch (docs/PERF-HARNESS.md)
suite_bg bench bash "$HERE/bench/run-tests.sh"
# the power-on picture (mklogo.py) against its mockup and handheld.c
suite_bg bootlogo bash "$HERE/bootlogo/run-tests.sh"
# the built-image audit (tools/ci/image-audit.py): every check of it on
# a tiny fake rootfs, and each check failing on a doctored one
suite_bg image bash "$HERE/image/run-tests.sh"
# the kernel patches' range checks (0020's page-flip offsets), compiled out
# of the patch itself and run against the edge values
suite_bg kernel bash "$HERE/kernel/run-tests.sh"
# the emulator session: writers, readers, pattern fillers and senders
suite_bg session bash "$HERE/session/run-tests.sh"
# which emulators keep their saves apart: the two lists and systems.txt
suite_bg seconds bash "$HERE/seconds/run-tests.sh"
suite_join

# the structure checks (docs/CONTRACTS.md's paths, the copied constants, the
# frontend's layers): after the others, as two of them read what
# frontend/builds left in the work directory (weak symbols, sizes)
suite arch bash "$HERE/arch/run-tests.sh"

suite clean-tree clean_tree

# --- the summary
t1_all=$(date +%s)
passed=0 failed=0 skips=0
echo
echo "== summary =="
for i in "${!names[@]}"; do
	case "${results[$i]}" in
		0) passed=$((passed + 1)); st=PASS ;;
		skip) skips=$((skips + 1)); st=SKIP ;;
		*) failed=$((failed + 1)); st=FAIL ;;
	esac
	printf '%-20s %5s s  %s\n' "${names[$i]}" "${times[$i]}" "$st"
done

# --- every skip inside the suites, and with X7TEST_STRICT=1 the ones the
# --- allow list does not name as failures: the PNG copies (Pillow), the
# --- phase 1 baseline (not committed), the MIPS passes where there is
# --- no cross compiler, and the remote viewer's optional backends (pygame,
# --- tkinter with a display: not installed everywhere, CI has neither)
ok_re='Pillow|PNG|base-phase1|phase 1 baseline|no pyserial|no pygame|no tkinter|no display'
# x7-bench against a real RetroArch needs a host build of the patched tree
[ -n "${X7_TEST_RETROARCH:-}" ] || ok_re="$ok_re|X7_TEST_RETROARCH"
# the ports' libraries are only checked in a firmware build's output
[ -n "${X7_BR_OUT:-}" ] || ok_re="$ok_re|no Buildroot output"
have_mips || ok_re="$ok_re|mipsel|MIPS"
# the size budget's baseline is one compiler's; another one's sizes say nothing
ok_re="$ok_re|baseline is from another compiler"
# the lists that may only get shorter are compared with the base branch:
# not where git or that branch is missing, or while it has no lists yet
ok_re="$ok_re|lists against the base branch"
[ -n "${X7TEST_SKIP_OK:-}" ] && ok_re="$ok_re|$X7TEST_SKIP_OK"
bad_skips=0
echo
echo "== skips =="
for i in "${!names[@]}"; do
	log=$(logof "${names[$i]}")
	[ -f "$log" ] || continue
	while IFS= read -r line; do
		if printf '%s\n' "$line" | grep -qE "$ok_re"; then
			echo "  ${names[$i]}: $line"
		else
			echo "  ${names[$i]}: $line   <- not on the allow list"
			bad_skips=$((bad_skips + 1))
		fi
	done < <(grep -aE '^(SKIP|skip)\b' "$log")
done
# (found once, by tests/lib/common.sh here: the suites only say "no busybox")
if [ -n "$X7_BUSYBOX_IGNORED" ]; then
	echo "  run.sh: SKIP: the BusyBox passes: $X7_BUSYBOX_IGNORED runs its own applets before the PATH (use the plain busybox package)   <- not on the allow list"
	bad_skips=$((bad_skips + 1))
fi
[ "$bad_skips" = 0 ] || echo "($bad_skips not on the allow list$([ "${X7TEST_STRICT:-0}" = 1 ] && echo ': X7TEST_STRICT=1 fails the run'))"
if [ "${X7TEST_STRICT:-0}" = 1 ] && [ "$bad_skips" != 0 ]; then
	failed=$((failed + 1))
fi

# --- the suites' warnings (WARN: lines, as the size budget's): they fail
# --- nothing, so they are said again here, where somebody looks
warns=0
for i in "${!names[@]}"; do
	log=$(logof "${names[$i]}")
	[ -f "$log" ] || continue
	while IFS= read -r line; do
		[ "$warns" != 0 ] || { echo; echo "== warnings =="; }
		echo "  ${names[$i]}: $line"
		# on GitHub also as a note on the run's page: nobody opens
		# the log of a green run
		[ "${GITHUB_ACTIONS:-}" != true ] ||
			echo "::warning::${names[$i]}: ${line#WARN: }"
		warns=$((warns + 1))
	done < <(grep -aE '^WARN:' "$log")
done

echo
if [ "$failed" -eq 0 ]; then
	echo "== overall: PASS ($passed passed, $skips skipped) in $((t1_all - t0_all)) s =="
	exit 0
else
	echo "== overall: FAIL ($failed failed, $passed passed, $skips skipped) in $((t1_all - t0_all)) s =="
	exit 1
fi
