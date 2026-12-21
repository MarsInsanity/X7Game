#!/bin/sh
# What root-tests.sh runs inside x7-sandbox --port: as a native port (the
# test program bin/nat execs this with its arguments) or as RetroArch for
# a libretro port (the test build's SB_RETROARCH execs this). One result
# per line, "R ok <name>" or "R FAIL <name>", as probe.sh.
#   portprobe.sh native <test dir> <uid> [the port's arguments]...
#   portprobe.sh retroarch <test dir> <uid> [RetroArch's arguments]...
mode=$1
T=$2
uid=$3
shift 3
PD=$X7_PORT_DIR
SD=$X7_SAVE_DIR
share=${PD%/roms/ports/*}
run=$T/run

t() { name=$1; shift; if "$@" > /dev/null 2>&1; then echo "R ok $name"; else echo "R FAIL $name"; fi; }
n() { name=$1; shift; if "$@" > /dev/null 2>&1; then echo "R FAIL $name"; else echo "R ok $name"; fi; }
is() {
	if [ "$2" = "$3" ]; then echo "R ok $1"; else echo "R FAIL $1 (got '$2', want '$3')"; fi
}
words() { ls -A "$1" 2> /dev/null | LC_ALL=C sort | tr '\n' ' '; }
envl() { tr '\0' '\n' < /proc/$$/environ | LC_ALL=C sort | tr '\n' ' '; }

# both: who it is, what of the card it sees
is "uid" "$(id -u)" "$uid"
is "gid" "$(id -g)" "$uid"
t "NoNewPrivs" grep -qx 'NoNewPrivs:	1' /proc/self/status
[ "$mode" = table ] || is "cwd is the port's folder" "$(pwd)" "$PD"
top=${SD#$share/}
is "the card: its folder and its saves" "$(words "$share")" "roms ${top%%/*} "
is "one port folder" "$(words "$share/roms/ports")" "$X7_PORT_ID "
n "see /share/system" test -e "$share/system/secret"
n "see another system's games" test -e "$share/roms/nes/game.nes"
n "write the card's top" touch "$share/x"
t "write its own folder" sh -c 'echo x > "$X7_PORT_DIR/written"'
t "write its save folder" sh -c 'echo x > "$X7_SAVE_DIR/written"'
printf '#!/bin/sh\nexit 0\n' > "$SD/x.sh" 2> /dev/null
chmod 755 "$SD/x.sh" 2> /dev/null
n "run a program from the save folder" "$SD/x.sh"
t "/dev/fb0" test -c /dev/fb0
t "the sound card" test -c /dev/snd/pcmC0D0p
# The control node comes with the sound card now: alsa-lib's hw open needs
# it before it opens the pcm. It is for opening the pcm, not for changing
# a control: the box's filter goes by the ioctl's type, so a 'U' request
# must be one of the reads and asks (the stand-in driver says ENOTTY,
# rc=2), while a write, a lock, a TLV write, an add or a replace is
# refused with EPERM (rc=1) before the driver sees it. A pcm ioctl ('A')
# on the same descriptor is not the filter's business (rc=2, ENOTTY).
is "the control: a write is refused by the box" \
	"$("$PD/ctlprobe" write 2>/dev/null; echo rc=$?)" "rc=1"
is "the control: a lock is refused" \
	"$("$PD/ctlprobe" lock 2>/dev/null; echo rc=$?)" "rc=1"
is "the control: a TLV write is refused" \
	"$("$PD/ctlprobe" tlvwrite 2>/dev/null; echo rc=$?)" "rc=1"
is "the control: an add is refused" \
	"$("$PD/ctlprobe" add 2>/dev/null; echo rc=$?)" "rc=1"
is "the control: a replace is refused" \
	"$("$PD/ctlprobe" replace 2>/dev/null; echo rc=$?)" "rc=1"
is "the control: a read reaches the driver" \
	"$("$PD/ctlprobe" read 2>/dev/null; echo rc=$?)" "rc=2"
is "the control: the protocol ask reaches the driver" \
	"$("$PD/ctlprobe" version 2>/dev/null; echo rc=$?)" "rc=2"
is "the control: the subdevice ask reaches the driver" \
	"$("$PD/ctlprobe" prefer 2>/dev/null; echo rc=$?)" "rc=2"
is "the control: a pcm ioctl is not the filter's" \
	"$("$PD/ctlprobe" pcm 2>/dev/null; echo rc=$?)" "rc=2"
n "a console tty" test -e /dev/tty0
n "see /boot's files" test -e "$T/boot/x7game/security"
echo "R input $(ls /dev/input 2> /dev/null | tr '\n' ' ')"

# TreeFrogUI's card layout (bind_mnt()): the port's folder again at
# /mnt/sdcard/roms/ports/<id>, nothing else of the card, a scratch at the top
M=$T/mnt/sdcard
layout() {
	local id=$X7_PORT_ID
	t "/mnt/sdcard/roms/ports/<id> is the port's own folder (the config is there)" \
		test -f "$M/roms/ports/$id/config.json"
	is "/mnt/sdcard holds only what the layout needs" "$(words "$M")" "$1"
	if [ "$mode" = retroarch ]; then
		is "a libretro port gets no TreeFrogUI button map" \
			"$(words "$M/frogui" 2>/dev/null)" ""
	else
		keymap_common
	fi
	is "only this port is at /mnt/sdcard/roms/ports" "$(words "$M/roms/ports")" "$id "
	n "another port's folder through /mnt" test -e "$M/roms/ports/other"
	n "a card folder through /mnt (saves, bios, system)" test -e "$M/saves"
	t "write a file through the /mnt path" sh -c 'echo m > "$1/mnt-marker"' - "$M/roms/ports/$id"
	is "...it is the same folder (the file is at the real path)" "$(cat "$PD/mnt-marker" 2> /dev/null)" m
	t "a log at the card's top (the box's own scratch)" touch "$M/q2.log"
	n "add to /mnt/sdcard/roms (root's folder)" touch "$M/roms/x"
	n "add to /mnt/sdcard/roms/ports" mkdir "$M/roms/ports/new"
	n "remove the port's mount point" rmdir "$M/roms/ports/$id"
	n "write /mnt" touch "$T/mnt/x"
	# a core's own storage, relative to its working folder
	t "write ./mcpe/x (storage relative to the cwd)" sh -c 'mkdir -p mcpe && echo w > mcpe/x'
}
# a child's private folders (--private games): the same at both paths, the
# child's own
private_checks() {
	local id=$X7_PORT_ID
	t "write games/w (the cwd's)" sh -c 'mkdir -p games && echo c > games/w'
	t "write games/w2 through /mnt" sh -c 'mkdir -p "$1/games" && echo d > "$1/games/w2"' - "$M/roms/ports/$id"
	is "games is the same folder at both paths" "$(cat "$M/roms/ports/$id/games/w" 2> /dev/null)" c
	is "...and the other way" "$(cat "$PD/games/w2" 2> /dev/null)" d
}
# TreeFrogUI's card has frogui/keymap.txt, the button map its ports read
# before their own (older) defaults; read-only in the box
keymap_common() {
	t "TreeFrogUI's button map at /mnt/sdcard/frogui/keymap.txt" \
		cmp "$T/mnt/sdcard/frogui/keymap.txt" "$T/keymap.txt"
	n "write the button map" sh -c 'echo x >> "$1"' - "$T/mnt/sdcard/frogui/keymap.txt"
}
native_common() {
	# TreeFrogUI's driver where three ports look for it: the same file,
	# read-only; a System V IPC namespace of its own
	t "the driver at /mnt/sdcard/cubegm" cmp "$T/mnt/sdcard/cubegm/driver_sf3500.so" "$T/x7-tfdriver.so"
	n "write the driver" sh -c 'echo x >> "$1"' - "$T/mnt/sdcard/cubegm/driver_sf3500.so"
	n "write next to it" touch "$T/mnt/sdcard/cubegm/x"
	is "/mnt holds only the driver's folder" "$(words "$T/mnt")" "sdcard "
	is "no shared memory of the system's" "$(tail -n +2 /proc/sysvipc/shm | wc -l)" 0
	is "/run is empty" "$(words "$run")" ""
	n "write /run" touch "$run/x"
}

# S30x7audio's ALSA override: copied into the box when the console has one,
# root's 0644, readable but not writable. No file means MONO.
asound_common() {
	exp=$(cat "$PD/expect-asound" 2>/dev/null)
	if [ -n "$exp" ]; then
		is "the ALSA override is copied in" "$(cat "$run/x7-asound.conf" 2>/dev/null)" "$exp"
		is "root's 0644" "$(stat -c %u:%a "$run/x7-asound.conf" 2>/dev/null)" "0:644"
		n "write the ALSA override" sh -c "echo x > '$run/x7-asound.conf'"
	else
		n "no ALSA override when the console has none" test -e "$run/x7-asound.conf"
	fi
}
case $mode in
native)
	is "environment" "$(envl)" "HOME=$PD LANG=pt_BR.UTF-8 LD_PRELOAD=$T/x7-tfdriver.so PATH=/usr/bin:/bin SDL_AUDIODRIVER=dummy SDL_NOMOUSE=1 SDL_NO_SIGNAL_HANDLERS=1 SDL_VIDEODRIVER=dummy TF_DRIVER=$T/x7-tfdriver.so TMPDIR=/tmp X7_OSD_FILL=0A84FF X7_PORT_DIR=$PD X7_PORT_ID=$X7_PORT_ID X7_SAVE_DIR=$SD "
	native_common
	layout "cubegm frogui roms "
	for a in "$@"; do echo "R arg $a"; done
	;;
profile)
	# a child's native port: its home is the child's save folder
	is "HOME is the save folder" "$HOME" "$SD"
	native_common
	;;
private)
	layout "cubegm frogui roms "
	private_checks
	;;
table)
	# X7 Game's table (x7-launch passes it): the working folder, HOME,
	# a folder made, its variables (LANG from the table, not the console's)
	is "cwd is the table's" "$(pwd)" "$PD/gamedata"
	is "HOME is the table's" "$HOME" "$PD/home"
	t "the table's folder made" test -d "$PD/home/.cfg"
	is "the table's variable" "$FOO" "a b"
	is "LANG from the table" "$LANG" "C"
	is "the box's own still set" "$TF_DRIVER" "$T/x7-tfdriver.so"
	;;
tableprofile)
	is "a child's HOME: the table's folder in the save folder" "$HOME" "$SD/home"
	t "...made there, with the folder inside it" test -d "$SD/home/.cfg"
	;;
retroarch)
	# (PWD: the stand-in for RetroArch is a shell script, which exports it
	# before it starts this; the box itself never sets it)
	is "environment" "$(envl | sed 's/PWD=[^ ]* //')" "HOME=$SD LANG=pt_BR.UTF-8 PATH=/usr/bin:/bin TMPDIR=/tmp X7_OSD_FILL=0A84FF X7_PORT_DIR=$PD X7_PORT_ID=$X7_PORT_ID X7_SAVE_DIR=$SD XDG_CONFIG_HOME=$run/x7-xdg "
	echo "R ra-args $*"
	layout "roms "
	[ -e "$T/probe-private" ] && private_checks
	is "the config is the one asked for" "$(head -n 1 "$run/x7-ra.cfg")" "$(cat "$T/expect-cfg")"
	is "x7-launch's port config copied in" "$(cat "$run/x7-port.cfg")" "$(cat "$T/run-port-cfg")"
	n "change the RetroArch config" sh -c 'echo x >> "$1"' - "$run/x7-ra.cfg"
	n "replace the RetroArch config" sh -c 'echo x > "$1/mine" && mv -f "$1/mine" "$1/x7-ra.cfg"' - "$run"
	n "delete the port config" rm -f "$run/x7-port.cfg"
	# the user's secrets (the cfg of the test has some) are not in the copy
	is "no secret in the config copy" "$(grep -ciE '^[[:space:]]*(cheevos_(username|password|token)|netplay_(spectate_)?password|webdav_(username|password)|kiosk_mode_password|(youtube|twitch|facebook)_stream_key|ai_service_url)[[:space:]]*=' "$run/x7-ra.cfg")" 0
	is "the other lines of it are all there" "$(grep -c -e '^audio_latency' -e '^input_player1_a_btn' "$run/x7-ra.cfg")" 2
	# the restarted RetroArch's default config (XDG_CONFIG_HOME): readable,
	# the port's values first, then the fixed config, then the user's with
	# no secret - and neither written nor replaced by the port
	x=$run/x7-xdg/retroarch/retroarch.cfg
	t "the restart config is readable" test -r "$x"
	is "its first line is the port's config" "$(head -n 1 "$x")" "$(head -n 1 "$T/run-port-cfg")"
	is "the fixed config is in it" "$(grep -c '^# fixed$' "$x")" 1
	is "the user's lines are in it" "$(grep -c -e '^audio_latency' -e '^input_player1_a_btn' "$x")" 2
	is "no secret in the restart config" "$(grep -ciE '^[[:space:]]*(cheevos_(username|password|token)|netplay_(spectate_)?password|webdav_(username|password)|kiosk_mode_password|(youtube|twitch|facebook)_stream_key|ai_service_url)[[:space:]]*=' "$x")" 0
	is "...nor the other spellings" "$(grep -ciE 'some_future_api_token|hunter2' "$x")" 0
	n "change the restart config" sh -c 'echo x >> "$1"' - "$x"
	n "replace the restart config" sh -c 'echo x > "$1/mine" && mv -f "$1/mine" "$1/retroarch.cfg"' - "$run/x7-xdg/retroarch"
	n "make a file in the restart config's folder" touch "$run/x7-xdg/retroarch/x"
	n "remove the restart config's folder" rmdir "$run/x7-xdg/retroarch"
	t "write a file of its own in /run" touch "$run/x7-emu.test"
	asound_common
	# what RetroArch writes for the in-game menu, the honest lines and
	# some that must not reach the frontend
	printf '1\t1\tInfinite lives\n2\t0\tRed\033[31m\ttext\nnot a cheat\n' > "$run/x7-emu.cheats.tmp"
	mv "$run/x7-emu.cheats.tmp" "$run/x7-emu.cheats"
	printf 'emu=retroarch\nstate=%s/game.state%%d\ncheats=%s/cheats/core/game.cht\nstate=%s/x%%s%%d\nstate=/etc/shadow%%d\nstate=%s/a%%d%%d\nstate=%s/../x%%d\ncheats=%s/../../boot\nevil=1\n' \
		"$SD" "$SD" "$SD" "$SD" "$SD" "$SD" > "$run/x7-emu.info.tmp"
	mv "$run/x7-emu.info.tmp" "$run/x7-emu.info"
	sleep 1
	;;
asound)
	asound_common
	;;
esac
echo "R done"
