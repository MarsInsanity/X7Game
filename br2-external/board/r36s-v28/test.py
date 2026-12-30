#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the V28 loader layout without a card, firmware or kernel build."""
import struct
import tempfile
import unittest
import zipfile
import zlib
from pathlib import Path

from image import build, write_gpt


class Diagnostic(unittest.TestCase):
    def test_gpt(self):
        with tempfile.TemporaryFile() as f:
            write_gpt(f)
            self.assertEqual(f.seek(0, 2), 128 << 20)
            f.seek(510)
            self.assertEqual(f.read(2), b'\x55\xaa')
            f.seek(2 * 512)
            table = f.read(16384)
            for lba, peer, entries in ((1, 262143, 2016), (262143, 1, 262111)):
                f.seek(lba * 512)
                h = f.read(92)
                self.assertEqual(h[:8], b'EFI PART')
                self.assertEqual(struct.unpack_from('<I', h, 16)[0],
                                 zlib.crc32(h[:16] + bytes(4) + h[20:]))
                self.assertEqual(struct.unpack_from('<4Q', h, 24), (lba, peer, 2048, 262110))
                self.assertEqual(struct.unpack_from('<Q3I', h, 72),
                                 (entries, 128, 128, zlib.crc32(table)))
                f.seek(entries * 512)
                self.assertEqual(f.read(len(table)), table)

            names = ('dtb', 'avp', 'linux', 'rootfs', 'eromfs', 'user_data_ready')
            starts = (1, 2, 4, 7, 25, 26, 126)
            for i, name in enumerate(names):
                first, last, flags, label = struct.unpack_from('<QQQ72s', table, i * 128 + 32)
                self.assertEqual((first, last + 1), (starts[i] * 2048, starts[i + 1] * 2048))
                self.assertEqual(flags, 0xd000000000000000 if i < 5 else 0)
                self.assertEqual(label.decode('utf-16le').rstrip('\0'), name)
            self.assertFalse(any(table[6 * 128:]))

    def test_wrong_stock_leaves_no_image(self):
        with tempfile.TemporaryDirectory() as tmp:
            kit = Path(tmp) / 'make-v28-diag2b.pyz'
            with zipfile.ZipFile(kit, 'x'):
                pass
            bad = Path(tmp) / 'wrong'
            bad.write_bytes(b'not the V28 dump')
            with self.assertRaisesRegex(ValueError, 'dtb'):
                build(bad, kit)
            self.assertEqual(list(Path(tmp).glob('*.img')), [])


if __name__ == '__main__':
    unittest.main()
