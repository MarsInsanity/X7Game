#!/bin/bash
# run-tests - x7ui and libx7ui.a:
#  - the test build (X7_HEADLESS, ASan + UBSan, strict warnings at zero),
#    every file once more with extra warnings (host, device code, MIPS);
#  - the Makefile's own targets in a copy of the sources: libx7ui.a
#    exports nothing but x7ui_*, a C app links against it with x7ui.h
#    alone; the MIPS build and its sizes; the start-up time on this PC;
#  - every command, driven by a script of buttons (X7FE_SCRIPT, as the
#    frontend's tests are) over a fake screen: the exit codes, the answer
#    on stdout, the screen put back byte for byte, snapshots XU-* in the
#    light and the dark theme with pixel checks;
#  - the C API sample (capp.c) and a shell app on x7ui.sh (sample-app/).
# Nothing is written inside the repository.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
. "$REPO/tests/lib/common.sh"
x7_work_init
XU=$X7TEST_WORK/x7ui
LOG=$XU/logs
OUT=$XU/shots
GEN=$XU/gen
BIN=$XU/x7ui-test
rc=0
rm -rf "$XU"
mkdir -p "$LOG" "$OUT" "$GEN"

ok() { echo "ok: $*"; }
bad() { echo "FAIL: $*"; rc=1; }

# the Makefile's variables
mkvar() {	# mkvar <dir> <name>
	make -s --no-print-directory -C "$1" -f Makefile \
	    -f <(printf 'print-var:\n\t@echo $(%s)\n' "$2") print-var
}

LIBSRC=$(mkvar "$SRC" X7UI_LIB_SOURCES | tr ' ' '\n' | sed "s|^|$SRC/|")
WARN="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes -Wmissing-declarations"
XWARN="$WARN -Wshadow -Wstrict-prototypes -Wformat=2"

# ------------------------------------------------------------- builds
echo "== builds =="
python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" "$GEN/i18n_data.h" \
	--check >"$LOG/gen.log" 2>&1 || { bad "gen.py"; cat "$LOG/gen.log"; }
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS $XWARN \
    -I"$SRC" -I"$GEN" -o "$BIN" "$SRC/x7ui_main.c" $LIBSRC -lm \
    2>"$LOG/build.log" && [ ! -s "$LOG/build.log" ]; then
	ok "test build (ASan + UBSan), zero warnings"
else
	bad "test build"; head -30 "$LOG/build.log"
fi
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS $XWARN \
    -I"$SRC" -I"$GEN" -o "$XU/capp-test" "$HERE/capp.c" $LIBSRC -lm \
    2>"$LOG/capp-build.log" && [ ! -s "$LOG/capp-build.log" ]; then
	ok "C app test build, zero warnings"
else
	bad "C app test build"; head -30 "$LOG/capp-build.log"
fi
# the x7ui program's parser and progress page, called directly (maintest.c)
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS $XWARN \
    -I"$SRC" -I"$GEN" -o "$XU/maintest" "$HERE/maintest.c" $LIBSRC -lm \
    2>"$LOG/maintest-build.log" && [ ! -s "$LOG/maintest-build.log" ]; then
	ok "x7ui program test build, zero warnings"
else
	bad "x7ui program test build"; head -30 "$LOG/maintest-build.log"
fi
# the C API function by function (apitest.c)
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS $XWARN \
    -I"$SRC" -I"$GEN" -o "$XU/apitest" "$HERE/apitest.c" $LIBSRC -lm \
    2>"$LOG/apitest-build.log" && [ ! -s "$LOG/apitest-build.log" ]; then
	ok "API test build, zero warnings"
else
	bad "API test build"; head -30 "$LOG/apitest-build.log"
fi
# the Android dialog (dialog.c) of any shape: tests/frontend/dialogtest.c
# (it includes x7ui_core.c, so the loop's helpers are in reach)
DT=$XU/dialogtest
DTSRC=$(printf '%s\n' $LIBSRC | grep -v '/x7ui_core.c$')
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS $XWARN \
    -I"$SRC" -I"$GEN" -o "$DT" "$REPO/tests/frontend/dialogtest.c" $DTSRC -lm \
    2>"$LOG/dt-build.log" && [ ! -s "$LOG/dt-build.log" ]; then
	ok "dialog test build, zero warnings"
else
	bad "dialog test build"; head -30 "$LOG/dt-build.log"
fi
gcc -O2 -std=gnu11 -DX7_HEADLESS $XWARN -Werror -I"$GEN" -c -o "$XU/x.o" \
	"$SRC/dialog.c" || bad "dialog.c (host headless)"
gcc -O2 -std=gnu11 $XWARN -Werror -I"$GEN" -c -o "$XU/x.o" "$SRC/dialog.c" ||
	bad "dialog.c (host, device code)"
if have_mips; then
	mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 -ffast-math \
		$XWARN -Werror -I"$GEN" -c -o "$XU/x.o" "$SRC/dialog.c" ||
		bad "dialog.c (MIPS)"
fi
for f in x7ui_core.c x7ui_main.c hints.c; do
	gcc -O2 -std=gnu11 -DX7_HEADLESS $XWARN -Werror -I"$GEN" -c \
		-o "$XU/x.o" "$SRC/$f" || bad "$f (host headless)"
	gcc -O2 -std=gnu11 $XWARN -Werror -I"$GEN" -c -o "$XU/x.o" \
		"$SRC/$f" || bad "$f (host, device code)"
	if have_mips; then
		mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 \
			-ffast-math $XWARN -Werror -I"$GEN" -c -o "$XU/x.o" \
			"$SRC/$f" || bad "$f (MIPS)"
	fi
done
ok "extra warnings: x7ui_core.c x7ui_main.c hints.c"

