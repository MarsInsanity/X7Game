#!/bin/bash
# ports - the Ports system of the Games page (docs/PORTS-PLAN.md, "The
# frontend and the launcher") over a fake roms/ports tree: x7-portcfg
# (x7-sandbox's validator, built for the PC) checks each port, x7-thumb
# (built for the PC too) decodes the box art and the setup QR.
#   - the scan: valid ports (libretro and native), one without its game
#     files, one not for this console (an x86 program), a damaged one (bad
#     JSON), a folder that is a link; the launchers (*.sh) and media/ left
#     out; no x7-portcfg on the console: no Ports system;
#   - Home and the list: the system after the systems.txt ones, its model
#     (ports.x7s: an R36S with a microSD card), sorted by name, the notes
#     and the greyed rows, the box art;
#   - A: a greyed port says why (toast), a missing-files port opens "Needs
#     game files" (the file, the folder, the guide's address, the QR), B
#     back; a port that starts: x7-launch --port <id>, and what its exit
#     statuses say (a refusal only without /run/x7-emu.port);
#   - the options: no Rename, no Delete, the port's kind;
#   - search finds a port; child mode blocks the system and single ports.
# Snapshots PT-*. Sourced by pages.sh after the other scenarios, or run
# alone (it then builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	PT_ALONE=1
fi
PTNOW='2026-03-04 10:11:12'
PTBASE=$FE/ptbase
PTCFG=share/system/x7-settings.cfg
PTCHECK_SRC=$REPO/br2-external/package/x7-sandbox/src/x7-portcfg.c
PTMKELF=$REPO/tests/sandbox/mkelf.py

