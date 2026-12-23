#!/bin/bash
# guide-check - docs/MAKING-APPS.md against what is built:
#  - the files the guide shows are apps-samples/ byte for byte;
#  - the manifests pass x7-launch's own checker;
#  - the AI prompt names every x7ui command, x7ui.sh function, permission
#    and picker folder there is;
#  - the five-minute app runs through its dialogs with the PC build of
#    x7ui, under dash (and BusyBox sh when there is one), with the
#    buttons the guide gives;
#  - the C example compiles against libx7ui.a with x7ui.h alone, its
#    "make dist" folder holds the source and the licences, and it runs;
#  - mkicon.py's tests, its icon of the sample reproduced, the console's
#    reader taking it.
# Run alone or from run-tests.sh (which passes BIN, its test build).
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
GUIDE=$REPO/docs/MAKING-APPS.md
SAMPLES=$REPO/apps-samples
if [ -z "${X7TEST_WORK:-}" ]; then
	X7TEST_WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7tests.XXXXXX")
	export X7TEST_WORK
	[ "${X7TEST_KEEP:-0}" = 1 ] || trap 'rm -rf "$X7TEST_WORK"' EXIT
fi
G=$X7TEST_WORK/guide
rm -rf "$G"
mkdir -p "$G/logs" "$G/shots"
rc=0
ok() { echo "ok: $*"; }
bad() { echo "FAIL: $*"; rc=1; }

echo "== the guide's files are the samples =="
python3 - "$GUIDE" "$G/extract" <<'EOF'
import os, re, sys
text = open(sys.argv[1], encoding='utf-8').read()
out = sys.argv[2]
for m in re.finditer(r'<!-- (file: ([^ ]+)|ai-prompt) -->\n```[a-z]*\n(.*?)```',
                     text, re.S):
    name = m.group(2) or 'ai-prompt.txt'
    p = os.path.join(out, name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, 'w', encoding='utf-8').write(m.group(3))
    print('extracted', name)
EOF
for f in hello/app.conf hello/run.sh hello-c/main.c; do
	if cmp -s "$G/extract/$f" "$SAMPLES/$f"; then
		ok "the guide's $f is apps-samples/$f"
	else
		bad "the guide's $f differs from apps-samples/$f"
		diff "$G/extract/$f" "$SAMPLES/$f" | head -10
	fi
done
[ -s "$G/extract/ai-prompt.txt" ] && ok "the AI prompt block is there" ||
	bad "no AI prompt block"

echo "== the manifests pass x7-launch's checker =="
LAUNCH=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-launch-userapp.sh
python3 - "$LAUNCH" "$G/manifest.awk" <<'EOF'
import re, sys
s = open(sys.argv[1]).read()
m = re.search(r"ua_manifest\(\) \{.*?awk -v want=\"\$2\" '\n(.*?)\n\t\}' \"\$1\"", s, re.S)
open(sys.argv[2], 'w').write(m.group(1) + '\n}\n')
EOF
for app in hello hello-c; do
	res=$(LC_ALL=C awk -v want="$app" -f "$G/manifest.awk" "$SAMPLES/$app/app.conf")
	if [ "$(echo "$res" | head -1)" = ok ] &&
	   [ "$(echo "$res" | sed -n 9p)" = "display input" ]; then
		ok "$app/app.conf: ok, permissions display input"
	else
		bad "$app/app.conf: $(echo "$res" | head -1)"
	fi
done

echo "== the AI prompt covers what is built =="
P=$G/extract/ai-prompt.txt
cmds=$(sed -n 's/^static const char cmd_names\[\] = "\(.*\)"$/\1/p;s/^\t"\(progress.*\) ";$/\1/p' "$SRC/x7ui_main.c")
funcs=$(sed -n 's/^\([a-z]*\)() {.*/\1/p' "$SRC/x7ui.sh" | grep -v '^_')
perms=$(sed -n '/known = "/,/settings "/p' "$LAUNCH" |
	grep -oE '[a-z]+(\.[a-z]+)?' | grep -v '^known$')
