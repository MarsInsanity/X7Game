#!/bin/bash
# devdiag - Developer Options' gamepad tester and system/file visibility
# inspector. Uses the real systems.txt and scanner. Sourced by pages.sh or
# run alone (which makes the strict ASan/UBSan build and its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	DG_ALONE=1
fi

DG_HOME='w300,R1,w300,R1,w500,D,D,D,D,D,D,D,D,A,w500'
DG_DEV='D,D,D,D,D,D,D,D,A,w500'
DG_BASE="$DG_HOME,$DG_DEV,D,D,D,D,D,D,A,w1000"

dg_fresh() {
	mktree "$PGROOT"
	printf 'dev_options=1\n' >>"$PGROOT/share/system/x7-settings.cfg"
}

dg_systems() {
	local tag=$1
	shift
	run "$tag" "$PGROOT" "$DG_BASE,q" "$@"
}

dg_index() {
	awk -F'|' -v want="$2" '
		/^x7fe: devsystem / {
			name = $1
			sub(/^x7fe: devsystem /, "", name)
			if (name == want) { print n + 0; found = 1; exit }
			n++
		}
		END { if (!found) exit 1 }
	' "$LOG/$1.err"
}

dg_moves() {
	local n=$1 out=
	while [ "$n" -ge 6 ]; do
		out="${out:+$out,}R2"
		n=$((n - 6))
	done
	while [ "$n" -gt 0 ]; do
		out="${out:+$out,}D"
		n=$((n - 1))
	done
	printf '%s' "$out"
}

dg_files() {
	local tag=$1 log=$2 folder=$3 after=$4 idx moves tokens
	shift 4
	idx=$(dg_index "$log" "$folder") || {
		echo "FAIL: $folder is absent from $log"
		fail=1
		return
	}
	moves=$(dg_moves "$idx")
	tokens=$DG_BASE
	[ -z "$moves" ] || tokens="$tokens,$moves"
	tokens="$tokens,A,w1000"
	[ -z "$after" ] || tokens="$tokens,$after"
	run "$tag" "$PGROOT" "$tokens,q" "$@"
}

echo "== DG: the visibility reason unit test =="
DGUNIT=$FE/devdiagtest
if gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -DX7_HEADLESS \
	-ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter \
	-Wmissing-prototypes -Wmissing-declarations -I"$SRC" -I"$X7_COMMON_DIR" \
	-I"$LOG/gen" "$PGDIR/devdiagtest.c" -Wl,--gc-sections -o "$DGUNIT" \
	-lm 2>"$LOG/devdiagtest-build.log" && [ ! -s "$LOG/devdiagtest-build.log" ]; then
	ASAN_OPTIONS=detect_leaks=1 "$DGUNIT" >"$LOG/devdiagtest.out" 2>&1 || fail=1
	cat "$LOG/devdiagtest.out"
	grep -q '^FAIL' "$LOG/devdiagtest.out" && fail=1
	grep -qE 'AddressSanitizer|runtime error' "$LOG/devdiagtest.out" && fail=1
else
	echo "FAIL: devdiag unit build"
	cat "$LOG/devdiagtest-build.log"
	fail=1
fi

echo "== DG: the gamepad frame-edge unit test =="
# ASan's global registration would root pd_gamepad and all its drawing
# dependencies; this test calls only pad_build() and pad_anim().
DGUNIT=$FE/gamepadtest
if gcc -O1 -g -fsanitize=address,undefined --param asan-globals=0 \
	-std=gnu11 -DX7_HEADLESS -ffunction-sections -fdata-sections \
	-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes \
	-Wmissing-declarations -I"$SRC" -I"$X7_COMMON_DIR" -I"$LOG/gen" \
	"$PGDIR/gamepadtest.c" -Wl,--gc-sections -o "$DGUNIT" -lm \
	2>"$LOG/gamepadtest-build.log" && [ ! -s "$LOG/gamepadtest-build.log" ]; then
	ASAN_OPTIONS=detect_leaks=1 "$DGUNIT" >"$LOG/gamepadtest.out" 2>&1 || fail=1
	cat "$LOG/gamepadtest.out"
	grep -q '^FAIL' "$LOG/gamepadtest.out" && fail=1
	grep -qE 'AddressSanitizer|runtime error' "$LOG/gamepadtest.out" && fail=1