pt_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$PTBASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
	mkdir -p "$PGROOT/run"
}
pt_cfg() { printf '%s\n' "$@" >>"$PGROOT/$PTCFG"; }
pt_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$PTNOW" X7FE_THUMB_WAIT=1 "$@"
}
# the security file (child mode: a PIN, 0000 at one PBKDF2 round, then
# these lines), in a folder the test build is pointed at (X7FE_SEC_DIR)
PTSALT=00112233445566778899aabbccddeeff
PTHASH=$(python3 -I -c 'import hashlib, sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$PTSALT")
pt_sec() {
	mkdir -p "$PGROOT/ptsec"
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\nboot_lock=0\n' \
		"$PTSALT" "$PTHASH" >"$PGROOT/ptsec/security"
	printf '%s\n' "$@" >>"$PGROOT/ptsec/security"
	chmod 600 "$PGROOT/ptsec/security"
}

. "$PGDIR/portsfix.sh"
rm -rf "$PTBASE"
mktree "$PTBASE"
chmod -R u+w "$PTBASE"
if ! ports_fixture "$PTBASE" >"$LOG/pt-fixture.log" 2>&1; then
	if [ -f "$PTCHECK_SRC" ] && [ -f "$PTMKELF" ]; then
		echo "FAIL: PT: the fake ports tree"; cat "$LOG/pt-fixture.log"
		fail=1
	else
		echo "SKIP: PT: the Ports system (no x7-portcfg.c or mkelf.py yet)"
	fi
else
	echo "== PT: the Ports system =="
	echo "ok: x7-portcfg and x7-thumb built for the PC, zero warnings"

	# Home: snes, psx, fbneo (systems.txt), then Ports. The Game page's
	# list, sorted: 2048 ('#' first), Arm Thing, broken, Diablo 1,
	# Gweled, linked, Quake
	PTHOME='w300,R,w500,R,w500,R,w700'
	PTLIST="$PTHOME,A,w1200"

	# the pictures (light) and the walk: Home on Ports, the list, the
	# missing-files port and its page, back; a greyed one's toast. The
	# carousel's games go Left/Right, the list's Up/Down
	for v in car lst; do
		pt_fresh
		if [ $v = lst ]; then
			pt_cfg games_view=list
			n=D p=U
		else
			n=R p=L
		fi
		pt_run pt_$v "$PTHOME,sPT-$v-home,A,w1200,sPT-$v-list,$n,w300,$n,w300,$n,w900,sPT-$v-diablo,A,w600,sPT-$v-needs,D,D,D,D,w600,sPT-$v-needs-end,B,w600,sPT-$v-back,$p,w300,$p,w900,A,w300,sPT-$v-arch,w300,$n,w900,A,w300,q"
	done
	# Arabic: the list and the page mirrored (Home's next system is on the
	# left, right to left)
	pt_fresh
	pt_cfg games_view=list language=ar
	pt_run pt_ar "w300,L,w500,L,w500,L,w700,sPT-ar-home,A,w1200,sPT-ar-list,D,w300,D,w300,D,w900,A,w600,sPT-ar-needs,q"

	# launching: a libretro and a native port; what the launcher's exit
	# statuses say (6-8 refusals only while /run/x7-emu.port is absent)
	PTARGS="printf '%s %s %s\n' \"\$0\" \"\$1\" \"\$2\" >>'$PGROOT/run/pt-args'"
	pt_fresh
	pt_cfg games_view=list
	pt_run pt_go "$PTLIST,A,w3000,w3000,D,w300,D,w300,D,w300,D,w900,A,w3000,w3000,q" \
		X7FE_FAKE_GAME="$PTARGS; exit 0"
	cp "$PGROOT/run/pt-args" "$LOG/pt-args" 2>/dev/null
	for c in 6 7 7a 8 8p 5 4 3 125 sig; do
		pt_fresh
		case $c in
		8p) fake="touch '$PGROOT/run/x7-emu.port'; exit 8" ;;
		# the card changed after the list was read: 2048's core is an
		# x86 one now, x7-launch refuses with 7, x7-portcfg says arch
		7a) fake="python3 -I '$REPO/tests/sandbox/mkelf.py' '$PGSHARE/roms/ports/2048/2048_libretro.so' x86; exit 7" ;;
		# the port dies of a signal (a core that crashes in RetroArch: x7-sandbox
		# ends the same way, the frontend says so)
		sig) fake="kill -SEGV \$\$" ;;
		# 125: the box could not be built (x7-sandbox's own code, the
		# kernel lacks what a port needs): its own message, not "error 125"
		125) fake="exit 125" ;;
		*) fake="exit $c" ;;
		esac
		pt_run pt_rc$c "$PTLIST,A,w3000,w3000,w2000,q" \
			X7FE_FAKE_GAME="$fake"
		[ -e "$PGROOT/run/x7-emu.port" ] && echo left >"$LOG/pt_rc$c.portfile"
	done

	# mmap_wc: a launcher script's box turns the screen's write-combining
	# off while it runs; a box killed outright leaves it off, so the
	# frontend puts the system setting back at start-up and after every
	# game/port/app that ends (a SIGKILLed one included)
	PTCWC=$PGROOT/sys/module/hc16xx_gma_fb/parameters/mmap_wc
	pt_fresh
	pt_cfg games_view=list
	mkdir -p "$(dirname "$PTCWC")"
	printf 'fb_writecombine=1\n' >"$PGROOT/run/x7game.conf"
	printf 'N\n' >"$PTCWC"
	pt_run pt_wc_start q
	cat "$PTCWC" >"$LOG/pt_wc_start.out" 2>/dev/null
	pt_fresh
	pt_cfg games_view=list
	mkdir -p "$(dirname "$PTCWC")"
	printf 'fb_writecombine=0\n' >"$PGROOT/run/x7game.conf"
	printf 'Y\n' >"$PTCWC"
	pt_run pt_wc_start0 q
	cat "$PTCWC" >"$LOG/pt_wc_start0.out" 2>/dev/null
	pt_fresh
	pt_cfg games_view=list
	mkdir -p "$(dirname "$PTCWC")"
	printf 'fb_writecombine=1\n' >"$PGROOT/run/x7game.conf"
	printf 'Y\n' >"$PTCWC"
	pt_run pt_wc_kill "$PTLIST,A,w3000,w3000,w2000,q" \
		X7FE_FAKE_GAME="printf 'N\n' > '$PTCWC'; kill -KILL \$\$"
	cat "$PTCWC" >"$LOG/pt_wc_kill.out" 2>/dev/null

	# FN over a port: a libretro one gets the game's menu, a native one
	# an app's (Continue, Exit Game)
	pt_fresh
	pt_cfg games_view=list
	pt_run pt_fn "$PTLIST,A,w4500,FN,w600,q" X7FE_FAKE_GAME='exec sleep 30'
	pt_fresh
	pt_cfg games_view=list
	pt_run pt_fnn "$PTLIST,D,w300,D,w300,D,w300,D,w900,A,w4500,FN,w600,q" \
		X7FE_FAKE_GAME='exec sleep 30'
	# a TreeFrogUI launcher script no config.json names (type=script) is a
	# native port to the menu, listed last here (Zed), started by its id
	pt_fresh
	pt_cfg games_view=list
	printf '#!/bin/sh\nexit 0\n' >"$PGSHARE/roms/ports/Zed.sh"
	pt_run pt_fns "$PTLIST,D,w300,D,w300,D,w300,D,w300,D,w300,D,w300,D,w900,A,w4500,FN,w600,q" \
		X7FE_FAKE_GAME='exec sleep 30'


	# x7-emu.info and x7-emu.cheats come from the emulator, for a libretro
	# port from code on the card: hostile contents never pass. The menu
	# reads them once its picture is up (a framebuffer, as the FN walks
	# have); each case is one start of 2048 with a fake RetroArch writing
	# the file, then FN
	pt_fb() {
		mkdir -p "$PGROOT/dev" "$PGROOT/sys/bus/platform/devices/1883a000.framebuffer"
		head -c $((640 * 480 * 2 * 2)) /dev/zero >"$PGROOT/dev/fb0"
		echo off >"$PGROOT/sys/bus/platform/devices/1883a000.framebuffer/scale"
	}
	PTSAVE=/share/saves/ports/2048
	python3 -B - "$LOG/pt-info" "$PTSAVE" <<'EOF'
