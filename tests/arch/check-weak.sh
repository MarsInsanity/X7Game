#!/bin/bash
# check-weak - no weak function in the frontend's programs, and the table of
# hooks that took their place is whole. A weak reference that no file
# defines links as nothing: rename a function or drop a file from the
# Makefile and nothing fails to compile, the call just never happens. The
# shared files call what only some programs have through a table of plain
# pointers instead (hooktab.h), which each main() sets. So:
#   sources   the only weak symbols are the two counters of perf.h and
#             movelog.h (one definition wherever the header is included);
#             x7-frontend's main() sets the table before anything else;
#             every hook is decided for every program (DECIDED below)
#   programs  x7-frontend, x7ui, x7-files and libx7ui.a hold no other weak
#             symbol, defined or not; libx7ui.a refers to nothing of the
#             frontend's by a name without x7ui__ (an app's own function of
#             that name would be called)
#   table     in a headless x7-frontend every hook is set, and to the
#             function of its own name (two hooks of one type swapped would
#             compile)
#
# check-weak.sh --table <headless program> [hook...]: the table alone; with
# names, those are set and every other one is NULL (tests/frontend/builds.sh
# and tests/files ask it)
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

# Every hook of the table, and what x7-files and x7ui do with it: set, or
# NULL on purpose (the reasons are in their main()). x7-frontend sets all of
# them. libx7ui.a sets none itself, so an app that links it has x7ui's
# column. A new hook fails here until it has its line: a hook nobody
# decided about is NULL, and its calls are skipped without a word.
#	hook		x7-files	x7ui
DECIDED="
	theme_follow	NULL		NULL
	i18n_follow	NULL		NULL
	screen_id	NULL		NULL
	sec_press	set		NULL
	devopts_set	NULL		NULL
	sec_init	set		NULL
	usbx_manual	NULL		NULL
	thumb_job	NULL		NULL
"

# the weak counters: data, never a function
DATA="x7pf x7mv"

rc=0
fail() {
	echo "FAIL: $*"
	rc=1
}

# ------------------------------------------------------- reading a binary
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

# check_table <headless program> [hook...]: the hooks named (none: all) are
# set, each to the function of its own name, and the others are NULL. The
# program says where each points, counted from hooktab_dump(); its symbols
# say what is there
check_table() {
	local bin=$1 want=" ${*:2} " tsyms zero base name at there n=0 set=0 bad=0

	tsyms=$(nm "$bin" 2>/dev/null)
	zero=$(awk '$3 == "hooktab_dump" { print $1; exit }' <<<"$tsyms")
	if [ -z "$zero" ]; then
		fail "$bin: no hooktab_dump() in its symbols (stripped, or not a headless build)"
		return
	fi
	base=$((16#$zero))
	while read -r name at; do
		n=$((n + 1))
		if [ "$want" != "  " ] && [[ $want != *" $name "* ]]; then
			[ "$at" = NULL ] && continue
			fail "$bin: the hook $name is set, and this program leaves it NULL on purpose"
			bad=1
			continue
		fi
		if [ "$at" = NULL ]; then
			fail "$bin: the hook $name is NULL: its calls do nothing"
			bad=1
			continue
		fi
		there=$(awk -v a="$(printf "%0${#zero}x" $((base + at)))" \
			'$1 == a { print $3 }' <<<"$tsyms")
		if ! grep -qxF -- "$name" <<<"$there"; then
			fail "$bin: the hook $name points to ${there:-no function}"
			bad=1
			continue
		fi
		set=$((set + 1))
	done < <(X7FE_HOOKS=1 ASAN_OPTIONS=detect_leaks=0 "$bin" 2>&1 |
		sed -nE 's/^x7fe: hook ([a-z0-9_]+) (NULL|-?[0-9]+)$/\1 \2/p')
	if [ "$n" = 0 ]; then
		fail "$bin: it does not say its hooks (X7FE_HOOKS)"
	elif [ "$want" != "  " ] && [ "$set" != $(($# - 1)) ]; then
		fail "$bin: $set hooks right, wanted:${want% }"
	elif [ "$bad" = 0 ]; then
		echo "ok: $bin: $set of $n hooks are set, each to its own function"
	fi
}

if [ "${1:-}" = --table ]; then
	[ -f "${2:-}" ] || { echo "FAIL: --table ${2:-}: no such program"; exit 1; }
	check_table "${@:2}"
	exit $rc
fi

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

# the table: each hook of the struct has its line in DECIDED, and the
# sources set what the lines say
before=$rc
code_of() {	# code_of <file>: its lines but a comment's
	grep -vE '^[[:space:]]*(/\*|\*|//)' "$SRC/$1"
}
fields=$(sed -n '/^struct hooktab {/,/^};/s/^.*(\*\([a-z0-9_]*\))(.*$/\1/p' "$SRC/hooktab.h")
decided=$(awk 'NF { print $1 }' <<<"$DECIDED")
[ -n "$fields" ] || fail "hooktab.h: no hooks to read in struct hooktab"
for name in $(sort <<<"$fields" | comm -23 - <(sort <<<"$decided")); do
	fail "the hook $name is new: decide what x7-files and x7ui do with it, and say so in check-weak.sh (DECIDED)"
done
for name in $(sort <<<"$fields" | comm -13 - <(sort <<<"$decided")); do
	fail "the hook $name is not in hooktab.h any more: take it out of check-weak.sh (DECIDED)"
done
for name in $fields; do
	code_of hooks.c | grep -qE "^[[:space:]]*\.$name = $name,\$" ||
		fail "hooks.c: x7-frontend does not set the hook $name to $name()"
done
# decide <file> <DECIDED's column>
decide() {
	local file=$1 name want is
	while read -r name want; do
		is=NULL
		code_of "$file" |
			grep -qE "x7ui__hooks\.$name[[:space:]]*=([^=]|\$)" && is=set
		[ "$is" = "$want" ] ||
			fail "$file: the hook $name is $is, and check-weak.sh says $want (DECIDED)"
	done < <(awk -v c="$2" 'NF { print $1, $c }' <<<"$DECIDED")
}
decide x7files.c 2
decide x7ui_main.c 3
# nobody else writes it: a file of libx7ui.a that did would set it for every
# app. (hooktab.c's own two lines, the definition and the dump, are known)
for f in "$SRC"/*.c "$SRC"/*.h; do
	f=${f##*/}
	case $f in
	hooks.c) continue ;;
	x7files.c | x7ui_main.c) write='x7ui__hooks[[:space:]]*=([^=]|$)|&[[:space:]]*x7ui__hooks' ;;
	*) write='x7ui__hooks(\.[a-z0-9_]+)?[[:space:]]*=([^=]|$)|&[[:space:]]*x7ui__hooks' ;;
	esac
	line=$(code_of "$f" | grep -E "$write" |
		grep -vxF '	memcpy(fn, &x7ui__hooks, sizeof(fn));')
	[ -z "$line" ] ||
		fail "$f writes the table of hooks, which each program's main() alone sets: $line"
done
[ "$rc" = "$before" ] && echo "ok: all $(wc -l <<<"$fields") hooks are decided: x7-frontend sets each, x7-files $(awk '$2 == "set"' <<<"$DECIDED" | wc -l), x7ui and libx7ui.a $(awk '$3 == "set"' <<<"$DECIDED" | wc -l)"

# ------------------------------------------------------ the built programs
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
