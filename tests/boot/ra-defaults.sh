#!/bin/bash
# x7-launch's RetroArch defaults version step: v1 -> v2 only adds integer
# scaling and the duplicate mode, so it is migrated in place; other version
# jumps still reset the user's copy. The three functions are cut out of the
# shipped x7-launch and run against a fake /share and /usr/share: a v1 file
# with menu changes keeps every other line byte-identical, a missing file
# gets the defaults, and a read-only /share is left untouched. Also
# PCSX-ReMIPSed's 4:3 core override and a core's buttons: copied once, kept
# when changed, not copied back once removed, tried again after a failed copy.
# And the starting core options: a file that is there gets the lines it lacks.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
. "$REPO/tests/lib/common.sh"
x7_work_init
W=$X7TEST_WORK/ra-defaults
mkdir -p "$W"
L=$REPO/br2-external/board/r36sx/overlay/usr/libexec/x7-launch-retroarch.sh
SHIP=$REPO/br2-external/board/r36sx/overlay/usr/share/x7game

# cut the functions out of the real script (a copy in a test would stop
# testing the shipped one): the config defaults and the per-system
# sharp-bilinear scaling config
for f in cfg_ok ra_migrate_v1_v2 ra_core_options ra_core_file ra_user_config \
	 ra_sharp_system ra_scale_config; do
	awk -v n="$f" '
		!on && $0 ~ "^" n "\\(\\) \\{" { on = 1 }
		on { print }
		on && /^}/ { exit }
	' "$L" >> "$W/funcs.sh" || exit 1
done
sed -i -e 's|/usr/share/x7game/|${USR}|g' -e 's|/run/|${RUN}/|g' "$W/funcs.sh"

pass=0; failn=0
check() {	# check <name> <condition...>
	local name=$1
	shift
	if "$@"; then
		echo "ok: $name"
		pass=$((pass + 1))
	else
		echo "FAIL: $name"
		failn=$((failn + 1))
	fi
}

fresh() {	# fresh <version>: an empty fake partition with that version
	T=$W/fake
	rm -rf "$T"
	mkdir -p "$T/usrshare/x7game" "$T/share/system/retroarch" "$T/run"
	RUN=$T/run
	printf '%s\n' "$1" > "$T/usrshare/x7game/retroarch-defaults.version"
	cp "$SHIP/retroarch.cfg" "$SHIP/retroarch-core-options.cfg" \
		"$T/usrshare/x7game/"
	cp -r "$SHIP/retroarch-overrides" "$T/usrshare/x7game/"
	mkdir "$T/usrshare/x7game/retroarch-remaps"
	printf 'input_player1_btn_select = "14"\n' > "$T/usrshare/x7game/retroarch-remaps/A Core.rmp"
	OPT=$T/share/system/retroarch/retroarch-core-options.cfg
	O=$T/share/system/retroarch/PCSX-ReMIPSed/PCSX-ReMIPSed.cfg
	: > "$T/log"
	USR=$T/usrshare/x7game/
	SYS=$T/share/system
	LOG=$T/log
	CFG=$T/share/system/retroarch/retroarch.cfg
	# shellcheck disable=SC1090
	. "$W/funcs.sh"
}

run() { ra_user_config; }	# sets CFG itself

echo "== v1 -> v2 keeps every other line =="
fresh 2
printf '1\n' > "$T/share/system/retroarch/defaults.version"
{
	echo '# my own header'
	echo 'input_player1_a_btn = "7"'
	echo 'input_exit_emulator_btn = "9"'
	echo 'video_scale_integer = "false"'
	echo 'audio_latency = "99"'
	echo 'video_smooth = "true"'
	echo 'video_vsync = "true"'
	echo 'x7fb_filter_type = "1"'
} > "$CFG"
cp "$CFG" "$W/before"
sed -e 's/^video_scale_integer .*/video_scale_integer = "true"/' \
    -e 's/^video_smooth .*/video_smooth = "false"/' "$W/before" > "$W/want"
run
check "only the two video keys changed" cmp -s "$W/want" "$CFG"
check "the version is now 2" grep -q '^2$' "$T/share/system/retroarch/defaults.version"
check "no full reset (.old)" test ! -e "$CFG.old"
check "the user's button and audio lines are still there" \
	sh -c 'grep -q "^input_player1_a_btn = \"7\"" "$1" && grep -q "^audio_latency = \"99\"" "$1"' sh "$CFG"