import os, sys
d, save = sys.argv[1], sys.argv[2]
os.makedirs(d, exist_ok=True)
long_line = "x" * 3000
cases = {
    "ok": "emu=retroarch\nstate=%s/2048.state%%d\ncheats=%s/cheats/2048.cht\n" % (save, save),
    "fmt": "state=%s/%%s%%n%%x%%d\n" % save,
    "two": "state=%s/a%%d.b%%d\n" % save,
    "none": "state=/boot/x7game/security\n",
    "dots": "state=/share/saves/../../boot/x7game/s%d\n",
    "out": "state=/etc/x7game%d\n",
    "dir": "state=/share/sav%des/a\n",
    "ctl": "state=/share/saves/a\x1b[2J%d\n",
    # a line too long is skipped whole, never read in parts: a "state="
    # past the buffer's end is no line of its own
    "split": "x" * 1023 + "state=/share/saves/a%d\nstate=/boot/b%d\n",
    "skip": long_line + "\nstate=%s/2048.state%%d\n" % save,
    "huge": "x" * (200 << 10) + "\nstate=%s/2048.state%%d\n" % save,
    "cheatpath": "state=%s/2048.state%%d\ncheats=/share/../etc/shadow\n" % save,
    # a file written on a PC, or by a port's own code: CR LF line endings
    "crlf": "emu=retroarch\r\nstate=%s/2048.state%%d\r\n"
            "cheats=%s/cheats/2048.cht\r\nlast=save 4 ok\r\n" % (save, save),
    # a key with nothing after it says nothing (never a later line)
    "empty": "state=\ncheats=\nlast=\n",
    # the last save's result (0002's last=save <slot> ok|fail): a toast at
    # the next menu open
    "lastok": "emu=retroarch\nstate=%s/2048.state%%d\nlast=save 3 ok\n" % save,
    "lastfail": "state=%s/2048.state%%d\nlast=save 2 fail\n" % save,
    # and nothing else is a result: a slot out of range or not digits,
    # another word, another command, more words or double spaces
    "lastbad": "state=%s/2048.state%%d\nlast=save -1 ok\nlast=save 1000 ok\n"
               "last=load 1 ok\nlast=save 3 maybe\nlast=save 3 ok extra\n"
               "last=save  3 ok\nlast=save 3 OK\nlast=saves 3 ok\n" % save,
}
for k, v in cases.items():
    open(os.path.join(d, k), "w").write(v)
# cheats: control characters in the text, a 20 MB file (read up to its
# budget only)
open(os.path.join(d, "cheats-ctl"), "w").write(
    "0\t1\tInfinite\x1b[31m lives\r\n1\t0\tA\nB\tbad\n2\t1\t\x07bell\n")
with open(os.path.join(d, "cheats-huge"), "w") as f:
    for i in range(70000):
        f.write("%d\t0\tcheat %d %s\n" % (i, i, "y" * 280))
# the PIPE_BUF test: 242 cheats with six-digit indices, so that toggling all
# of them is 242 * "CHEAT_SET 900241 1\n" = 4114 bytes, over one PIPE_BUF
with open(os.path.join(d, "cheats-batch"), "w") as f:
    for i in range(242):
        f.write("%d\t0\tcheat %d\n" % (900000 + i, i))
