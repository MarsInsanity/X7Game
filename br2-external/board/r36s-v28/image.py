#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The tester's Python zipapp. Only read three partitions from a stock file."""
import hashlib
import struct
import sys
import uuid
import zipfile
import zlib
from pathlib import Path

MIB = 1 << 20
SECTOR = 512
LAST = 128 * MIB // SECTOR - 1
PARTS = (
    # GPT name, start MiB, length MiB, SHA-256 of required factory partition
    ('dtb', 1, 1, '699f36a93f67b1e697365ab94a6a603dc250383348bd8076291c5c819823c69b'),
    ('avp', 2, 2, '2cdd5667e774648c5538ec85b71a10d5ab2f969aa8444c61eac5584972f043c7'),
    ('linux', 4, 3, None),
    ('rootfs', 7, 18, None),
    ('eromfs', 25, 1, '32a4bbdbe30d52646aadc8c84b9c151771dce950c4a614a8bd7801248481cd29'),
    ('user_data_ready', 26, 100, None),
)


def write_gpt(f):
    # V28 points to LBA 2016, not 2. Reserve the whole first MiB for both.
    basic = uuid.UUID('ebd0a0a2-b9e5-4433-87c0-68b6b72699c7').bytes_le
    guid = uuid.uuid4().bytes_le
    table = bytearray(128 * 128)
    for i, (name, start, size, _) in enumerate(PARTS):
        struct.pack_into('<16s16sQQQ72s', table, i * 128, basic, uuid.uuid4().bytes_le,
                         start * 2048, (start + size) * 2048 - 1,
                         0xd000000000000000 if i < 5 else 0, name.encode('utf-16le'))
    mbr = bytearray(SECTOR)
    struct.pack_into('<8BII', mbr, 446, 0, 0, 2, 0, 0xee, 255, 255, 255, 1, LAST)
    mbr[510:] = b'\x55\xaa'
    f.seek(0)
    f.write(mbr)
    for lba in (2, 2016, LAST - 32):
        f.seek(lba * SECTOR)
        f.write(table)
    for here, peer, entries in ((1, LAST, 2016), (LAST, 1, LAST - 32)):
        header = bytearray(SECTOR)
        struct.pack_into('<8s4I4Q16sQ3I', header, 0, b'EFI PART', 0x10000, 92, 0, 0,
                         here, peer, 2048, LAST - 33, guid, entries, 128, 128, zlib.crc32(table))
        struct.pack_into('<I', header, 16, zlib.crc32(header[:92]))
        f.seek(here * SECTOR)
        f.write(header)


def build(stock, kit):
    if not stock.is_file():
        raise ValueError('use a V28 stock image file, not a drive')
    files = {}
    with stock.open('rb') as src, zipfile.ZipFile(kit) as z:
        for name, start, size, expected in PARTS:
            if expected:
                src.seek(start * MIB)
                data = src.read(size * MIB)
                if hashlib.sha256(data).hexdigest() != expected:
                    raise ValueError(f'not the supported V28 {name} partition')
            else:
                if not 0 < z.getinfo(name).file_size <= size * MIB:
                    raise ValueError(f'bad {name} size')
                data = z.read(name)
            files[name] = data
    dest = kit.with_name('x7game-r36s-v28-diag2b-private.img')
    with dest.open('xb') as f:
        for name, start, _, _ in PARTS:
            f.seek(start * MIB)
            f.write(files[name])
        write_gpt(f)
    return dest


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('usage: python make-v28-diag2b.pyz STOCK.img')
    try:
        dest = build(Path(sys.argv[1]), Path(sys.argv[0]).resolve())
    except (OSError, ValueError, KeyError, zipfile.BadZipFile) as e:
        sys.exit(f'Image not ready. Do not use a partial file. {e}')
    print(f'Private: {dest} contains factory firmware. Do not redistribute.')
