#!/bin/bash
# The File Manager's screens: x7files built for the PC (X7_HEADLESS, ASan +
# UBSan, strict warnings at zero), driven by a script of buttons
# (X7FE_SCRIPT) over a fake screen, against a fake tree: /share, /boot and
# the system folders are folders of the work directory (X7FILES_*). What it
# did is read from the files it changed and from the lines it traces on
# stderr ("x7files: panel 0 /path", "msg TITLE | TEXT", "unlocked" ...).
# Snapshots in the light and dark theme and right to left get pixel checks.
# Called by run-tests.sh (it shares its work directory); alone it makes one.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
SRC=${X7_SRC:-$REPO/br2-external/package/x7-frontend/src}
. "$REPO/tests/lib/common.sh"
x7_work_init
U=$X7TEST_WORK/files-ui
GEN=$U/gen
BIN=$U/x7files-test
MKPIN=$U/mkpin
rc=0
rm -rf "$U"
mkdir -p "$GEN"

ok() { echo "ok: $*"; }
bad() { echo "FAIL: $*"; rc=1; }

mkvar() {	# the Makefile's variables
	make -s --no-print-directory -C "$1" -f Makefile \
	    -f <(printf 'print-var:\n\t@echo $(%s)\n' "$2") print-var
}
LIBSRC=$(mkvar "$SRC" X7UI_LIB_SOURCES | tr ' ' '\n' | sed "s|^|$SRC/|")
XWARN="-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes -Wmissing-declarations -Wshadow -Wstrict-prototypes -Wformat=2"
SAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"

echo "== builds =="
python3 -B "$REPO/tools/i18n/gen.py" "$REPO/assets/i18n" "$GEN/i18n_data.h" \
	>"$U/gen.log" 2>&1 || { bad "gen.py"; cat "$U/gen.log"; }
if gcc $SAN -std=gnu11 -DX7_HEADLESS $XWARN -I"$SRC" -I"$GEN" -o "$BIN" \
    "$SRC/x7files.c" "$SRC/fileops.c" "$SRC/security.c" $LIBSRC \
    "$HERE/statwrap.c" -Wl,--wrap=statfs,--wrap=statfs64,--wrap=fstatfs \
    -Wl,--wrap=fstatfs64,--wrap=statvfs,--wrap=statvfs64,--wrap=fstatvfs \
    -Wl,--wrap=fstatvfs64 -lm \
    2>"$U/build.log" && [ ! -s "$U/build.log" ]; then
	ok "x7files test build (ASan + UBSan), zero warnings"
else
	bad "x7files test build"; head -30 "$U/build.log"
	exit 1
fi
# the cut names (fit_end, fit_start): the program's own functions, against
# the one-character-at-a-time version, and a long path in a short time
FIT=$U/fit-test
if gcc $SAN -std=gnu11 -DX7_HEADLESS $XWARN \
    -Wno-unused-function -I"$SRC" -I"$GEN" -o "$FIT" "$HERE/fit_test.c" \
    "$SRC/fileops.c" "$SRC/security.c" $LIBSRC "$HERE/statwrap.c" \
    -Wl,--wrap=statfs,--wrap=statfs64,--wrap=fstatfs,--wrap=fstatfs64 \
    -Wl,--wrap=statvfs,--wrap=statvfs64,--wrap=fstatvfs,--wrap=fstatvfs64 \
    -lm 2>"$U/fit-build.log" &&
   [ ! -s "$U/fit-build.log" ]; then
	ok "the cut-name test builds (ASan + UBSan), zero warnings"
	if ASAN_OPTIONS=detect_leaks=1 "$FIT" >"$U/fit.out" 2>&1; then
		ok "fit_end / fit_start: $(tail -1 "$U/fit.out")"
	else
		bad "fit_end / fit_start"; head -20 "$U/fit.out"
	fi
else
	bad "the cut-name test build"; head -20 "$U/fit-build.log"
fi
if gcc -O1 -std=gnu11 -Wall -Wextra -I"$SRC" -o "$MKPIN" "$HERE/mkpin.c" \
    "$SRC/security.c" -DX7_HEADLESS 2>"$U/mkpin.log"; then
	:
else
	bad "mkpin build"; head "$U/mkpin.log"; exit 1
fi
# the same files for the console's build (no X7_HEADLESS), strict, host and MIPS
for f in x7files.c fileops.c; do
	if gcc -O2 -std=gnu11 $XWARN -Werror -I"$SRC" -c -o "$U/x.o" "$SRC/$f"; then
		ok "$f (host, device code), zero warnings"
	else
		bad "$f (host, device code)"
	fi
	if have_mips; then
		mipsel-linux-gnu-gcc -march=mips32r2 -O2 -std=gnu11 -ffast-math \
			$XWARN -Werror -I"$SRC" -c -o "$U/x.o" "$SRC/$f" &&
			ok "$f (MIPS), zero warnings" || bad "$f (MIPS)"
	fi
done
have_mips || x7_skip "the MIPS build of x7files.c - no mipsel-linux-gnu-gcc"

# ------------------------------------------------------------ the world
W=$U/w			# the fake file system: $W/share $W/boot $W/etc ...
OUT=$U/shots
mkdir -p "$OUT"