EOF
	for c in ok fmt two none dots out dir ctl split skip huge cheatpath \
		 cheats-ctl cheats-huge crlf empty lastok lastfail lastbad; do
		pt_fresh
		pt_fb
		info=$c
		cheats=
		case $c in
		cheats-*) info=ok cheats=$c ;;
		esac
		fake="cp '$LOG/pt-info/$info' '$PGROOT/run/x7-emu.info'"
		[ -n "$cheats" ] && fake="$fake; cp '$LOG/pt-info/$cheats' '$PGROOT/run/x7-emu.cheats'"
		pt_run pt_info_$c "$PTLIST,A,w4500,FN,w600,D,A,w600,B,B,w300,q" \
			X7FE_FAKE_GAME="$fake; exec sleep 30"
	done

	# A batch of changed cheats larger than one PIPE_BUF is refused whole
	# (bug: half of it would reach the emulator while the menu kept them
	# all as unchanged). The pipe is there - a fake emulator holds it open -
	# so a refusal is the menu's own, not a missing FIFO. 242 toggles of
	# six-digit indices are 4114 bytes; the test script holds 512 tokens.
	pt_fresh
	pt_fb
	BATCHKEYS=
	i=0
	while [ $i -lt 242 ]; do
		BATCHKEYS="$BATCHKEYS,D,A"
		i=$((i + 1))
	done
	pt_run pt_batch "$PTLIST,A,w4500,FN,w600,D,D,D,D,A$BATCHKEYS,B,B,w600,q" \
		X7FE_FAKE_GAME="cp '$LOG/pt-info/ok' '$PGROOT/run/x7-emu.info'; cp '$LOG/pt-info/cheats-batch' '$PGROOT/run/x7-emu.cheats'; mkfifo '$PGROOT/run/x7-emu.cmd'; exec 3<>'$PGROOT/run/x7-emu.cmd'; exec sleep 30"
	if [ -p "$PGROOT/run/x7-emu.cmd" ]; then
		echo there >"$LOG/pt_batch.fifo"
	else
		echo missing >"$LOG/pt_batch.fifo"
	fi

	# the refused batch does not take the menu's action with it: Save
	# sends SAVE_STATE_SLOT on its own, and no cheat (the batch was
	# refused whole, the emulator kept its cheats) reaches the pipe
	pt_fresh
	pt_fb
	pt_run pt_batch_action "$PTLIST,A,w4500,FN,w600,D,D,D,D,A$BATCHKEYS,B,U,U,U,A,w600,A,w600,q" \
		X7FE_FAKE_GAME="cp '$LOG/pt-info/ok' '$PGROOT/run/x7-emu.info'; cp '$LOG/pt-info/cheats-batch' '$PGROOT/run/x7-emu.cheats'; mkfifo '$PGROOT/run/x7-emu.cmd'; cat '$PGROOT/run/x7-emu.cmd' >'$LOG/pt_batch_action.cmd' & sleep 0.2; exec sleep 30"

	# the time's-up save of a libretro port in child mode (10 s of the
	# allowance left): the frontend removes the slot's old file first. A
	# pattern without %d names no slot (nothing removed); a save folder
	# with a link in it is not followed (the old file outside stays)
	pt_victim() {
		mkdir -p "$PGROOT/outside"
		printf 'victim\n' >"$PGROOT/outside/x.state10"
		printf 'victim\n' >"$PGSHARE/victim.txt"
		mkdir -p "$PGSHARE/saves/ports/2048"
		ln -s "$PGROOT/outside" "$PGSHARE/saves/ports/2048/l"
		printf 'played_s=50\nrest_s=0\nrest_need_s=0\n' \
			>"$PGROOT/ptsec/playtime"
	}
	for c in nod link; do
		pt_fresh
		pt_sec child=1 mode=block limit_min=1
		pt_victim
		case $c in
		nod) pat=/share/victim.txt ;;
		link) pat=/share/saves/ports/2048/l/x.state%d ;;
		esac
		pt_run pt_tu_$c "$PTLIST,A,w16000,q" X7FE_SEC_DIR="$PGROOT/ptsec" \
			X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/secemu.py $PGROOT $pat"
		cat "$PGSHARE/victim.txt" "$PGROOT/outside/x.state10" \
			>"$LOG/pt_tu_$c.victims" 2>&1
		cp "$PGROOT/run/game.log" "$LOG/pt_tu_$c.game.log" 2>/dev/null
	done

	# a port that ignores SIGTERM cannot be left: Exit Game (the native
	# port's app menu) and the time's-up save both end it by SIGKILL to
	# its group within 5 s of the SIGTERM, and the lock comes up
	PTIGN='trap "" TERM; exec sleep 100'
	pt_fresh
	pt_cfg games_view=list
	pt_fb
	pt_run pt_kill_exit "$PTLIST,D,w300,D,w300,D,w300,D,w900,A,w4500,FN,w600,D,A,w9000,q" \
		X7FE_FAKE_GAME="$PTIGN"
	# Exit Game on it: the box ends of SIGTERM (as x7-sandbox mirrors what
	# cubevol's program died of), which is asked for, not an error
	pt_fresh
	pt_cfg games_view=list
	pt_fb
	printf '#!/bin/sh\nexit 0\n' >"$PGSHARE/roms/ports/Zed.sh"
	pt_run pt_exit_s "$PTLIST,D,w300,D,w300,D,w300,D,w300,D,w300,D,w300,D,w900,A,w4500,FN,w600,D,A,w9000,q" \
		X7FE_FAKE_GAME='exec sleep 30'
	pt_fresh
	pt_sec child=1 mode=block limit_min=1
	printf 'played_s=50\nrest_s=0\nrest_need_s=0\n' >"$PGROOT/ptsec/playtime"
	pt_run pt_kill_tu "$PTLIST,A,w30000,q" X7FE_SEC_DIR="$PGROOT/ptsec" \
		X7FE_FAKE_GAME="$PTIGN"

	# a port that dresses up its name and its files (bidi and C1
	# controls) and a folder named like an option
	pt_fresh
	pt_cfg games_view=list
	python3 -B - "$PGSHARE/roms/ports" <<'EOF'
