#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The executable lives in the initramfs. Only assets come from the card.
set -euo pipefail
board=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$board/../../.." && pwd)
out=$(cd "$1" && pwd)
data=$out/root/usr/share/x7game
mkdir "$out/frontend"
cp "$repo"/br2-external/package/x7-frontend/src/{*.c,*.h,Makefile,OFL-*.txt} \
	"$board"/{monitor.c,v28-tone.h} "$out/frontend/"
cp "$board/gamepad.c" "$out/frontend/v28-gamepad.c"
patch --batch --fuzz=0 -s -p1 -d "$out/frontend" <"$board/frontend.patch"
# Don't rely on the FPU or change the factory clock during board bring-up.
make -s -C "$out/frontend" -j"${JOBS:-4}" \
	CC="zig cc -target mipsel-linux-musleabi -mcpu=mips32r2+soft_float -msoft-float" \
	FRONTEND_CFLAGS="-Os -ffunction-sections -fdata-sections" \
	LDFLAGS="-static -s -Wl,-z,noexecstack,--gc-sections" \
	X7_COMMON_DIR="$repo/br2-external/common" \
	I18N_GEN="$repo/tools/i18n/gen.py" I18N_DIR="$repo/assets/i18n" x7-frontend
LC_ALL=C mipsel-linux-gnu-readelf -A "$out/frontend/x7-frontend" | grep 'FP ABI: Soft float'

mkdir -p "$data"/{apps,frontend/fonts,licenses} "$out/root/etc"
python3 -B "$repo/tools/frontend/mkmodels.py" "$repo/assets/models" "$data/frontend/models"
cp "$repo"/assets/i18n/fonts/*.x7f "$data/frontend/fonts/"
cp "$out"/frontend/OFL-*.txt "$data/licenses/"
cp "$repo/assets/bios/bios.tsv" "$data/frontend/"
printf 'X7_BOARD=r36s-v28\nX7_VERSION=diagnostic-3\n' >"$out/root/etc/x7game-release"
printf 'Name=Audio & Battery\nIcon=speaker\nExec=--app monitor\nOrder=1\n' >"$data/apps/monitor.app"
printf 'Name=Gamepad Tester\nIcon=retroarch\nExec=--app gamepad\n' >"$data/apps/gamepad.app"
cat >"$data/systems.txt" <<EOF
snes demo Super Nintendo / Super Famicom
megadrive demo Sega Mega Drive / Genesis
gba demo Game Boy Advance
EOF