check "a saved x7fb filter type survives" grep -q '^x7fb_filter_type = "1"$' "$CFG"
# the shipped defaults never set it: a missing key is the default, and a
# player's saved choice is not overwritten by the migration or a fresh copy
check "no X7 default writes x7fb_filter_type" \
	sh -c 'for f; do test -f "$f" || exit 1; done
	       ! grep -Eq "^[[:space:]]*x7fb_filter_type[[:space:]]*=" "$@"' sh \
	  "$SHIP/retroarch.cfg" "$SHIP/retroarch-fixed.cfg" \
	  "$SHIP/retroarch-overrides/PCSX-ReMIPSed.cfg"

echo "== a missing video_smooth key is added =="
fresh 2
printf '1\n' > "$T/share/system/retroarch/defaults.version"
{
	echo 'input_player1_a_btn = "7"'
	echo 'input_exit_emulator_btn = "9"'
	echo 'video_scale_integer = "false"'
} > "$CFG"
run
check "video_smooth was added" grep -q '^video_smooth = "false"$' "$CFG"
check "video_scale_integer was changed" grep -q '^video_scale_integer = "true"$' "$CFG"
check "the other lines are kept" sh -c 'test "$(wc -l < "$1")" = 4 && grep -q "^input_exit_emulator_btn = \"9\"" "$1"' sh "$CFG"
check "no reset" test ! -e "$CFG.old"

echo "== a missing file gets the defaults =="
fresh 2
printf '1\n' > "$T/share/system/retroarch/defaults.version"
run
check "the defaults were copied" cmp -s "$CFG" "$SHIP/retroarch.cfg"
check "the version is now 2" grep -q '^2$' "$T/share/system/retroarch/defaults.version"
check "integer scaling is on in the new file" grep -q '^video_scale_integer = "true"' "$CFG"

echo "== an unwritable /share is left alone =="
fresh 2
printf '1\n' > "$T/share/system/retroarch/defaults.version"
{
	echo 'input_player1_a_btn = "7"'
	echo 'input_exit_emulator_btn = "9"'
	echo 'video_scale_integer = "false"'
	echo 'video_smooth = "true"'
} > "$CFG"
cp "$CFG" "$W/untouched"
chmod 555 "$T/share/system/retroarch"
trap 'chmod 755 "$T/share/system/retroarch" 2>/dev/null' EXIT
run
check "the config is byte-identical" cmp -s "$W/untouched" "$CFG"
check "the version is still 1" grep -q '^1$' "$T/share/system/retroarch/defaults.version"
check "no half-migrated temp file" test ! -e "$CFG.mig"
check "no override folder" test ! -e "$T/share/system/retroarch/PCSX-ReMIPSed"
chmod 755 "$T/share/system/retroarch"
trap - EXIT

echo "== other version jumps still reset =="
fresh 3
printf '1\n' > "$T/share/system/retroarch/defaults.version"
printf 'input_player1_a_btn = "7"\n' > "$CFG"
cp "$CFG" "$W/v1copy"
run
check "the old copy was kept" cmp -s "$CFG.old" "$W/v1copy"
check "the new defaults were copied" cmp -s "$CFG" "$SHIP/retroarch.cfg"
check "the version is now 3" grep -q '^3$' "$T/share/system/retroarch/defaults.version"

echo "== the version file is on the card before it replaces the old one =="
fresh 2
V=$T/share/system/retroarch/defaults.version
printf '1\n' > "$V"
ln "$V" "$T/old-inode"
sync() { cat "$V" > "$T/at-sync"; cat "$V.new" >> "$T/at-sync" 2>/dev/null; }
run
unset -f sync
check "synced while the old version was still in place" \
	test "$(tr '\n' ' ' < "$T/at-sync")" = "1 2 "
check "renamed over it, not written in place" grep -qx 1 "$T/old-inode"
check "the version is 2, no temporary file left" \
	sh -c 'grep -qx 2 "$1" && test ! -e "$1.new"' sh "$V"