import json, os, shutil, sys
P = sys.argv[1]
shutil.copytree(P + "/diablo", P + "/evil")
c = json.load(open(P + "/evil/config.json"))
c["id"] = "evil"
c["name"] = "Evil‮DOOM\u0085⁧x‏"
c["required_file_sets"] = [["a‮b.mpq", "c\u0085d.mpq"]]
json.dump(c, open(P + "/evil/config.json", "w"))
os.makedirs(P + "/--list")
EOF
	pt_run pt_evil "$PTLIST,D,w300,D,w300,D,w300,D,w300,D,w900,A,w600,q"

	# the options panel of a port
	pt_fresh
	pt_cfg games_view=list
	pt_run pt_opt "$PTLIST,X,w300,sPT-opt,B,w300,D,w300,D,w300,D,w300,D,w900,X,w300,sPT-opt-native,q"

	# search: q (the first key of the row under the digits) finds Quake
	# alone, from Home
	pt_fresh
	pt_run pt_search "w300,ST,w300,D,w100,A,w300,sPT-search,q"

	# child mode: the system blocked; one port blocked; allow mode with
	# only one port allowed
	pt_fresh
	pt_sec mode=block child=1 block_sys=ports
	pt_run pt_ch1 "w300,q" X7FE_SEC_DIR="$PGROOT/ptsec"
	pt_fresh
	pt_sec mode=block child=1 block_game=ports/gweled
	pt_run pt_ch2 "$PTLIST,sPT-child,q" X7FE_SEC_DIR="$PGROOT/ptsec"
	pt_fresh
	pt_sec mode=allow child=1 allow_game=ports/quake allow_sys=snes
	pt_run pt_ch3 "w300,R,w700,A,w1200,A,w3000,w3000,q" \
		X7FE_SEC_DIR="$PGROOT/ptsec" X7FE_FAKE_GAME="$PTARGS; exit 0"
	cp "$PGROOT/run/pt-args" "$LOG/pt-args-child" 2>/dev/null

	# a port is no favorite of the child's: Y on the Security page's Ports
	# (Settings' and Security's eighth rows, then the fourth system) does
	# nothing
	pt_fresh
	pt_sec mode=block child=0
	PT7='D,w150,D,w150,D,w150,D,w150,D,w150,D,w150,D,w150'
	pt_run pt_secfav "w300,R1,w600,R1,w800,$PT7,A,w800,$PT7,A,w800,D,w150,D,w150,D,w150,A,w800,Y,w600,q" \
		X7FE_SEC_DIR="$PGROOT/ptsec"
	cp "$PGROOT/ptsec/security" "$LOG/pt-secfav" 2>/dev/null

	# no validator on the console: no Ports system
	pt_fresh
	rm -f "$PGROOT/usr/bin/x7-portcfg"
	pt_run pt_none "w300,q"

	python3 -B - "$LOG" "$OUT" <<'EOF' || fail=1
import os, re, sys
log, out = sys.argv[1], sys.argv[2]
bad = 0

def ck(msg, ok):
    global bad
    print(("ok: " if ok else "FAIL: ") + msg)
    if not ok:
        bad = 1

def err(tag):
    try:
        return open(os.path.join(log, tag + ".err"), errors="replace").read()
    except OSError:
        return ""

def ppm(name):
    with open(os.path.join(out, name + ".ppm"), "rb") as f:
        d = f.read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", d)
    return int(m.group(1)), int(m.group(2)), d[m.end():]

def crop(img, box):
    w, h, d = img
    return b"".join(d[3 * (y * w + box[0]):3 * (y * w + box[2])]
                    for y in range(box[1], box[3]))

def count(img, pred, box=(0, 0, 640, 480), step=2):
    w, h, d = img
    n = 0
    for y in range(box[1], box[3], step):
        for x in range(box[0], box[2], step):
            i = 3 * (y * w + x)
            if pred(d[i], d[i + 1], d[i + 2]):
                n += 1
    return n

e = err("pt_secfav")
ck("the Security page lists the ports", "x7fe: secgames ports sel=0: [" in e)
ck("Y on one makes it no favorite, and no hint says it would",
   " fav]" not in e and "FAVORITE" not in e and
   "fav_game" not in open(os.path.join(log, "pt-secfav")).read())
e = err("pt_lst")
states = dict(re.findall(r"x7fe: port (\S+) (ok|files|arch|bad)", e))
ck("the scan: 2048, gweled and quake start (%s)" % states,
   all(states.get(p) == "ok" for p in ("2048", "gweled", "quake")))
ck("the scan: diablo needs its game files", states.get("diablo") == "files")
ck("the scan: an x86 program is not for this console",
   states.get("armthing") == "arch")
ck("the scan: bad JSON is a damaged port", states.get("broken") == "bad")
ck("the scan: a folder that is a link is damaged, never followed (%s)"
   % re.findall(r"x7fe: port linked .*", e),
   states.get("linked") == "bad" and "link" in
   "".join(re.findall(r"x7fe: port linked .*", e)))
runs = re.findall(r"x7fe: x7-portcfg (\S+)", e)
ck("the scan: one x7-portcfg --list for all 7, one run for the page (%s)"
   % runs, runs == ["--list", "diablo"])
ck("the scan: media/ and the *.sh launchers are no ports",
   "media" not in states and not any(k.endswith(".sh") for k in states))
