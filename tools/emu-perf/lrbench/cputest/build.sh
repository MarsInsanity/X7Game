#!/bin/bash
# Build cputest.exe (a PS-X EXE) with the X7 toolchain's GCC as a MIPS I
# (R3000) compiler.  wsl -d Ubuntu-24.04 -e bash .../cputest/build.sh
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
BR_OUT=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}
X=$BR_OUT/host/bin/mipsel-buildroot-linux-gnu-
O=$HOME/x7cputest
mkdir -p "$O"
CF="-march=r3000 -mabi=32 -msoft-float -mno-abicalls -fno-pic -G0 -O2
 -ffreestanding -fno-builtin -nostdlib -mno-check-zero-division -Wall"
${X}gcc $CF -c "$HERE/start.S" -o "$O/start.o"
${X}gcc $CF -c "$HERE/cputest.c" -o "$O/cputest.o"
${X}ld -T "$HERE/ps1.ld" -nostdlib -o "$O/cputest.elf" "$O/start.o" "$O/cputest.o"
${X}objcopy -O binary "$O/cputest.elf" "$O/cputest.bin"
E=$(${X}nm "$O/cputest.elf" | awk '$3=="_start"{print $1}')
python3 "$HERE/mkexe.py" "$O/cputest.bin" "$E" "$O/cputest.exe"
${X}objdump -d "$O/cputest.elf" > "$O/cputest.dis"
ls -la "$O/cputest.exe"
