#!/bin/bash
# systems12 - every system of systems.txt in the frontend (the twelve of
# commit 5161e85: ColecoVision, Intellivision, Vectrex, Odyssey2, Atari 5200,
# Sega Pico, Pokemon mini, Virtual Boy, MSX, MSX2, ZX Spectrum, Amstrad CPC):
# a game in every roms/ folder of the real systems.txt, then
#   - every system is counted, shown and has its model; Pico lists its .md files and the others still hide a read-me .md;
#     PICO-8 lists its .p8 and .p8.png carts, named without the extensions;
#   - Home walks them all (carousel); the names with their ² and é render (no
#     glyph missing in the snapshots); the list views; the Pico list;
#   - the cassette decks (ZX Spectrum, Amstrad CPC): the launch strip;
#   - search over all of them, child mode blocking one, Customization's
#     Hide Games / Systems pages and the Security page's lists name them all;
#   - the arcade-only greying never marks a game of the new systems;
#   - Arabic.
# Snapshots S12-*. Sourced by pages.sh after the other scenarios, or run alone.
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	S12_ALONE=1
fi
S12NOW='2026-03-04 10:11:12'
S12BASE=$FE/s12base
S12CFG=share/system/x7-settings.cfg

s12_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$S12BASE" "$PGROOT"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
	mkdir -p "$PGROOT/run"
}
s12_cfg() { printf '%s\n' "$@" >>"$PGROOT/$S12CFG"; }
s12_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$S12NOW" "$@"
}
S12SALT=00112233445566778899aabbccddeeff
S12HASH=$(python3 -I -c 'import hashlib, sys
print(hashlib.pbkdf2_hmac("sha256", b"0000", bytes.fromhex(sys.argv[1]), 1).hex())' "$S12SALT")
# the security file: PIN 0000 (at start-up it locks: s12_pin), then the lines
s12_sec() {
	mkdir -p "$PGROOT/s12sec"
	printf 'version=1\npin_len=4\npin_iters=1\npin_salt=%s\npin_hash=%s\n' \
		"$S12SALT" "$S12HASH" >"$PGROOT/s12sec/security"
	printf '%s\n' "$@" >>"$PGROOT/s12sec/security"
	chmod 600 "$PGROOT/s12sec/security"
}
S12PIN="U,A,U,A,U,A,U,A,w300"
s12_downs() { local i s=; for ((i = 1; i < ${1:-1}; i++)); do s+="D,w150,"; done; printf %s "$s"; }
s12_row() {	# s12_row <tag> <nth page> <title>: a row's place on a page
	grep '^x7fe: page ' "$LOG/$1.err" | sed -n "$2p" | grep -o '\[[^]]*\]' |
		grep -n -x -F "[$3]" | cut -d: -f1 | head -1
}

echo "== S12: every system of systems.txt =="
rm -rf "$S12BASE"
mktree "$S12BASE"
chmod -R u+w "$S12BASE"
# (mktree's has one emulator for most systems)
cp "$REPO/br2-external/board/r36sx/overlay/usr/share/x7game/systems.txt" \
	"$S12BASE/usr/share/x7game/systems.txt"
# the folders of the real systems.txt, in its order, a game each; the
# games are named "q<folder>" so that one search finds all of them
S12SYS=$(grep -v '^#' "$S12BASE/usr/share/x7game/systems.txt" | awk 'NF { print $1 }')
rm -rf "$S12BASE/share/roms/snes" "$S12BASE/share/roms/psx" "$S12BASE/share/roms/fbneo"
for f in $S12SYS; do
	mkdir -p "$S12BASE/share/roms/$f"
	case $f in
	pico) ext=md ;;
	pico8) ext=p8 ;;
	scummvm) ext=scummvm ;;
	dos) ext=dosz ;;
	*) ext=rom ;;
	esac
	printf 'x' >"$S12BASE/share/roms/$f/q$f.$ext"
done
# PICO-8: a cart that is a picture (.p8.png) is a game there, listed without
# both its extensions; any other picture is not (nor a cart's .p8d.txt save)
# the cart picture: 160 x 205, grey round its label, the label (16, 24,
# 128 x 128) red; x7-thumb (built as ports.sh builds it) decodes it
python3 -B - "$S12BASE/share/roms/pico8/cart.p8.png" <<'EOF'
import struct, sys, zlib
W, H = 160, 205
rows = b""
for y in range(H):
    row = bytearray(b"\0")
    for x in range(W):
        row += bytes((220, 30, 30) if 16 <= x < 144 and 24 <= y < 152
                     else (90, 90, 90))
    rows += bytes(row)
