#!/bin/sh
# X7 Game: who has the data card X7DATA, and every step that changes it. A
# fragment (". /usr/libexec/x7-data.sh") for the three scripts that do:
# S05x7data (power-on, "mount"), x7-datarepair and x7-usb-transfer. No other
# program writes these files; x7-hwmon, x7-files, the frontend, x7-browser
# and S07x7kexec only look whether they are there.
#
#   GUARD       /run/x7-usb-transfer: X7DATA is the PC's (Transfer files),
#               from before the unmount until the drive is back. Its first
#               field is the owner's pid, the second the file system the
#               probe last named, when one is known.
#   DIRTY       /run/x7-data.dirty: the repair is to be offered. The file
#               system's name, or empty when it is not known.
#   REPAIRLOCK  /run/x7-datarepair.lock: a check of X7DATA runs, a repair's
#               or a transfer's (x7-lock.sh's folder lock; the caller sources
#               that file before it calls x7_data_lock).
#   STATE       /run/x7-data.state: one sentence for people
#
# Three rules: no step loses data; nothing here formats (the first start's
# format is S05x7data's alone); and a state that is not known is not mounted
# and not given to the PC. So a script that can't have this file whole does
# neither. The last line sets X7DATA_LIB, and each script looks for it:
# missing, or cut between two commands, the script says so and leaves X7DATA
# alone. Cut inside a function, the shell itself ends the script where it
# reads this file (exit 2, whatever the script was asked): X7DATA is left
# alone too, but nothing says why.
#
#	X7DATA_LIB=
#	test -r /usr/libexec/x7-data.sh && . /usr/libexec/x7-data.sh
#	test "$X7DATA_LIB" = ok || (leave X7DATA alone and say so)
#
# (". file || ..." is no such test: dash and BusyBox ash end the script when
# the file is missing.) Closing X7DATA at power-off is not here: S05x7data's
# "stop" does it with nothing but itself.
DEV=/dev/mmcblk0
PART=/dev/mmcblk0p4
START=2097152			# 1 GiB in 512-byte sectors (post-image.sh DATA_START_MIB)
MNT=/share
STATE=/run/x7-data.state
FOLDERS=/usr/share/x7game/data-folders.txt
GUARD=/run/x7-usb-transfer
DIRTY=/run/x7-data.dirty
REPAIRLOCK=/run/x7-datarepair.lock

say() {
	echo "X7 Game: $*"
	echo "$*" > "$STATE"
}

# The probe's KEY=VALUE lines (x7-datapart's, in $probe) into the variables of
# these names; one that is not in there is empty. Without eval: a future
# datapart that echoes a card-derived string must never become shell code or
# set another variable (a "created=1" line in the card's settings was exactly
# that). And without a program: a sed for each value took a fifth of a second
# of every start.
probe_read() {
	too_small= entry1= entry2= entry2_sectors= fs= fs_sectors=
	card_sectors= data_sectors= dirty=
	for _p in $probe; do
		case $_p in
		too_small=*) too_small=${_p#*=} ;;
		entry1=*) entry1=${_p#*=} ;;
		entry2=*) entry2=${_p#*=} ;;
		entry2_sectors=*) entry2_sectors=${_p#*=} ;;
		fs=*) fs=${_p#*=} ;;
		fs_sectors=*) fs_sectors=${_p#*=} ;;
		card_sectors=*) card_sectors=${_p#*=} ;;
		data_sectors=*) data_sectors=${_p#*=} ;;
		dirty=*) dirty=${_p#*=} ;;
		esac
	done
}

# --- the guard ---

# our pid and the fs type known so far (empty when unknown). A stop whose
# probe fails still names the fs for the repair marker from it
x7_data_guard_put() {	# x7_data_guard_put [fs]: 1 when it does not hold them
	if test -n "$1"; then echo "$$ $1" > "$GUARD"
	else echo "$$" > "$GUARD"
	fi
	# a full /run takes the file's name but not its content
	test "$(cat "$GUARD" 2>/dev/null)" = "$$${1:+ $1}"
}

x7_data_guard_fs() {
	_gp=; _gf=
	test -r "$GUARD" && read -r _gp _gf < "$GUARD" 2>/dev/null
	printf '%s\n' "$_gf"
}

x7_data_guard_drop() {
	rm -f "$GUARD"
}

# --- the repair marker ---

# the fs type when one is known, else empty so x7-datarepair probes the card
# itself (never guesses a fsck)
x7_data_dirty() {	# x7_data_dirty [fs]
	if test -n "$1"; then echo "$1" > "$DIRTY"
	else : > "$DIRTY"
	fi
}

x7_data_clean() {
	test ! -e "$DIRTY" || rm -f "$DIRTY"
}

# --- the repair lock ---

# One check (x7-datarepair or the transfer check x7-usb-transfer runs)
# at a time: a second fsck on the same FAT would interleave its writes
# with the first (x7-lock.sh holds the protocol, with x7-update and
# x7-usb-transfer).
x7_data_lock() {	# 1: another check is running
	x7_lock_take "$REPAIRLOCK" "x7-datarepair|x7-usb-transfer"
}

x7_data_unlock() {	# (only our own: x7-lock.sh)
	x7_lock_drop "$REPAIRLOCK"
}

# the lock is x7-datarepair's, and it is alive (not a transfer's)
x7_data_repairing() {
	_x7l_owner "$(cat "$REPAIRLOCK/pid" 2>/dev/null)" "x7-datarepair"
}

# --- mounted here or not ---

x7_data_mounted() {
	mountpoint -q "$MNT"
}

x7_data_unmount() {
	umount "$MNT"
}

# root:apps (gid 1000), group-writable, nothing for others: user apps run
# as "apps" and x7-sandbox decides which folders they see and whether
# read-only (a mount flag: exFAT and FAT32 keep no owners or permission
# bits, so these options are the only DAC there is).
mount_data() {
	if test "$fs" = exfat; then
		mount -t exfat -o rw,noatime,iocharset=utf8,gid=1000,dmask=0007,fmask=0007 "$PART" "$MNT" 2>/dev/null
	else
		mount -t vfat -o rw,noatime,utf8,gid=1000,umask=0007,flush "$PART" "$MNT" 2>/dev/null
	fi
}

# the folder layout (RecalBox names); existing folders are left alone
make_folders() {
	while read -r d; do
		case "$d" in ''|\#*) continue ;; esac
		test -d "$MNT/$d" || mkdir -p "$MNT/$d"
	done < "$FOLDERS"
	# (under its name only when it is whole: the console may be switched off
	# meanwhile, and nobody looks into it again)
	test -f "$MNT/README.txt" ||
		{ cp /usr/share/x7game/data-README.txt "$MNT/README.x7new" &&
			mv -f "$MNT/README.x7new" "$MNT/README.txt"; } ||
		rm -f "$MNT/README.x7new"
}

# "S05x7data mount", and the way back of x7-datarepair and x7-usb-transfer:
# mount what is there, never the first-start branches of "start"
# (formatting, the partition table). A check that leaves the boot sector
# unreadable, or a torn one on a re-flashed card without partition 2, must
# not end in a format. Never while the PC has X7DATA as a USB drive (the
# guard): two file system drivers on one partition wreck it. "mine": a
# transfer that never gave the drive away mounts under its own guard (our
# pid in it, nobody else's). The gadget's drive itself is asked too:
# its partition set means the PC has it, whatever the guard says. Always 0:
# whether it is mounted is x7_data_mounted's to say. (A subshell: its exit,
# fs and probe are not the caller's.)
x7_data_mount() (	# x7_data_mount [mine]
	_gp=
	test "${1:-}" = mine && test -r "$GUARD" && read -r _gp _gf < "$GUARD"
	if { test -e "$GUARD" && test "$_gp" != "$$"; } ||
		test -n "$(cat /sys/kernel/config/usb_gadget/x7game2/functions/mass_storage.usb0/lun.0/file 2>/dev/null)"; then
		echo "<4>x7game: X7DATA not mounted: the PC has it (Transfer files)" > /dev/kmsg 2>/dev/null
		exit 0
	fi
	test -b "$PART" || { say "no data area on this card ($PART missing)"; exit 0; }
	probe=$(/usr/sbin/x7-datapart probe "$DEV" "$START") || { say "could not read the card: X7DATA left alone"; exit 0; }
	probe_read
	case "$fs" in
	exfat|fat32) ;;
	*)
		say "the data partition shows no exFAT/FAT32 file system now ($fs): left alone (check it on a PC)"
		exit 0
		;;
	esac
	mount_data
	if ! x7_data_mounted; then
		say "could not mount the data partition ($fs)"
		exit 0
	fi
	# a computer may have formatted it: without the folders, the settings
	# changed while it was away are never written
	make_folders
	echo "X7DATA ($fs) mounted at $MNT" > "$STATE"
	exit 0
)

# x7_data_mount for a transfer that ends before the PC had the drive, under
# its own guard: the guard stays as it is, so nobody takes X7DATA for free
# meanwhile, and a transfer killed here is still there for "stop" to finish.
# (Not after a check that found problems: start drops the guard before this
# there. Killed in that mount, it leaves the marker and its locks: "status"
# says off, though X7DATA may not be mounted, and "stop" mounts it.)
# 1 when X7DATA is not mounted after the try.
x7_data_mount_back() {
	x7_data_mount mine > /dev/null 2>&1
	x7_data_mounted
}

X7DATA_LIB=ok	# the last line: this file was there, and whole