# the Makefile's targets, in a copy (the translations' paths as Buildroot
# passes them)
I18N="I18N_DIR=$REPO/assets/i18n I18N_GEN=$REPO/tools/i18n/gen.py X7_COMMON_DIR=$X7_COMMON_DIR"
MK=$XU/mk
mkdir -p "$MK"
cp "$SRC"/* "$MK"/
rm -f "$MK/i18n_data.h"
J=-j$X7_JOBS
if make -s $J -C "$MK" $I18N CFLAGS="-Wmissing-prototypes -Werror" x7ui \
    libx7ui.a >"$LOG/make.log" 2>&1; then
	ok "make x7ui libx7ui.a"
else
	bad "make x7ui libx7ui.a"; tail -20 "$LOG/make.log"
fi
# every name defined starts with x7ui_: an app's own names never clash;
# the API is exactly what x7ui.h declares
leak=$(nm -g --defined-only "$MK/libx7ui.a" 2>/dev/null |
       awk 'NF == 3 { print $3 }' | grep -v '^x7ui_' | head -5)
api=$(nm -g --defined-only "$MK/libx7ui.a" 2>/dev/null |
      awk 'NF == 3 && $3 ~ /^x7ui_[a-z]/ { print $3 }' | sort)
hdr=$(grep -oE '\bx7ui_[a-z_]+\(' "$SRC/x7ui.h" | tr -d '(' | sort -u)
if [ -f "$MK/libx7ui.a" ] && [ -z "$leak" ]; then
	ok "libx7ui.a defines only x7ui_* names"
else
	bad "libx7ui.a defines more than x7ui_*: $leak"
fi
if [ -n "$api" ] && [ "$api" = "$hdr" ]; then
	ok "libx7ui.a's API is x7ui.h's $(echo "$api" | wc -l) functions"
else
	bad "libx7ui.a's API and x7ui.h differ:"
	diff <(echo "$api") <(echo "$hdr")
fi
# a C app needs x7ui.h and the library, nothing else (and may use names
# the frontend uses itself)
mkdir -p "$XU/sdk"
cp "$SRC/x7ui.h" "$XU/sdk/"
printf 'int gfx_fill, now_ms, path_of;\n' >"$XU/sdk/clash.c"
if gcc -O2 -std=gnu11 $WARN -Werror -I"$XU/sdk" -o "$XU/capp" \
    "$HERE/capp.c" "$XU/sdk/clash.c" "$MK/libx7ui.a" -lm \
    >"$LOG/capp-link.log" 2>&1; then
	ok "a C app links against libx7ui.a with x7ui.h alone"
else
	bad "C app against libx7ui.a"; head -20 "$LOG/capp-link.log"
fi
# the start-up on this PC: the optimised test build, a message box that
# the first button closes (the device is estimated from it in the report)
make -s $J -C "$MK" $I18N x7ui-host >>"$LOG/make.log" 2>&1 &&
	cp "$MK/x7ui-host" "$XU/x7ui-fast" || bad "make x7ui-host"
# no weak function in the three programs, and libx7ui.a refers to none of
# the frontend's names outside its x7ui__ (an app's own function of that
# name would be called)
if make -s $J -C "$MK" $I18N x7-frontend x7-files >"$LOG/make-fe.log" 2>&1; then
	X7_ARCH_FE=$MK/x7-frontend bash "$REPO/tests/arch/check-weak.sh" || rc=1
else
	# (frontend/builds says why it does not build; this check is lost
	# meanwhile, so it fails too)
	bad "the hooks check: x7-frontend or x7-files does not build here"
	tail -20 "$LOG/make-fe.log"
fi
echo "size: x7ui (this PC, -O2) $(stat -c %s "$MK/x7ui" 2>/dev/null) bytes"
if have_mips; then
	make -s -C "$MK" clean >/dev/null
	if make -s $J -C "$MK" $I18N CC=mipsel-linux-gnu-gcc \
	    CFLAGS="-march=mips32r2 -mtune=74kf2_1 -Wmissing-prototypes -Werror" \
	    x7ui libx7ui.a >"$LOG/make-mips.log" 2>&1; then
		mipsel-linux-gnu-strip -o "$XU/x7ui.mips" "$MK/x7ui"
		sz=$(stat -c %s "$XU/x7ui.mips")
		ok "make (MIPS) x7ui libx7ui.a"
		echo "size: x7ui (MIPS, -O2, stripped) $sz bytes = $((sz / 1024)) KiB"
		mipsel-linux-gnu-size "$MK/x7ui" | sed 's/^/size: /'
		echo "size: libx7ui.a $(stat -c %s "$MK/libx7ui.a") bytes"
		mipsel-linux-gnu-size -A "$MK/x7ui" |
			awk '$1 == ".rodata" || $1 == ".text" || $1 == ".data" || $1 == ".bss" { printf "size:   %-8s %7d KiB\n", $1, $2 / 1024 }'
		[ "$sz" -le $((450 * 1024)) ] ||
			echo "NOTE: x7ui is over the 450 KiB target"
	else
		bad "make (MIPS)"; tail -20 "$LOG/make-mips.log"
	fi
	# as a PIE toolchain builds it (-fPIE, -pie): the library, x7ui and
	# a C app on it; and what linking it adds to an app
	make -s -C "$MK" clean >/dev/null
	if make -s $J -C "$MK" $I18N CC=mipsel-linux-gnu-gcc \
	    CFLAGS="-march=mips32r2 -fPIE" LDFLAGS=-pie x7ui libx7ui.a \
	    >"$LOG/make-pie.log" 2>&1 &&
	   mipsel-linux-gnu-gcc -O2 -fPIE -pie -I"$XU/sdk" -o "$XU/capp.pie" \
	    "$HERE/capp.c" "$MK/libx7ui.a" -lm >>"$LOG/make-pie.log" 2>&1; then
		ok "PIE: libx7ui.a, x7ui and a C app link as position-independent"
		printf '#include <stdio.h>\nint main(void){puts("hi");return 0;}\n' \
			>"$XU/plain.c"
		printf '#include "x7ui.h"\nint main(void){if(x7ui_open())return 3;x7ui_msgbox("hi","hi",0);x7ui_close();return 0;}\n' \
			>"$XU/min.c"
		mipsel-linux-gnu-gcc -O2 -fPIE -pie -o "$XU/plain" "$XU/plain.c" &&
		mipsel-linux-gnu-gcc -O2 -fPIE -pie -I"$XU/sdk" -o "$XU/min" \
			"$XU/min.c" "$MK/libx7ui.a" -lm &&
		mipsel-linux-gnu-strip "$XU/plain" "$XU/min" &&
		echo "size: an app gains $(( ($(stat -c %s "$XU/min") - $(stat -c %s "$XU/plain")) / 1024 )) KiB (MIPS, stripped) by linking libx7ui.a for one x7ui_msgbox"
	else
		bad "PIE build (MIPS)"; tail -20 "$LOG/make-pie.log"
	fi
else
	x7_skip "MIPS build - no mipsel-linux-gnu-gcc"
fi

# ------------------------------------------------------ the fake world
# a screen of one colour (red) on both pages, the theme's settings, a
# card with games and saves, a link out of the games, the CJK fonts
R=$XU/root
mktree() {	# mktree <theme>
	rm -rf "$R"
	mkdir -p "$R/dev" "$R/run" "$R/share/system" "$R/share/saves" \
		 "$R/share/roms/snes/sub" "$R/share/roms/psx" "$R/etc/secret" \
		 "$R/usr/share/x7game/frontend/fonts" "$R/share/appdata/demo"
	python3 -c 'import sys; sys.stdout.buffer.write(b"\x00\xf8" * 640 * 960)' \
		>"$R/dev/fb0"
	cp "$R/dev/fb0" "$XU/fb0.orig"
	printf '# test\ntheme=%s\n' "$1" >"$R/share/system/x7-settings.cfg"
	cp "$REPO/assets/i18n/fonts/NotoSansSC.x7f" \
	   "$REPO/assets/i18n/fonts/NotoSansJP.x7f" \
	   "$REPO/assets/i18n/fonts/NotoSansArabic.x7f" \
	   "$REPO/assets/i18n/fonts/NotoSansThai.x7f" \
	   "$R/usr/share/x7game/frontend/fonts/"
	for g in mario zelda sonic; do printf '%s' "$g" >"$R/share/roms/snes/$g.smc"; done
	printf 'read me' >"$R/share/roms/snes/readme.txt"
	printf 'deep' >"$R/share/roms/snes/sub/deep.smc"
	printf 'cue' >"$R/share/roms/psx/game.cue"
	printf 'hidden' >"$R/share/roms/.hidden"
	printf 'secret' >"$R/etc/secret/key.smc"
	ln -s "$R/etc/secret" "$R/share/roms/away"
	printf 'old' >"$R/share/saves/slot1.sav"
	for d in screenshots videos downloads userscripts photos; do
		mkdir -p "$R/share/$d"
		printf 'x' >"$R/share/$d/in-$d.txt"
	done
}

# images in X7 Game's own formats, and a text to read
python3 - "$XU" <<'EOF'
import struct, sys, math
d = sys.argv[1]
w = h = 32
px = b''.join(struct.pack('<H', ((x * 31 // 31) << 11) | ((y * 63 // 31) << 5) | 12)
              for y in range(h) for x in range(w))
open(d + '/pic.x7c', 'wb').write(b'X7C1' + struct.pack('<HH', w, h) + px)
w = h = 48
m = bytes(255 if math.hypot(x - 23.5, y - 23.5) < 20 else 0
          for y in range(h) for x in range(w))
open(d + '/icon.x7i', 'wb').write(b'X7I1' + struct.pack('<HH', w, h) + m)
open(d + '/bad.x7c', 'wb').write(b'X7C1' + struct.pack('<HH', 64, 64) + b'\0' * 10)
t = ['Chapter %d\n\n' % (i + 1) + 'The quick brown fox jumps over the lazy '
     'dog, again and again, until the line is long enough to wrap twice on '
     'the screen. ' * 2 for i in range(8)]
open(d + '/story.txt', 'w').write('\n'.join(t))
EOF

# xu <tag> <exit> <script> [VAR=value ...] -- <x7ui arguments>: one run;
# its stdout in $LOG/<tag>.out
xu() {
	local tag=$1 want=$2 toks=$3 got envs=()
	shift 3
	while [ $# -gt 0 ] && [ "$1" != "--" ]; do envs+=("$1"); shift; done
	shift
	env X7FE_ROOT="$R" X7FE_OUT="$OUT" X7FE_SCRIPT="$toks" \
	    ASAN_OPTIONS=detect_leaks=1 "${envs[@]}" "$BIN" "$@" \
	    <"${XU_STDIN:-/dev/null}" >"$LOG/$tag.out" 2>"$LOG/$tag.err"
	got=$?
	if [ "$got" != "$want" ]; then
		bad "$tag: exit $got, wanted $want"; tail -3 "$LOG/$tag.err"
	elif grep -qE 'AddressSanitizer|LeakSanitizer|runtime error' \
	    "$LOG/$tag.err"; then
		bad "$tag: sanitizer report"; grep -m3 -E 'Sanitizer|runtime error' "$LOG/$tag.err"
	elif ! cmp -s "$R/dev/fb0" "$XU/fb0.orig"; then
		bad "$tag: the screen was not put back"
	else
		ok "$tag: exit $got"
	fi
}

# feed_until_shot <fifo> <stderr file> <snapshot> <first data>: a background
# writer for progress's stdin. It sends the first data, then keeps the pipe
# open until the app has TAKEN the snapshot (its "snapshot <name>" line in
# the stderr file), and only then sends 100 and ends the work. Nothing waits
# on wall time: an app that starts slowly (a loaded runner: ASan, font
# tables) finds the whole story still to come, not the end of stdin before
# its script reached the snapshot (CI run 48920700521: "no snapshot
# XU-progress-dark"). The wait is bounded (120 s) so a dead app frees it.
feed_until_shot() {
	local fifo=$1 errf=$2 shot=$3 first=$4
	(
		printf "$first"
		n=0
		until grep -q "snapshot $shot " "$errf" 2>/dev/null; do
			sleep 0.05
			n=$((n + 1))
			[ $n -gt 2400 ] && break
		done
		# a cap hit is no pass: the app never took the snapshot
		if [ $n -gt 2400 ]; then
			echo "no snapshot $shot in 120 s (feed_until_shot)" >>"$XU/feed-timeouts"
		fi
		printf '100\n'
	) >"$fifo" &
	FEED_PID=$!
}

# said <tag> <text>: the answer on stdout
said() {
	if [ "$(cat "$LOG/$1.out")" = "$2" ]; then
		ok "$1 said \"$2\""
	else
		bad "$1 said \"$(cat "$LOG/$1.out")\", wanted \"$2\""
	fi
}

# px <shot> <checks...>: the snapshot exists, nothing showed as '?', and
# its pixels are as said
px() {
	local s=$1 f=$OUT/$1.ppm
	shift
	if [ ! -s "$f" ]; then
		bad "no snapshot $s"
		return
	fi
	if grep -q "snapshot $s missing=[1-9]" "$LOG"/*.err; then
		bad "$s: characters without a glyph"
	fi
	python3 "$HERE/xucheck.py" "$f" "$@" && ok "$s pixels" || bad "$s pixels"
}

# ------------------------------------------------------------ commands
TXT="This file goes for good. The line is long enough to wrap onto a second line in the panel."
for th in light dark; do
	echo "== commands, $th theme =="
	mktree "$th"
	if [ "$th" = light ]; then
		BG=FFFFFF SEL=B5B6E4 SURF=D9D9D9 KB=EEF0F6 FILL=4F43AE
		SCR=ADAEAD CARD=FFFFFF
	else
		BG=121214 SEL=2D2A5A SURF=2C2C33 KB=1E1E24 FILL=6A5EE0
		SCR=080808 CARD=181C21
	fi
	t=-$th
	xu "msgbox$t" 0 "w300,sXU-msgbox$t,A" -- msgbox --title "Saved" --text "$TXT"
	px "XU-msgbox$t" "5,5=$SCR" "100,240=$CARD" "510,283=$FILL"
	# the frame after the first comes late: the box opens all the same
	xu "msgbox-late$t" 0 "z400,w300,sXU-msgbox-late$t,A" -- msgbox --title "Saved" --text "$TXT"
	cmp -s "$OUT/XU-msgbox-late$t.ppm" "$OUT/XU-msgbox$t.ppm" &&
		ok "msgbox-late$t: as when it is not late" ||
		bad "msgbox-late$t: not as when it is not late"
	xu "msgbox-b$t" 0 "B" -- msgbox --title "Saved" --text "x"
	xu "yesno$t" 1 "L,w300,sXU-yesno$t,A" -- yesno --title "Delete?" --text "$TXT"
	px "XU-yesno$t" "5,5=$SCR" "100,240=$CARD" "440,283=$FILL"
	xu "yesno-yes$t" 0 "A" -- yesno --title "Q" --text "T"
	xu "yesno-defno$t" 1 "A" -- yesno --title "Q" --text "T" --default no
	xu "yesno-b$t" 1 "B" -- yesno --title "Q" --text "T"
	xu "menu$t" 0 "D,D,w300,sXU-menu$t,A" -- menu --title "Main" --item Play --item Settings --item Quit
	said "menu$t" 2
	px "XU-menu$t" "630,5=$BG" "600,170=$SEL" "600,120=$BG"
	xu "menu-b$t" 1 "D,B" -- menu --title "Main" -- Play Quit
	printf 'Alpha\tfirst game\t12 MB\nBeta\tsecond\t3 MB\nGamma\tthird\t1 KB\n' >"$XU/list.txt"
	XU_STDIN=$XU/list.txt xu "list$t" 0 "D,w300,sXU-list$t,A" -- list --title "Files" --stdin --cols 3
	said "list$t" "$(printf 'Beta\tsecond\t3 MB')"
	px "XU-list$t" "600,140=$SEL" "600,62=$BG"
	XU_STDIN=$XU/list.txt xu "list-index$t" 0 "D,D,A" -- list --title "Files" --stdin --cols 3 --index
	said "list-index$t" 2
	XU_STDIN=$XU/list.txt xu "list-multi$t" 0 "A,D,D,A,w300,sXU-list-multi$t,ST" -- list --title "Pick some" --stdin --cols 2 --select --index
	said "list-multi$t" "$(printf '0\n2')"
	px "XU-list-multi$t" "5,5=$BG"
	XU_STDIN=$XU/list.txt xu "list-b$t" 1 "B" -- list --title "Files" --stdin
	# "Rex" typed: Shift, down to q, right to r; e left of it; two rows
	# down from e is x
	xu "input$t" 0 "X,D,R,R,R,A,L,A,D,D,A,w300,sXU-input$t,ST" -- input --title "Name"
	said "input$t" "Rex"
	px "XU-input$t" "23,370=$KB" "5,5=$BG"
	xu "input-text$t" 0 "B,ST" -- input --title "Name" --text "Anna"
	said "input-text$t" "Ann"
	xu "input-b$t" 1 "B" -- input --title "Name"
	xu "input-select$t" 1 "A,SE" -- input --title "Name" --text "x"
	xu "input-max$t" 0 "A,A,A,A,ST" -- input --title "Name" --max 2
	said "input-max$t" "11"
	xu "input-secret$t" 0 "A,R,A,w300,sXU-input-secret$t,ST" -- input --title "Secret" --password
	said "input-secret$t" "12"
	# the digits: 1 2 3 4; a letter is not taken; too short says so
	xu "password$t" 0 "A,R,A,R,A,ST,w300,sXU-password$t,R,A,D,A,ST" -- password --title "PIN"
	said "password$t" "1234"
	px "XU-password$t" "5,5=$BG"
	grep -q 'snapshot XU-password' "$LOG/password$t.err" || bad "no password snapshot"
	xu "password-b$t" 1 "B" -- password --title "PIN"
	xu "slider$t" 0 "R,R,R,sXU-slider$t,A" -- slider --title "Volume" --min 0 --max 10 --value 5 --text "Level"
	said "slider$t" 8
	px "XU-slider$t" "5,5=$BG" "600,80=$SEL"
	xu "slider-step$t" 0 "R1,L,A" -- slider --title "S" --min 0 --max 100 --step 5
	said "slider-step$t" 45
	# L2/R2 never reach an app: they do nothing here
	xu "slider-l2$t" 0 "R2,L2,L1,A" -- slider --title "S" --min 0 --max 100 --value 50
	said "slider-l2$t" 40
	grep -q 'hints \[L1/R1 FASTER\] \[DPAD CHANGE\]' "$LOG/slider$t.err" &&
		ok "the slider's hints name L1/R1" ||
		bad "the slider's hints do not name L1/R1"
	xu "slider-b$t" 1 "R,B" -- slider --title "S" --min 0 --max 10
	# the values arrive on stdin while the page is up
	mkfifo "$XU/prog.fifo"
	feed_until_shot "$XU/prog.fifo" "$LOG/progress$t.err" "XU-progress$t" '40\n#Copying saves\n'
	XU_STDIN=$XU/prog.fifo xu "progress$t" 0 "w100,sXU-progress$t" -- progress --title "Copying" --text "Starting" --max 100
	wait "$FEED_PID"
	rm -f "$XU/prog.fifo"
	px "XU-progress$t" "5,5=$BG" "70,253=$FILL" "500,253=$SURF"
	mkfifo "$XU/prog.fifo"
	# (held open until the test kills it: B, not the end of stdin, must
	# end the work, however slow the start was)
	( printf -- '-1\n'; exec sleep 120 ) >"$XU/prog.fifo" &
	FEED_PID=$!
	XU_STDIN=$XU/prog.fifo xu "progress-b$t" 1 "w200,sXU-progress-busy$t,B" -- progress --title "Working"
	# (by its pid: a job number does not name it once earlier jobs ended,
	# and the wait then ran the whole 120 s)
	kill "$FEED_PID" 2>/dev/null; wait "$FEED_PID" 2>/dev/null
	rm -f "$XU/prog.fifo"
	px "XU-progress-busy$t" "5,5=$BG"
	printf '10\n20\n' >"$XU/prog.txt"
	XU_STDIN=$XU/prog.txt xu "progress-eof$t" 0 "" -- progress --title "Fast"
	# the picker: folders first, a filter, B goes up, the area's rules
	A="X7_APP_AREAS=games:ro,saves:rw"
	# the root: away (the link), psx, snes; snes: sub, then the games
	xu "picker$t" 0 "sXU-picker$t,D,D,A,w300,sXU-picker-snes$t,D,A" "$A" -- picker --title "A game" --area games --filter '*.smc'
	said "picker$t" "/share/roms/snes/mario.smc"
	px "XU-picker$t" "5,5=$BG" "600,90=$SEL"
	px "XU-picker-snes$t" "5,5=$BG"
	# up from snes/sub lands on sub; the next row is mario.smc
	xu "picker-up$t" 0 "B,D,A" "$A" -- picker --title "A game" --area games --dir snes/sub
	said "picker-up$t" "/share/roms/snes/mario.smc"
	xu "picker-dir$t" 0 "A" "$A" -- picker --title "A game" --area games --dir "psx/../snes/sub"
	said "picker-dir$t" "/share/roms/snes/sub/deep.smc"
	xu "picker-b$t" 1 "B" "$A" -- picker --title "A game" --area games
	xu "picker-denied$t" 2 "" "X7_APP_AREAS=saves:rw" -- picker --title "A game" --area games
	xu "picker-noenv$t" 2 "" -- picker --title "A game" --area games
	xu "picker-escape$t" 2 "" "$A" -- picker --title "A game" --area games --dir ../../etc
	xu "picker-link$t" 2 "" "$A" -- picker --title "A game" --area games --dir away
	xu "picker-ro-save$t" 2 "" "$A" -- picker --title "Save" --area games --save
	# the link out of the area is listed but never followed
	xu "picker-linkin$t" 1 "A,B" "$A" -- picker --title "A game" --area games
	# save: "Save here", a name typed, an existing one replaced on yes
	xu "picker-save$t" 0 "sXU-picker-save$t,A,A,R,A,ST" "$A" -- picker --title "Save" --area saves --save
	said "picker-save$t" "/share/saves/12"
	xu "picker-replace$t" 0 "D,A,w200,sXU-picker-replace$t,R,A" "$A" -- picker --title "Save" --area saves --save
	said "picker-replace$t" "/share/saves/slot1.sav"
	xu "picker-appdata$t" 1 "B" "X7_APP_ID=demo" -- picker --title "Mine" --area appdata
	xu "picker-badid$t" 2 "" "X7_APP_ID=../x" -- picker --title "Mine" --area appdata
	# the toast over what is on the screen, then the screen as it was
	xu "toast$t" 0 "w300,sXU-toast$t" -- toast --text "Saved to the card" --ms 600
	px "XU-toast$t" "5,5=FF0000" "320,393=$SURF"
	xu "toast-wait$t" 0 "w300,A" -- toast --text "Press a button" --wait
	xu "image-x7c$t" 0 "sXU-image-x7c$t,B" -- image --file "$XU/pic.x7c" --title "Colour"
	px "XU-image-x7c$t" "5,5=$BG" "320,248!=$BG"
	xu "image-x7i$t" 0 "sXU-image-x7i$t,A" -- image --file "$XU/icon.x7i" --title "Icon"
	px "XU-image-x7i$t" "5,5=$BG" "320,248=$( [ $th = light ] && echo 4F43AE || echo B3ACFF)"
	xu "image-bad$t" 2 "" -- image --file "$XU/bad.x7c"
	xu "image-none$t" 2 "" -- image --file "$XU/none.png"
	xu "text$t" 0 "D,D,w300,sXU-text$t,R,w300,B" -- text --file "$XU/story.txt" --title "Story"
	px "XU-text$t" "5,5=$BG"
	xu "text-none$t" 2 "" -- text --file "$XU/none.txt"
	xu "wait$t" 0 "sXU-wait$t,X,ST" -- wait --text "Press START to go on" --key START
	said "wait$t" START
	px "XU-wait$t" "5,5=$BG"
	xu "wait-any$t" 0 "sXU-wait-any$t,Y" -- wait --text "Ready?" --key any
	said "wait-any$t" Y
	xu "wait-b$t" 1 "B" -- wait --text "Press A" --key A
	xu "wait-timeout$t" 1 "w2000" -- wait --text "Soon" --ms 500
done

echo "== a 1 MB paragraph: text lays it out in time =="
# one paragraph each, just under --file's 1 MiB: Latin words, Latin with
# no space, Arabic words; breaking it into lines must not read the rest of
# the text again for every line (the ASan build: a generous bound)
python3 - "$XU" <<'EOF'
import sys
d = sys.argv[1]
n = 1000000
for name, unit in (('latin', 'word '), ('nospace', 'x'),
                   ('arabic', 'بيت ')):
    b = unit.encode() * (n // len(unit.encode()))
    open('%s/big-%s.txt' % (d, name), 'wb').write(b)
EOF
for k in latin nospace arabic; do
	t0=$(date +%s%N)
	timeout 120 env X7FE_ROOT="$R" X7FE_OUT="$OUT" X7FE_SCRIPT="w100,B" \
	    ASAN_OPTIONS=detect_leaks=1 "$BIN" text --file "$XU/big-$k.txt" \
	    --title "Big" >"$LOG/big-$k.out" 2>"$LOG/big-$k.err"
	st=$?
	ms=$(( ($(date +%s%N) - t0) / 1000000 ))
	if [ $st = 0 ] && [ $ms -lt 30000 ] &&
	    ! grep -qE 'Sanitizer|runtime error' "$LOG/big-$k.err"; then
		ok "text --file big-$k.txt (1 MB, one paragraph): $ms ms"
	else
		bad "text --file big-$k.txt: exit $st after $ms ms (bound 30 s)"
	fi
done

echo "== languages, the script running out, usage =="
mktree light
for l in de ja zh-CN ru ar; do
	xu "yesno-$l" 0 "w300,sXU-yesno-$l,A" "X7_LANG=$l" -- yesno --title "?" --text "x"
	px "XU-yesno-$l" "5,5=ADAEAD"
done
grep -q 'hints \[B CANCEL\]' "$LOG/yesno-de.err" && ok "hints keep their English keys in the log" ||
	bad "the hints lost their English keys"
xu "theme-env" 0 "w300,sXU-theme-env,A" "X7_THEME=dark" -- msgbox --title "Dark" --text "From the environment"
px "XU-theme-env" "5,5=080808"
xu "stopped" 130 "D" -- menu --title "Main" -- A B
xu "usage" 3 "" -- frobnicate
xu "usage-cols" 3 "" -- list --title x --stdin --cols 9
xu "usage-slider" 3 "" -- slider --title x --min 5 --max 5
xu "usage-key" 3 "" -- wait --text x --key Z9
xu "usage-novalue" 3 "" -- msgbox --title
xu "usage-text" 3 "" -- text --title x
xu "unknown-option" 0 "A" -- msgbox --title x --text y --bogus 1
grep -q -- '--bogus is not an option' "$LOG/unknown-option.err" &&
	ok "an unknown option is said on stderr" ||
	bad "no word on stderr about --bogus"
# more --item than the 64 options there is room for
set -- menu --title Many
for i in $(seq 1 100); do set -- "$@" --item "Item $i"; done
xu "items-100" 0 "R,R,A" -- "$@"
said "items-100" "$(( 2 * (390 / 52) ))"
# five rows a shoulder press, L1/R1 (L2/R2 do nothing)
xu "items-r1" 0 "R1,R1,L1,R2,A" -- "$@"
said "items-r1" 5
# no button device (an app without the input permission): exit 3 at once,
# with the reason, instead of a dialog nobody can answer
xu "no-buttons" 3 "A" "X7FE_NOPAD=1" -- msgbox --title x --text y
grep -q 'no buttons.*input permission' "$LOG/no-buttons.err" &&
	ok "no buttons: x7ui says why (the input permission)" ||
	bad "no buttons: stderr does not say why"
# the picker's folders and the sandbox's grants (X7_APP_AREAS names)
for pair in screenshots:photos videos:video video:video downloads:other \
	    userscripts:other photos:photos; do
	f=${pair%%:*} g=${pair#*:}
	d=$f; [ "$f" = video ] && d=videos
	xu "area-$f" 0 "A" "X7_APP_AREAS=$g:ro" -- picker --title P --area "$f"
	said "area-$f" "/share/$d/in-$d.txt"
done
xu "area-screenshots-denied" 2 "" "X7_APP_AREAS=games:rw" -- picker --title P --area screenshots
xu "area-other-is-a-grant" 2 "" "X7_APP_AREAS=other:rw" -- picker --title P --area other
xu "area-downloads-save" 0 "A,A,ST" "X7_APP_AREAS=other:rw" -- picker --title P --area downloads --save
said "area-downloads-save" "/share/downloads/1"
xu "area-ro-save" 2 "" "X7_APP_AREAS=other:ro" -- picker --title P --area userscripts --save
# a writer that never pauses: the page still draws and B still ends it
env X7FE_ROOT="$R" X7FE_OUT="$OUT" X7FE_SCRIPT="w100,sXU-progress-yes,B" \
    ASAN_OPTIONS=detect_leaks=1 timeout 30 sh -c "yes 50 | '$BIN' progress \
    --title Flood" >"$LOG/progress-yes.out" 2>"$LOG/progress-yes.err"
st=$?
if [ "$st" = 1 ] && ! grep -qE 'Sanitizer|runtime error' "$LOG/progress-yes.err"; then
	ok "yes 50 | x7ui progress: drawn, B ends it (exit 1)"
else
	bad "yes 50 | x7ui progress: exit $st"; tail -3 "$LOG/progress-yes.err"
fi
px XU-progress-yes "70,253=4F43AE" "5,5=FFFFFF"

echo "== right to left: each dialog as it is and mirrored (rtlcheck.py) =="
# docs/RTL-PLAN.md 4.3, as tests/frontend/rtl.sh does for the frontend's
# pages: every dialog twice, left to right and laid out right to left
# (X7FE_FORCE_RTL=1, the side keys swapped: rtl_mirror_toks), each
# snapshot with its draw log; the answers must be the same, and
# rtlcheck.py holds each mirrored picture to the left-to-right one flipped
# (its walk "x7ui": RTLL-x7ui-<name>, RTLR-x7ui-<name>)
. "$REPO/tests/frontend/rtlwalks.sh"
mktree light
: >"$LOG/rtl_x7ui_L.err"
: >"$LOG/rtl_x7ui_R.err"
rtlx() {	# rtlx <name> <script, @ the snapshot> [VAR=value ...] -- <args>
	local name=$1 toks=$2 d t envs=() fe
	shift 2
	while [ $# -gt 0 ] && [ "$1" != "--" ]; do envs+=("$1"); shift; done
	shift
	for d in L R; do
		if [ $d = L ]; then
			t=$(rtl_plain_toks "$toks") fe=X7FE_FORCE_RTL=0
		else
			t=$(rtl_mirror_toks "$toks") fe=X7FE_FORCE_RTL=1
		fi
		[ -n "${RTLX_FIFO:-}" ] && { rm -f "$XU/rtlx.fifo"; mkfifo "$XU/rtlx.fifo"
			feed_until_shot "$XU/rtlx.fifo" "$LOG/rtlx-$name-$d.err" \
				"RTL$d-x7ui-$name" "$RTLX_FIFO"; }
		env X7FE_ROOT="$R" X7FE_OUT="$OUT" X7FE_SCRIPT="${t//@/RTL$d-x7ui-$name}" \
		    X7FE_DRAWLOG=1 "$fe" ASAN_OPTIONS=detect_leaks=1 "${envs[@]}" \
		    "$BIN" "$@" <"${RTLX_STDIN:-/dev/null}" \
		    >"$LOG/rtlx-$name-$d.out" 2>"$LOG/rtlx-$name-$d.err"
		echo "exit $?" >>"$LOG/rtlx-$name-$d.out"
		[ -n "${RTLX_FIFO:-}" ] && { wait "$FEED_PID"; rm -f "$XU/rtlx.fifo"; }
		cat "$LOG/rtlx-$name-$d.err" >>"$LOG/rtl_x7ui_$d.err"
	done
	if grep -qE 'Sanitizer|runtime error' "$LOG/rtlx-$name-L.err" \
	    "$LOG/rtlx-$name-R.err"; then
		bad "rtl $name: sanitizer report"
	elif cmp -s "$LOG/rtlx-$name-L.out" "$LOG/rtlx-$name-R.out"; then
		ok "rtl $name: the same answer both ways ($(tr '\n' ' ' <"$LOG/rtlx-$name-L.out"))"
	else
		bad "rtl $name: $(tr '\n' ' ' <"$LOG/rtlx-$name-L.out") left to right, $(tr '\n' ' ' <"$LOG/rtlx-$name-R.out") mirrored"
	fi
}
rtlx msgbox "w300,s@,A" -- msgbox --title "Saved" --text "$TXT"
rtlx yesno "L,w300,s@,A" -- yesno --title "Delete?" --text "$TXT"
rtlx menu "D,w300,s@,A" -- menu --title "Main" --item Play --item Settings --item Quit
RTLX_STDIN=$XU/list.txt rtlx list "D,w300,s@,A" -- list --title "Files" --stdin --cols 3
RTLX_STDIN=$XU/list.txt rtlx list-multi "A,D,D,A,w300,s@,ST" -- list --title "Pick some" --stdin --cols 2 --select --index
rtlx input "w100,s@,SE" -- input --title "Name"
# the knob three steps toward the max end: Right, or Left mirrored
rtlx slider "R,R,R,w100,s@,A" -- slider --title "Volume" --min 0 --max 10 --value 5 --text "Level"
RTLX_FIFO='40\n#Copying saves\n' RTLX_STDIN=$XU/rtlx.fifo \
	rtlx progress "w100,s@" -- progress --title "Copying" --text "Starting" --max 100
rtlx picker "w300,s@,B" "X7_APP_AREAS=games:ro" -- picker --title "A game" --area games --filter '*.smc'
rtlx text "D,D,w300,s@,B" -- text --file "$XU/story.txt" --title "Story"
python3 -B "$REPO/tests/frontend/rtlcheck.py" "$LOG" "$OUT" x7ui || rc=1

echo "== Android dialogs (dialog.c): shapes, keys, focus, both themes =="
# dt <tag> <exit> <script> -- <dialogtest arguments>: one dialog, its exit
# code the way it ended (100 + n a button, 200 + n a row, 90 B); a w300
# first lets the opening play, so the dialog stands and says what it is
# dtr <tag> <pattern>: the dialog's trace line holds the pattern
dt() { local BIN=$DT tag=$1 want=$2 toks=$3; shift 3; xu "$tag" "$want" "w300,$toks" "$@"; }
dtr() {
	if grep -q "x7fe: dialog .*$2" "$LOG/$1.err"; then
		ok "$1: $2"
	else
		bad "$1: no dialog line with '$2'"
		grep 'x7fe: dialog' "$LOG/$1.err" | head -3
	fi
}
DTLONG=$(python3 -c 'print("\n".join("Paragraph %d of a message that goes on and on until it does not fit the card." % i for i in range(1, 15)))')
for th in light dark; do
	mktree "$th"
	t=-$th
	# one button: the positive one has the focus; A presses it, B cancels
	dt "dlg-one$t" 100 "sDLG-one$t,A" -- --title "Saved" --btn OK
	dtr "dlg-one$t" 'title=\[Saved\] rows=0 buttons=\[OK\] focus=0'
	dt "dlg-one-b$t" 90 "B" -- --title "Saved" --btn OK
	# a title alone, no message; a message alone, no title
	dt "dlg-notitle$t" 101 "sDLG-notitle$t,A" -- --msg "Nothing but a message." --btn No --btn Yes
	dtr "dlg-notitle$t" 'title=\[\] rows=0 buttons=\[NO\]\[YES\] focus=1'
	# two buttons: the positive one first has the focus (a normal dialog)
	dt "dlg-two$t" 101 "sDLG-two$t,A" -- --title "Turn on?" --msg "$TXT" --btn Cancel --btn "Turn on"
	dtr "dlg-two$t" 'buttons=\[CANCEL\]\[TURN ON\] focus=1'
	dt "dlg-two-left$t" 100 "L,A" -- --title "Turn on?" --msg "$TXT" --btn Cancel --btn "Turn on"
	dt "dlg-two-lr$t" 101 "L,R,A" -- --title "Turn on?" --msg "$TXT" --btn Cancel --btn "Turn on"
	dt "dlg-two-b$t" 90 "B" -- --title "Turn on?" --msg "$TXT" --btn Cancel --btn "Turn on"
	# destructive: the safe, negative button has the focus
	dt "dlg-destr$t" 100 "sDLG-destr$t,A" -- --title "Delete?" --msg "$TXT" --destructive --btn Cancel --btn Delete
	dtr "dlg-destr$t" 'buttons=\[CANCEL\]\[DELETE\] focus=0'
	dt "dlg-destr-r$t" 101 "R,sDLG-destr-r$t,A" -- --title "Delete?" --msg "$TXT" --destructive --btn Cancel --btn Delete
	# a key past the last button stays on it
	dt "dlg-edge$t" 101 "R,R,R,A" -- --title "Delete?" --destructive --btn Cancel --btn Delete
	dt "dlg-edge-l$t" 100 "L,L,L,A" -- --title "Delete?" --btn Cancel --btn Delete
	# three buttons
	dt "dlg-three$t" 102 "sDLG-three$t,A" -- --title "Update" --msg "A new version is ready." --btn Later --btn Cancel --btn Update
	dtr "dlg-three$t" 'buttons=\[LATER\]\[CANCEL\]\[UPDATE\] focus=2'
	dt "dlg-three-l$t" 100 "L,L,A" -- --title "Update" --msg "A new version is ready." --btn Later --btn Cancel --btn Update
	dt "dlg-three-m$t" 101 "L,A" -- --title "Update" --msg "A new version is ready." --btn Later --btn Cancel --btn Update
	# a long title wraps; a long message scrolls inside the card (Down
	# scrolls, the card stays where it is)
	dt "dlg-longtitle$t" 101 "sDLG-longtitle$t,A" -- --title "Delete this very long game title with many words in it and more?" --msg "$TXT" --btn Cancel --btn Delete
	dt "dlg-long$t" 90 "w300,sDLG-long$t,D,D,D,w50,sDLG-long-scrolled$t,B" -- --title "Release notes" --msg "$DTLONG" --btn Close
	dtr "dlg-long$t" 'rows=0 buttons=\[CLOSE\] focus=0 card=[0-9]*,[0-9]*,480,[0-9]* scroll=0/[1-9]'
	dtr "dlg-long$t" 'scroll=[1-9][0-9]*/[1-9]'
	grep -q 'hints .*MOVE.*CANCEL.*SELECT' "$LOG/dlg-long$t.err" &&
		ok "dlg-long$t: the hints say MOVE (the message scrolls)" ||
		bad "dlg-long$t: no MOVE hint"
	# a list dialog: rows only, Up and Down, A picks, B cancels
	dt "dlg-list$t" 202 "w300,sDLG-list$t,D,D,A" -- --title "Options" --msg "System: SNES" --row "Open" --row "Delete the game|frees 12 KB" --row "Delete everything|frees 30 KB"
	dtr "dlg-list$t" 'rows=3 buttons= focus=0'
	dt "dlg-list-up$t" 200 "U,U,A" -- --title "Options" --row "Open" --row "Delete|frees 1 KB"
	dt "dlg-list-b$t" 90 "D,B" -- --title "Options" --row "Open" --row "Delete|frees 1 KB"
	# a row that is off is passed, and A on the others works
	dt "dlg-list-off$t" 202 "D,A" -- --title "Clean up" --row "Clear the cache|nothing to clear|off" --row "Old states" --row "Third"
	dtr "dlg-list-off$t" 'rows=3 buttons= focus=1'
	# rows and buttons: Down past the last row lands on the button row
	# (the positive one), Up goes back to the last row; Left reaches the
	# negative button
	dt "dlg-rb$t" 101 "D,D,A" -- --title "Pick" --row "One" --row "Two" --btn Cancel --btn Select
	dt "dlg-rb-l$t" 100 "D,D,L,A" -- --title "Pick" --row "One" --row "Two" --btn Cancel --btn Select
	dt "dlg-rb-u$t" 201 "D,D,U,A" -- --title "Pick" --row "One" --row "Two" --btn Cancel --btn Select