else
	echo "FAIL: gamepad unit build"
	cat "$LOG/gamepadtest-build.log"
	fail=1
fi

dg_basic() {
	dg_fresh
	R=$PGROOT/share/roms
	mkdir -p "$R/gb" "$R/cps1" "$R/cps2" "$R/ps1" "$R/nds" 		"$R/pico8" "$R/megadrive" "$R/mame" 		"$R/psx/Chrono Cross/media"
	rm -rf "$R/nes"
	printf zip >"$R/cps1/3wonders.zip"
	printf txt >"$R/cps1/readme.txt"
	printf cue >"$R/ps1/game.cue"
	printf nds >"$R/nds/game.nds"
	printf p8 >"$R/pico8/game.p8.png"
	printf png >"$R/pico8/image.png"
	printf bin >"$R/megadrive/game.bin"
	printf txt >"$R/mame/readme.txt"
	printf zip >"$R/fbneo/redearth.zip"
	printf bin >"$R/psx/Chrono Cross/game.bin"
	printf txt >"$R/psx/Chrono Cross/readme.txt"
	printf sav >"$R/psx/Chrono Cross/game.sav"
	printf hidden >"$R/psx/Chrono Cross/.hidden"
	printf png >"$R/psx/Chrono Cross/media/cover.png"
	printf png >"$R/psx/media/x7/art.png"
	mkdir -p "$PGROOT/share/unknown-target"
	printf zip >"$PGROOT/share/unknown-target/game.zip"
	ln -s ../unknown-target "$R/fds"
	ln -s ../unknown-target "$R/cpslink"
}

echo "== DG: the gamepad tester =="
dg_basic
DG_PAD="$DG_HOME,$DG_DEV,D,D,D,D,D,A,w500"
run dg_pad "$PGROOT" "$DG_PAD,+A,-A,+FN,w100,-FN,w100,+B,w100,-B,w300,+X,w100,-X,w100,+B,w1200,-B,w300,A,w500,q"
DG_PAD_ALL=$DG_PAD
for k in L1 R1 L2 R2 U D L R X Y A ST SE; do
	DG_PAD_ALL="$DG_PAD_ALL,+$k,w100,-$k,w100"
done
run dg_pad_all "$PGROOT" "$DG_PAD_ALL,+FN,w100,-FN,w100,+B,w1200,-B,w300,A,w500,q"
run dg_pad_fn_edge "$PGROOT" "$DG_PAD,+FN,-FN,w100,q"
run dg_pad_initial_edge "$PGROOT" "$DG_HOME,$DG_DEV,D,D,D,D,D,+X,A,w500,-X,+X,w100,q"
run dg_pad_order_fn_x "$PGROOT" "$DG_PAD,+FN,-FN,+X,-X,w100,spad_order_fn_x,q" X7FE_DRAWLOG=1
run dg_pad_order_x_fn "$PGROOT" "$DG_PAD,+X,-X,+FN,-FN,w100,spad_order_x_fn,q" X7FE_DRAWLOG=1
run dg_pad_plain_x "$PGROOT" "$DG_PAD,X,w100,spad_plain_x,q" X7FE_DRAWLOG=1
run dg_pad_plain_after_a "$PGROOT" "$DG_PAD,+A,-A,X,w100,spad_plain_after_a,q" X7FE_DRAWLOG=1
run dg_pad_plain_fn_x "$PGROOT" "$DG_PAD,+FN,-FN,X,w100,spad_plain_fn_x,q" X7FE_DRAWLOG=1

