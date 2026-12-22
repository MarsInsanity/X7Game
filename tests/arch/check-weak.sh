#!/bin/bash
# check-weak - the frontend's weak symbols. A weak reference that no file
# defines links as nothing: rename a function or drop a file from the
# Makefile and nothing fails to compile, the call just never happens. So, on
# a built frontend (nm): no weak symbol is left unresolved, the strong hooks
# of hooks.c win over the weak no-ops, and every function the frontend
# refers to weakly is there. x7ui, x7-files and libx7ui.a, built without
# some of the frontend's files, may leave only the references named below.
# The sources are checked too: a new weak symbol has to be named here.
#
# It builds nothing. Binaries, unstripped:
#   X7_ARCH_FE       an x7-frontend (the console's or a headless one); else
#                    $X7TEST_WORK's, as tests/frontend/builds.sh
#                    (buildsrc/, MIPS) and pages.sh (frontend/) leave them
#   X7_ARCH_X7UI, X7_ARCH_X7FILES, X7_ARCH_LIBX7UI
#                    else the ones beside that frontend
#   X7_ARCH_NM       the nm to use (else one that fits the binary)
# X7_SRC: other frontend sources, as for the other suites.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}

# weak no-ops in theme.c, i18n.c, ripple.c; hooks.c's must win
HOOKS="theme_follow i18n_follow screen_id"
# weak references (input.c, security.c): the frontend has all of them
REFS="usbx_manual thumb_job sec_init sec_press devopts_set"
# weak counters (perf.h, movelog.h): defined wherever they are used
DATA="x7pf x7mv"
# what each of the other programs is built without
X7UI_MAY="usbx_manual thumb_job sec_init sec_press"
X7FILES_MAY="usbx_manual thumb_job devopts_set"

rc=0
fail() {
	echo "FAIL: $*"
	rc=1
}

# ------------------------------------------------------------- the sources
declared=
while IFS= read -r line; do
	decl=${line//__attribute__((weak))/}
	case $decl in
	*'('*) name=$(sed -E 's/^([^(]*[^A-Za-z0-9_])?([A-Za-z0-9_]+)[[:space:]]*\(.*/\2/' <<<"$decl") ;;
	*) name=$(sed -E 's/.*[^A-Za-z0-9_]([A-Za-z0-9_]+)[[:space:]]*;.*/\1/' <<<"$decl") ;;
	esac
	case " $HOOKS $REFS $DATA " in
	*" $name "*) declared="$declared $name" ;;
	*) fail "a weak symbol check-weak.sh does not know, name it there (hooks, references or data): $line" ;;
	esac
# (lines of code only: not the ones of a comment)
done < <(grep -hE '__attribute__ *\(\( *(__)?weak|#[[:space:]]*pragma[[:space:]]+weak|\b__weak\b' \
	"$SRC"/*.c "$SRC"/*.h | grep -vE '^[[:space:]]*(/\*|\*|//)')
for name in $HOOKS $REFS $DATA; do
	case " $declared " in
	*" $name "*) ;;
	*) fail "$name is not declared weak any more: take it out of check-weak.sh" ;;
	esac
done
[ "$rc" = 0 ] && echo "ok: the sources' weak symbols are the known ones"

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

# unresolved <symbols>: the weak references nothing defines, without the
# toolchain's own (all of them reserved names, _...)
unresolved() {
	awk 'NF == 2 && ($1 == "w" || $1 == "v") && $2 !~ /^_/ { sub(/@.*/, "", $2); print $2 }' \
		<<<"$1" | sort -u
}

# type_of <symbols> <name>: nm's letter for it, empty when it is not there
type_of() {
	awk -v n="$2" '$NF == n { print $(NF - 1); exit }' <<<"$1"
}

check_fe() {
	local bin=$1 syms name t before=$rc ok=1
	if ! syms=$(nm_of "$bin" 2>&1) || [ -z "$(type_of "$syms" main)" ]; then
		fail "$bin: no symbols to read (stripped, or no nm for it)"
		return
	fi
	for name in $(unresolved "$syms"); do
		fail "$bin: the weak reference $name is unresolved: its calls do nothing"
		ok=0
	done
	for name in $HOOKS; do
		t=$(type_of "$syms" "$name")
		if [ "$t" != T ]; then
			fail "$bin: $name is '${t:-missing}', not hooks.c's strong one (T)"
			ok=0
		fi
	done
	for name in $REFS; do
		t=$(type_of "$syms" "$name")
		if [ "$t" != T ]; then
			fail "$bin: $name is '${t:-missing}', not a function of the frontend (T)"
			ok=0
		fi
	done
	[ "$ok" = 1 ] && echo "ok: $bin: no unresolved weak reference, hooks.c's hooks win"
}

# check_kit <file> <what it may leave unresolved>
check_kit() {
	local bin=$1 may=" $2 " syms name ok=1 left=
	if ! syms=$(nm_of "$bin" 2>&1) || [ -z "$(grep -E ' [Tt] ' <<<"$syms")" ]; then
		fail "$bin: no symbols to read (stripped, or no nm for it)"
		return
	fi
	for name in $(unresolved "$syms"); do
		case $may in
		*" $name "*) left="$left $name" ;;
		*)
			fail "$bin: the weak reference $name is unresolved, and it is not one this program is built without"
			ok=0
			;;
		esac
	done
	[ "$ok" = 1 ] && echo "ok: $bin: unresolved only as meant (${left# })"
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
	    "$X7TEST_WORK/frontend/x7-frontend"; do
		[ -f "$f" ] && fes+=("$f")
	done
fi
if [ ${#fes[@]} = 0 ]; then
	echo "SKIP: the weak symbols of a built frontend: give X7_ARCH_FE=<unstripped x7-frontend>, or the X7TEST_WORK in which tests/frontend/builds.sh or pages.sh ran"
	exit $rc
fi
for f in "${fes[@]}"; do
	check_fe "$f"
done

dir=$(dirname "${fes[0]}")
kit=0
for spec in "${X7_ARCH_X7UI:-$dir/x7ui}|$X7UI_MAY" \
    "${X7_ARCH_X7FILES:-$dir/x7-files}|$X7FILES_MAY" \
    "${X7_ARCH_LIBX7UI:-$dir/libx7ui.a}|$X7UI_MAY"; do
	f=${spec%%|*}
	if [ -f "$f" ]; then
		check_kit "$f" "${spec#*|}"
		kit=$((kit + 1))
	fi
done
[ "$kit" = 3 ] || echo "SKIP: $((3 - kit)) of x7ui, x7-files and libx7ui.a are not beside $dir/x7-frontend (X7_ARCH_X7UI, X7_ARCH_X7FILES, X7_ARCH_LIBX7UI)"
exit $rc
