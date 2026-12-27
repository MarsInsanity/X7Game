#!/bin/bash
# bios - Settings > System > BIOS Checklist (biospage.c, bioscheck.c,
# biosmd5.c).
#   - the data file matches the Owner's Guide and systems.txt (data_check.py);
#   - the matcher, the safe case-folded lookup, the MD5 and the session
#     cache (biostest.c, ASan + UBSan): OK, Wrong, Missing, found-not-
#     checked, a one-of group, a link out of bios/ and a huge file;
#   - the pages in the frontend suite: the checklist orders systems with
#     games first, A opens a system's files, the rows show the states, and
#     light/dark snapshots of both pages.
# Sourced by pages.sh, or run alone (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	BIOS_ALONE=1
fi

echo "== BIOS: the data file against the Owner's Guide =="
python3 -B "$REPO/tests/bios/data_check.py" "$REPO" || fail=1

echo "== BIOS: the matcher unit test =="
BIOSUT=$X7TEST_WORK/biostest
mkdir -p "$BIOSUT/root"
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wextra \
    -Wno-unused-parameter -I"$SRC" -o "$BIOSUT/bin" \
    "$REPO/tests/bios/biostest.c" "$SRC/bioscheck.c" "$SRC/biosmd5.c" \
    2>"$LOG/biostest.log"; then
	ASAN_OPTIONS=detect_leaks=1 "$BIOSUT/bin" "$BIOSUT/root" \
	    >"$LOG/biostest.out" 2>&1 || { echo "FAIL: biostest"; fail=1; }
	grep -E '^(ok|FAIL|biostest:)' "$LOG/biostest.out"
	grep -c '^ok:' "$LOG/biostest.out" | sed 's/^/biostest checks ok: /'
	grep -q '^biostest: PASS' "$LOG/biostest.out" || fail=1
	grep -qE 'AddressSanitizer|runtime error' "$LOG/biostest.out" &&
		{ echo "FAIL: sanitizer in biostest"; fail=1; }
else
	echo "FAIL: biostest build"; cat "$LOG/biostest.log"; fail=1
fi

echo "== BIOS: the pages =="
BIOSBASE=$FE/biosbase
[ -d "$BIOSBASE" ] || { mktree "$BIOSBASE"; chmod -R u+w "$BIOSBASE"; }
bios_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$BIOSBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
	mkdir -p "$PGROOT/share/roms/ts1" "$PGROOT/share/bios"
	printf 'game' >"$PGROOT/share/roms/ts1/game.bin"
	# the test table uses tiny files with published MD5s; no BIOS data
	cat >"$PGROOT/usr/share/x7game/frontend/bios.tsv" <<'EOF'
# frontend page test data (checksums only)
ts1	Test System One	bios/scph1001.bin	optional	psx-one	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts1	Test System One	bios/syscard2.pce	option-only	-	900150983cd24fb0d6963f7d28e17f72	Option dump (USA)	unit	Used if the emulator's BIOS option is set to System Card 2
ts1	Test System One	bios/other.bin	optional	psx-one	00000000000000000000000000000000	Bad dump	unit	-
ts2	Test System Two	bios/missing.bin	required	-	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts3	Test System Three	bios/unchecked.bin	optional	-	-	No checksum published	unit	-
ts4	Test System Four	bios/oneopt.bin	optional	-	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts5	Test System Five	bios/twoopt1.bin	optional	-	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts5	Test System Five	bios/twoopt2.bin	optional	-	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts6	Test System Six	bios/grp1.bin	optional	six-grp	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts6	Test System Six	bios/grp2.bin	optional	six-grp	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts7	Test System Seven	bios/rgus.bin	required	region:USA	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts7	Test System Seven	bios/rgus2.bin	required	region:USA	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts7	Test System Seven	bios/rgeu.bin	required	region:Europe	900150983cd24fb0d6963f7d28e17f72	Test dump (Europe)	unit	-
ts8	Test System Eight	bios/provided.bin	provided	-	-	Copied by X7 Game	unit	Provided by X7 Game
ts9	Test System Nine	bios/pair1.bin	optional	nine-pair	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
ts9	Test System Nine	bios/pair2.bin	optional	nine-pair	900150983cd24fb0d6963f7d28e17f72	Test dump (USA)	unit	-
EOF
	# exFAT/FAT names are case-insensitive: the file on the card is upper
	printf 'abc' >"$PGROOT/share/bios/SCPH1001.BIN"
	printf 'abc' >"$PGROOT/share/bios/syscard2.pce"
	printf 'bad' >"$PGROOT/share/bios/other.bin"
	printf 'plain' >"$PGROOT/share/bios/unchecked.bin"
	printf 'abc' >"$PGROOT/share/bios/grp1.bin"
	printf 'abc' >"$PGROOT/share/bios/rgus.bin"
}
bios_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="2026-12-18 10:00:00" "$@"
}

