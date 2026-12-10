#!/bin/bash
# run.sh - every test suite, one after another (the builds are single
# threaded and some use sanitizers: no parallel runs, memory stays modest),
# then a summary; the exit status is non-zero when anything failed.
#
# Everything a run makes lives under one work directory (mktemp, removed by
# a trap at the end). Run a suite alone instead - they each make and clean
# their own - or set X7TEST_WORK to reuse one.
#
#   tests/run.sh                 run everything
#   X7TEST_KEEP=1 tests/run.sh   keep the work directory, print its path
#
# Environment:
#   X7_SRC        the frontend sources (default: the repo's own)
#   X7TEST_WORK   reuse an existing work directory
#   X7TEST_KEEP   1: keep the work directory instead of removing it
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/.." && pwd)
FE_SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}

# the fake /share partition (another device than the work directory) and
# the tmp root the C tests put their fake trees under
PGSHARE=${PGSHARE:-/dev/shm/x7-pgshare-$$}
export PGSHARE X7TEST_TMP

# the work directory, shared by all the suites
made_work=0
if [ -z "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	made_work=1
fi
# Every way out: the /share folder goes when it is ours (its name ends in
# our pid; the suites' common.sh leaves it to us), X7TEST_KEEP=1 or not -
# it is memory, not disk; kept, its files move into the work directory. The
# work directory goes when we made it, unless it is to be kept.
cleanup() {
	local rc=$?

	if [ "${PGSHARE##*-}" = "$$" ] && [ -e "$PGSHARE" ]; then
		if [ "${X7TEST_KEEP:-0}" = 1 ]; then
			rm -rf "$X7TEST_WORK/pgshare"
			mv "$PGSHARE" "$X7TEST_WORK/pgshare" &&
				echo "the last /share kept: $X7TEST_WORK/pgshare"
		fi
		rm -rf "$PGSHARE"
	fi
	if [ "$made_work" = 1 ]; then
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

names=() results=() times=()
t0_all=$(date +%s)

suite() {	# suite <name> <command...>
	local name=$1 t0 t1 rc
	shift
	printf '\n######## %s ########\n' "$name"
	t0=$(date +%s)
	"$@" 2>&1 | tee "$X7TEST_WORK/${name//\//_}.log"
	rc=${PIPESTATUS[0]}
	t1=$(date +%s)
	names+=("$name")
	results+=("$rc")
	times+=("$((t1 - t0))")
	if [ "$rc" -eq 0 ]; then
		echo "######## $name: PASS ($((t1 - t0)) s) ########"
	else
		echo "######## $name: FAIL ($((t1 - t0)) s) ########"
	fi
	return 0
}

skipped() {	# skipped <name> <why>
	names+=("$1")
	results+=(skip)
	times+=(0)
	echo "######## $1: SKIP - $2 ########"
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
	return $rc
}

suite i18n i18n
suite frontend/builds bash "$HERE/frontend/builds.sh"
suite frontend/chk bash "$HERE/frontend/chk.sh"
suite frontend/pages bash "$HERE/frontend/pages.sh"
suite x7ui bash "$HERE/x7ui/run-tests.sh"
suite arabic bash "$HERE/arabic/run-tests.sh"
suite hints bash "$HERE/hints/run-tests.sh"
suite hwmon bash "$HERE/hwmon/run-tests.sh"
# the emulators' patches on their pinned sources (needs the archives)
if bash "$HERE/osd/run-tests.sh" --check; then
	suite osd bash "$HERE/osd/run-tests.sh"
else
	skipped osd "no pinned RetroArch/PCSX4All archives (set X7_DL_DIR)"
fi
suite sandbox bash "$HERE/sandbox/run-tests.sh"
# the built-in arcade names (its generator check needs the cores' archives)
suite arcade bash "$HERE/arcade/run-tests.sh"
if [ -f "$FE_SRC/security.c" ]; then
	suite security bash "$HERE/security/run-tests.sh"
else
	skipped security "no $FE_SRC/security.c (the module is not wired in yet)"
fi
if [ -f "$FE_SRC/storscan.c" ]; then
	# build and run in the work directory: no artifacts in the repository
	rm -rf "$X7TEST_WORK/storscan-build"
	cp -a "$HERE/storscan" "$X7TEST_WORK/storscan-build"
	suite storscan make -C "$X7TEST_WORK/storscan-build" SRC="$FE_SRC" run
else
	skipped storscan "no $FE_SRC/storscan.c"
fi
# --- nothing generated left in the source tree (an i18n_data.h there
# --- would shadow the fresh one the suites make, as it did once)
clean_tree() {
	local left
	left=$(ls "$FE_SRC"/i18n_data.h* "$FE_SRC"/*.o "$FE_SRC"/x7-frontend \
		"$FE_SRC"/x7-frontend-host 2>/dev/null)
	if [ -n "$left" ]; then
		echo "FAIL: generated files in the source tree:"
		echo "$left"
		return 1
	fi
	echo "ok: no generated files in $FE_SRC"
}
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
echo
if [ "$failed" -eq 0 ]; then
	echo "== overall: PASS ($passed passed, $skips skipped) in $((t1_all - t0_all)) s =="
	exit 0
else
	echo "== overall: FAIL ($failed failed, $passed passed, $skips skipped) in $((t1_all - t0_all)) s =="
	exit 1
fi