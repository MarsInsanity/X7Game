#!/bin/bash
# folderanim - sub-folders with pictures, and the open/close move:
#   FA1  a PICO-8 cart inside a folder (name.p8.png) is its own picture:
#        the folder's peeking carts (its preview sheets), a one-game
#        folder's cart and the carts inside a folder, in all three Game
#        page views (carousel, list, shelf); a game's .x7l under a nested
#        folder path too;
#   FA2  opening and closing a folder in each view moves the page as the
#        Console -> Cartridge move does (same times: an opening page down,
#        the folder's from above; a closing page up, its parent's from
#        below), the list switching at the move's half way; snapshots at
#        100 ms steps through the move; Reduce motion Mild and Max open
#        and close at once.
# Snapshots FA-*. Sourced by pages.sh, or run alone (it then builds and
# makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	FA_ALONE=1
fi
FANOW='2026-12-18 10:11:12'
FABASE=$FE/fa-base

if [ ! -d "$FABASE" ]; then
	mktree "$FABASE"
	chmod -R u+w "$FABASE"
	rm -rf "$FABASE/share/roms"/*
	mkdir -p "$FABASE/share/roms/psx/Cat" \
		 "$FABASE/share/roms/psx/Nest/Deep" \
		 "$FABASE/share/roms/psx/media/x7/Cat" \
		 "$FABASE/share/roms/psx/media/x7/Nest/Deep" \
		 "$FABASE/share/roms/pico8/Cat" \
		 "$FABASE/share/roms/pico8/Sub" \
		 "$FABASE/usr/libexec"
	for g in a b c; do
		printf '%s' "$g" >"$FABASE/share/roms/psx/Cat/$g.sfc"
	done
	printf 'top' >"$FABASE/share/roms/psx/Top.sfc"
	printf 'x1' >"$FABASE/share/roms/psx/Nest/Deep/x1.sfc"
	printf 'x2' >"$FABASE/share/roms/psx/Nest/Deep/x2.sfc"
	python3 - "$FABASE" <<'PY'
import struct, sys, zlib

root = sys.argv[1]


def x7l(path, rgb565):
    open(path, "wb").write(
        b"X7L1" + struct.pack("<HH", 8, 8) +
        struct.pack("<H", rgb565) * 64)


def p8(path, label):
    W, H = 160, 205
    rows = b""
    for y in range(H):
        row = bytearray(b"\0")
        for x in range(W):
            row += bytes(label if 16 <= x < 144 and 24 <= y < 152
                         else (90, 90, 90))
        rows += bytes(row)

    def ch(t, d):
        return (struct.pack(">I", len(d)) + t + d +
                struct.pack(">I", zlib.crc32(t + d)))
    open(path, "wb").write(
        b"\x89PNG\r\n\x1a\n" +
        ch(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)) +
        ch(b"IDAT", zlib.compress(rows)) + ch(b"IEND", b""))


psx = root + "/share/roms/psx"
x7l(psx + "/media/x7/Cat/a.sfc.x7l", 0xF800)	# red
x7l(psx + "/media/x7/Cat/b.sfc.x7l", 0x07E0)	# green
x7l(psx + "/media/x7/Cat/c.sfc.x7l", 0x001F)	# blue
x7l(psx + "/media/x7/Nest/Deep/x1.sfc.x7l", 0xFFE0)	# yellow
p8r = root + "/share/roms/pico8"
p8(p8r + "/Cat/a.p8.png", (220, 30, 30))
p8(p8r + "/Cat/b.p8.png", (30, 190, 40))
p8(p8r + "/Sub/solo.p8.png", (30, 60, 220))
p8(p8r + "/top.p8.png", (230, 210, 40))
PY
	if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wextra \
		-Werror -I"$SRC" -o "$FABASE/usr/libexec/x7-thumb" \
		"$SRC/x7thumb.c" 2>"$LOG/fa-thumb.log"; then
		:
	else
		echo "FAIL: FA: x7-thumb"; cat "$LOG/fa-thumb.log"
		fail=1
	fi
fi

fa_fresh() {	# fa_fresh p8|anim: a tree with only that system's games
	rm -rf "$PGROOT"
	cp -a "$FABASE" "$PGROOT"
	case $1 in
	p8) rm -rf "$PGROOT/share/roms/psx" ;;
	anim) rm -rf "$PGROOT/share/roms/pico8" ;;
	esac
}
fa_cfg() { printf '%s\n' "$@" >>"$PGROOT/share/system/x7-settings.cfg"; }
fa_run() {
	local tag=$1 toks=$2
	shift 2
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$FANOW" "$@"
}
fa_other_key() {	# the next pick in this view
	[ "$1" = list ] && echo D || echo R
}
# The decoder waits until the script writes Wstate=go (10 ms of real time
# each), so a cart's label job can still be in flight when its folder closes.
# Then 0.1 s more, as on a slow PC: the script's J has to wait for it.
fa_slow_thumb() {
	local h=$PGROOT/usr/libexec
	rm -f "$PGROOT/run/x7-display.state"
	mv "$h/x7-thumb" "$h/x7-thumb-real"
	cat >"$h/x7-thumb" <<'SH'
#!/bin/sh
d=$(dirname "$0")
r=$(cd "$d/../.." && pwd)
while [ ! -e "$r/run/x7-display.state" ]; do sleep 0.002; done
sleep 0.1
exec "$d/x7-thumb-real" "$@"
SH
	chmod +x "$h/x7-thumb"
}

echo "== FA1: PICO-8 carts inside folders, and art under a nested path =="
for v in cartridges list shelf; do
	nk=$(fa_other_key "$v")
	fa_fresh p8
	fa_cfg "games_view=$v"
	fa_run "fa_p8_${v}_top" "w300,A,w1800,sFA-p8-${v}-top,${nk},w1200,sFA-p8-${v}-sub,q" \
		X7FE_THUMB_WAIT=1
	fa_fresh p8
	fa_cfg "games_view=$v"
	fa_run "fa_p8_${v}_in" "w300,A,w1800,A,w1800,sFA-p8-${v}-inside,${nk},w1200,sFA-p8-${v}-inside2,q" \
		X7FE_THUMB_WAIT=1
done
# a cart's label decoder still running when its folder closes finishes
# after it: the old job's picture is not put on the parent's game
echo "== FA1: a PICO-8 cart's decode completes after its folder closed =="
# The parent has two folder entries and a game beyond the carousel's
# preload reach; the folder's cart starts the decoder, the folder closes
# before the script lets it finish (Wstate=go), and the parent's game is
# picked to poll it.
for v in cartridges list shelf; do
	fa_fresh p8
	fa_cfg "games_view=$v"
	mkdir -p "$PGROOT/share/roms/pico8/Other"
	cp -a "$PGROOT/share/roms/pico8/Cat/a.p8.png" \
		"$PGROOT/share/roms/pico8/Other/x.p8.png"
	cp -a "$PGROOT/share/roms/pico8/Cat/b.p8.png" \
		"$PGROOT/share/roms/pico8/Other/y.p8.png"
	rm -rf "$PGROOT/share/roms/pico8/Sub"
	fa_slow_thumb
	nk=$(fa_other_key "$v")
	fa_run "fa_p8late_$v" "w300,A,w1800,A,w1800,B,w1024,${nk},w80,${nk},w300,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,Wstate=go,w80,J,w1200,sFA-p8late-$v,q"
done

# a game's .x7l under a nested folder ("Nest/Deep/x1.sfc.x7l"): the
# folder's preview reads it through its path key
fa_fresh anim
fa_run fa_nest "w300,A,w1200,R,w1200,sFA-nest,q" X7FE_THUMB_WAIT=1

echo "== FA2: a folder opened and closed moves, in each view =="
for v in cartridges list shelf; do
	fa_fresh anim
	fa_cfg systems_view=carousel "games_view=$v"
	fa_run "fa_anim_$v" "w300,A,w1200,sFA-anim-${v}-rest,A,w100,sFA-anim-${v}-in1,w100,sFA-anim-${v}-in2,w100,sFA-anim-${v}-in3,w100,sFA-anim-${v}-in4,w100,sFA-anim-${v}-in5,w100,sFA-anim-${v}-in6,w500,sFA-anim-${v}-opened,B,w100,sFA-anim-${v}-out1,w100,sFA-anim-${v}-out2,w100,sFA-anim-${v}-out3,w100,sFA-anim-${v}-out4,w100,sFA-anim-${v}-out5,w100,sFA-anim-${v}-out6,w500,sFA-anim-${v}-closed,q"
done

echo "== FA2: buttons mashed during the folder move are ignored =="
for v in cartridges list shelf; do
	fa_fresh anim
	fa_cfg systems_view=carousel "games_view=$v"
	fa_run "fa_mash_$v" "w300,A,w1200,sFA-mash-${v}-rest,A,w16,A,w16,B,w16,X,w16,D,w16,U,w16,L,w16,R,w16,ST,w16,SE,w16,L1,w16,R1,w16,L2,w16,R2,w16,sFA-mash-${v}-inmid,w500,sFA-mash-${v}-in,B,w16,A,w16,X,w16,B,w16,L,w16,R,w16,D,w16,ST,w16,SE,w16,sFA-mash-${v}-outmid,w500,sFA-mash-${v}-out,q"
done

echo "== FA2: Reduce motion Mild and Max open and close at once =="
for rm in 1 2; do
	for v in cartridges list shelf; do
		fa_fresh anim
		fa_cfg "games_view=$v" "reduce_motion=$rm"
		fa_run "fa_rm${rm}_${v}" "w300,A,w300,A,w300,sFA-rm${rm}-${v}-open,B,w300,sFA-rm${rm}-${v}-closed,q"
	done
done

echo "== FA: the checks =="
python3 -B "$PGDIR/folderanim_check.py" "$LOG" "$OUT" || fail=1

if [ "${FA_ALONE:-0}" = 1 ]; then
	if [ "$fail" = 0 ]; then
		echo "== result: PASS =="
	else
		echo "== result: FAIL =="
		exit 1
	fi
fi