done
# the dark theme's card is the dark panel, the light theme's the light one
# (the scrim over the page is 5,5)
for th in light dark; do
	if [ $th = light ]; then BGD=FFFFFF; else BGD=121214; fi
	python3 - "$OUT/DLG-two-$th.ppm" "$BGD" <<'EOF' && ok "dialogs $th: the scrim darkens the page, the card is lighter than the scrim" || bad "dialogs $th: scrim or card"
import sys
d = open(sys.argv[1], 'rb').read()
# P6 640 480 255
i = 0
toks = []
while len(toks) < 4:
    while d[i:i + 1].isspace(): i += 1
    j = i
    while not d[j:j + 1].isspace(): j += 1
    toks.append(d[i:j]); i = j
i += 1
w = int(toks[1])
def px(x, y):
    o = i + (y * w + x) * 3
    return tuple(d[o:o + 3])
bg = int(sys.argv[2], 16)
bgc = (bg >> 16, (bg >> 8) & 255, bg & 255)
corner = px(5, 5)
mid = px(100, 240)
assert sum(corner) < sum(bgc), (corner, bgc)
assert sum(mid) > sum(corner), (mid, corner)
EOF
done
# right to left: the same dialogs mirrored (the buttons at the bottom left)
mktree light
: >"$LOG/rtl_x7ui_L.err"
: >"$LOG/rtl_x7ui_R.err"
dtrtl() { local BIN=$DT; rtlx "$@"; }
dtrtl dlg-two "w300,L,s@,A" -- --title "Turn on?" --msg "$TXT" --btn Cancel --btn "Turn on"
dtrtl dlg-destr "w300,s@,R" -- --title "Delete?" --msg "$TXT" --destructive --btn Cancel --btn Delete
dtrtl dlg-three "w300,s@,A" -- --title "Update" --msg "A new version is ready." --btn Later --btn Cancel --btn Update
dtrtl dlg-list "w300,D,s@,A" -- --title "Options" --msg "System: SNES" --row "Open" --row "Delete the game|frees 12 KB"
dtrtl dlg-long "w300,D,D,s@,B" -- --title "Release notes" --msg "$DTLONG" --btn Close
python3 -B "$REPO/tests/frontend/rtlcheck.py" "$LOG" "$OUT" x7ui || rc=1