m = re.search(r"x7fe: ports: (\d+) on the card, (\d+) shown, model (\S+)", e)
ck("the system: 7 ports, all shown, its own model, ports.x7s (%s)"
   % (m.group(0) if m else None),
   m is not None and m.groups() == ("7", "7", "ports"))
ck("Home: Ports is the 4th of 4 systems, after the systems.txt ones",
   re.search(r"x7fe: home \+1: target 3, system 3 of 4", e) is not None)
for v in ("car", "lst"):
    e = err("pt_" + v)
    ck("%s: the box art came through x7-thumb (2048 %s)" % (v,
       re.findall(r"port art done \S+ \S+2048/config.json", e)),
       re.search(r"port art done (\d+)x120 \S+/2048/config.json", e)
       is not None)
    ck("%s: A on Diablo 1 opens Needs game files: 2 files, the address, "
       "the QR" % v,
       "x7fe: port files diablo missing=2 url=1 qr=1" in e and
       "x7fe: port help done 120x120" in e)
    ck("%s: no launch from the page or a greyed port" % v,
       "launching" not in e)
    ck("%s: A on Arm Thing says why" % v,
       "x7fe: toast Not a port for this console" in e)
    ck("%s: A on broken says why" % v, "x7fe: toast Damaged port" in e)
    shots = ["home", "list", "diablo", "needs", "back"]
    imgs = {s: ppm("PT-%s-%s" % (v, s)) for s in shots}
    ck("%s: the snapshots differ along the walk" % v,
       all(imgs[a][2] != imgs[b][2] for a, b in zip(shots, shots[1:])))
    # (the model keeps turning: the list's column, the carousel's name)
    box = (0, 60, 390, 480) if v == "lst" else (0, 350, 640, 480)
    ck("%s: B on the page is the Game page again" % v,
       crop(imgs["back"], box) == crop(imgs["diablo"], box))
    # the QR's black squares in the middle of the page
    blk = count(imgs["needs"], lambda r, g, b: r < 30 and g < 30 and b < 30,
                (260, 88, 380, 446))
    ck("%s: the QR shows on the page (%d dark samples)" % (v, blk),
       blk > 200)
ck("list: the box art's red on the 2048 port's card (%d samples)" %
   count(ppm("PT-lst-list"), lambda r, g, b: r > 180 and g < 90 and b < 90),
   count(ppm("PT-lst-list"), lambda r, g, b: r > 180 and g < 90 and b < 90)
   > 30)
e = err("pt_ar")
ck("Arabic: the page opens too", "x7fe: port files diablo" in e)

e = err("pt_go")
args = open(os.path.join(log, "pt-args")).read() if os.path.exists(
    os.path.join(log, "pt-args")) else ""
ck("launch: 2048 as a libretro port (%s)" %
   re.findall(r"launching port: .*", e),
   "launching port: /usr/bin/x7-launch --port 2048 (libretro, headless)"
   in e)
ck("launch: Gweled as a native port",
   "launching port: /usr/bin/x7-launch --port gweled (native, headless)"
   in e)
ck("launch: x7-launch is given --port <id> (%r)" % args,
   args.splitlines() == ["/usr/bin/x7-launch --port 2048",
                         "/usr/bin/x7-launch --port gweled"])
for c, want in (("6", "x7fe: toast Not available in child mode"),
                ("7", "x7fe: toast Damaged port"),
                ("7a", "x7fe: toast Not a port for this console"),
                ("8", "x7fe: toast Needs game files"),
                ("8p", "x7fe: toast The port stopped with error 8."),
                ("4", "x7fe: toast A game is already running (started "
                      "from the USB shell?)"),
                ("3", "x7fe: toast Could not start the port."),
                ("5", "x7fe: toast The port stopped with error 5."),
                ("125", "x7fe: toast This port needs a newer X7 Game "
                        "system."),
                ("sig", "x7fe: toast The port crashed (signal 11). Log: "
                        "/share/system/logs/last-game.log")):
    ck("exit %s: %s" % (c, want[len("x7fe: toast "):]), want in err("pt_rc" + c))
ck("the port's file is gone after it",
   not os.path.exists(os.path.join(log, "pt_rc8p.portfile")))

m = re.findall(r"x7fe: ingame menu .*", err("pt_fn"))
ck("FN over a libretro port: the game's menu (%s)" % m,
   len(m) == 1 and "app=0 port=0" in m[0] and "rows=2 " not in m[0])
m = re.findall(r"x7fe: ingame menu .*", err("pt_fnn"))
ck("FN over a native port: Continue and Exit Game (%s)" % m,
   m == ["x7fe: ingame menu rows=2 app=1 port=1 reset=0"])
e = err("pt_fns")
m = re.findall(r"x7fe: ingame menu .*", e)
ck("a launcher script is a port, a native one for the menu (%s)" % m,
   "x7fe: port zed.sh ok" in e and "ports: 8 on the card, 8 shown" in e and
   "launching port: /usr/bin/x7-launch --port zed.sh (native, headless)" in e
   and m == ["x7fe: ingame menu rows=2 app=1 port=1 reset=0"])

