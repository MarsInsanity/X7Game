#!/bin/bash
# check-weak - no weak function in the frontend's programs, and the table of
# hooks that took their place is whole. A weak reference that no file
# defines links as nothing: rename a function or drop a file from the
# Makefile and nothing fails to compile, the call just never happens. The
# shared files call what only some programs have through a table of plain
# pointers instead (hooktab.h), which each main() sets. So:
#   sources   the only weak symbols are the two counters of perf.h and
#             movelog.h (one definition wherever the header is included);
#             x7-frontend's main() sets the table before anything else
#   programs  x7-frontend, x7ui, x7-files and libx7ui.a hold no other weak
#             symbol, defined or not; libx7ui.a refers to nothing of the
#             frontend's by a name without x7ui__ (an app's own function of
#             that name would be called)
#   table     a headless x7-frontend says it has set every hook
#             (tests/frontend/builds.sh asks its own build the same)
#
# It builds nothing. Binaries, unstripped:
#   X7_ARCH_FE       an x7-frontend (the console's or a headless one); else
#                    $X7TEST_WORK's, as tests/frontend/builds.sh
#                    (buildsrc/, MIPS), x7ui/run-tests.sh (x7ui/mk/, this
#                    PC's, left only where there is no MIPS compiler) and
#                    pages.sh (frontend/, headless) leave them
#   X7_ARCH_X7UI, X7_ARCH_X7FILES, X7_ARCH_LIBX7UI
#                    else the ones beside the first frontend found: the
#                    MIPS build's, or without a MIPS compiler this PC's
#   X7_ARCH_NM       the nm to use (else one that fits the binary)
# X7_SRC: other frontend sources, as for the other suites.
set -o pipefail	# a check whose awk dies must not pass
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}

# the weak counters: data, never a function
DATA="x7pf x7mv"

rc=0
fail() {
	echo "FAIL: $*"
	rc=1
}

# ------------------------------------------------------------- the sources
declared=
while IFS= read -r line; do
	name=$(sed -nE 's/^__attribute__\(\(weak\)\) struct [a-z0-9_]+ ([a-z0-9_]+);$/\1/p' <<<"$line")
	case " $DATA " in
	*" ${name:-?} "*) declared="$declared $name" ;;
	*) fail "a weak symbol: call through the table of hooks instead (hooktab.h): $line" ;;
	esac
# (lines of code only: not the ones of a comment)
done < <(grep -hE '__attribute__ *\(\( *(__)?weak|#[[:space:]]*pragma[[:space:]]+weak|\b__weak\b' \
	"$SRC"/*.c "$SRC"/*.h | grep -vE '^[[:space:]]*(/\*|\*|//)')
for name in $DATA; do
	case " $declared " in
	*" $name "*) ;;
	*) fail "$name is not declared weak any more: take it out of check-weak.sh" ;;
	esac
done
[ "$rc" = 0 ] && echo "ok: the sources' weak symbols are the two counters"

# the first statement of x7-frontend's main(), comments aside
first=$(awk '/^int main\(void\)/ { on = 1; next }
	!on || /^{/ { next }
	/^[ \t]*\/\*/ { c = 1 }
	c { if (/\*\//) c = 0; next }
	NF { sub(/^[ \t]+/, ""); print; exit }' "$SRC/main.c")
if [ "$first" = "hooks_set();" ]; then
	echo "ok: x7-frontend's main() sets the hooks before anything else"
else
	fail "main.c: main() starts with '$first', not hooks_set(): a press or child mode could come before the hooks"
fi

# ------------------------------------------------------------ the binaries
# nm_of <file>: its symbols, with an nm that reads its machine
nm_of() {
	local n
	if [ -n "${X7_ARCH_NM:-}" ]; then
		"$X7_ARCH_NM" "$1"
		return
	fi
	# e_machine 8: MIPS (a plain PC nm does not read it)
	if [ "$(od -An -tx1 -j18 -N2 "$1" | tr -d ' ')" = 0800 ] ||
	    [[ $1 == *.a ]]; then
		for n in mipsel-linux-gnu-nm mipsel-buildroot-linux-gnu-nm \
		    mipsel-linux-nm; do
			if command -v "$n" >/dev/null 2>&1; then
				# (an archive of the PC's own objects: plain nm)
				"$n" "$1" 2>/dev/null && return
			fi
		done
	fi
	nm "$1"
}

# weak_of <symbols>: the weak ones, defined or not, without the toolchain's
# own (reserved names, _..., the C library's name@version, data_start) and
# the two counters, which libx7ui.a renames
weak_of() {
	awk -v data="$DATA" 'BEGIN {
		n = split(data, d, " ")
		for (i = 1; i <= n; i++)
			ok[d[i]] = ok["x7ui__" d[i]] = 1
	}
	NF >= 2 && $(NF - 1) ~ /^[wWvV]$/ && $NF !~ /^_|@/ && $NF != "data_start" {
		t = $(NF - 1)
		if (!(t == "V" && $NF in ok))
			print $NF "(" t ")"
	}' <<<"$1" | sort -u
}

# check_bin <file>: its symbols in $syms, and no weak one of ours
check_bin() {
	local bin=$1 left
	if ! syms=$(nm_of "$bin" 2>&1) || ! grep -qE ' [Tt] ' <<<"$syms"; then
		fail "$bin: no symbols to read (stripped, or no nm for it)"
		return 1
	fi
	if ! left=$(weak_of "$syms" | tr '\n' ' '); then
		fail "$bin: its symbols could not be read"
		return 1
	fi
	if [ -n "$left" ]; then
		fail "$bin: weak symbols of ours: $left"
		return 1
	fi
	echo "ok: $bin: no weak symbol of ours"
}

# check_table <file>: a headless x7-frontend says which hooks it has set
check_table() {
	local out
	if out=$(X7FE_HOOKS=1 ASAN_OPTIONS=detect_leaks=0 "$1" 2>&1) &&
	    grep -q '^x7fe: hook ' <<<"$out" && ! grep -q ' NULL$' <<<"$out"; then
		echo "ok: $1: all $(grep -c '^x7fe: hook ' <<<"$out") hooks are set"
	else
		fail "$1: the table of hooks is not whole:"
		echo "$out"
	fi
}

fes=()
if [ -n "${X7_ARCH_FE:-}" ]; then
	if [ -f "$X7_ARCH_FE" ]; then
		fes=("$X7_ARCH_FE")
	else
		fail "X7_ARCH_FE=$X7_ARCH_FE: no such file"
		exit 1
	fi
elif [ -n "${X7TEST_WORK:-}" ]; then
	for f in "$X7TEST_WORK/buildsrc/x7-frontend" \
	    "$X7TEST_WORK/x7ui/mk/x7-frontend" \
	    "$X7TEST_WORK/frontend/x7-frontend"; do
		[ -f "$f" ] && fes+=("$f")
	done
fi
if [ ${#fes[@]} = 0 ]; then
	echo "SKIP: the weak symbols of a built frontend: give X7_ARCH_FE=<unstripped x7-frontend>, or the X7TEST_WORK in which tests/frontend/builds.sh or pages.sh ran"
	exit $rc
fi
ours=
for f in "${fes[@]}"; do
	check_bin "$f" || continue
	# the frontend's own global names (its files'), for the library
	[ -n "$ours" ] || ours=$(awk 'NF == 3 && $2 ~ /^[A-Z]$/ && $3 !~ /^_|@/ { print $3 }' \
		<<<"$syms" | sort -u)
	# (only the test build knows the variable, and it alone is run)
	if grep -qa X7FE_HOOKS "$f"; then
		check_table "$f"
	else
		echo "note: $f is a console build: its table is not asked, a headless one's is"
	fi
done

dir=$(dirname "${fes[0]}")
kit=0
for f in "${X7_ARCH_X7UI:-$dir/x7ui}" "${X7_ARCH_X7FILES:-$dir/x7-files}"; do
	if [ -f "$f" ]; then
		check_bin "$f"
		kit=$((kit + 1))
	fi
done
f=${X7_ARCH_LIBX7UI:-$dir/libx7ui.a}
if [ -f "$f" ]; then
	kit=$((kit + 1))
	if check_bin "$f"; then
		if ! leak=$(awk 'NF >= 2 && $(NF - 1) ~ /^[Uwv]$/ { print $NF }' \
		    <<<"$syms" | sort -u | comm -12 - <(echo "$ours") |
		    tr '\n' ' '); then
			fail "$f: its symbols could not be read"
		elif [ -z "$ours" ]; then
			fail "$f: no frontend names to hold it against"
		elif [ -n "$leak" ]; then
			fail "$f: refers to the frontend's $leak- without x7ui__"
		else
			echo "ok: $f: refers to no name of the frontend's outside x7ui__"
		fi
	fi
fi
[ "$kit" = 3 ] || echo "SKIP: $((3 - kit)) of x7ui, x7-files and libx7ui.a are not beside $dir/x7-frontend (X7_ARCH_X7UI, X7_ARCH_X7FILES, X7_ARCH_LIBX7UI)"
exit $rc