echo "== DG: issue 46's folders and the basic file reasons =="
dg_systems dg_basic_systems X7FE_EMU_MISSING=picodrive
dg_files dg_psx dg_basic_systems psx '' X7FE_EMU_MISSING=picodrive
dg_files dg_cps1 dg_basic_systems cps1 '' X7FE_EMU_MISSING=picodrive
dg_files dg_cpslink dg_basic_systems cpslink '' X7FE_EMU_MISSING=picodrive
dg_files dg_pico8 dg_basic_systems pico8 '' X7FE_EMU_MISSING=picodrive
dg_files dg_megadrive dg_basic_systems megadrive '' X7FE_EMU_MISSING=picodrive
dg_files dg_gb dg_basic_systems gb '' X7FE_EMU_MISSING=picodrive
dg_files dg_fbneo dg_basic_systems fbneo '' X7FE_EMU_MISSING=picodrive
dg_files dg_oom dg_basic_systems psx sdiagoom X7FE_EMU_MISSING=picodrive X7FE_LIST_OOM=psx X7FE_DRAWLOG=1
dg_files dg_resume dg_basic_systems snes 'sresume_before,R1,w600,L1,w900,sresume_after,B,w800' X7FE_DRAWLOG=1
dg_files dg_resume_loaderror dg_basic_systems snes 'R1,w600,Wloaderror=5,w300,L1,w900,sloaderror_after,B,w800' X7FE_DRAWLOG=1
dg_files dg_resume_reorder dg_basic_systems snes 'R1,w600,Wsystems=gb gambatte Game Boy;snes snes9x2005 Super Nintendo;psx pcsx4all PlayStation,w300,L1,w900,sreorder_after,B,w800' X7FE_DRAWLOG=1
echo language=ar >>"$PGROOT/share/system/x7-settings.cfg"
run dg_pad_ar "$PGROOT" "${DG_PAD//R1/L1},+A,-A,+FN,w100,-FN,w100,q"

echo "== DG: Customization's metadata rules =="
dg_fresh
R=$PGROOT/share/roms
rm -rf "$R"
mkdir -p "$R/nes" "$R/gb" "$R/gba" "$R/nes/cat" "$R/nes/cat2"
for f in show notgame hidden unscraped; do printf '%s' "$f" >"$R/nes/$f.nes"; done
for f in cat/a.nes cat/b.nes cat2/c.nes cat2/d.nes; do printf '%s' "$f" >"$R/nes/$f"; done
printf gb >"$R/gb/readme.gb"
printf gba >"$R/gba/alpha.gba"
cat >"$R/nes/gamelist.xml" <<'EOF'
<gameList>
 <game><path>./show.nes</path><name>Shown</name></game>
 <game><path>./notgame.nes</path><name>ZZZ(notgame):#NONGAME</name></game>
 <game><path>./hidden.nes</path><name>Hidden</name><hidden>true</hidden></game>
 <game><path>./cat/a.nes</path><name>Hidden A</name><hidden>true</hidden></game>
 <game><path>./cat/b.nes</path><name>Hidden B</name><hidden>true</hidden></game>
 <game><path>./cat2/c.nes</path><name>Visible C</name></game>
 <game><path>./cat2/d.nes</path><name>Visible D</name></game>
</gameList>
EOF
cat >"$R/gb/gamelist.xml" <<'EOF'
<gameList><game><path>./readme.gb</path><name>ZZZ(notgame):#README</name></game></gameList>
EOF
printf 'hide_nongames=1\nhide_unscraped=1\n' >>"$PGROOT/share/system/x7-settings.cfg"
dg_systems dg_meta_systems
dg_files dg_meta_nes dg_meta_systems nes ''
dg_files dg_meta_gb dg_meta_systems gb ''
dg_files dg_meta_gba dg_meta_systems gba ''

echo "== DG: depth, long paths, links, J2ME and DOS data =="
dg_fresh
printf 'j2me fakeemu Java ME\n' >>"$PGROOT/usr/share/x7game/systems.txt"
python3 -B - "$PGROOT" <<'PY'
from pathlib import Path
import sys
root = Path(sys.argv[1])
share = root / "share"
roms = share / "roms"
for folder in ("psx", "j2me", "dos"):
    (roms / folder).mkdir(parents=True, exist_ok=True)
def put(base, rel):
    p = base / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text("x")
put(roms, "nes/a/b/c/d/e/game.nes")
put(roms, "gb/a/b/c/d/game.gb")
put(roms, "psx/deep/d2/d3/d4/ok.chd")
put(roms, "psx/deep/d2/d3/d4/d5/game.chd")
a, b, c = "a" * 90, "b" * 90, "c" * 100
put(roms, f"psx/{a}/{b}/{c}.chd")
x, y, z = "x" * 90, "y" * 90, "z" * 90
put(roms, f"psx/{x}/{y}/{z}/game.chd")
put(share, "linktarget/game.chd")
put(share, "linkcategory/a.chd")
put(share, "linkcategory/b.chd")
put(share, "single.chd")
put(roms, "psx/disc.cue")
put(roms, "psx/Track 1.wav/one.chd")
put(roms, "psx/Track 1.wav/two.chd")
(roms / "psx/backup.ips").mkdir()
put(share, "track.bin")
put(share, "game.jad")
(roms / "psx/linkgame").symlink_to("../../linktarget")
(roms / "psx/linkcat").symlink_to("../../linkcategory")
(roms / "psx/linkrom.chd").symlink_to("../../single.chd")
(roms / "psx/broken").symlink_to("../../absent")
(roms / "psx/linktrack.bin").symlink_to("../../track.bin")
for name in ("game.jar", "other.jad"):
    put(roms, f"j2me/{name}")