info = {c: re.findall(r"x7fe: ingame info (.*)", err("pt_info_" + c))
        for c in ("ok", "fmt", "two", "none", "dots", "out", "dir", "ctl",
                  "split", "skip", "huge", "cheatpath", "cheats-ctl",
                  "cheats-huge", "crlf", "empty", "lastok", "lastfail",
                  "lastbad")}
ck("x7-emu.info: a good one is read (%s)" % info["ok"],
   info["ok"] and all(i == "state=ok cheats=ok" for i in info["ok"]))
for c, why in (("fmt", "other conversions"), ("two", "two %d"),
               ("none", "no %d (any file)"), ("dots", "a .. part"),
               ("out", "outside the data partition"),
               ("dir", "%d in a folder's name"), ("ctl", "an escape"),
               ("split", "a too long line read in parts"),
               ("huge", "past the file's budget")):
    ck("x7-emu.info: no state pattern with %s (%s)" % (why, info[c]),
       info[c] and all(i.startswith("state=none") for i in info[c]))
ck("x7-emu.info: a too long line is skipped, the next one read (%s)"
   % info["skip"], info["skip"] and all(i.startswith("state=ok")
                                        for i in info["skip"]))
# the file may come from a PC or from a port's own code: CR LF is read the
# same (launch.c reads the same file for the time's-up save)
ck("x7-emu.info: CR LF line endings are read (%s)" % info["crlf"],
   info["crlf"] and all(i == "state=ok cheats=ok" for i in info["crlf"]) and
   "x7fe: ingame last save 4 ok" in err("pt_info_crlf"))
ck("x7-emu.info: a key with no value says nothing (%s)" % info["empty"],
   info["empty"] and all(i == "state=none cheats=none"
                         for i in info["empty"]))
ck("x7-emu.info: cheats= outside the data partition is refused (%s)"
   % info["cheatpath"],
   info["cheatpath"] and all(i == "state=ok cheats=none"
                             for i in info["cheatpath"]))
m = re.findall(r"x7fe: ingame cheats n=(\d+) ctl=(\d)", err("pt_info_cheats-ctl"))
ck("x7-emu.cheats: bad lines left out, control characters made spaces (%s)"
   % m, m and m[0] == ("3", "0"))
m = re.findall(r"x7fe: ingame cheats n=(\d+)", err("pt_info_cheats-huge"))
ck("x7-emu.cheats: 20 MB read only up to its budget (%s cheats)" % m,
   m and 0 < int(m[0]) < 2000)
# a save's result (last=save <slot> ok|fail): the menu says it as a toast
# when it next opens, which is the only place a failed save shows
ck("x7-emu.info: last=save 3 ok is read (%s)" % err("pt_info_lastok"),
   "x7fe: ingame last save 3 ok" in err("pt_info_lastok"))
ck("x7-emu.info: a save that worked is a toast (%s)" %
   re.findall(r"x7fe: ingame toast .*", err("pt_info_lastok")),
   "x7fe: ingame toast Saved to slot 3" in err("pt_info_lastok"))
ck("x7-emu.info: a save that failed is a toast that says so (%s)" %
   re.findall(r"x7fe: ingame toast .*", err("pt_info_lastfail")),
   "x7fe: ingame toast Could not save to slot 2"
   in err("pt_info_lastfail"))
ck("x7-emu.info: no other last= line is a save's result (%s)" %
   re.findall(r"x7fe: ingame last .*", err("pt_info_lastbad")),
   "x7fe: ingame last " not in err("pt_info_lastbad") and
   "Saved to slot" not in err("pt_info_lastbad") and
   "Could not save to slot" not in err("pt_info_lastbad") and
   "state=ok" in info["lastbad"][0])
# a batch over one PIPE_BUF: refused whole (half of it would have reached
# the emulator while the menu kept the cheats as unchanged)
e = err("pt_batch")
ck("a cheat batch over PIPE_BUF is refused whole (%s)" %
   re.findall(r"x7fe: ingame toast .*", e),
   "x7fe: ingame toast The game can't take commands: cheats unchanged."
   in e)
ck("the batch test's pipe was there (%s)" %
   open(os.path.join(log, "pt_batch.fifo")).read().strip(),
   open(os.path.join(log, "pt_batch.fifo")).read().strip() == "there")
e = err("pt_batch_action")
p = os.path.join(log, "pt_batch_action.cmd")
s = open(p).read() if os.path.exists(p) else ""
ck("a cheat batch over PIPE_BUF does not drop the Save (%r)" % s,
   "SAVE_STATE_SLOT 1" in s and "CHEAT_SET" not in s and
   "The game can't take commands yet." not in e)
e = err("pt_tu_nod")
v = open(os.path.join(log, "pt_tu_nod.victims")).read()
gl = open(os.path.join(log, "pt_tu_nod.game.log")).read() if os.path.exists(
    os.path.join(log, "pt_tu_nod.game.log")) else ""