echo "== the C API (capp.c) =="
env X7FE_ROOT="$R" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=1 \
    X7FE_SCRIPT="D,A,B,ST,R,R,A,w200,sXU-capp,A" "$XU/capp-test" \
    >"$LOG/capp.out" 2>"$LOG/capp.err"
want=$(printf 'menu 0 1\ninput 0 An\nslider 0 6\nprogress 5\nkey A lang en dark 0 rtl 0')
if [ "$(cat "$LOG/capp.out")" = "$want" ] && ! grep -qE 'Sanitizer|runtime error' "$LOG/capp.err"; then
	ok "capp: $(tr '\n' ';' <"$LOG/capp.out")"
else
	bad "capp said: $(tr '\n' ';' <"$LOG/capp.out")"; tail -3 "$LOG/capp.err"
fi
px XU-capp "200,170=D9D9D9" "5,5=FFFFFF"
# laid out right to left: x7ui_rtl() says so, and the slider's Left and
# Right are the screen's (L, L: the knob two steps to the left, the max
# end, so the same 6)
env X7FE_ROOT="$R" X7FE_OUT="$OUT" ASAN_OPTIONS=detect_leaks=1 \
    X7FE_SCRIPT="D,A,B,ST,L,L,A,w200,A" X7FE_FORCE_RTL=1 "$XU/capp-test" \
    >"$LOG/capp-rtl.out" 2>"$LOG/capp-rtl.err"
