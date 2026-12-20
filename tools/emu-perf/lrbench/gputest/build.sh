#!/bin/bash
# Build gputest.exe (a PS-X EXE) with the X7 toolchain's GCC as a MIPS I
# (R3000) compiler; start code, linker script and EXE packer come from
# ../cputest.  wsl -d Ubuntu-24.04 -e bash .../gputest/build.sh
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
C=$HERE/../cputest
BR_OUT=${BR_OUT:?set BR_OUT to the output folder of an X7 Game Buildroot build}
X=$BR_OUT/host/bin/mipsel-buildroot-linux-gnu-
O=$HOME/x7gputest
mkdir -p "$O"
CF="-march=r3000 -mabi=32 -msoft-float -mno-abicalls -fno-pic -G0 -O2
 -ffreestanding -fno-builtin -nostdlib -mno-check-zero-division -Wall
 -fno-stack-protector"
${X}gcc $CF -c "$C/start.S" -o "$O/start.o"
# gputest.exe, and gputest-hires.exe (640x480i, -DHIRES)
for v in gputest:"" gputest-hires:-DHIRES; do
	n=${v%%:*}; d=${v#*:}
	${X}gcc $CF $d -c "$HERE/gputest.c" -o "$O/$n.o"
	${X}ld -T "$C/ps1.ld" -nostdlib -o "$O/$n.elf" "$O/start.o" "$O/$n.o"
	${X}objcopy -O binary "$O/$n.elf" "$O/$n.bin"
	E=$(${X}nm "$O/$n.elf" | awk '$3=="_start"{print $1}')
	python3 "$C/mkexe.py" "$O/$n.bin" "$E" "$O/$n.exe"
	${X}objdump -d "$O/$n.elf" > "$O/$n.dis"
	ls -la "$O/$n.exe"
done
