#!/bin/bash
# self-weak - check-weak.sh's own test: a copy of the frontend's sources with
# one mistake at a time, and the check has to say each. The rules that read
# the sources, that is; the ones that read a built program (its symbols, where
# each hook points) need a build and are not tried here.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
W=$(mktemp -d) || exit 1
trap 'rm -rf "$W"' EXIT
rc=0

check() {	# the check over the copy, with no built program to read
	env -u X7TEST_WORK -u X7_ARCH_FE X7_SRC="$W/src" \
		bash "$HERE/check-weak.sh" 2>&1
}
fresh() {
	rm -rf "$W/src"
	mkdir "$W/src" && cp "$SRC"/*.c "$SRC"/*.h "$W/src/"
}

# try <the mistake> <what the check must say> <file> <sed script>
try() {
	local what=$1 want=$2 file=$3 out st
	fresh
	sed -i "$4" "$W/src/$file"
	if cmp -s "$SRC/$file" "$W/src/$file"; then
		echo "FAIL: $what: the mistake did not go into $file (update self-weak.sh)"
		rc=1
		return
	fi
	out=$(check)
	st=$?
	if [ "$st" != 0 ] && grep -qE "^FAIL: .*$want" <<<"$out"; then
		echo "ok: said: $what"
	else
		echo "FAIL: not said: $what (exit $st)"
		sed 's/^/	/' <<<"$out"
		rc=1
	fi
}

fresh
if out=$(check); then
	echo "ok: the sources as they are pass"
else
	echo "FAIL: the sources as they are do not pass:"
	sed 's/^/	/' <<<"$out"
	rc=1
fi
try "a weak function" 'a weak symbol: .*newthing' theme.c \
	'$a extern int newthing(void) __attribute__((weak));'
try "a third weak counter" 'a weak symbol: .*x7new' perf.h \
	'$a __attribute__((weak)) struct x7new x7new;'
try "a counter that is weak no more" 'x7mv is not declared weak' movelog.h \
	's/^__attribute__((weak)) struct x7mv/struct x7mv/'
try "main() without hooks_set()" 'main\(\) starts with' main.c \
	'/^	hooks_set();$/d'
try "main() that sets the hooks late" 'main\(\) starts with' main.c \
	'/^	hooks_set();$/d; s/^	signal(SIGCHLD, SIG_DFL);$/&\n	hooks_set();/'
try "a new hook nobody decided about" 'the hook another is new' hooktab.h \
	's/^	int (\*sec_init)(void);$/&\n	int (*another)(void);/'
try "a hook gone from the struct" 'thumb_job is not in hooktab.h' hooktab.h \
	'/(\*thumb_job)/d'
try "a hook x7-frontend leaves out" 'does not set the hook devopts_set' \
	hooks.c '/\.devopts_set = /d'
try "two hooks swapped in x7-frontend" 'does not set the hook usbx_manual' \
	hooks.c 's/= i18n_follow,/= TMP,/; s/= usbx_manual,/= i18n_follow,/; s/= TMP,/= usbx_manual,/'
try "a hook x7-files leaves out" 'x7files.c: the hook sec_press is NULL' \
	x7files.c '/x7ui__hooks\.sec_press = /d'
try "a hook x7-files should not set" 'x7files.c: the hook screen_id is set' \
	x7files.c 's/^	x7ui__hooks\.sec_init = .*/&\n	x7ui__hooks.screen_id = my_screen;/'
try "a hook set in x7ui" 'x7ui_main.c: the hook sec_press is set' \
	x7ui_main.c 's/^	catch_signals();$/&\n	x7ui__hooks.sec_press = my_press;/'
try "a hook set inside libx7ui.a" 'x7ui_core.c writes the table' \
	x7ui_core.c 's/^	input_open_raw();$/&\n	x7ui__hooks.sec_press = my_press;/'
try "a table that does not start empty" 'hooktab.c writes the table' \
	hooktab.c 's/^struct hooktab x7ui__hooks;$/struct hooktab x7ui__hooks = { 0 };/'
exit $rc
