#!/bin/sh
# What root-tests.sh runs inside x7-sandbox --port script: a launcher
# script as TreeFrogUI has them, roms/ports/Probe.sh, started by the test
# build's stand-in for cubevol (it records its arguments on the card and
# execs the rest of its command line). The test's values come from
# Probe.conf, next to the script on the card:
#   T the test directory  TUID the app's uid  S the card's real path
#   ID the port's id      SD its save folder  RUN 1, 2 (the card's top has
#   what run 1 wrote)     WORDS the card's top as it is listed
#   ROMS the folder roms as it is listed  SAVESTOP the card's top in the box
# One result per line, "R ok <name>" or "R FAIL <name>", as probe.sh.
. "${0%/*}/Probe.conf"
M=$T/mnt/sdcard
run=$T/run

t() { name=$1; shift; if "$@" > /dev/null 2>&1; then echo "R ok $name"; else echo "R FAIL $name"; fi; }
n() { name=$1; shift; if "$@" > /dev/null 2>&1; then echo "R FAIL $name"; else echo "R ok $name"; fi; }
is() {
	if [ "$2" = "$3" ]; then echo "R ok $1"; else echo "R FAIL $1 (got '$2', want '$3')"; fi
}
words() { ls -A "$1" 2> /dev/null | LC_ALL=C sort | tr '\n' ' '; }
envl() { tr '\0' '\n' < /proc/$$/environ | LC_ALL=C sort | tr '\n' ' '; }
flagset() { awk -v p="$1" '$2 == p { f = $4 } END { print f }' /proc/self/mounts; }
has() { case ",$1," in *,$2,*) return 0 ;; *) return 1 ;; esac; }
flags() {	# flags <mountpoint> <flag>... : each there; !flag: not there
	m=$1
	shift
	f=$(flagset "$m")
	for fl in "$@"; do
		case $fl in
		!*) if has "$f" "${fl#!}"; then echo "R FAIL $m: '$f' has ${fl#!}"; return; fi ;;
		*) if ! has "$f" "$fl"; then echo "R FAIL $m: '$f' has no $fl"; return; fi ;;
		esac
	done
	echo "R ok $m: $*"
}

# who it is, in what environment (no LD_PRELOAD: cubevol serves the buttons)
is "uid" "$(id -u)" "$TUID"
is "gid" "$(id -g)" "$TUID"
t "NoNewPrivs" grep -qx 'NoNewPrivs:	1' /proc/self/status
is "cwd is /mnt/sdcard/roms/ports" "$(pwd)" "$M/roms/ports"
is "HOME is the card" "$HOME" "$M"
is "environment" "$(envl | sed 's/PWD=[^ ]* //')" "HOME=$M LANG=pt_BR.UTF-8 PATH=/usr/bin:/bin SDL_AUDIODRIVER=dummy SDL_NOMOUSE=1 SDL_NO_SIGNAL_HANDLERS=1 SDL_VIDEODRIVER=dummy TF_DRIVER=$T/x7-tfdriver.so TMPDIR=/tmp X7_OSD_FILL=0A84FF X7_PORT_ID=$ID X7_SAVE_DIR=$SD "

# the screen mapping: the kernel's mmap_wc switch off while the script runs
is "the screen maps uncached while the launcher script runs" \
	"$(cat "$T/mmap_wc" 2>&1)" 0
# TreeFrogUI's card button map (ports that read it use the real layout)
t "TreeFrogUI's button map at /mnt/sdcard/frogui/keymap.txt" \
	cmp "$T/mnt/sdcard/frogui/keymap.txt" "$T/keymap.txt"
n "write the button map" sh -c 'echo x >> "$1"' - "$T/mnt/sdcard/frogui/keymap.txt"

# the card as TreeFrogUI has it
is "/mnt holds only the card" "$(words "$T/mnt")" "sdcard "
is "the top of the card: the mount points and what the port wrote" "$(words "$M")" "$WORDS"
is "the games are at /mnt/sdcard/roms" "$(words "$M/roms")" "$ROMS"
t "the script is there" test -f "$M/roms/ports/Probe.sh"
[ "$RUN" = 2 ] && is "the top of the card keeps what the last start wrote" \
	"$(cat "$M/picoarch/Pico_emu/emu_cfg.txt" 2>&1)" v
t "write the card's top (picoarch/...)" sh -c 'mkdir -p "$1/picoarch/Pico_emu" && echo v > "$1/picoarch/Pico_emu/emu_cfg.txt"' - "$M"
is "...and read it back" "$(cat "$M/picoarch/Pico_emu/emu_cfg.txt" 2>&1)" v
t "write a file of its own at the card's top" sh -c 'echo w > "$1/own.txt"' - "$M"
printf '#!/bin/sh\nexit 0\n' > "$M/x.sh" 2> /dev/null
chmod 755 "$M/x.sh" 2> /dev/null
n "run a program from the card's top (noexec)" "$M/x.sh"
rm -f "$M/x.sh"
n "write the games" touch "$M/roms/x"
n "write a game" sh -c 'echo x >> "$1"' - "$M/roms/nes/game.nes"
n "write the script" sh -c 'echo x >> "$1"' - "$M/roms/ports/Probe.sh"
n "make a folder in the ports folder" mkdir "$M/roms/ports/new"
n "delete a game" rm -f "$M/roms/nes/game.nes"
n "remove the roms mount point" rmdir "$M/roms"
n "write /mnt" touch "$T/mnt/x"
n "delete the driver (a mount point)" rm -f "$M/cubegm/driver_sf3500.so"
n "delete the player (a mount point)" rm -f "$M/cubegm/video_player"
n "move the player away" mv "$M/cubegm/video_player" "$M/cubegm/p2"
t "the driver at /mnt/sdcard/cubegm" cmp "$M/cubegm/driver_sf3500.so" "$T/x7-tfdriver.so"
n "write the driver" sh -c 'echo x >> "$1"' - "$M/cubegm/driver_sf3500.so"
t "the player at /mnt/sdcard/cubegm" cmp "$M/cubegm/video_player" "$T/video_player"
n "write the player" sh -c 'echo x >> "$1"' - "$M/cubegm/video_player"
t "the player runs from there (read-only, not noexec)" "$M/cubegm/video_player" x.wav
flags "$M" rw nosuid nodev noexec
flags "$M/roms" ro nosuid nodev '!noexec'
flags "$M/cubegm/driver_sf3500.so" ro nosuid nodev
flags "$M/cubegm/video_player" ro nosuid nodev '!noexec'

# what it must not see or reach
is "the card: only the save folder (no games at their real path)" "$(words "$S")" "$SAVESTOP"
is "no shared memory of the system's" "$(tail -n +2 /proc/sysvipc/shm | wc -l)" 0
is "/run is empty" "$(words "$run")" ""
n "write /run" touch "$run/x"
n "see /share/system" test -e "$S/system/secret"
n "see another system's games at their real path" test -e "$S/roms/nes/game.nes"
n "write the card's top at its real path" touch "$S/x"
is "a mount on the card under roms is not carried (the bind is not recursive)" "$(words "$M/roms/ports/other/tmpm")" ""
t "write its save folder" sh -c 'echo x > "$1/written"' - "$SD"
t "/dev/fb0" test -c /dev/fb0
t "the sound card" test -c /dev/snd/pcmC0D0p
n "a console tty" test -e /dev/tty0
n "see /boot's files" test -e "$T/boot/x7game/security"
echo "R input $(ls /dev/input 2> /dev/null | tr '\n' ' ')"
echo "R done"