want=$(printf 'menu 0 1\ninput 0 An\nslider 0 6\nprogress 5\nkey A lang en dark 0 rtl 1')
if [ "$(cat "$LOG/capp-rtl.out")" = "$want" ] &&
   ! grep -qE 'Sanitizer|runtime error' "$LOG/capp-rtl.err"; then
	ok "capp right to left: $(tr '\n' ';' <"$LOG/capp-rtl.out")"
else
	bad "capp right to left said: $(tr '\n' ';' <"$LOG/capp-rtl.out")"
	tail -3 "$LOG/capp-rtl.err"
fi

echo "== a shell app on x7ui.sh (sample-app/run.sh) =="
mktree light
# every x7ui the app starts takes the next line of the steps as its
# buttons
cat >"$XU/steps" <<'EOF'
A
A
B
ST
B
D,D,A
w100
R,R,R,A
R,R,A
D,D,A,D,A
A
A,D,A,ST
w100
X,ST
B
A
EOF
cat >"$XU/step.sh" <<EOF
#!/bin/sh
n=\$(cat "$XU/steps.n" 2>/dev/null || echo 0)
n=\$((n + 1))
echo \$n >"$XU/steps.n"
X7FE_SCRIPT=\$(sed -n "\${n}p" "$XU/steps") exec "$BIN" "\$@"
EOF
chmod +x "$XU/step.sh"
rm -f "$XU/steps.n"
env X7UI="$XU/step.sh" X7UI_SH="$SRC/x7ui.sh" X7FE_ROOT="$R" \
    X7_APP_AREAS=games:ro,saves:ro ASAN_OPTIONS=detect_leaks=1 \
    sh "$HERE/sample-app/run.sh" >"$LOG/app.out" 2>"$LOG/app.err"
