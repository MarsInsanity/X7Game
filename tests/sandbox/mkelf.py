"""mkelf - an ELF header (and some bytes after it) for the port tests:
nothing runs it, x7-portcfg and x7-sandbox only read the header.

    python3 mkelf.py PATH [KIND]

KIND: exec (a MIPS32r2 o32 little-endian program, the default), lib (the
same as a shared object: a libretro core), mips1 (an old-ISA program),
be (big-endian), elf64 (MIPS64), n32, r6 (MIPS32r6), x86 (an x86-64
program), short (a header cut off)
"""
import struct
import sys

path = sys.argv[1]
kind = sys.argv[2] if len(sys.argv) > 2 else 'exec'

O32_R2 = 0x70001000      # EF_MIPS_ARCH_32R2 | EF_MIPS_ABI_O32
cls, data, etype, machine, flags = 1, 1, 2, 8, O32_R2
if kind == 'lib':
    etype = 3
elif kind == 'mips1':
    flags = 0x00001000
elif kind == 'be':
    data = 2
elif kind == 'elf64':
    cls, flags = 2, 0x80000000
elif kind == 'n32':
    flags = 0x70000020
elif kind == 'r6':
    flags = 0x90001000
elif kind == 'x86':
    cls, machine, flags = 2, 62, 0

endian = '<' if data == 1 else '>'
ident = b'\x7fELF' + bytes([cls, data, 1, 0]) + bytes(8)
if cls == 1:
    rest = struct.pack(endian + 'HHIIIIIHHHHHH', etype, machine, 1, 0, 52, 0,
                       flags, 52, 32, 0, 40, 0, 0)
else:
    rest = struct.pack(endian + 'HHIQQQIHHHHHH', etype, machine, 1, 0, 64, 0,
                       flags, 64, 56, 0, 64, 0, 0)
blob = ident + rest + bytes(64)
if kind == 'short':
    blob = blob[:30]
open(path, 'wb').write(blob)