# a fresh tree; the PIN and the child mode of the console are made after
world() {
	rm -rf "$W"
	mkdir -p "$W/share/Dir1" "$W/boot/x7game" "$W/etc" "$W/sec" "$W/root"
	# the console's font tables (CJK, Arabic, Thai) where the frontend's
	# drawing code looks for them under the fake root; links, not copies
	# (some 6 MB, and a world is made a hundred times)
	mkdir -p "$W/root/usr/share/x7game/frontend/fonts"
	ln -s "$REPO"/assets/i18n/fonts/*.x7f \
		"$W/root/usr/share/x7game/frontend/fonts/"
	echo inner >"$W/share/Dir1/inner.txt"
	printf bee >"$W/share/b.txt"
	printf sea >"$W/share/c.txt"
	printf 'a\0b' >"$W/share/bin.dat"
	head -c 300000 /dev/zero | tr '\0' 'x' >"$W/share/big.txt"
	printf 'hello\nworld\n' >"$W/share/readme.txt"
	ln -s "$W/boot" "$W/share/linkout"
	echo secret >"$W/boot/x7game/secret.txt"
	echo root >"$W/etc/passwd"
	rm -f "$W/usbflag"
}
pin() { env X7FE_SEC_DIR="$W/sec" "$MKPIN" "$@"; }

# pinseq <digits>: the PIN wheel's keys to enter them, the last A entering
# (Up starts an untouched slot at 0 going up, Down at 9 going down)
pinseq() {
	local s=$1 out="" d i j n k

	for ((i = 0; i < ${#s}; i++)); do
		d=${s:i:1}
		if [ "$d" -le 4 ]; then k=U; n=$((d + 1));
		else k=D; n=$((10 - d)); fi
		for ((j = 0; j < n; j++)); do out="$out$k,"; done
		out="${out}A,"
	done
	printf '%s' "${out%,}"
}

# ui <name> <script> [VAR=value ...]: one run; RC, and the trace in $ERR
ui() {
	local name=$1 script=$2
	shift 2
	ERR=$U/$name.err
	mkdir -p "$OUT/$name"
	env X7FILES_ROOT="$W/share" X7FILES_TOP="$W" X7FILES_USB="$W/usbflag" \
	    X7FILES_MOUNTED=1 X7FE_ROOT="$W/root" X7FE_SEC_DIR="$W/sec" \
	    X7FE_OUT="$OUT/$name" X7FE_SCRIPT="$script" X7_THEME=light \
	    X7_LANG=en ASAN_OPTIONS=detect_leaks=1 "$@" \
	    timeout 120 "$BIN" 2>"$ERR"
	RC=$?
}
traced() { grep -qF -- "x7files: $1" "$ERR"; }
ptraced() { grep -qxF -- "x7files: $1" "$ERR"; }	# the whole line (a path that is a prefix of another)
puntraced() { ! grep -qxF -- "x7files: $1" "$ERR"; }
untraced() { ! grep -qF -- "x7files: $1" "$ERR"; }
sane() {	# no sanitizer report, no crash
	! grep -qE 'AddressSanitizer|UndefinedBehaviorSanitizer|LeakSanitizer|runtime error' "$ERR"
}
expect() {	# expect <name> <condition...>: the condition is a command
	local what=$1
	shift
	if "$@"; then ok "$what"; else bad "$what"; fi
}
body() { [ "$(cat "$1" 2>/dev/null)" = "$2" ]; }
gone() { [ ! -e "$1" ] && [ ! -L "$1" ]; }
differs() { [ -s "$1" ] && [ -s "$2" ] && ! cmp -s "$1" "$2"; }
finish() {	# finish <name>: the run ended well and said nothing wrong
	if [ "$RC" -ne 0 ] || ! sane; then
		bad "$1: exit $RC or a sanitizer report"
		head -20 "$ERR"
	fi
}

S=$W/share
echo "== start, quit, panels =="
world
ui start 'sA,Y,D,D,D,D,A'
finish start
expect "starts at /share: both panels" ptraced "panel 0 $S"
expect "the second panel too" ptraced "panel 1 $S"
expect "the snapshot was taken" [ -s "$OUT/start/A.ppm" ]
world
ui end-of-script 'U,D'
expect "a script that ends ends the program (exit 0)" [ "$RC" -eq 0 ]

echo "== moving about =="
world
ui nav 'A,sIN,B,sOUT'
finish nav
expect "A opens the folder" ptraced "panel 0 $S/Dir1"
expect "B goes back up to /share" [ "$(grep -c "panel 0 $S\$" "$ERR")" -ge 2 ]
world
ui nonup 'B'
finish nonup
expect "B at /share without a PIN: the System files message" \
	traced "msg System files | Set a PIN in Settings to open X7 Game's own files."
expect "... and stays" puntraced "panel 0 $W"
world
ui startfolder 'ST,sS'
expect "START opens the highlighted folder in the other panel" ptraced "panel 1 $S/Dir1"
world
ui startfile 'D,D,ST'
expect "START on a file: the other panel gets this folder" [ "$(grep -c "panel 1 $S\$" "$ERR")" -ge 2 ]
world
ui noparent 'U,U,A'
expect "no \"..\" at /share without a PIN (the first row is the first folder)" \
	ptraced "panel 0 $S/Dir1"
world
ui link-nopin 'D,A'
finish link-nopin
expect "a link out of /share, no PIN: refused" traced "msg System files |"
expect "... and the folder behind it is not listed" untraced "boot"

echo "== the PIN =="
world; pin 1111
ui pin-ok "A,sPAD,$(pinseq 1111)"
finish pin-ok
expect "the PIN pad is drawn: a headless snapshot" \
	[ -s "$OUT/pin-ok/PAD.ppm" ]
expect "... with every glyph" \
	grep -qF "x7ui: snapshot PAD missing=0" "$ERR"
expect "... it is the frontend's wheel (4 slots)" \
	grep -qF "x7ui: pinpad wheel 4" "$ERR"
expect "with a PIN set, \"..\" is listed at /share" ptraced "panel 0 $S"
expect "the PIN opens the folder above: unlocked, panel at /" traced "unlocked"
expect "... the panel goes up" ptraced "panel 0 $W"
# a 6-digit PIN whose file lost its pin_len line: the length is not known,
# so the pad asks 4, 5 or 6 first (the wheel's length cards) and checks
# what was typed (a guess of 4 would lock it out)
world; pin 111111 nolen
ui pin-nolen "A,sLEN,R,R,A,$(pinseq 111111)"
finish pin-nolen
expect "a 6-digit PIN with no pin_len line: the length cards first" \
	grep -qF "x7ui: pinpad length cards" "$ERR"
expect "... the 6-digit wheel opens" \
	grep -qF "x7ui: pinpad wheel 6" "$ERR"
expect "... and the PIN still opens" traced "unlocked"
world; pin 111111
ui pin-six "A,$(pinseq 111111)"
finish pin-six
expect "a 6-digit PIN with its length known: opens" traced "unlocked"
expect "... the wheel has its 6 slots" \
	grep -qF "x7ui: pinpad wheel 6" "$ERR"
# tries that cannot be written (a damaged security or playtime file): the
# PIN is not asked here - a start of the program would give the tries back
for dmg in nultail badusage; do
	world; pin 1111 $dmg
	ui "pin-$dmg" 'A,A'
	finish "pin-$dmg"
	expect "$dmg: said, the PIN is not asked" \
		traced "msg System files | The security settings cannot be saved"
	expect "... nothing opened" untraced "unlocked"
done
# a card that takes no write after the start (it went read-only, or full): a
# wrong try is only counted in memory, so after the first one this run does
# not ask for the PIN again (a start of the program would give the tries
# back), and says why - the same words as for a damaged file
world; pin 1111 nosave
ui pin-nosave "A,$(pinseq 0000),A,A,A,A,A"
finish pin-nosave
NOSAVE="msg System files | The security settings cannot be saved"
expect "a try that cannot be saved: tries lost" traced "tries lost"
expect "... and why the PIN stops being asked" traced "$NOSAVE"
expect "... the pad opened once only" \
	[ "$(grep -c '^x7ui: pinpad wheel' "$ERR")" -eq 1 ]
expect "... said again at every later try, no prompt" \
	[ "$(grep -cF "x7files: $NOSAVE" "$ERR")" -ge 3 ]
expect "... nothing opened" untraced "unlocked"
world; pin 1111
ui pin-wrong "A,sPAD,$(pinseq 0000),sWRONG"
finish pin-wrong
expect "a wrong PIN: the wheel stays up and shows tries left" \
	grep -qF "x7ui: pinpad status tries left: 4" "$ERR"
expect "... the status line is on the wheel (the snapshot changed)" \
	differs "$OUT/pin-wrong/PAD.ppm" "$OUT/pin-wrong/WRONG.ppm"
expect "... and nothing opened" untraced "unlocked"
expect "... the panel stayed" puntraced "panel 0 $W"
world; pin 1111
ui pin-cancel "A,sBEFORE,B"
finish pin-cancel
expect "B cancels the PIN pad: nothing opened" untraced "unlocked"
expect "... the snapshot is the pad" [ -s "$OUT/pin-cancel/BEFORE.ppm" ]
world; pin 1111
ui pin-link "D,D,A,$(pinseq 1111)"
finish pin-link
expect "a link out of /share asks the PIN, and with it goes in" traced "unlocked"
expect "... to the real folder behind the link" ptraced "panel 0 $W/boot"
world; pin 1111
ui pin-lockout "A,$(pinseq 0000),A,A,A,A,A,A,A,sLOCK"
finish pin-lockout
expect "wrong PINs: the wheel shows the tries left" \
	grep -qF "x7ui: pinpad status tries left: 4" "$ERR"
expect "... five wrong PINs: the cool-down is shown on the wheel" \
	grep -qF "x7ui: pinpad status Try again in" "$ERR"
expect "... the wheel says it is waiting" traced "pin wait"
expect "... extra A presses during the cool-down add no try" \
	[ "$(grep -cE '^x7files: pin (wrong|wait)' "$ERR")" -eq 5 ]
expect "... nor change the card's count" grep -qx 'fail=5' "$W/sec/security"
expect "... and never unlocked" untraced "unlocked"
expect "... the lockout screen is a snapshot" [ -s "$OUT/pin-lockout/LOCK.ppm" ]
ui pin-lockout-again "A,sAGAIN"
finish pin-lockout-again
expect "... and a new start still waits: the cool-down is in the file" \
	grep -qF "x7ui: pinpad status Try again in" "$ERR"
expect "... drawn on the wheel's first frame" [ -s "$OUT/pin-lockout-again/AGAIN.ppm" ]
# after the cool-down has passed, one more try is allowed: a wrong one is
# checked, counted (fail=6) and starts the next cool-down at 1:00
sed -i '/^fail_until=/d' "$W/sec/security"
ui pin-after-cool "A,$(pinseq 0000)"
finish pin-after-cool
expect "after the cool-down one more try is allowed: it was checked" \
	traced "pin wait"
expect "... counted: the next wait starts at its level" \
	grep -qx 'fail=6' "$W/sec/security"
expect "... shown on the wheel" \
	grep -qE 'x7ui: pinpad status Try again in (0:59|1:00)' "$ERR"
expect "... and nothing opened" untraced "unlocked"
# SIGTERM while the pad is up (the test build held open like the device)
# ends it at once, not unlocked; the cool-down line counts down meanwhile
world; pin 1111
fail_until=$(( $(date +%s) + 4 ))
sed -i -e 's/^fail=.*/fail=5/' -e "s/^fail_until=.*/fail_until=$fail_until/" \
    "$W/sec/security"
mkdir -p "$OUT/pin-term"
ERR=$U/pin-term.err
env X7FILES_ROOT="$W/share" X7FILES_TOP="$W" X7FILES_USB="$W/usbflag" \
    X7FILES_MOUNTED=1 X7FE_ROOT="$W/root" X7FE_SEC_DIR="$W/sec" \
    X7FE_OUT="$OUT/pin-term" X7FE_SCRIPT="A" X7FE_BLOCK=1 \
    X7_THEME=light X7_LANG=en ASAN_OPTIONS=detect_leaks=1 \
    "$BIN" >/dev/null 2>"$ERR" &
pid=$!
n=0
until [ "$(grep '^x7ui: pinpad status Try again in' "$ERR" 2>/dev/null |
           sort -u | wc -l)" -ge 2 ] || [ "$n" -gt 160 ]; do
    sleep 0.05
    n=$((n + 1))
done
sleep 0.2
kill -TERM "$pid" 2>/dev/null
n=0
while kill -0 "$pid" 2>/dev/null && [ "$n" -lt 100 ]; do
    sleep 0.05
    n=$((n + 1))
done
if kill -0 "$pid" 2>/dev/null; then
    kill -KILL "$pid" 2>/dev/null
    wait "$pid" 2>/dev/null
    bad "SIGTERM with the PIN pad up (X7FE_BLOCK) did not end it"
else
    wait "$pid"
    RC=$?
    expect "SIGTERM with the PIN pad up (X7FE_BLOCK) ends it: not unlocked" \
        [ "$RC" -eq 0 ]
    expect "... the pad was up first" \
        grep -q '^x7ui: pinpad wheel 4' "$ERR"
    expect "... the cool-down line recorded a new second" \
        [ "$(grep '^x7ui: pinpad status Try again in' "$ERR" |
            sort -u | wc -l)" -ge 2 ]
    expect "... no sanitizer report" sane
    expect "... and nothing was unlocked" untraced "unlocked"
fi
world; pin 1111
ui pin-once "A,$(pinseq 1111),D,D,A,B,B,B"
finish pin-once
expect "the PIN is asked once per run" [ "$(grep -c '^x7files: unlocked' "$ERR")" -eq 1 ]
world; pin - garbage
ui pin-garbage 'B'
finish pin-garbage
expect "a PIN that does not decode counts as no PIN: nothing opens" \
	traced "msg System files | Set a PIN in Settings to open X7 Game's own files."
world; pin 1111 unreadable
st=$?
if [ "$st" = 77 ]; then
	x7_skip "an unreadable security file - running as root, which can open it"
else
	ui pin-unreadable 'B'
	finish pin-unreadable
	expect "a security file that cannot be read: said, nothing opened" \
		traced "msg System files | Security settings could not be read"
	expect "... and nothing was unlocked" untraced "unlocked"
fi
chmod 600 "$W/sec/security" 2>/dev/null
world; pin 1111 child
ui child 'A'
expect "child mode: the program refuses to run (exit 2)" [ "$RC" -eq 2 ]
expect "... with the child mode toast" traced "toast Not available in child mode"
expect "... and shows no folder" untraced "panel"
# a save profile in the environment is child mode too (x7-launch's rule:
# any non-empty X7_SAVE_PROFILE, a bad name as well), with no PIN made
world
ui child-profile 'A' X7_SAVE_PROFILE=child
expect "a save profile in the environment: refused (exit 2)" [ "$RC" -eq 2 ]
expect "... with the same toast" traced "toast Not available in child mode"
expect "... and shows no folder" untraced "panel"
world
ui child-badprofile 'A' "X7_SAVE_PROFILE=Not A Word!"
expect "a save profile that is no plain word counts too" [ "$RC" -eq 2 ]
world
ui child-emptyprofile 'sA,Y,D,D,D,D,A' X7_SAVE_PROFILE=
finish child-emptyprofile
expect "an empty one is no profile: it starts" ptraced "panel 0 $S"

echo "== the drive =="
world
ui unmounted 'A' X7FILES_MOUNTED=0
finish unmounted
expect "no /share mounted, no PIN: said, and quits" traced "msg File Manager | The game card is not mounted."
expect "... without showing anything" untraced "panel"
world
: >"$W/usbflag"
ui usb-start 'A' 
finish usb-start
expect "a PC has the drive, no PIN: said, and quits" \
	traced "msg File Manager | A computer is using the card. Eject it there first."
expect "... without showing anything" untraced "panel"
world; pin 1111
ui unmounted-pin "A,R,A,$(pinseq 1111)" X7FILES_MOUNTED=0
finish unmounted-pin
expect "no /share, a PIN: offered, the PIN given: starts at /" ptraced "panel 0 $W"
world; pin 1111
: >"$W/usbflag"
# the PC has the drive: start at / with the PIN, go into /share, copy out of it
ui usb-op "A,R,A,$(pinseq 1111),D,D,D,D,A,D,D,D,X,A,w2000"
finish usb-op
expect "a PC has the drive: no copy out of /share" gone "$W/b.txt"
expect "... and it said so in the operation too" [ "$(grep -c 'A computer is using the card' "$ERR")" -ge 2 ]

echo "== copy, move, delete =="
world
ui copy 'ST,D,D,X,A,w2500'
finish copy
expect "copy: the file arrived" body "$S/Dir1/b.txt" bee
expect "copy: the source is still there" body "$S/b.txt" bee
expect "copy: said so" traced "toast Done"
world
ui move 'ST,D,D,D,D,D,X,D,A,w2500'
finish move
expect "move: the file arrived" body "$S/Dir1/c.txt" sea
expect "move: the source is gone" gone "$S/c.txt"
world
ui copy-link 'ST,D,X,A,w2500'
finish copy-link
expect "a link is copied as a link, never what it points at" [ -L "$S/Dir1/linkout" ]
expect "... the target is untouched" body "$W/boot/x7game/secret.txt" secret
world
ui copy-two 'ST,D,D,SE,D,D,SE,X,A,w2500'
finish copy-two
expect "two files copied in one action" [ "$(ls "$S/Dir1" | wc -l)" -eq 3 ]
expect "... the destination looked at once, not once per file" \
	traced "clean-scans 1"
world
echo old >"$S/Dir1/b.txt"
ui over-skip 'ST,D,D,X,A,w100,D,A,w2500'
finish over-skip
expect "a name that is there asks: Skip leaves it" body "$S/Dir1/b.txt" old
expect "... the question was asked" traced "exists b.txt 0"
world
echo old >"$S/Dir1/b.txt"
ui over-yes 'ST,D,D,X,A,w100,A,w2500'
finish over-yes
expect "Overwrite replaces it" body "$S/Dir1/b.txt" bee
world
echo old >"$S/Dir1/b.txt"
echo oldc >"$S/Dir1/c.txt"
ui over-cancel 'ST,D,D,SE,D,D,SE,X,A,w100,D,D,A,w2500'
finish over-cancel
expect "Cancel stops the copy: the first file is untouched" body "$S/Dir1/b.txt" old
expect "... and the second never asked" body "$S/Dir1/c.txt" oldc
world
echo old >"$S/Dir1/b.txt"
echo oldc >"$S/Dir1/c.txt"
ui over-all 'ST,D,D,SE,D,D,SE,X,A,w100,D,D,D,A,w2500'
finish over-all
expect "Overwrite all replaces both after one question" body "$S/Dir1/b.txt" bee
expect "... the second too" body "$S/Dir1/c.txt" sea
expect "... asked once" [ "$(grep -c '^x7files: exists' "$ERR")" -eq 1 ]
world
echo old >"$S/Dir1/b.txt"
echo oldc >"$S/Dir1/c.txt"
ui skip-all 'ST,D,D,SE,D,D,SE,X,A,w100,D,D,D,D,A,w2500'
finish skip-all
expect "Skip all leaves both" body "$S/Dir1/b.txt" old
expect "... and the second" body "$S/Dir1/c.txt" oldc
world
ui samefolder 'D,D,X,A'
finish samefolder
expect "both panels on one folder: said" traced "msg File Manager | Both panels show the same folder."
expect "... nothing copied over itself" body "$S/b.txt" bee

world
ui del-no 'D,D,X,D,D,D,A,A'
finish del-no
expect "delete: the question has No focused, A keeps the file" body "$S/b.txt" bee
world
ui del-yes 'D,D,X,D,D,D,A,R,A,w2500'
finish del-yes
expect "delete: Yes deletes" gone "$S/b.txt"
expect "... only that one" body "$S/c.txt" sea
world
ui del-many 'D,D,SE,D,SE,X,D,D,A,R,A,w2500'
finish del-many
expect "delete the marked: both gone" gone "$S/b.txt"
expect "... the second too" gone "$S/bin.dat"
expect "... an unmarked one stays" body "$S/c.txt" sea
world
ui del-folder 'X,D,D,D,A,R,A,w2500'
finish del-folder
expect "a folder goes with what is in it" gone "$S/Dir1"
world
ui del-link 'D,X,D,D,D,A,R,A,w2500'
finish del-link
expect "a link is deleted, not what it points at" gone "$S/linkout"
expect "... the folder behind it is whole" body "$W/boot/x7game/secret.txt" secret
world
ui size 'X,D,D,D,D,A,sSZ,B'
finish size
expect "size: a page with the numbers (no crash)" [ -s "$OUT/size/SZ.ppm" ]

echo "== a big tree: the delete question at once, then progress, B cancels =="
# 5,000 small files in 200 folders: the question comes before any scan, the
# marked folders go, and B stops a delete half way
bigtree() {
	rm -rf "$1"
	python3 - "$1" <<'PY'
import os, sys
root = sys.argv[1]
os.mkdir(root)
for i in range(200):
    d = os.path.join(root, "d%03d" % i)
    os.mkdir(d)
    for j in range(25):
        open(os.path.join(d, "f%02d.txt" % j), "w").close()
PY
}
# world has Big at the top of the list (the first folder)
world
bigtree "$S/Big"
ui big-del-ask 'A,Y,A,X,D,D,A,w300'
finish big-del-ask
df0=$(sed -n 's/^x7files: delete 200 frame \([0-9][0-9]*\) statfs [0-9][0-9]*$/\1/p' "$ERR" | head -1)
sc=$(sed -n 's/^x7files: ask delete 200 mount-scans \([0-9][0-9]*\) frame [0-9][0-9]* statfs [0-9][0-9]*$/\1/p' "$ERR" | head -1)
af=$(sed -n 's/^x7files: ask delete 200 mount-scans [0-9][0-9]* frame \([0-9][0-9]*\) statfs [0-9][0-9]*$/\1/p' "$ERR" | head -1)
sf0=$(sed -n 's/^x7files: delete 200 frame [0-9][0-9]* statfs \([0-9][0-9]*\)$/\1/p' "$ERR" | head -1)
sf1=$(sed -n 's/^x7files: ask delete 200 mount-scans [0-9][0-9]* frame [0-9][0-9]* statfs \([0-9][0-9]*\)$/\1/p' "$ERR" | head -1)
expect "a big marked tree: Delete asks for the 200 marked folders" \
	traced "ask delete 200"
expect "... with the mount table read twice, not once per name (no scan before it)" \
	test -n "$sc" -a "$sc" -le 2
expect "... within 2 script frames of choosing Delete" \
	test -n "$df0" -a -n "$af" -a "$((af - df0))" -le 32
expect "... with no statfs/statvfs call between choosing Delete and it" \
	test -n "$sf0" -a -n "$sf1" -a "$sf1" = "$sf0"
expect "... and the Delete question is on the screen" \
	grep -qF 'x7fe: dialog title=[Delete]' "$ERR"
expect "the delete timing trace names choosing Delete, the checks and the question drawn" \
	test "$(grep -c '^x7-files: delete timing: ' "$ERR")" -ge 5
expect "... with chosen and question drawn" \
	grep -qF 'x7-files: delete timing: chosen t=' "$ERR"
expect "... and question drawn" \
	grep -qF 'x7-files: delete timing: question drawn t=' "$ERR"
ui big-del-yes 'A,Y,A,X,D,D,A,R,A,w3000'
finish big-del-yes
expect "the marked folders of a big tree go with everything in them" \
	test -d "$S/Big" -a -z "$(ls -A "$S/Big")"
expect "... and it says Done" traced "toast Done"
world
bigtree "$S/Big"
ui big-del-cancel 'X,D,D,D,A,R,A,sPROG,w32,B,w3000'
finish big-del-cancel
left=$(find "$S/Big" -type f 2>/dev/null | wc -l)
expect "B during a delete of a big tree: the progress page was drawn" \
	[ -s "$OUT/big-del-cancel/PROG.ppm" ]
expect "... some of the tree is gone and the rest stays" \
	test "$left" -gt 0 -a "$left" -lt 5000
expect "... and it says Cancelled" traced "toast Cancelled"
expect "... with no error reported" untraced "msg Error"

echo "== rename, new folder =="
world
ui rename 'D,D,X,D,D,A,B,B,B,B,B,A,ST,w1000'
finish rename
expect "rename: the new name is there" body "$S/1" bee
expect "... the old one is gone" gone "$S/b.txt"
world
echo one >"$S/1"
ui rename-exists 'D,D,D,X,D,D,A,B,B,B,B,B,A,ST,A,w1000'
finish rename-exists
expect "rename onto a name that is there: said, nothing replaced" traced "msg Rename | 1 is there already"
expect "... both files whole" body "$S/b.txt" bee
world
ui mkdir 'Y,D,D,A,A,ST,w1000'
finish mkdir
expect "new folder is made" [ -d "$S/1" ]
world
mkdir "$S/1"
ui mkdir-exists 'Y,D,D,A,A,ST,A,w1000'
finish mkdir-exists
expect "new folder that is there: said" traced "msg New folder | 1 is there already"
world
ui mkdir-cancel 'Y,D,D,A,SE'
finish mkdir-cancel
expect "SELECT cancels the name: no folder" gone "$S/1"

echo "== a card taken out in the middle of an operation =="
# the copy ends, /share is gone (the test moves it away just before the
# panels are read again): the panels do not climb out of /share to "/"
# without the PIN
world
ui vanish 'ST,D,D,X,A,w2500' X7FILES_VANISH="$S"
finish vanish
expect "the card vanished: the panels stay on /share's side (no listing of the folder above)" \
	puntraced "panel 0 $W"
expect "... nor the other panel" puntraced "panel 1 $W"
expect "... the copy had been made" body "$W/share.gone/Dir1/b.txt" bee

echo "== the running system and the boot partition =="
# mi <mount point> <type> [rw|ro]: a mount table in which the world's
# device is that mount (the real table says the world is stored files)
mi() {
	local d maj min opt=${3:-rw}
	d=$(stat -c %d "$W")
	maj=$(( ((d >> 8) & 0xfff) | ((d >> 32) & ~0xfff) ))
	min=$(( (d & 0xff) | ((d >> 12) & ~0xff) ))
	printf '36 1 %s:%s / %s %s - %s src rw\n' "$maj" "$min" "$1" "$opt" "$2" \
		>"$U/mountinfo"
}
SYS="msg System files | This is the console's live system"
world
mi /run tmpfs
ui sys-delete 'D,D,X,D,D,D,A,A' X7FILES_MOUNTINFO="$U/mountinfo"
finish sys-delete
expect "the running system: delete refused, said" traced "$SYS"
expect "... the file is there" body "$S/b.txt" bee
ui sys-copy 'ST,D,D,X,A,A,w300' X7FILES_MOUNTINFO="$U/mountinfo"
finish sys-copy
expect "the running system: copy refused, said" traced "$SYS"
expect "... nothing copied" [ ! -e "$S/Dir1/b.txt" ]
ui sys-move 'ST,D,D,X,D,A,A,w300' X7FILES_MOUNTINFO="$U/mountinfo"
finish sys-move
expect "the running system: move refused, said" traced "$SYS"
expect "... the file stays" body "$S/b.txt" bee
ui sys-rename 'D,D,X,D,D,A,A' X7FILES_MOUNTINFO="$U/mountinfo"
finish sys-rename
expect "the running system: rename refused, said" traced "$SYS"
expect "... same name" body "$S/b.txt" bee
ui sys-mkdir 'Y,D,D,A,A' X7FILES_MOUNTINFO="$U/mountinfo"
finish sys-mkdir
expect "the running system: new folder refused, said" traced "$SYS"
ui sys-size 'X,D,D,D,D,A,A' X7FILES_MOUNTINFO="$U/mountinfo"
finish sys-size
expect "the running system: size refused, said" traced "$SYS"
expect "... no size page" untraced "msg Size"
for t in proc sysfs devtmpfs configfs debugfs tracefs securityfs cgroup2; do
	world
	mi /x "$t"
	ui "sys-$t" 'D,D,X,D,D,D,A,A' X7FILES_MOUNTINFO="$U/mountinfo"
	finish "sys-$t"
	expect "$t: delete refused, the file is there" traced "$SYS"
done
world
mi /tmp tmpfs
ui sys-tmp 'D,D,X,D,D,D,A,R,A,w2500' X7FILES_MOUNTINFO="$U/mountinfo"
finish sys-tmp
expect "another tmpfs is stored files: delete goes" gone "$S/b.txt"

# a read-only file system (the root): refused at once, in one message, never
# one question per file (X7FILES_RDONLY says which folder the test makes so)
RO="msg File Manager | This folder is read-only"
world
ui ro-delete 'D,D,X,D,D,D,A,A' X7FILES_RDONLY="$S"
finish ro-delete
expect "read-only: delete refused, said once" traced "$RO"
expect "... once" [ "$(grep -cF "x7files: $RO" "$ERR")" -eq 1 ]
expect "... no question per file" untraced "msg Error"
expect "... the file is there" body "$S/b.txt" bee
world
ui ro-copy 'ST,D,D,X,A,A,w300' X7FILES_RDONLY="$S"
finish ro-copy
expect "read-only: copy refused, said" traced "$RO"
expect "... nothing copied" [ ! -e "$S/Dir1/b.txt" ]
world
ui ro-move 'ST,D,D,X,D,A,A,w300' X7FILES_RDONLY="$S"
finish ro-move
expect "read-only: move refused, said" traced "$RO"
expect "... the file stays" body "$S/b.txt" bee
world
ui ro-rename 'D,D,X,D,D,A,A' X7FILES_RDONLY="$S"
finish ro-rename
expect "read-only: rename refused, said" traced "$RO"
expect "... same name" body "$S/b.txt" bee
world
ui ro-mkdir 'Y,D,D,A,A' X7FILES_RDONLY="$S"
finish ro-mkdir
expect "read-only: new folder refused, said" traced "$RO"
world
ui ro-size 'X,D,D,D,D,A,A' X7FILES_RDONLY="$S"
finish ro-size
expect "read-only: Size is reading, it goes" untraced "$RO"
world
ui ro-elsewhere 'D,D,X,D,D,D,A,R,A,w2500' X7FILES_RDONLY="$W/etc"
finish ro-elsewhere
expect "read-only somewhere else: delete goes" gone "$S/b.txt"
# read-only from the mount table's ro flag (the mount's own or the
# superblock's options)
world
mi / ext4 ro
ui ro-mount 'D,D,X,D,D,D,A,A' X7FILES_MOUNTINFO="$U/mountinfo"
finish ro-mount
expect "a ro mount in the table: delete refused, said once" traced "$RO"
expect "... once" [ "$(grep -cF "x7files: $RO" "$ERR")" -eq 1 ]
expect "... before any question" untraced "ask delete"
expect "... the file is there" body "$S/b.txt" bee

world
mi /boot vfat
ui boot-no 'D,D,X,D,D,D,A,A' X7FILES_MOUNTINFO="$U/mountinfo"
finish boot-no
expect "the boot partition: delete asks first" traced "bootwarn"
expect "... No (the default) leaves the file" body "$S/b.txt" bee
world
mi /boot vfat
ui boot-yes 'D,D,X,D,D,D,A,R,A,R,A,w2500' X7FILES_MOUNTINFO="$U/mountinfo"
finish boot-yes
expect "the boot partition: Yes, then the usual question: deleted" gone "$S/b.txt"
world
mi /boot vfat
ui boot-copy 'ST,D,D,X,A,R,A,w2500' X7FILES_MOUNTINFO="$U/mountinfo"
finish boot-copy
expect "the boot partition: copy into it asks too" traced "bootwarn"
expect "... Yes: copied" body "$S/Dir1/b.txt" bee
world
ui share-nowarn 'D,D,X,D,D,D,A,R,A,w2500'
finish share-nowarn
expect "stored files: no warning" untraced "bootwarn"

echo "== marks, view, details, disk =="
world
ui marks 'SE,SE,sM,Y,A,sALL,Y,D,A,sNONE'
finish marks
expect "mark all, mark none, SELECT marks and moves down" [ -s "$OUT/marks/NONE.ppm" ]
world
ui view 'D,D,D,D,D,D,A,A,sV,B,B'
finish view
expect "View of a text file: a page" [ -s "$OUT/view/V.ppm" ]
world
ui view-bin 'D,D,D,D,A,A'
finish view-bin
expect "a file with a NUL byte: not text" traced "msg File Manager | This is not a text file"
world
ui view-big 'D,D,D,A,A'
finish view-big
expect "a file over 256 KiB: too big" traced "msg File Manager | This file is too big to view"
world
# a pipe is never opened to be viewed (mode 000: opening it would fail with
# "Not permitted" when not root - the answer is the same either way)
mkfifo -m 000 "$S/zz.fifo"
ui view-fifo 'D,D,D,D,D,D,D,A,A,A'
finish view-fifo
expect "a pipe: not text, and not opened" traced "msg File Manager | This is not a text file"
world
ln -sf "$W/boot/x7game/secret.txt" "$S/readme.txt"
ui view-link-out 'D,D,D,D,D,D,A,A'
finish view-link-out
expect "a link to a file outside /share: the PIN's business, no PIN: refused" \
	traced "msg System files |"
world
ui details 'D,D,D,D,D,D,A,D,A,sD,B'
finish details
expect "details of a file" [ -s "$OUT/details/D.ppm" ]
world
ui disk 'Y,D,D,D,A,sDK,B'
finish disk
expect "disk info" [ -s "$OUT/disk/DK.ppm" ]

echo "== names that are shell syntax =="
world
echo x >"$S/\$(touch PWNED)"
echo x >"$S/a;touch PWNED;b"
printf 'x' >"$S/it's \"quoted\""
ui shellnames 'ST,D,D,SE,SE,D,D,D,D,SE,X,A,w2500'
finish shellnames
dollar='$(touch PWNED)'
quoted="it's \"quoted\""
expect "names with \$() ; quotes copy as plain names" \
	[ -e "$S/Dir1/a;touch PWNED;b" -a -e "$S/Dir1/$dollar" -a -e "$S/Dir1/$quoted" ]
expect "no command was run" gone "$W/PWNED"
expect "... not in the folder it runs in either" gone "PWNED"

echo "== the look: both themes, right to left =="
world
ui look-light 'sL' X7_THEME=light
world
ui look-dark 'sL' X7_THEME=dark
missing() { grep -oE 'snapshot L missing=[0-9]+' "$ERR" | tail -1 | cut -d= -f2; }
world
ui look-rtl 'sL' X7_LANG=ar X7FE_FORCE_RTL=1
expect "Arabic: the title and the rows are drawn with real glyphs (none missing)" \
	[ "$(missing)" = 0 ]
world
ui look-lang 'sL' X7_LANG=de
# the scripts' own languages, each with its font table: no glyph is missing
# (a missing one is drawn as a box). The same run with no font tables is the
# control: the check must see boxes there, or it proves nothing
world
ui look-ja 'sL' X7_LANG=ja
expect "Japanese: no glyph missing" [ "$(missing)" = 0 ]
world
ui look-zh 'sL' X7_LANG=zh-CN
expect "Chinese: no glyph missing" [ "$(missing)" = 0 ]
world
rm -rf "$W/root/usr"
ui look-ar-nofont 'sL' X7_LANG=ar X7FE_FORCE_RTL=1
expect "control: with no font tables the Arabic screen has boxes" \
	[ "$(missing)" -gt 0 ]
ui look-ja-nofont 'sL' X7_LANG=ja
expect "control: ... and the Japanese one" [ "$(missing)" -gt 0 ]
python3 - "$OUT" <<'EOF' && ok "pixel checks: themes, mirrored panels, the title" || bad "pixel checks"
import sys

def load(name):
    with open('%s/%s/L.ppm' % (sys.argv[1], name), 'rb') as f:
        data = f.read()
    # P6 w h 255 \n bytes
    parts = data.split(b'\n', 3)
    w, h = (int(v) for v in parts[1].split())
    pix = parts[3]
    return w, h, pix

def px(img, x, y):
    w, h, pix = img
    o = (y * w + x) * 3
    return tuple(pix[o:o + 3])

L = load('look-light')
D = load('look-dark')
R = load('look-rtl')
G = load('look-lang')
bad = []
if L[0] != 640 or L[1] != 480:
    bad.append('size')
bgl, bgd = px(L, 2, 2), px(D, 2, 2)
if bgl == bgd:
    bad.append('the dark theme has the light background')
if sum(bgl) < sum(bgd):
    bad.append('light darker than dark')
# the active panel: its border is the accent fill, left in LTR, right in RTL
if px(L, 21, 200) == bgl:
    bad.append('no panel border at the left in LTR')
if px(R, 618, 200) != px(L, 21, 200):
    bad.append('the active panel is not mirrored to the right')
if px(R, 312, 200) != px(L, 327, 200):
    bad.append('the second panel is not mirrored to the left')

def ink(img, x0, x1, y0, y1, bg):
    return any(px(img, x, y) != bg for x in range(x0, x1) for y in range(y0, y1))

# the title ("File Manager") starts at the left in LTR, at the right in RTL
if not ink(L, 24, 120, 12, 32, bgl) or ink(L, 400, 640, 12, 32, bgl):
    bad.append('the title is not at the left in LTR')
bgr = px(R, 2, 2)
if not ink(R, 500, 616, 10, 34, bgr) or ink(R, 0, 300, 10, 34, bgr):
    bad.append('the title is not at the right in RTL')
if px(G, 2, 2) != bgl:
    bad.append('another language changed the background')
if bad:
    print('\n'.join(bad))
    sys.exit(1)
EOF

echo "== nothing left behind =="
# a copy's temporary names, a made PWNED
if find "$W" -name '.x7files-*' | grep -q .; then
	bad "a temporary file was left behind"
else
	ok "no temporary copy left behind"
fi

exit $rc