echo "== a config cut short is replaced, a whole one kept =="
# as RetroArch saves it: every key, sorted
sorted() { grep '^[a-z]' "$SHIP/retroarch.cfg" | LC_ALL=C sort; echo 'video_vsync_x = "1"'; }
fresh 2
printf '2\n' > "$T/share/system/retroarch/defaults.version"
sorted | sed '/^input_state/q' > "$CFG"
check "(it has both buttons and no video_smooth)" sh -c 'grep -q "^input_player1_a_btn" "$1" &&
	grep -q "^input_exit_emulator_btn" "$1" && ! grep -q "^video_smooth" "$1"' sh "$CFG"
cp "$CFG" "$W/cut"
run
check "cut off after the buttons: the defaults again" cmp -s "$CFG" "$SHIP/retroarch.cfg"
check "the rejected file is kept as .old" cmp -s "$CFG.old" "$W/cut"
# an empty file does not take an older .old's place
: > "$CFG"
run
check "an empty file: the defaults, the .old as it was" \
	sh -c 'cmp -s "$1" "$2" && cmp -s "$1.old" "$3"' sh "$CFG" "$SHIP/retroarch.cfg" "$W/cut"
# the defaults cannot be written: the rejected file stays where it is
sorted | sed '/^input_state/q' > "$CFG"
rm -f "$CFG.old"
mv "$T/usrshare/x7game/retroarch.cfg" "$W/def-away"
run
check "no copy of the defaults: the rejected file is left in place" \
	sh -c 'cmp -s "$1" "$2" && test ! -e "$1.old"' sh "$T/share/system/retroarch/retroarch.cfg" "$W/cut"
mv "$W/def-away" "$T/usrshare/x7game/retroarch.cfg"
# (that run left CFG on the defaults: the fixture goes in the user's file)
CFG=$T/share/system/retroarch/retroarch.cfg
for gone in video_smooth video_vsync; do
	sorted | grep -v "^$gone " > "$CFG"
	cp "$CFG" "$W/whole"
	run
	check "the $gone line deleted by hand: kept" cmp -s "$CFG" "$W/whole"
done

echo "== PCSX-ReMIPSed's 4:3 override is copied once =="
fresh 2
printf '2\n' > "$T/share/system/retroarch/defaults.version"
run
check "the override was copied" cmp -s "$O" "$SHIP/retroarch-overrides/PCSX-ReMIPSed.cfg"
check "it turns whole-number scaling off" grep -qx 'video_scale_integer = "false"' "$O"
check "the other cores keep whole-number scaling" grep -qx 'video_scale_integer = "true"' "$CFG"
printf 'video_scale_integer = "true"\n' > "$O"
run
check "an override changed in the menu is kept" grep -qx 'video_scale_integer = "true"' "$O"
rm -f "$O"
run
check "a removed override is not copied back" test ! -e "$O"

echo "== a failed override copy is tried again =="
fresh 2
printf '2\n' > "$T/share/system/retroarch/defaults.version"
# (a card that fills up: cp leaves half a file and fails)
cp() { case "$2" in */PCSX-ReMIPSed.cfg) echo half > "$2"; return 1 ;; esac; command cp "$@"; }
run
unset -f cp
check "no folder and no half file is left behind" test ! -e "$T/share/system/retroarch/PCSX-ReMIPSed"
run
check "the next start copies it" cmp -s "$O" "$SHIP/retroarch-overrides/PCSX-ReMIPSed.cfg"

echo "== a core's buttons are copied once =="
fresh 2
printf '2\n' > "$T/share/system/retroarch/defaults.version"
K="$T/share/system/retroarch/remaps/A Core/A Core.rmp"
run
check "the buttons were copied" cmp -s "$K" "$T/usrshare/x7game/retroarch-remaps/A Core.rmp"
printf 'input_player1_btn_select = "2"\n' > "$K"
run
check "changed in the menu: kept" grep -qx 'input_player1_btn_select = "2"' "$K"
rm -f "$K"
run
check "removed in the menu: not copied back" test ! -e "$K"
rm -rf "$T/usrshare/x7game/retroarch-remaps" "$T/share/system/retroarch/remaps"/*
run
check "an image without any: nothing is made" \
	sh -c 'test -z "$(ls -A "$1")"' sh "$T/share/system/retroarch/remaps"

echo "== the starting core options =="
fresh 2
printf '2\n' > "$T/share/system/retroarch/defaults.version"
run
check "none there: the whole file" cmp -s "$OPT" "$SHIP/retroarch-core-options.cfg"
command cp "$OPT" "$W/opt-whole"
run
check "all there: not touched" cmp -s "$OPT" "$W/opt-whole"
# as RetroArch leaves it after a core has run: its lines only, no comments,
# one of them changed; and the last line without its end
printf 'core_a = "x"\npicodrive_frameskip = "disabled"\nvb_3dmode="side-by-side"' > "$OPT"
run
check "what is there stays, first in the file" \
	sh -c 'head -n 3 "$1" | cmp -s - "$2"' sh "$OPT" \
	<(printf 'core_a = "x"\npicodrive_frameskip = "disabled"\nvb_3dmode="side-by-side"\n')
check "each option is there once" \
	sh -c '! grep -v "^#" "$1" | sed -n "s/[ ]*=.*//p" | sort | uniq -d | grep -q .' sh "$OPT"