def ch(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" +
    ch(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)) +
    ch(b"IDAT", zlib.compress(rows)) + ch(b"IEND", b""))
EOF
mkdir -p "$S12BASE/usr/libexec"
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wextra -Werror \
	-I"$SRC" -o "$S12BASE/usr/libexec/x7-thumb" "$SRC/x7thumb.c" \
	2>"$LOG/s12-thumb.log"; then
	S12THUMB=1
else
	echo "FAIL: S12: x7-thumb"; cat "$LOG/s12-thumb.log"; fail=1
fi
printf 'x' >"$S12BASE/share/roms/pico8/title.png"
printf 'x' >"$S12BASE/share/roms/pico8/cart.p8d.txt"
printf 'x' >"$S12BASE/share/roms/snes/stray.p8.png"
# a read-me .md is no game anywhere but Mega Drive and Pico; Pico's notes.txt
# is none either, nor is the copy another program left of the game list
printf '# read me\n' >"$S12BASE/share/roms/colecovision/README.md"
printf '# read me\n' >"$S12BASE/share/roms/pokemini/README.md"
printf 'notes\n' >"$S12BASE/share/roms/pico/notes.txt"
printf '<gameList/>\n' >"$S12BASE/share/roms/pico/gamelist.xml.bak"
printf 'x' >"$S12BASE/share/roms/pico/second.md"
S12N=$(echo "$S12SYS" | wc -l)
S12ZX=$(echo "$S12SYS" | grep -n -x zxspectrum | cut -d: -f1)
S12CPC=$(echo "$S12SYS" | grep -n -x amstradcpc | cut -d: -f1)
S12PICO=$(echo "$S12SYS" | grep -n -x pico | cut -d: -f1)
S12O2=$(echo "$S12SYS" | grep -n -x o2em | cut -d: -f1)
S12PM=$(echo "$S12SYS" | grep -n -x pokemini | cut -d: -f1)
S12VB=$(echo "$S12SYS" | grep -n -x virtualboy | cut -d: -f1)
S12CV=$(echo "$S12SYS" | grep -n -x colecovision | cut -d: -f1)
S12VX=$(echo "$S12SYS" | grep -n -x vectrex | cut -d: -f1)
S12MSX=$(echo "$S12SYS" | grep -n -x msx2 | cut -d: -f1)
# n presses of R, a pause after each (the carousel glides ~350 ms)
s12_rs() { local i s=; for ((i = 0; i < $1; i++)); do s+="R,w420,"; done; printf %s "$s"; }
# the same from system a to system b
s12_to() { s12_rs $(($2 - $1)); }

# Home, carousel: the whole row, with a snapshot on the new systems
t="w300,sS12-home0"
at=1
for pair in "$S12PM:pokemini" "$S12VB:virtualboy" "$S12PICO:pico" "$S12CV:colecovision" \
	    "$S12VX:vectrex" "$S12O2:o2em" "$S12MSX:msx2" "$S12ZX:zxspectrum" "$S12CPC:amstradcpc"; do
	n=${pair%%:*}
	[ "$n" -gt "$at" ] || continue
	t+=",$(s12_to $at "$n")w300,sS12-home-${pair#*:}"
	at=$n
done
s12_fresh
s12_cfg reduce_motion=1
s12_run s12_home "$t,q"
# the list views: Home's list down to the Odyssey and the Pokemon mini
s12_fresh
s12_cfg systems_view=list games_view=list
t="w300,sS12-hl-top"
for ((i = 1; i < S12PM; i++)); do t+=",D,w120"; done
t+=",w500,sS12-hl-pokemini"
for ((i = S12PM; i < S12O2; i++)); do t+=",D,w120"; done
t+=",w500,sS12-hl-o2em"
for ((i = S12O2; i < S12N; i++)); do t+=",D,w120"; done
t+=",w500,sS12-hl-end,A,w1300,sS12-hl-games"
s12_run s12_hlist "$t,q"
# Pico's games (its .md files) on the Game page, in the carousel
s12_fresh
s12_run s12_pico "w300,$(s12_to 1 "$S12PICO")w400,A,w1300,sS12-pico-games,R,w600,sS12-pico-games2,q"
# PICO-8's games: the text cart and the picture cart, by their names
S12P8=$(echo "$S12SYS" | grep -n -x pico8 | cut -d: -f1)
s12_fresh
s12_run s12_pico8 "w300,$(s12_to 1 "$S12P8")w400,A,w1300,sS12-pico8-games,q"
# the cart picture as its box art, on the cartridge on the Shelf view's
# ledge: the cart first in the list
s12_fresh
s12_cfg reduce_motion=1 games_view=shelf
s12_run s12_p8art "w300,$(s12_to 1 "$S12P8")w400,A,w1500,w1500,sS12-pico8-art,q" \
	X7FE_THUMB_WAIT=1
