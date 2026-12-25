#!/bin/bash
# Buildroot post-image: build the boot files, the SD card image(s) and the
# update file(s).
#
# Always:   x7game-r36sx-<version>.img        flash this onto a card
#           x7game-r36sx-<version>.x7update   copy this into X7DATA to update
#           for consoles whose bootloader loads unencrypted boot files - the
#           R36SX / R36S V2.6 firmware stack (also on V2.7 hardware running
#           it). Boot files are plain uImages, like the stock V2.6 card's.
# Optional: x7game-r36sx-v27protected-<version>.img / .x7update
#           for "bootloader protected" V2.7 consoles; only built when the
#           wrapper key is given in X7_V27_KEY (64 hex digits, e.g. a GitHub
#           Actions secret). The key is never printed or stored.
set -euo pipefail

BOARD=$(cd "$(dirname "$0")" && pwd)
OUT=$BINARIES_DIR
VERSION=${X7_VERSION:-dev}
COMMIT=${X7_COMMIT:-unknown}
# Only the characters the GitHub workflow allows: both end up in file names,
# a sed program and the update manifest. Stop here, before anything is made,
# not in mkupdate.py with half the images written.
case "$VERSION$COMMIT" in
*[!A-Za-z0-9._-]*)
	echo "bad X7_VERSION '$VERSION' or X7_COMMIT '$COMMIT': only A-Z a-z 0-9 . _ - are allowed"
	exit 1 ;;
esac
# Earlier results in a reused output directory (another version, or a build
# with the V2.7 key) must not pass for this build's.
rm -f "$OUT"/x7game-*.img "$OUT"/x7game-*.json "$OUT"/x7game-*.x7update

# ---- SD card layout (MiB); layout 2. The kernel command line, x7-update and
# S05x7data must match. ----
#   0 ..    1  partition table
#   1 ..   49  partition 1: FAT32 "X7GAME" (boot files, settings, logs)
#  49 ..  536  system slot A (squashfs root, hidden)    /dev/mmcblk0p2
# 536 .. 1024  system slot B (squashfs root, hidden)    /dev/mmcblk0p3
# 1024 .. end  the data partition "X7DATA", made at the first start
#              (S05x7data, x7-datapart)                  /dev/mmcblk0p4
# The card image starts on slot A. An update (x7-update) writes the other
# slot and switches the kernel files to the kernel built for that slot. The
# data partition's start must never move: re-flashed cards keep it.
LAYOUT=2
FAT_MIB=48
SLOT_A_MIB=487
SLOT_B_MIB=488
DATA_START_MIB=1024
[ $((1 + FAT_MIB + SLOT_A_MIB + SLOT_B_MIB)) = "$DATA_START_MIB" ] || { echo "layout does not add up"; exit 1; }
PARTS="blkdevparts=mmcblk0:${FAT_MIB}M@1M(x7boot),${SLOT_A_MIB}M(x7rootA),${SLOT_B_MIB}M(x7rootB),-(x7data)"
# bootargs for a kernel that starts system slot $1 (A or B).
# sysctl.vm.compaction_proactiveness=0 turns off proactive memory compaction.
# With it on, kcompactd wakes every 500 ms and, once the page cache has used up
# the free 4 MiB blocks it aims for (nothing here needs them: no huge pages, no
# CMA), moves pages across the whole RAM on the only core while a game runs;
# only after a pass with no progress does it back off, for 32 s. Compaction
# for an allocation that needs it (direct or through kswapd) still works.
bootargs() {
	local root=/dev/mmcblk0p2
	[ "$1" = B ] && root=/dev/mmcblk0p3
	# loglevel=3 (not 5): the boot/shutdown console is hidden by default
	# (Developer options, /boot/x7game/devopts boot_console=on brings the
	# scripts' text back), so only kernel critical messages and worse reach
	# tty1; errors, warnings, info and debug still go to dmesg, boot.log
	# and the bug report. This has to be baked in: messages before
	# userspace cannot be turned back on from a file on the card.
	echo "console=tty0 root=$root rootfstype=squashfs ro rootwait $PARTS" \
		"panic=0 clk_ignore_unused nzclk=900 consoleblank=0 loglevel=3 vt.global_cursor_default=0" \
		"sysctl.vm.compaction_proactiveness=0"
}

# first existing file of a list (no pipelines: pipefail + a missing file
# would stop the script silently)
first() {
	local f
	for f in "$@"; do
		[ -e "$f" ] && { echo "$f"; return 0; }
	done
	return 0
}
gcc=$(first "$HOST_DIR"/bin/mipsel-*-linux-gnu-gcc)
[ -n "$gcc" ] || { echo "no mipsel cross gcc in $HOST_DIR/bin"; exit 1; }
CROSS=${gcc%gcc}
MKFS=$(first "$HOST_DIR"/sbin/mkfs.fat "$HOST_DIR"/bin/mkfs.fat "$HOST_DIR"/sbin/mkfs.vfat \
	"$HOST_DIR"/bin/mkfs.vfat)
[ -n "$MKFS" ] || { echo "mkfs.fat not found in $HOST_DIR (host-dosfstools)"; exit 1; }
MCOPY=$HOST_DIR/bin/mcopy
export MTOOLS_SKIP_CHECK=1

key_args=()
if [ -n "${X7_V27_KEY:-}" ]; then
	key_args=(--v27-key "$X7_V27_KEY")
fi
SYSMAP=$(first "$BUILD_DIR"/linux-custom/System.map)
for slot in A B; do
	echo ">>> X7 Game: boot files for system slot $slot"
	# Start empty: mkx7boot.py writes the V2.7 files only when it has the key,
	# and old ones would become a v27protected image with an old kernel.
	rm -rf "$OUT/boot-files-$slot"
	python3 "$BOARD/mkx7boot.py" --vmlinux "$OUT/vmlinux" ${SYSMAP:+--system-map "$SYSMAP"} \
		--dts "$BOARD/x7game-r36sx.dts" \
		--bootargs "$(bootargs $slot)" --cross "$CROSS" --dtc "$HOST_DIR/bin/dtc" \
		--out "$OUT/boot-files-$slot" "${key_args[@]}"
done
rm -rf "$OUT/boot-files"
cp -r "$OUT/boot-files-A" "$OUT/boot-files"	# what the card image uses

root_bytes=$(stat -c %s "$OUT/rootfs.squashfs")
echo ">>> X7 Game: root file system $root_bytes bytes (room for $((SLOT_A_MIB * 1024 * 1024)) per slot)"
[ "$root_bytes" -le $((SLOT_A_MIB * 1024 * 1024)) ] || { echo "rootfs.squashfs is too big for a $SLOT_A_MIB MiB slot"; exit 1; }

python3 "$BOARD/mklogo.py" "$OUT/boot-files/xgame-logo.bmp"
sed "s/@VERSION@/$VERSION/" "$BOARD/sdcard/VERSION.txt" > "$OUT/boot-files/VERSION.txt"

# The same files for every firmware version; these sums are of the files
# tested on consoles, so other bytes have to be tested there first.
"$HOST_DIR/bin/dtc" -I dts -O dtb -q -o "$OUT/boot-files/Bubbles.scr" \
	"$BOARD/board-files/Bubbles.dts"
"$HOST_DIR/bin/dtc" -I dts -O dtb -q -o "$OUT/boot-files/dtb.bin" \
	"$BOARD/board-files/dtb.dts"
(cd "$OUT/boot-files" && sha256sum -c "$BOARD/board-files/SHA256SUMS")

# make_card NAME KERNEL AVP
make_card() {
	local name=$1 kernel=$2 avp=$3
	local fs=$OUT/fat-$name img=$OUT/$name.img fat=$OUT/$name.vfat
	echo ">>> X7 Game: $name.img"
	rm -rf "$fs" "$fat"
	mkdir -p "$fs/cubegm" "$fs/x7game/logs"
	# The bootloader looks for these names (both sets exist on stock cards):
	# kernel, AVP firmware (here a stand-in), board file, power-on picture.
	cp "$kernel" "$fs/cubegm/advapi32.dll"
	cp "$kernel" "$fs/cubegm/vmlinux.uImage"
	cp "$avp" "$fs/cubegm/ApplicationFrame.dll"
	cp "$avp" "$fs/cubegm/avp.uImage"
	cp "$OUT/boot-files/Bubbles.scr" "$fs/cubegm/Bubbles.scr"
	cp "$OUT/boot-files/dtb.bin" "$fs/cubegm/dtb.bin"
	cp "$OUT/boot-files/xgame-logo.bmp" "$fs/cubegm/xgame-logo.bmp"
	cp "$BOARD/sdcard/x7game.cfg" "$fs/x7game/x7game.cfg"
	cp "$BOARD/sdcard/README.txt" "$fs/x7game/README.txt"
	cp "$OUT/boot-files/VERSION.txt" "$fs/x7game/VERSION.txt"
	touch "$fs/x7game/logs/.keep"
	# without it, going back to 0.5.0-rc2 or older would switch the USB
	# shell on (their update step)
	echo off > "$fs/x7game/usb-shell-default"
	# nothing to undo on a new card (S00x7boot's usb_shell_once)
	echo checked > "$fs/x7game/usb-shell-checked"
	# FAT32 like a PC formats it: hidden sectors = partition start (LBA 2048)
	"$MKFS" -F 32 -s 1 -S 512 -h 2048 -n X7GAME -i 58374741 -C "$fat" $((FAT_MIB * 1024)) > /dev/null
	"$MCOPY" -i "$fat" -s -p -m "$fs/cubegm" "$fs/x7game" ::/
	python3 "$BOARD/mkdisk.py" --fat "$fat" --root "$OUT/rootfs.squashfs" \
		--fat-mib "$FAT_MIB" --root-mib "$SLOT_A_MIB" --out "$img"
	rm -f "$fat"
}

# make_update NAME VARIANT KERNEL_A KERNEL_B AVP
make_update() {
	echo ">>> X7 Game: $1.x7update"
	python3 "$BOARD/mkupdate.py" --out "$OUT/$1.x7update" --version "$VERSION" \
		--commit "$COMMIT" --variant "$2" --layout "$LAYOUT" \
		--kernel-a "$3" --kernel-b "$4" --avp "$5" --board-files "$OUT/boot-files" \
		--logo "$OUT/boot-files/xgame-logo.bmp" --readme "$BOARD/sdcard/README.txt" \
		--version-txt "$OUT/boot-files/VERSION.txt" --root "$OUT/rootfs.squashfs"
}

make_card "x7game-r36sx-$VERSION" "$OUT/boot-files-A/kernel.uImage" "$OUT/boot-files-A/avp.uImage"
make_update "x7game-r36sx-$VERSION" plain "$OUT/boot-files-A/kernel.uImage" \
	"$OUT/boot-files-B/kernel.uImage" "$OUT/boot-files-A/avp.uImage"
if [ -f "$OUT/boot-files-A/kernel-v27.dll" ]; then
	make_card "x7game-r36sx-v27protected-$VERSION" "$OUT/boot-files-A/kernel-v27.dll" \
		"$OUT/boot-files-A/avp-v27.dll"
	make_update "x7game-r36sx-v27protected-$VERSION" v27protected "$OUT/boot-files-A/kernel-v27.dll" \
		"$OUT/boot-files-B/kernel-v27.dll" "$OUT/boot-files-A/avp-v27.dll"
fi
echo ">>> X7 Game: images and updates in $OUT:"
ls -l "$OUT"/x7game-*.img "$OUT"/x7game-*.x7update