ck("time's up: a pattern without %%d removes nothing, saves nothing (%r)"
   % v, v.startswith("victim\n") and "SAVE_STATE_SLOT" not in gl and
   "the play time is used up" in e)
e = err("pt_tu_link")
v = open(os.path.join(log, "pt_tu_link.victims")).read()
ck("time's up: a link in the save folder is not followed (%r)" % v,
   "the time's-up slot's old file was left" in e and
   v.count("\n") >= 2 and "No such file" not in v)

for tag, what in (("pt_kill_exit", "Exit Game"), ("pt_kill_tu", "Time's up")):
    e = err(tag)
    k = e.find("the box did not leave 5 s after SIGTERM: killed")
    go = e.find("game over, status 0")
    ck("%s: a port that ignores SIGTERM is ended by SIGKILL (%d, %d)" %
       (what, k, go), k > 0 and go > k)
e = err("pt_kill_exit")
ck("Exit Game: it was asked to leave first (the menu's Exit Game)",
   "ingame menu rows=2 app=1 port=1 reset=0" in e and
   "The port crashed" not in e)
e = err("pt_exit_s")
ck("Exit Game on a launcher script: the menu is the app's, the box ended of SIGTERM "
   "is asked for: no error toast (%s)" % re.findall(r"x7fe: toast .*", e),
   "ingame menu rows=2 app=1 port=1 reset=0" in e and "game over, status 0" in e and
   "x7fe: toast The port" not in e and "The port crashed" not in e)
e = err("pt_kill_tu")
k = e.find("killed")
ck("Time's up: then the lock comes up",
   "the play time is used up" in e and
   e.find("pinpick lock play", k) > k > 0)
e = err("pt_evil")
ck("names: bidi and C1 controls in a port's name are made '?' (%s)" %
   re.findall(r"x7fe: port name evil .*", e),
   "x7fe: port name evil [Evil?DOOM??x?]" in e)
ck("names: and in the files it asks for (%s)" %
   re.findall(r"x7fe: port file .*", e),
   re.findall(r"x7fe: port file \[(.*)\]", e) == ["a?b.mpq", "c?d.mpq"])
ck("names: a folder called --list is a damaged port, never an argument "
   "(%s)" % re.findall(r"x7fe: x7-portcfg .*", e),
   re.search(r"x7fe: port --list bad", e) is not None and
   re.findall(r"x7fe: x7-portcfg (\S+)", e) == ["--list", "evil"])

e = err("pt_opt")
ck("options: a port's rows: no Game info, no Rename, no Delete (%s)" %
   re.findall(r"x7fe: options:.*", e),
   re.findall(r"x7fe: options:.*", e) ==
   ["x7fe: options: [Search this system] [Change cartridge color]"] * 2)
ck("options: the kind in place of the size (libretro, native)",
   ppm("PT-opt")[2] != ppm("PT-opt-native")[2])
e = err("pt_ar")
ck("Arabic: Home's next system is on the left: Ports",
   re.search(r"x7fe: home -1: target 3, system 3 of 4|"
             r"x7fe: home [+-]1: target -?\d+, system 3 of 4", e) is not None)

e = err("pt_search")
m = re.search(r'x7fe: search "(\w+)": (\d+) matches', e)
ck("search: a port is found (%s)" % (m.group(0) if m else None),
   m is not None and m.group(1) == "q" and m.group(2) == "1")

e = err("pt_ch1")
ck("child mode: the system blocked, no Ports on Home",
   re.search(r"ports: 7 on the card, 0 shown", e) is not None)
e = err("pt_ch2")
ck("child mode: one port blocked (%s)" %
   re.findall(r"ports: .*", e), "ports: 7 on the card, 6 shown" in e)
e = err("pt_ch3")
args = open(os.path.join(log, "pt-args-child")).read() if os.path.exists(
    os.path.join(log, "pt-args-child")) else ""
ck("child mode, allow: only Quake, and it starts (%r)" % args,
   "ports: 7 on the card, 1 shown" in e and
   args.splitlines() == ["/usr/bin/x7-launch --port quake"])
e = err("pt_none")
ck("no x7-portcfg: no Ports system",
   "x7fe: ports:" not in e and "x7fe: port " not in e)
for tag, want, msg in [
    ("pt_wc_start", "1", "start-up: the screen's write-combining goes back to the config's 1"),
    ("pt_wc_start0", "0", "start-up: ...and to the config's 0"),
    ("pt_wc_kill", "1", "a port killed outright (SIGKILL) still ends with it restored"),
]:
    f = os.path.join(log, tag + ".out")
    got = open(f).read().split() if os.path.exists(f) else []
    ck("mmap_wc: " + msg + " (%s)" % got, got == [want])
sys.exit(bad)
EOF
fi
[ "${PT_ALONE:-0}" = 1 ] && {
	echo "== ports: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
}
true