check "and none is missing" \
	sh -c 'grep "^[a-z]" "$2" | sed "s/ =.*//" | while read -r k; do
		grep -q "^$k *=" "$1" || exit 1; done' sh "$OPT" "$SHIP/retroarch-core-options.cfg"
check "a line of the image is there as it is" grep -qx 'nestopia_blargg_ntsc_filter = "disabled"' "$OPT"
check "no temporary file is left" test ! -e "$OPT.new"
# a full card: the file the user has stays whole
printf 'core_a = "x"\n' > "$OPT"
mv() { case "$*" in *core-options*) return 1 ;; esac; command mv "$@"; }
run
unset -f mv
check "a failed write leaves the user's file, and nothing beside it" \
	sh -c 'test "$(cat "$1")" = "core_a = \"x\"" && test ! -e "$1.new"' sh "$OPT"

echo "== small screens get the sharp-bilinear config, others keep integer =="
fresh 2
printf '2\n' > "$T/share/system/retroarch/defaults.version"
SC=$T/run/x7-scale.cfg
for s in gba gb gbc gamegear ngp ngpc wswan wswanc lynx pico8 tic80 lowresnx \
	 virtualboy intellivision o2em amstradcpc vic20; do
	if ra_sharp_system "$s" a_core && ra_scale_config "$s" a_core &&
	   grep -qx 'video_scale_integer = "false"' "$SC" &&
	   grep -qx 'video_smooth = "true"' "$SC" &&
	   grep -q "^# X7 Game: sharp-bilinear scaling for $s " "$SC"; then
		check "$s gets video_scale_integer off and video_smooth on" true
	else
		check "$s gets the sharp-bilinear config" false
	fi
done
# x7-launch's per-system file must not force the filter type either
ra_scale_config gba gpsp
check "the launch scaling config never writes x7fb_filter_type" \
	sh -c 'test -f "$1" && ! grep -Eq "^[[:space:]]*x7fb_filter_type[[:space:]]*=" "$1"' sh "$SC"
# arcade: by the emulator that runs the set
for s in fbalpha2012_cps1 fbalpha2012_cps2 mame2000; do
	check "mame in $s gets the sharp-bilinear config" ra_sharp_system mame "$s"
done
for s in fbalpha2012_neogeo geolith; do
	check "neogeo and mame in $s stay integer" \
		sh -c '. "$1"; ! ra_sharp_system neogeo "$2" && ! ra_sharp_system mame "$2"' sh "$W/funcs.sh" "$s"
done
for s in snes nes megadrive mastersystem psx c64 dos; do
	if ra_sharp_system "$s" a_core; then
		check "$s stays integer" false
	else
		check "$s stays integer" true
	fi
done
ra_scale_config snes snes9x2005
check "a game outside the list removes a stale scaling config" test ! -e "$SC"
printf 'stale\n' > "$SC"
ra_scale_config "" snes9x2005
check "an unknown system (no system folder) removes it too" test ! -e "$SC"
# a config that cannot be written (a directory in its place): the game still
# starts, with the integer default, and the log says so
rm -f "$SC"
mkdir "$SC"
ra_scale_config gba gpsp 2>/dev/null
r=$?
check "a failed write returns 0 (the game starts)" test "$r" = 0
check "a failed write logs the integer fallback" \
	grep -q "cannot write $SC: gba starts with the integer default" "$LOG"
rmdir "$SC"

echo "== ra-defaults: $pass passed, $failn failed =="
exit $((failn != 0))