cat >"$XU/app.want" <<'EOF'
msgbox ok
yes
no
name=Ann
input cancelled 1
menu=2
progress done
slider=8
slider=20
picked=/share/roms/snes/mario.smc
picker refused 2
list=Beta	second Alpha	first 
toast ok
key=START
pin cancelled
textview 2
done
EOF
if diff -u "$XU/app.want" "$LOG/app.out" >"$LOG/app.diff"; then
	ok "sample app: every function gave what its buttons said"
else
	bad "sample app:"; cat "$LOG/app.diff"
fi
grep -qE 'Sanitizer|runtime error' "$LOG/app.err" && bad "sample app: sanitizer report"
if which dash >/dev/null; then
	dash -n "$SRC/x7ui.sh" && ok "x7ui.sh: dash -n" || bad "x7ui.sh: dash -n"
fi
if [ -n "$X7_BUSYBOX" ]; then
	"$X7_BUSYBOX" sh -n "$SRC/x7ui.sh" && ok "x7ui.sh: busybox sh -n" || bad "x7ui.sh: busybox sh -n"
	# the shell app once more under the console's own shell
	mktree light
	rm -f "$XU/steps.n"
	env X7UI="$XU/step.sh" X7UI_SH="$SRC/x7ui.sh" X7FE_ROOT="$R" \
	    X7_APP_AREAS=games:ro,saves:ro ASAN_OPTIONS=detect_leaks=1 \
	    "$X7_BUSYBOX" sh "$HERE/sample-app/run.sh" >"$LOG/app-bb.out" 2>"$LOG/app-bb.err"
	if diff -u "$XU/app.want" "$LOG/app-bb.out" >"$LOG/app-bb.diff"; then
		ok "sample app under BusyBox sh: the same answers"
	else
		bad "sample app under BusyBox sh:"; cat "$LOG/app-bb.diff"
	fi
else
	x7_no_busybox "x7ui.sh under BusyBox"
fi

