#!/bin/bash
# wsl -d Ubuntu-24.04 -e bash .../line15test/build.sh: builds line15test (DSP)
# and line15test-c (plain C) as static MIPS programs, runs both under qemu.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
BR_OUT=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}
X=$BR_OUT/host/bin/mipsel-buildroot-linux-gnu-
SRC=${SRC:?set SRC to PCSX4ALL src/port/r36sx (with patch 0033, x7_line15.h)}
O=$HOME/x7line15test; mkdir -p $O
CF="-O3 -march=mips32r2 -mtune=74kc -static -Wall -Wextra -I$SRC"
${X}gcc $CF -mdspr2 "$HERE/line15test.c" -o $O/line15test
${X}gcc $CF -mno-dspr2 -mno-dsp "$HERE/line15test.c" -o $O/line15test-c
for t in line15test line15test-c; do echo "== qemu $t"; QEMU_CPU=74Kf qemu-mipsel-static $O/$t; done
