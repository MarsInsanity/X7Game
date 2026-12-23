#!/bin/bash
# check-size - the size budget of the frontend's MIPS programs: each one,
# stripped, against size-baseline.txt. It warns (WARN:, exit 0) when one
# grew by more than the baseline's "percent" (X7_ARCH_SIZE_PCT: another).
# A program that is missing beside a MIPS x7-frontend fails, whatever the
# compiler: the build left it out, or PROGS names one that is gone.
#
# It builds nothing. The programs, unstripped, are taken from
# X7_ARCH_MIPS_DIR, else $X7TEST_WORK/buildsrc, where the MIPS pass of
# tests/frontend/builds.sh leaves them.
#
# Refresh the baseline, when the growth is wanted or the compiler changed
# (commit the file with the change that made it grow):
#   export X7TEST_WORK=$(mktemp -d)
#   bash tests/frontend/builds.sh
#   bash tests/arch/check-size.sh --update
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
BASE=$HERE/size-baseline.txt
PROGS="x7-frontend x7ui x7-files x7-thumb x7-arcadeset"

DIR=${X7_ARCH_MIPS_DIR:-${X7TEST_WORK:+$X7TEST_WORK/buildsrc}}

skip() {
	echo "SKIP: $*"
	exit 0
}

# a tool of a MIPS toolchain: the one builds.sh compiles with first
tool() {
	local p
	for p in mipsel-linux-gnu- mipsel-buildroot-linux-gnu- mipsel-linux-; do
		if command -v "$p$1" >/dev/null 2>&1; then
			echo "$p$1"
			return 0
		fi
	done
	return 1
}

is_mips() {
	[ -f "$1" ] && [ "$(od -An -tx1 -j18 -N2 "$1" | tr -d ' ')" = 0800 ]
}

is_mips "$DIR/x7-frontend" ||
	skip "the size budget: no MIPS build (run tests/frontend/builds.sh with X7TEST_WORK set, or give X7_ARCH_MIPS_DIR)"
STRIP=$(tool strip) && READELF=$(tool readelf || command -v readelf) ||
	skip "the size budget: no MIPS strip"

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

# the compiler(s) whose code is in the frontend: sizes of two compilers
# are not comparable
toolchain=$("$READELF" -p .comment "$DIR/x7-frontend" |
	sed -n 's/^ *\[ *[0-9a-f]*\] *//p' | sort -u | paste -sd ';')

declare -A now
missing=0
for p in $PROGS; do
	if ! is_mips "$DIR/$p"; then
		# true whatever the compiler: said before the baseline's is
		# looked at, and before --update writes anything
		echo "FAIL: no MIPS $p in $DIR, where x7-frontend is: the build left it out, or PROGS in check-size.sh names a program that is gone"
		missing=1
		continue
	fi
	"$STRIP" -o "$tmp/$p" "$DIR/$p" || { echo "FAIL: strip $DIR/$p"; exit 1; }
	now[$p]=$(stat -c %s "$tmp/$p")
done
[ "$missing" = 0 ] || exit 1

if [ "${1:-}" = --update ]; then
	pct=$(awk '$1 == "percent" { print $2 }' "$BASE" 2>/dev/null)
	text=$(
		echo "# Stripped sizes in bytes of the frontend's MIPS programs, for check-size.sh"
		echo "# (how to refresh: its header). percent: the growth that warns."
		echo "percent ${pct:-3}"
		echo "toolchain $toolchain"
		for p in $PROGS; do
			echo "$p ${now[$p]}"
		done
	)
	# written beside it, then put in its place: never half a baseline
	new=$BASE.new.$$
	printf '%s\n' "$text" >"$new" && mv -f "$new" "$BASE" || {
		rm -f "$new"
		echo "FAIL: cannot write $BASE"
		exit 1
	}
	echo "ok: wrote $BASE"
	exit 0
fi

[ -f "$BASE" ] || { echo "FAIL: no $BASE (check-size.sh --update makes it)"; exit 1; }
pct=${X7_ARCH_SIZE_PCT:-$(awk '$1 == "percent" { print $2 }' "$BASE")}
case $pct in
'' | *[!0-9]*) echo "FAIL: $BASE: no whole number after 'percent'"; exit 1 ;;
esac
was_tc=$(sed -n 's/^toolchain //p' "$BASE")
[ "$was_tc" = "$toolchain" ] ||
	skip "the size budget: the baseline is from another compiler ($was_tc; this build: $toolchain)"

for p in $PROGS; do
	was=$(awk -v p="$p" '$1 == p { print $2 }' "$BASE")
	is=${now[$p]}
	case $was in
	'' | *[!0-9]*) echo "FAIL: $BASE: no size for $p"; exit 1 ;;
	esac
	if [ $(((is - was) * 100)) -gt $((was * pct)) ]; then
		echo "WARN: $p grew by more than $pct%: $was -> $is bytes (+$((is - was)))"
	else
		echo "ok: $p $is bytes (baseline $was, $((is - was)))"
	fi
done
exit 0