(roms / "j2me/game.jad").symlink_to("../../game.jad")
put(roms, "dos/game.zip")
put(roms, "dos/readme.bin")
put(roms, "snes/Game.sfc")
put(roms, "snes/Game.ips")
put(roms, "snes/Solo.bin")
PY
dg_systems dg_deep_systems
dg_files dg_deep_nes dg_deep_systems nes ''
dg_files dg_deep_psx dg_deep_systems psx ''
dg_files dg_j2me dg_deep_systems j2me ''
dg_files dg_dos dg_deep_systems dos ''
dg_files dg_snes dg_deep_systems snes ''

echo "== DG: more than 100 files and more than 100 systems =="
dg_fresh
R=$PGROOT/share/roms
rm -rf "$R"
mkdir -p "$R/nes"
python3 -B - "$R/nes" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
for i in range(105):
    (p / f"game{i:03}.nes").write_text("x")
PY
dg_systems dg_large_systems
dg_files dg_large_nes dg_large_systems nes "$(dg_moves 105)"

echo "== DG: the nested-game cap =="
dg_fresh
R=$PGROOT/share/roms
rm -rf "$R"
mkdir -p "$R/nes/cat/nest"
python3 -B - "$R/nes/cat/nest" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
for i in range(8193):
    (p / f"game{i:04}.nes").write_text("x")
PY
mkdir -p "$R/nes/zz/nest" "$R/nes/zz-1/g"
printf x >"$R/nes/zz/nest/overflow.nes"
printf x >"$R/nes/zz-1/g/two.nes"
dg_systems dg_nest_systems
dg_files dg_nest dg_nest_systems nes ''

dg_fresh
python3 -B - "$PGROOT" <<'PY'
from pathlib import Path
import sys
root = Path(sys.argv[1])
systems = root / "usr/share/x7game/systems.txt"
with systems.open("a") as f:
    for i in range(100):
        f.write(f"extra{i} fakeemu Extra {i}\n")
        p = root / f"share/roms/extra{i}"
        p.mkdir(parents=True)
        (p / "game.rom").write_text("x")
PY
dg_systems dg_full_systems
dg_files dg_full_extra dg_full_systems extra99 ''

echo "== DG: a partial system report =="
dg_fresh
rm -rf "$PGROOT/share/roms"
dg_systems dg_root_systems

echo "== DG: the built-in Ports row =="
dg_fresh
mkdir -p "$PGROOT/usr/bin"
printf '#!/bin/sh\nexit 0\n' >"$PGROOT/usr/bin/x7-portcfg"
chmod +x "$PGROOT/usr/bin/x7-portcfg"
dg_systems dg_ports_missing
mkdir -p "$PGROOT/share/roms/ports"
dg_systems dg_ports_empty
mkdir -p "$PGROOT/share/roms/ports/leftover"
printf '{}\n' >"$PGROOT/share/roms/ports/leftover/config.json"
dg_systems dg_ports_unplaced
rm -rf "$PGROOT/share/roms/ports/leftover"
mkdir -p "$PGROOT/share/roms/ports/badport"
printf '{}\n' >"$PGROOT/share/roms/ports/badport/config.json"
cat >"$PGROOT/usr/bin/x7-portcfg" <<'EOF'
#!/bin/sh
printf 'port=badport\nname=Bad Port\nresult=bad\nreason=damaged\nend=1\n'
EOF
chmod +x "$PGROOT/usr/bin/x7-portcfg"
dg_systems dg_ports_placed
dg_files dg_ports_files dg_ports_placed ports ''

python3 -B "$PGDIR/devdiag_check.py" "$LOG" "$PGROOT" || fail=1
if [ -n "${DG_ALONE:-}" ]; then
	echo "== devdiag: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi
