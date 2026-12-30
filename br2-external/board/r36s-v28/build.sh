#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the X7 payloads and offline image maker. No devices or stock files.
set -euo pipefail
umask 022
board=$(cd "$(dirname "$0")" && pwd)
tarball=$(realpath "${1:?linux-hichip 8703c9b72f858454dc2600f5c231ad0adce6f11a tar.gz}")
echo "53922c469afdb0c7f5ba2dae3d1ce82f6606a62ee1128067be07a9522271a57d  $tarball" | sha256sum -c -
mkdir "${2:?new output directory}"
out=$(cd "$2" && pwd)
k=$out/kernel
mkdir "$out/linux" "$k" "$out/root"
bash "$board/frontend.sh" "$out"
cd "$out/linux"
tar -xf "$tarball" --strip-components=1
for p in "$board"/../r36sx/patches/linux/{0001,0003,0009,0011,0026}-*.patch "$board/diagnostic.patch"; do
	patch --batch --fuzz=0 -s -p1 <"$p"
done
cp "$board/v28-keypad.h" drivers/input/keyboard/
cp "$board/v28-adc.c" drivers/misc/
cp "$board/v28-audio.h" sound/soc/hichip/
cpp -P -nostdinc -undef -D__DTS__ -x assembler-with-cpp -I include \
	-I arch/mips/boot/dts/hichip "$board/diagnostic.dts" >"$out/diagnostic.dts"
dtc -I dts -O dtb -o "$out/diagnostic.dtb" "$out/diagnostic.dts"

export ARCH=mips CROSS_COMPILE=mipsel-linux-gnu-
export KBUILD_BUILD_USER=x7game KBUILD_BUILD_HOST=x7game
"${CROSS_COMPILE}gcc" -Os -Wall -Werror -static -nostdlib -s -fno-stack-protector \
	-mips32r2 -msoft-float -isystem tools/include/nolibc -include nolibc.h \
	"$board/init.c" -o "$out/init"
echo ok >"$out/boot.state"
touch "$out/empty"
cat >"$out/initramfs.list" <<EOF
dir /dev 755 0 0
nod /dev/console 600 0 0 c 5 1
dir /check 755 0 0
dir /proc 555 0 0
dir /tmp 700 1000 1000
dir /run 755 1000 1000
file /run/x7-boot.state $out/boot.state 444 0 0
dir /boot 755 0 0
dir /boot/x7game 700 1000 1000
dir /share 755 1000 1000
dir /share/system 755 1000 1000
dir /share/roms 755 0 0
slink /usr /check/usr 777 0 0
slink /etc /check/etc 777 0 0
file /x7-frontend $out/frontend/x7-frontend 755 0 0
file /init $out/init 755 0 0
EOF
for item in snes/smc megadrive/gen gba/gba; do
	echo "dir /share/roms/${item%/*} 755 0 0"
	echo "file /share/roms/${item%/*}/Display-test.${item#*/} $out/empty 444 0 0"
done >>"$out/initramfs.list"
make -s O="$k" sf3000_defconfig
scripts/config -k --file "$k/.config" --set-str LOCALVERSION -x7game-v28-diag3 \
	--set-str DEFAULT_HOSTNAME x7game -e CC_OPTIMIZE_FOR_SIZE \
	-d HC16XX_TIMER -d HZ_24 -e HZ_250 -d CPU_FREQ -d SERIAL_8250_CONSOLE \
	-d MIPS_CMDLINE_DTB_EXTEND -e MIPS_CMDLINE_FROM_DTB \
	-d USB_SUPPORT -d MTD -d POWER_RESET -d PWM -d DRM -d LOGO \
	-e SOUND -e SND -e SND_SOC -e SND_SOC_HC16XX_I2S -e SND_SOC_SIMPLE_DAC \
	-e SND_SIMPLE_CARD -d SND_SOC_SIMPLE_AMPLIFIER -d SND_HRTIMER \
	-d SND_AUDIO_GRAPH_CARD -d SND_AUDIO_GRAPH_CARD2 -d SND_SEQUENCER \
	-d PHY_HICHIP_USB -d PHY_HICHIP_INNO_DSIDPHY \
	-d NET -d EXT4_FS -d VFAT_FS -d EXFAT_FS -d BLK_DEV_LOOP -d DEBUG_FS \
	-d KALLSYMS -d KEYBOARD_GPIO -e KEYBOARD_GPIO_POLLED -e KEYBOARD_GPIO_SERIALIZER \
	-d INPUT_MISC -d GPIO_CDEV -e INPUT_EVDEV -e PROC_FS \
	-e FB -e FB_HC16XX_GMA_FIRMWARE -e FRAMEBUFFER_CONSOLE -e FONT_TER16x32 \
	-e BLK_DEV_INITRD --set-str INITRAMFS_SOURCE "$out/initramfs.list" \
	-e INITRAMFS_COMPRESSION_NONE -e EFI_PARTITION -e SQUASHFS_ZLIB \
	-d SQUASHFS_LZO -d SQUASHFS_ZSTD
make -s O="$k" olddefconfig
for opt in CEVT_R4K CSRC_R4K HZ_250 MIPS_RAW_APPENDED_DTB MIPS_CMDLINE_FROM_DTB \
	FB_HC16XX_GMA_FIRMWARE FRAMEBUFFER_CONSOLE FONT_TER16x32 VT_CONSOLE \
	PINCTRL_HC16XX GPIO_HC16XX KEYBOARD_GPIO_POLLED KEYBOARD_GPIO_SERIALIZER \
	INPUT_EVDEV PROC_FS MULTIUSER SND_SOC_HC16XX_I2S SND_SOC_SIMPLE_DAC SND_SIMPLE_CARD \
	BLK_DEV_INITRD DEVTMPFS MMC_BLOCK MMC_DW_PLTFM EFI_PARTITION SQUASHFS_ZLIB; do
	grep -qx "CONFIG_$opt=y" "$k/.config" || { echo "missing $opt"; exit 1; }
done
if grep -E '^CONFIG_(USB_SUPPORT|PHY_HICHIP_.*|MTD|POWER_RESET|CPU_FREQ|SERIAL_8250_CONSOLE|SND_SOC_SIMPLE_AMPLIFIER|PWM|DRM|NZEUS_.*|GPIO_CDEV|DEVMEM)=' "$k/.config"; then
	exit 1
fi
make -s O="$k" -j"${JOBS:-4}" vmlinux
echo "X7 Game R36S_V28 diagnostic 3" >"$out/root/v28.txt"
mksquashfs "$out/root" "$out/rootfs.squashfs" -noappend -all-root -comp gzip -quiet -no-progress
python3 -B "$board/pack.py" "$out"