echo "== the C API, function by function (apitest.c) =="
# at <tag> <exit> <script> [VAR=value ...] -- <case> [args]: one run; stdout
# in $LOG/<tag>.out, the screen checked as for xu
at() {
	local tag=$1 want=$2 toks=$3 got envs=()
	shift 3
	while [ $# -gt 0 ] && [ "$1" != "--" ]; do envs+=("$1"); shift; done
	shift
	env X7FE_ROOT="$R" X7FE_OUT="$OUT" X7FE_SCRIPT="$toks" \
	    ASAN_OPTIONS=detect_leaks=1 "${envs[@]}" "$XU/apitest" "$@" \
	    </dev/null >"$LOG/$tag.out" 2>"$LOG/$tag.err"
	got=$?
	if [ "$got" != "$want" ]; then
		bad "$tag: exit $got, wanted $want"; tail -3 "$LOG/$tag.err"
		return 1
	elif grep -qE 'AddressSanitizer|LeakSanitizer|runtime error' \
	    "$LOG/$tag.err"; then
		bad "$tag: sanitizer report"; grep -m3 -E 'Sanitizer|runtime error' "$LOG/$tag.err"
		return 1
	fi
	return 0
}
# out_is <tag> <what>: the case printed exactly this (a here-document)
out_is() {
	local tag=$1 what=$2
	if diff -u - "$LOG/$tag.out" >"$LOG/$tag.diff"; then
		ok "$tag: $what"
	else
		bad "$tag: $what"; cat "$LOG/$tag.diff"
	fi
}

# ---- x7ui_area, x7ui_pick, x7ui_input, x7ui_slider, x7ui_wait, the title
mktree light
if at area 0 w10 -- area; then
	out_is area "bad arguments are ERROR, *writable only on OK, buffers too small" <<'EOF'
no_root=3
n0=3
no_area=3
empty_area=3
w_after_errors=7
games=0 /share/roms w=0
saves=0 /share/saves w=1
games_tiny=3 w=7
appdata_tiny=3 w=7
appdata=0 /share/appdata/demo
appdata_w=0 w=1
music=2 w=7
bogus=2
EOF
fi
# pick <tag> <script> <root> <start> <outn>
pick() {
	at "$1" 0 "$2" -- pick $3 $4 $5
}
# pickis <tag> <script> <root> <start> <outn> <rc> <out>
pickis() {
	if pick "$1" "$2" "$3" "$4" "$5"; then
		out_is "$1" "x7ui_pick $3 $4: rc $6${7:+, $7}" <<EOF
rc=$6
out=$7
EOF
	fi
}
pickis pick-up B /share/roms ../saves 0 2 unset
pickis pick-up2 B /share/roms ../nosuch 0 2 unset
pickis pick-up3 B /share/roms nosuch/../.. 0 2 unset
pickis pick-link B /share/roms away 0 2 unset
pickis pick-gone B /share/roms nosuch 0 1 unset
pickis pick-sub A /share/roms snes/sub 0 0 /share/roms/snes/sub/deep.smc
pickis pick-slash 'B,B' /share/roms/ ./snes// 0 1 unset
pickis pick-rootfs 'D,A' / share/roms/snes 0 0 /share/roms/snes/mario.smc
pickis pick-rootin 'A,A' / - 0 0 /dev/fb0
pickis pick-short 'D,A' /share/roms snes 8 3 ""
# input: more characters wanted than there is room for; the size cap; digits
input() {	# input <tag> <script> <min> <max> <size> <text> <flags> <rc> <text out>
	if at "$1" 0 "$2" -- input $3 $4 $5 $6 $7; then
		out_is "$1" "x7ui_input min $3 max $4 size $5 '$6' flags $7" <<EOF
rc=$8
text=$9
EOF
	fi
}
input in-min ST 8 4 16 x 0 3 x
input in-size ST 0 0 2000 x 0 3 x
input in-digits ST 0 0 16 ab1 2 0 ""
input in-digits2 ST 0 0 16 123 2 0 123
# slider: ten steps of a step near INT_MAX do not overflow
slider() {	# slider <tag> <script> <min> <max> <step> <value> <out>
	if at "$1" 0 "$2" -- slider $3 $4 $5 $6; then
		out_is "$1" "x7ui_slider $3..$4 step $5: $7" <<EOF
rc=0
value=$7
EOF
	fi
}
slider sl-big R1,A 0 2000000000 1000000000 0 2000000000
slider sl-big2 R1,R1,A 0 2000000000 2000000000 5 2000000000
slider sl-neg L1,A -2000000000 2000000000 1000000000 0 -2000000000
# a stop is not a B
if at progstop 0 w10 -- progstop; then
	out_is progstop "x7ui_progress_cancelled() is B only, not a stop" <<'EOF'
cancelled=0
stopped=1
EOF
fi
# a text of 30 lines: 12 drawn, centred on them; a title of 150 words
if at waitlong 0 "w50,sXU-waitlong,A" -- waitlong; then
	if python3 - "$OUT/XU-waitlong.ppm" <<'EOF'
import sys
d = open(sys.argv[1], 'rb').read().split(b'\n', 3)
px = d[3]
def dark(y0, y1):
    return any(px[(y * 640 + x) * 3] < 200 for y in range(y0, y1) for x in range(200, 440))
# first line at 220 - 12 * 26 / 2 = 64; the hint at 64 + 12 * 26 + 16 = 392
sys.exit(0 if dark(64, 86) and dark(392, 410) and not dark(0, 60) and not dark(420, 480) else 1)
EOF
	then ok "waitlong: 12 lines, centred, the hint under them"
	else bad "waitlong: the page is not centred on the 12 lines drawn"; fi
fi
if at longtitle 0 "w50,sXU-longtitle,A" -- longtitle; then
	out_is longtitle "a long title is cut at 3 lines: msgbox ends OK" <<'EOF'
rc=0
EOF
	px XU-longtitle "520,294=6359AD" "5,5=BDBEBD"
fi
# the x7ui program's parser and progress page (maintest.c)
( cd "$XU" && ASAN_OPTIONS=detect_leaks=1 ./maintest ) >"$LOG/maintest.out" 2>&1
if [ $? = 0 ] && ! grep -q FAIL "$LOG/maintest.out"; then
	ok "x7ui program: parser and progress ($(grep -c '^ok:' "$LOG/maintest.out") checks)"
else
	bad "x7ui program: parser and progress"; grep -E 'FAIL|Sanitizer|runtime' "$LOG/maintest.out"
fi
# ---- the session, the look, the canvas, lists, images, the pill
SCALEF=$R/sys/bus/platform/devices/1883a000.framebuffer/scale
mkdir -p "$(dirname "$SCALEF")"
echo "320 240 640 480 0 0 smooth" >"$SCALEF"
if at scale 0 w10 -- scale; then
	out_is scale "the scaler: off while the screen is up, back at close" <<'EOF'
before=320 240 640 480 0 0 smooth
opened=320 240 640 480 0 0 smooth
shown=off
closed=320 240 640 480 smooth
EOF
fi
# (the kernel would show the line it was given in its own format again)
echo "320 240 640 480 0 0 smooth" >"$SCALEF"
if at crash 0 w10 -- crash; then
	out_is crash "x7ui_crash_restore() puts the scaler back (twice is harmless)" <<'EOF'
shown=off
restored=320 240 640 480 smooth
again=320 240 640 480 smooth
closed=320 240 640 480 smooth
EOF
fi
rm -f "$SCALEF"
if at open-nopad 0 w10 X7FE_NOPAD=1 -- open; then
	out_is open-nopad "no pad device: the open fails and says why" <<'EOF'
open=3
error=no buttons: no pad device in /dev/input (an app needs the input permission)
key_after=-1
EOF
fi
mktree light
if at reopen 0 A -- reopen; then
	out_is reopen "open twice, close twice, open again: the screen comes back" <<'EOF'
open1=0
open1b=0
open2=0
msgbox=0
screen_back=1
EOF
fi
if at keys 0 w10 -- keys; then
	out_is keys "x7ui_key_name() and x7ui_key_of(): both ways, any case, no FN" <<'EOF'
names_roundtrip_bad=0
names=UP A L1 START SELECT
of=4 12 13 -1
none=-1 -1 -1
out_of_range=NULL NULL
EOF
fi
if at look-en 0 w10 -- look; then
	out_is look-en "language en, light: tr, colours" <<'EOF'
lang=en dark=0 rtl=0
tr_same=1
tr_null=NULL
cancel=Cancel
bg=ffff ink=0000 fill=4a15 panel=ffff
color_bad=0000 0000
EOF
fi
if at look-de 0 w10 X7_LANG=de X7_THEME=dark -- look; then
	out_is look-de "X7_LANG=de, X7_THEME=dark win over the settings" <<'EOF'
lang=de dark=1 rtl=0
tr_same=1
tr_null=NULL
cancel=Abbrechen
bg=1082 ink=f79e fill=6afc panel=18e4
color_bad=f79e f79e
EOF
fi
if at look-ar 0 w10 X7_LANG=ar -- look; then
	if grep -q '^lang=ar dark=0 rtl=1$' "$LOG/look-ar.out" &&
	   grep -q '^cancel=.\+' "$LOG/look-ar.out" &&
	   ! grep -q '^cancel=Cancel$' "$LOG/look-ar.out"; then
		ok "look-ar: Arabic reads right to left (x7ui_rtl() 1), tr gives Arabic"
	else
		bad "look-ar: $(cat "$LOG/look-ar.out")"
	fi
fi
if at draw 0 w10 -- draw; then
	out_is draw "canvas drawing at the edges and far outside; text, widths, hints" <<'EOF'
fill_corner=ffff f800 0000
fill_far=07e0 07e0
zero_width=0000
round=f81f
round_edges=07ff 07ff
text_drawn=1
width_empty=0
width_grows=1
width_size=1
width_big=1
screen=ffff 07e0
canvas_kept=1
EOF
fi
if at list 0 "D,A,A,D,A,ST,B" -- list; then
	out_is list "x7ui_list: one choice, ticks, empty, NULL, a stop" <<'EOF'
single=0 chosen=1
multi=0 on=111
empty=1 chosen=-1
null=3
back=130
EOF
fi
if at image 0 A -- image "$XU/pic.x7c"; then
	out_is image "x7ui_image: a picture, and NULL" <<'EOF'
image=0
null=2
EOF
fi
if at stopall 0 w10 -- stopall "$XU/pic.x7c"; then
	out_is stopall "after x7ui_stop() every dialog ends with 130, at once" <<'EOF'
stopped=1
key=-1
msgbox=130
yesno=130
menu=130
list=130
input=130
slider=130
pick=130
toast=130
toast_wait=130
text_view=130
image=130
wait=130
progress_cancelled=0
EOF
fi
if at nulls 0 "B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B,B" -- nulls; then
	out_is nulls "a NULL text, array or pointer: no crash, a usable answer" <<'EOF'
msgbox=0
yesno=1
menu_null_item=1
menu_no_items=3
menu_no_chosen=1
list_null_title=1
list_no_items=3
list_none=1
list_negative=3
text_view=0
input=1
input_no_text=3
slider=1
slider_no_value=3
wait=0
pick_no_root=3
pick_no_out=3
pick_relative_root=3
pick_null_title=1
toast=3
progress=drawn
EOF
fi
# the pill from x7-hwmon's file, over an app's own screen
if at pill 0 w10 -- pill; then
	out_is pill "the volume pill: pill_tick() says when, x7ui_key() presents it" <<'EOF'
quiet=0
quiet_wait=1
changed=1
wait_short=1
pill_over_screen=1
null_ok=1
EOF
fi
# ---- MAKING-APPS.md section 4 against the code
# x7ui.sh sets only X7UI and names starting with _x7; the 13 functions of
# the table are all there (dash, and BusyBox sh when there is one)
cat >"$XU/shnames.sh" <<'EOF'
vars() { set | sed -n 's/^\([A-Za-z_][A-Za-z0-9_]*\)=.*/\1/p' | sort; }
vars >"$1.before"
X7UI=/bin/true
. "$2"
for _x7f in msgbox yesno input password menu list progress slider picker toast image textview waitkey; do
	"$_x7f" a b c </dev/null >/dev/null 2>&1 || echo "$_x7f: not a function that runs"
done
vars >"$1.after"
comm -13 "$1.before" "$1.after" | grep -v '^_x7' | grep -vx 'X7UI' | sed 's/^/stray variable: /'
EOF
for sh in sh ${X7_BUSYBOX:+"$X7_BUSYBOX sh"}; do
	out=$($sh "$XU/shnames.sh" "$XU/shnames" "$SRC/x7ui.sh" 2>&1)
	if [ -z "$out" ]; then
		ok "x7ui.sh under ${sh##*/}: 13 functions, no variable but X7UI and _x7*"
	else
		bad "x7ui.sh under ${sh##*/}: $out"
	fi
done
xu "wait-l2" 3 "" -- wait --text x --key L2
xu "wait-r2" 3 "" -- wait --text x --key R2
# a SIGTERM to x7ui progress: exit 130 (the FN menu's Exit App), the screen back
mktree light
mkfifo "$XU/pstop.fifo"
env X7FE_ROOT="$R" X7FE_OUT="$OUT" X7FE_SCRIPT="w50,sXU-pstop" \
    "$BIN" progress --title Work --text "x" --max 10 <"$XU/pstop.fifo" \
    >"$LOG/pstop.out" 2>"$LOG/pstop.err" &
ppid=$!
exec 7>"$XU/pstop.fifo"
n=0
until grep -q 'snapshot XU-pstop' "$LOG/pstop.err" 2>/dev/null || [ $n -gt 300 ]; do
	sleep 0.05; n=$((n + 1))
done
kill -TERM $ppid 2>/dev/null
n=0
while kill -0 $ppid 2>/dev/null && [ $n -lt 100 ]; do sleep 0.05; n=$((n + 1)); done
if kill -0 $ppid 2>/dev/null; then
	kill -KILL $ppid 2>/dev/null; bad "progress: SIGTERM did not end it"
else
	wait $ppid; st=$?
	exec 7>&-
	if [ "$st" = 130 ] && cmp -s "$R/dev/fb0" "$XU/fb0.orig"; then
		ok "x7ui progress: SIGTERM ends it with 130, the screen is back"
	else
		bad "x7ui progress: SIGTERM: exit $st"
	fi
fi
# x7ui_key(-1) and a real SIGTERM (X7FE_BLOCK: the test build waits for a
# button as the device does, only x7ui_stop() ends it)
mktree light
# the canvas starts as the page that was on the screen (red, from mktree)
if at seed 0 w10 -- seed; then
	out_is seed "the canvas is the page at open, not memory" <<'EOF'
seed=f800 f800
EOF
fi
# drawing and dialogs before x7ui_open() and after x7ui_close()
if at closed 0 w10 -- closed; then
	out_is closed "no crash, no canvas, every dialog says ERROR (3)" <<'EOF'
canvas=null
width=0
msgbox=3
yesno=3
menu=3
input=3
slider=3
toast=3
text_view=3
pill=0
pill_null=0
key=-1
-- after close
canvas=null
width=0
msgbox=3
yesno=3
menu=3
input=3
slider=3
toast=3
text_view=3
pill=0
pill_null=0
key=-1
EOF
fi
# a toast over the app's own screen: the app's screen is back after it
if at toastscreen 0 w10 -- toastscreen; then
	out_is toastscreen "the canvas is the app's screen again after a toast" <<'EOF'
canvas=07e0
EOF
	if [ "$(od -An -tx1 -j $(( (100 * 640 + 100) * 2 )) -N2 "$R/dev/fb0" | tr -d ' \n')" = e007 ]; then
		ok "toastscreen: the screen shows the app's screen, not the page it started from"
	else
		bad "toastscreen: the screen after the toast is not the app's"
	fi
fi
mktree light
if at toastkeys 0 A -- toastkeys; then
	out_is toastkeys "a toast without wait leaves the button for the app" <<'EOF'
toast=0
key=A
EOF
fi
mktree light
env X7FE_ROOT="$R" X7FE_OUT="$OUT" X7FE_SCRIPT=w10 X7FE_BLOCK=1 \
    "$XU/apitest" keystop >"$LOG/keystop.out" 2>"$LOG/keystop.err" </dev/null &
kpid=$!
n=0
until grep -q '^ready' "$LOG/keystop.out" 2>/dev/null || [ $n -gt 200 ]; do
	sleep 0.05; n=$((n + 1))
done
sleep 0.3
kill -TERM $kpid 2>/dev/null
n=0
while kill -0 $kpid 2>/dev/null && [ $n -lt 100 ]; do sleep 0.05; n=$((n + 1)); done
if kill -0 $kpid 2>/dev/null; then
	kill -KILL $kpid 2>/dev/null
	bad "keystop: x7ui_key(-1) did not return after SIGTERM"
else
	wait $kpid
	late=$(sed -n 's/^late_ms=//p' "$LOG/keystop.out")
	if [ "$(sed -n 's/^key=//p' "$LOG/keystop.out")" = -1 ] &&
	   [ "$(sed -n 's/^stopped=//p' "$LOG/keystop.out")" = 1 ] &&
	   [ -n "$late" ] && [ "$late" -le 300 ]; then
		ok "x7ui_key(-1) returns -1 within ${late} ms of a real SIGTERM"
	else
		bad "keystop: $(tr '\n' ' ' <"$LOG/keystop.out")"
	fi
fi
echo "== start-up (this PC; optimised test build, no sanitizers) =="
mktree light
if [ -x "$XU/x7ui-fast" ]; then
	t0=$(date +%s%N)
	for i in 1 2 3 4 5 6 7 8 9 10; do
		X7FE_ROOT="$R" X7FE_SCRIPT=A "$XU/x7ui-fast" msgbox \
			--title hi --text hi >/dev/null 2>&1 ||
			bad "x7ui-fast msgbox"
	done
	t1=$(date +%s%N)
	echo "time: x7ui msgbox, start to exit, $(( (t1 - t0) / 10000 )) us per run (mean of 10)"
else
	echo "SKIP: the start-up time (no optimised test build)"
fi

echo "== gfx_text_has at the exact size (fix3-texthas.sh) =="
bash "$HERE/fix3-texthas.sh" || rc=1

echo "== docs/MAKING-APPS.md, apps-samples/, tools/apps/ (guide-check.sh) =="
BIN=$BIN bash "$HERE/guide-check.sh" || rc=1

# the pictures as PNG, for a human look (needs Pillow; never a check)
if python3 -c 'import PIL' 2>/dev/null; then
	mkdir -p "$XU/png"
	python3 - "$OUT" "$XU/png" <<'EOF'
import os, sys
from PIL import Image
for f in sorted(os.listdir(sys.argv[1])):
    if f.startswith('XU-') and f.endswith('.ppm'):
        Image.open(os.path.join(sys.argv[1], f)).save(
            os.path.join(sys.argv[2], f[:-4] + '.png'))
EOF
fi

# a feed_until_shot that hit its cap: the snapshot never came
if [ -s "$XU/feed-timeouts" ]; then
	while IFS= read -r l; do bad "$l"; done <"$XU/feed-timeouts"
fi

echo "== x7ui: $([ $rc -eq 0 ] && echo PASS || echo FAIL) =="
exit $rc