folders=$(sed -n 's/^\t{ "\([a-z]*\)", "\/share.*/\1/p' "$SRC/x7ui_core.c")
missing=
for w in $cmds $funcs $perms $folders appdata; do
	grep -qw -- "$w" "$P" || missing="$missing $w"
done
n=$(echo $cmds $funcs $perms $folders | wc -w)
if [ -z "$missing" ] && [ "$n" -gt 40 ]; then
	ok "the prompt names all $n commands, functions, permissions and folders"
else
	bad "the prompt misses:$missing (of $n)"
fi
for w in 'POSIX' 'BusyBox' 'no bash' 'REPLACE it, never append' 'exit 0' \
	 'D-pad, A, B, X, Y, L1, R1, SELECT, START' 'No network' '$HOME' \
	 'GPL-3.0-or-later'; do
	grep -qF -- "$w" "$P" || bad "the prompt does not say \"$w\""
done
ok "the prompt's rules are there"

echo "== mkicon =="
python3 "$REPO/tools/apps/test_mkicon.py" >"$G/logs/mkicon.log" 2>&1 &&
	ok "test_mkicon.py: $(tail -1 "$G/logs/mkicon.log")" ||
	{ bad "test_mkicon.py"; grep -v '^ok' "$G/logs/mkicon.log"; }
python3 "$REPO/tools/apps/mkicon.py" "$SAMPLES/hello/icon.svg" \
	"$G/icon.x7i" >/dev/null &&
	cmp -s "$G/icon.x7i" "$SAMPLES/hello/icon.x7i" &&
	ok "apps-samples/hello/icon.x7i is mkicon.py's icon of icon.svg" ||
	bad "apps-samples/hello/icon.x7i is not what mkicon.py makes of icon.svg"

echo "== builds =="
python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" "$G/i18n_data.h" \
	>/dev/null || bad "gen.py"
LIBSRC=$(make -s --no-print-directory -C "$SRC" -f Makefile \
	-f <(printf 'p:\n\t@echo $(X7UI_LIB_SOURCES)\n') p | tr ' ' '\n' |
	sed "s|^|$SRC/|")
if [ -z "${BIN:-}" ]; then
	BIN=$G/x7ui-test
	gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS \
		-I"$SRC" -I"$G" -o "$BIN" "$SRC/x7ui_main.c" $LIBSRC -lm ||
		bad "the x7ui test build"
fi
gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS -Wall \
	-Wextra -Werror -I"$SRC" -I"$G" -o "$G/hello-c-test" \
	"$SAMPLES/hello-c/main.c" $LIBSRC -lm 2>"$G/logs/hello-c.log" &&
	ok "hello-c: the test build" || { bad "hello-c test build"; head "$G/logs/hello-c.log"; }