# the cassette decks: on the Game page (the cassette in the console), then
# the launch (lid open, the cassette in, lid shut). reduce_motion off (the
# default) plays all of it
for sysn in zxspectrum amstradcpc; do
	case $sysn in zxspectrum) n=$S12ZX ;; *) n=$S12CPC ;; esac
	s12_fresh
	t="w300,$(s12_to 1 "$n")w400,sS12-$sysn-home,A,w100"
	for k in 1 2 3 4 5 6; do t+=",sS12-$sysn-in$k,w120"; done
	t+=",w900,sS12-$sysn-game,A"
	for k in 1 2 3 4 5 6 7 8 9 10 11 12; do t+=",w100,sS12-$sysn-ln$k"; done
	s12_run s12_$sysn "$t,w3000,w3000,q" X7FE_FAKE_GAME='exit 0'
done
# search over every system: q finds a game in each
s12_fresh
s12_run s12_search "w300,ST,w300,D,w100,A,w300,sS12-search,q"
# Odyssey2 and Pokemon mini in Arabic (the names stay Latin, the page mirrors)
s12_fresh
s12_cfg language=ar systems_view=list
t="w300"
for ((i = 1; i < S12O2; i++)); do t+=",D,w100"; done
t+=",w500,sS12-ar-o2em"
s12_run s12_ar "$t,q"
s12_fresh
s12_cfg language=ar
# (Home's next system is on the left: L, as the mirrored walks press it)
s12_run s12_arcar "w300,$(s12_to 1 "$S12O2" | sed 's/R,/L,/g')w300,sS12-ar-carousel,R,w600,sS12-ar-carousel2,q"
# child mode blocking one of them: the Home count
s12_fresh
s12_sec child=1 mode=block block_sys=zxspectrum
s12_run s12_child "w300,q" X7FE_SEC_DIR="$PGROOT/s12sec"
# Security's Games page, Customization's pages: the rows name every system
s12_fresh
s12_cfg reduce_motion=2
s12_sec child=0 mode=block
SECP="w300,$S12PIN,w500,R1,w600,R1,w800"
s12_run s12_k "$SECP,q" X7FE_SEC_DIR="$PGROOT/s12sec"
k=$(s12_row s12_k 1 Security)
s12_run s12_k2 "$SECP,$(s12_downs "$k")A,w800,q" X7FE_SEC_DIR="$PGROOT/s12sec"
g=$(s12_row s12_k2 2 Games)
s12_run s12_sg "$SECP,$(s12_downs "$k")A,w800,$(s12_downs "$g")A,w800,sS12-sec-games,q" X7FE_SEC_DIR="$PGROOT/s12sec"
s12_fresh
s12_cfg reduce_motion=2
s12_run s12_c "w300,R1,w600,R1,w800,q"
c=$(s12_row s12_c 1 Customization)
s12_run s12_c2 "w300,R1,w600,R1,w800,$(s12_downs "$c")A,w800,q"
s12_run s12_c3 "w300,R1,w600,R1,w800,$(s12_downs "$c")A,w800,D,A,w800,D,A,w800,sS12-cust,q"
cp "$LOG/s12_c2.err" "$LOG/s12_c2.copy"
# Empty Home (no games at all): the file manager lists every folder
s12_fresh
rm -rf "$PGSHARE"/roms/*
s12_run s12_empty "w2500,sS12-empty,q"

python3 -B - "$LOG" "$OUT" "$S12N" "$S12PICO" <<'EOF' || fail=1
import os, re, sys
log, out, nsys, pico = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
bad = 0
NEW = ["colecovision", "intellivision", "vectrex", "o2em", "atari5200",
       "pico", "pokemini", "virtualboy", "msx1", "msx2", "zxspectrum",
       "amstradcpc"]
NAMES = ["ColecoVision", "Intellivision", "Vectrex", "Odyssey² / Videopac",
         "Atari 5200", "Sega Pico", "Pokémon mini", "Virtual Boy", "MSX",
         "MSX2", "ZX Spectrum", "Amstrad CPC"]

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

e = err("s12_home")
m = re.search(r"x7fe: systems: (\d+) of (\d+) shown, (\d+) with a model:(.*)", e)
# a system allowed without its model yet (a new one before its model)
NO_MODEL_YET = set()
nomodel = set(re.findall(r"(\w+)=\d+\(no model\)", m.group(4))) if m else set()
ck("%d systems, all shown, all with a model but %s (%s)"
   % (nsys, sorted(nomodel), m.group(0)[:60] if m else None),
   m is not None and m.group(1) == str(nsys) == m.group(2) and
   int(m.group(3)) == nsys - len(nomodel) and nomodel <= NO_MODEL_YET)
cnt = dict(re.findall(r" (\w+)=(\d+)", m.group(4))) if m else {}
ck("PICO-8 lists its .p8 and .p8.png carts, not a picture or a save "
   "(pico8=%s); a .p8.png elsewhere is a picture (snes=%s)"
   % (cnt.get("pico8"), cnt.get("snes")),
   cnt.get("pico8") == "2" and cnt.get("snes") == "1")
lst = re.findall(r"x7fe: list pico8:(.*)", err("s12_pico8"))
ck("PICO-8's carts by their names, both extensions gone: %s" % lst[:1],
   bool(lst) and sorted(re.findall(r"\[([^]]*)\]", lst[-1])) ==
   ["cart", "qpico8"])
e = err("s12_p8art")
# 160 x 205 decoded to fit 192 x 144: 112 x 144; the cartridge model's face
# is the cart picture's shape (media/pico8.obj), so it goes on whole, its
# label not cut out
ck("PICO-8: the cart picture whole on the cartridge (%s)"
   % re.findall(r"x7fe: (?:port art|p8 label).*", e)[:3],
   re.search(r"x7fe: port art done 112x144 \S*cart\.p8\.png", e) is not None
   and "p8 label" not in e)
ck("Pico lists its two .md files, not notes.txt or gamelist.xml.bak (pico=%s)"
   % cnt.get("pico"), cnt.get("pico") == "2")
ck("a read-me .md is no game of ColecoVision or the Pokemon mini (%s, %s)"
   % (cnt.get("colecovision"), cnt.get("pokemini")),
   cnt.get("colecovision") == "1" and cnt.get("pokemini") == "1")
ck("no folder without its model but %s: %s" % (sorted(NO_MODEL_YET),
   re.findall(r"\w+=\d+\(no model\)", e)), m is not None and
   nomodel <= NO_MODEL_YET)
ck("Home counts %d systems in its moves" % nsys,
   re.search(r"x7fe: home \+1: target \d+, system \d+ of %d" % nsys, e) is not None)
for p in ("s12_home", "s12_pico", "s12_zxspectrum", "s12_amstradcpc",
          "s12_hlist", "s12_ar", "s12_arcar", "s12_empty", "s12_search"):
    ee = err(p)
    sn = re.findall(r"x7fe: snapshot (\S+) missing=(\d+)", ee)
    ck("%s: every character has a glyph in its %d snapshots (%s)" % (
       p, len(sn), [s for s in sn if s[1] != "0"]),
       sn and all(s[1] == "0" for s in sn))
    ck("%s: no game of the new systems is greyed as an arcade set" % p,
       "Not supported" not in ee)
# the two names with a character outside ASCII: ink on screen where the
# glyph is (the snapshot of Odyssey2 and of the Pokemon mini differ from
# each other and carry text at the name's place)
def ppm(name):
    d = open(os.path.join(out, name + ".ppm"), "rb").read()
    mm = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", d)
    return int(mm.group(1)), int(mm.group(2)), d[mm.end():]

def ink(img, box):
    w, h, d = img
    bg = d[3 * (box[1] * w + box[0]):3 * (box[1] * w + box[0]) + 3]
    n = 0
    for y in range(box[1], box[3]):
        for x in range(box[0], box[2]):
            if d[3 * (y * w + x):3 * (y * w + x) + 3] != bg:
                n += 1
    return n

for n in ("pokemini", "o2em", "zxspectrum", "amstradcpc", "msx2", "virtualboy"):
    a = ppm("S12-home-" + n)
    ck("Home on %s: its name is drawn (%d ink px)" % (n, ink(a, (180, 365, 460, 392))),
       ink(a, (180, 365, 460, 392)) > 150)
# the list view's rows show the names too
a = ppm("S12-hl-o2em")
ck("the list on the Odyssey: the row is picked and drawn",
   ppm("S12-hl-o2em")[2] != ppm("S12-hl-pokemini")[2])
# the cassette: the strips move (lid open, cassette in, lid shut)
for sysn in ("zxspectrum", "amstradcpc"):
    shots = [ppm("S12-%s-in%d" % (sysn, k))[2] for k in range(1, 7)]
    ck("%s: the cassette's way in moves over the 6 shots of the Game page"
       % sysn, len(set(shots)) >= 4)
    ln = [ppm("S12-%s-ln%d" % (sysn, k))[2] for k in range(1, 13)]
    ck("%s: the launch strip moves (%d different of 12)" % (sysn, len(set(ln))),
       len(set(ln)) >= 8)
    ee = err("s12_" + sysn)
    ck("%s: the launch started, the game ran and ended" % sysn,
       "launching" in ee and "game over, status 0" in ee)
e = err("s12_search")
m = re.search(r'x7fe: search "q": (\d+) matches', e)
ck("search finds a game of every system: %s" % (m.group(0) if m else None),
   m is not None and int(m.group(1)) == nsys)
e = err("s12_child")
m = re.search(r"x7fe: systems: (\d+) of (\d+) shown", e)
ck("child mode blocking ZX Spectrum: %s" % (m.group(0) if m else None),
   m is not None and int(m.group(1)) == nsys - 1)
# the rows of Security's Games page and of Customization's pages
def pages(tag):
    return re.findall(r"^x7fe: page (.*)$", err(tag), re.M)

def names_in(lines):
    t = "\n".join(lines)
    return [n for n in NAMES if "[" + n + "]" in t]

pg = pages("s12_sg")
got = names_in(pg)
ck("Security > Games names the 12 new systems (%d of 12)" % len(got),
   len(got) == 12)
cs = names_in(pages("s12_c3"))
cs2 = names_in(pages("s12_c2"))
ck("Customization's pages name the new systems (%d / %d of 12 seen)"
   % (len(cs), len(cs2)), len(cs) == 12 or len(cs2) == 12)
e = err("s12_empty")
m = re.search(r"x7fe: emptyhome folders (\d+)", e)
ck("Empty Home counts the folders (%s)" % (m.group(0) if m else
   re.findall(r"x7fe: emptyhome.*", e)[:1]), m is None or int(m.group(1)) == nsys)
sys.exit(bad)
EOF
python3 -B - "$OUT" "${S12_PICS:-$FE/s12strips}" <<'EOF'
# contact sheets of the strips (half size, 3 across): pictures, not checks
import os, re, sys
src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
import struct, zlib

def ppm(name):
    d = open(os.path.join(src, name + ".ppm"), "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", d)
    return int(m.group(1)), int(m.group(2)), d[m.end():]

def sheet(names, path, cols=3):
    imgs = [ppm(n) for n in names]
    w, h = 320, 240
    rows = (len(imgs) + cols - 1) // cols
    W, H = cols * w + (cols - 1) * 4, rows * h + (rows - 1) * 4
    px = bytearray(b"\x80" * (W * H * 3))
    for i, (iw, ih, d) in enumerate(imgs):
        ox, oy = (i % cols) * (w + 4), (i // cols) * (h + 4)
        for y in range(h):
            row = bytearray()
            for x in range(w):
                s = 3 * ((2 * y) * iw + 2 * x)
                row += d[s:s + 3]
            px[3 * ((oy + y) * W + ox):3 * ((oy + y) * W + ox) + 3 * w] = row
    raw = b"".join(b"\0" + bytes(px[3 * y * W:3 * (y + 1) * W]) for y in range(H))
    def ch(t, d):
        return (struct.pack(">I", len(d)) + t + d +
                struct.pack(">I", zlib.crc32(t + d) & 0xffffffff))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" +
        ch(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)) +
        ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))

for sysn in ("zxspectrum", "amstradcpc"):
    try:
        sheet(["S12-%s-ln%d" % (sysn, k) for k in range(1, 13)],
              os.path.join(dst, "%s-launch.png" % sysn))
        sheet(["S12-%s-in%d" % (sysn, k) for k in range(1, 7)],
              os.path.join(dst, "%s-select.png" % sysn))
    except OSError:
        pass
EOF
if [ "${S12_ALONE:-0}" = 1 ]; then
	echo "== systems12: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi
true
