#!/usr/bin/env python3
"""flat binary loaded at 0x80010000 -> PS-X EXE (2 KB header, text padded
to 2 KB). usage: mkexe.py IN.bin ENTRY_HEX OUT.exe"""
import struct, sys
data = open(sys.argv[1], "rb").read()
entry = int(sys.argv[2], 16)
data += b"\0" * (-len(data) % 2048)
h = bytearray(2048)
h[0:8] = b"PS-X EXE"
struct.pack_into("<IIIIIIIIII", h, 0x10,
                 entry, 0, 0x80010000, len(data), 0, 0, 0, 0, 0x801dfff0, 0)
marker = b"Sony Computer Entertainment Inc. for North America area"
h[0x4c:0x4c + len(marker)] = marker
open(sys.argv[3], "wb").write(bytes(h) + data)