# the library as the SDK has it, and the C app against it with the header
# alone (make's own targets, in a copy)
MK=$G/mk
S=$G/sdk	# a sysroot as the SDK has it: install-sdk's
mkdir -p "$MK"
cp "$SRC"/* "$MK"/ 2>/dev/null
rm -f "$MK/i18n_data.h"
if make -s -C "$MK" I18N_DIR="$REPO/assets/i18n" \
    I18N_GEN="$REPO/tools/i18n/gen.py" X7_LICENSE="$REPO/LICENSE" \
    DESTDIR="$S" PREFIX=/usr install-sdk >"$G/logs/make.log" 2>&1; then
	for f in lib/libx7ui.a include/x7ui.h share/x7ui/licenses/GPL-3.0.txt \
		 share/x7ui/licenses/OFL-Roboto.txt \
		 share/x7ui/licenses/OFL-NotoSansSC.txt \
		 share/x7ui/licenses/OFL-NotoSansJP.txt \
		 share/x7ui/licenses/OFL-NotoSansArabic.txt \
		 share/x7ui/licenses/OFL-NotoSansThai.txt; do
		[ -f "$S/usr/$f" ] || bad "install-sdk put no usr/$f"
	done
	cmp -s "$S/usr/share/x7ui/licenses/GPL-3.0.txt" "$REPO/LICENSE" &&
		ok "install-sdk: libx7ui.a, x7ui.h, the GPL and the OFL texts" ||
		bad "install-sdk's GPL-3.0.txt is not the repository's LICENSE"
	cp -r "$SAMPLES/hello-c" "$G/hello-c"
	if make -s -C "$G/hello-c" CC=gcc STRIP=strip SYSROOT="$S" \
	    CFLAGS="-O2 -Wall -Wextra -Werror -I$S/usr/include -L$S/usr/lib" \
	    dist >"$G/logs/dist.log" 2>&1; then
		ok "hello-c: make dist against the sysroot's libx7ui.a and x7ui.h alone"
		for f in app.conf bin/hello-c source/main.c source/Makefile \
			 LICENSES/GPL-3.0.txt LICENSES/OFL-Roboto.txt \
			 LICENSES/OFL-NotoSansSC.txt LICENSES/OFL-NotoSansJP.txt \
			 LICENSES/OFL-NotoSansArabic.txt \
			 LICENSES/OFL-NotoSansThai.txt; do
			[ -f "$G/hello-c/dist/hello-c/$f" ] ||
				bad "hello-c's dist folder has no $f"
		done
		ok "hello-c's dist folder: binary, source, GPL and OFL notices"
	else
		bad "hello-c: make dist"; tail "$G/logs/dist.log"
	fi
else
	bad "make install-sdk"; tail "$G/logs/make.log"
fi

# a fake console: a screen (dev/fb0), the fonts
R=$G/root
mkdir -p "$R/dev" "$R/usr/share/x7game/frontend/fonts" "$R/share/system"
python3 -c 'import sys; sys.stdout.buffer.write(b"\x00\x00" * 640 * 960)' \
	>"$R/dev/fb0"
cp "$REPO/assets/i18n/fonts/"*.x7f "$R/usr/share/x7game/frontend/fonts/"
env X7FE_ROOT="$R" X7FE_SCRIPT=A ASAN_OPTIONS=detect_leaks=1 "$BIN" image \
	--file "$SAMPLES/hello/icon.x7i" >/dev/null 2>"$G/logs/image.err" &&
	ok "x7ui shows the sample's icon.x7i (the console's reader takes it)" ||
	bad "x7ui image refused icon.x7i"

echo "== the five-minute app =="
# every x7ui the app starts takes the next line of steps as its buttons
cat >"$G/step.sh" <<EOF
#!/bin/sh
n=\$(cat "$G/steps.n" 2>/dev/null || echo 0)
n=\$((n + 1))
echo \$n >"$G/steps.n"
X7FE_SCRIPT=\$(sed -n "\${n}p" "$G/steps") exec "$BIN" "\$@"
EOF
chmod +x "$G/step.sh"
sed "s#/usr/share/x7game/x7ui.sh#$SRC/x7ui.sh#" "$SAMPLES/hello/run.sh" \
	>"$G/run-pc.sh"
SHELLS="dash"
# the console's shell: tests/lib/common.sh's choice (X7_BUSYBOX, empty when
# there is none or the one found ignores the PATH: X7_BUSYBOX_IGNORED)
. "$REPO/tests/lib/common.sh"
if [ -n "${X7_BUSYBOX:-}" ]; then
	SHELLS="$SHELLS busybox"
else
	echo "SKIP: the hello app under BusyBox sh (${X7_BUSYBOX_IGNORED:+$X7_BUSYBOX_IGNORED ignores the PATH; }no usable BusyBox: X7_BUSYBOX)"
fi
# hello <tag> <exit> <steps...>: one run with a fresh step counter
hello() {
	local tag=$1 want=$2 sh got
	shift 2
	printf '%s\n' "$@" >"$G/steps"
	for sh in $SHELLS; do
		rm -f "$G/steps.n"
		if [ "$sh" = busybox ]; then
			set -- "$X7_BUSYBOX" sh
		else
			set -- dash
		fi
		env X7UI="$G/step.sh" HOME="$G/home" X7FE_ROOT="$R" \
		    X7FE_OUT="$G/shots" ASAN_OPTIONS=detect_leaks=1 \
		    "$@" "$G/run-pc.sh" >"$G/logs/$tag-$sh.out" \
		    2>"$G/logs/$tag-$sh.err"
		got=$?
		if [ "$got" = "$want" ] &&
		   ! grep -qE 'Sanitizer|runtime error' "$G/logs/$tag-$sh.err"; then
			ok "hello ($sh) $tag: exit $got"
		else
			bad "hello ($sh) $tag: exit $got, wanted $want"
			tail -3 "$G/logs/$tag-$sh.err"
		fi
	done
}
# the guide's own buttons (section 10): "Ann" typed, hello said, quit
GUIDE_STEPS="X,D,D,A,D,R,R,R,R,R,R,A,A,ST"
grep -qx "$GUIDE_STEPS" "$GUIDE" && ok "the guide shows these buttons" ||
	bad "the guide's PC example has other buttons"
for sh in $SHELLS; do
	rm -rf "$G/home"; mkdir -p "$G/home"
	SHELLS=$sh hello "first-run" 0 "$GUIDE_STEPS" "A" "A" "D,D,A"
	[ "$(cat "$G/home/name.txt" 2>/dev/null)" = Ann ] &&
		ok "hello ($sh): name.txt holds Ann" ||
		bad "hello ($sh): name.txt is \"$(cat "$G/home/name.txt" 2>/dev/null)\""
	# known: straight to the menu; forget, yes, the toast, gone
	SHELLS=$sh hello "forget" 0 "D,A" "R,A" ""
	[ ! -e "$G/home/name.txt" ] && ok "hello ($sh): forgotten" ||
		bad "hello ($sh): name.txt still there"
	# B on the keyboard with nothing typed: the app leaves, writes nothing
	SHELLS=$sh hello "cancel" 0 "B"
	[ ! -e "$G/home/name.txt" ] && ok "hello ($sh): cancel writes nothing" ||
		bad "hello ($sh): cancel wrote name.txt"
	# Done with nothing typed: "friend"
	SHELLS=$sh hello "friend" 0 "ST" "D,D,A"
	[ "$(cat "$G/home/name.txt" 2>/dev/null)" = friend ] &&
		ok "hello ($sh): an empty name is friend" ||
		bad "hello ($sh): empty name gave \"$(cat "$G/home/name.txt")\""
	rm -f "$G/home/name.txt"
done
for sh in $SHELLS; do
	if [ "$sh" = busybox ]; then
		"$X7_BUSYBOX" sh -n "$SAMPLES/hello/run.sh"
	else
		dash -n "$SAMPLES/hello/run.sh"
	fi && ok "run.sh: $sh -n" || bad "run.sh: $sh -n"
done

echo "== the C example, run =="
mkdir -p "$G/home-c"
env HOME="$G/home-c" X7FE_ROOT="$R" X7FE_OUT="$G/shots" \
    ASAN_OPTIONS=detect_leaks=1 \
    X7FE_SCRIPT="A,A,ST,w100,shello-c,A,D,D,A" "$G/hello-c-test" \
    >"$G/logs/hello-c.out" 2>"$G/logs/hello-c.err"
got=$?
if [ "$got" = 0 ] && [ "$(cat "$G/home-c/name.txt" 2>/dev/null)" = 1 ] &&
   ! grep -qE 'Sanitizer|runtime error' "$G/logs/hello-c.err"; then
	ok "hello-c: menu, keyboard, its own screen, quit (exit 0, name kept)"
else
	bad "hello-c: exit $got, name \"$(cat "$G/home-c/name.txt" 2>/dev/null)\""
	tail -3 "$G/logs/hello-c.err"
fi
python3 "$HERE/xucheck.py" "$G/shots/hello-c.ppm" "200,170=D9D9D9" \
	"5,5=FFFFFF" && ok "hello-c's own screen drawn" || bad "hello-c's screen"

echo "== guide-check: $([ $rc -eq 0 ] && echo PASS || echo FAIL) =="
exit $rc