# Settings list: Battery, Storage, Memory, Display, Sound, Customization,
# Apps, Security, System (eighth Down), About. On System the checklist is
# the last row, after Reset all settings and the two USB rows (eight Downs
# with the switches on).
BIOSOPEN='w300,L1,w700,D,D,D,D,D,D,D,D,A,w700,D,D,D,D,D,D,D,D,D,A,w1200'
bios_fresh
bios_run bios_light "$BIOSOPEN,sBIOS-light,w2500,sBIOS-light-done,A,w900,sBIOS-light-one,B,w900,D,A,w900,sBIOS-light-two,B,w900,D,A,w900,sBIOS-light-three,B,w900,D,D,D,A,w900,sBIOS-light-six,B,w900,D,A,w900,sBIOS-light-seven,B,w900,D,A,w900,sBIOS-light-eight,q"
bios_fresh
printf 'theme=dark\n' >>"$PGROOT/share/system/x7-settings.cfg"
bios_run bios_dark "$BIOSOPEN,sBIOS-dark,w2500,sBIOS-dark-done,A,w900,sBIOS-dark-one,B,w900,q"
# Reduce motion Max: no slide, the rows are there at once
bios_fresh
printf 'reduce_motion=2\n' >>"$PGROOT/share/system/x7-settings.cfg"
bios_run bios_max "$BIOSOPEN,sBIOS-max,q"

echo "== BIOS: a game that does not start =="
# with the real list: ColecoVision needs one of six names, the Lynx none
bios_need() {	# <tag> <system> <what the emulator does> [a file for bios/]
	bios_fresh
	cp "$REPO/assets/bios/bios.tsv" "$PGROOT/usr/share/x7game/frontend/bios.tsv"
	rm -rf "$PGROOT/share/roms/"* "$PGROOT/share/bios/"*
	mkdir -p "$PGROOT/share/roms/$2"
	printf 'game' >"$PGROOT/share/roms/$2/game.zip"
	[ -z "${4:-}" ] || printf 'a wrong one' >"$PGROOT/share/bios/$4"
	bios_run "$1" "w300,A,w900,A,w3000,w3000,q" X7FE_FAKE_GAME="$3"
}
bios_toast() {	# <tag> <text, "" for none>
	local got
	got=$(sed -n 's/^x7fe: toast //p' "$LOG/$1.err" | head -1)
	if ! grep -q 'game over, status' "$LOG/$1.err"; then
		echo "FAIL: $1: the game did not run"; fail=1
	elif [ "$got" = "$2" ]; then
		echo "ok: $1: ${2:-no message}"
	else
		echo "FAIL: $1: says \"$got\", should say \"$2\""; fail=1
	fi
}
BIOSNEED="This system needs a BIOS file; see Settings > System > BIOS Checklist."
BIOSERR="The emulator stopped with error 1. Log: /share/system/logs/last-game.log"
bios_need bios_need colecovision "exit 1"
bios_toast bios_need "$BIOSNEED"
bios_need bios_there colecovision "exit 1" coleco.rom
bios_toast bios_there "$BIOSERR"
bios_need bios_neednot lynx "exit 1"
bios_toast bios_neednot "$BIOSERR"
bios_need bios_none snes "exit 1"
bios_toast bios_none "$BIOSERR"
bios_need bios_refused colecovision "exit 3"
bios_toast bios_refused "${BIOSERR/error 1/error 3}"
bios_need bios_ran colecovision "exit 0"
bios_toast bios_ran ""

echo "== BIOS: the checks =="
python3 -B "$PGDIR/bios_check.py" "$LOG" "$OUT" || fail=1

if [ -n "${BIOS_ALONE:-}" ]; then
	echo "== bios: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi
