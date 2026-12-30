#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Plain V28 Linux uImage. Keep the factory load base, not its arguments."""
import gzip
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

from image import PARTS

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'r36sx'))
from mkx7boot import assemble, check_uimage, kernel_symbols, uimage

LOAD = 0x80000000
ENTRY = LOAD + 0x400
CROSS = 'mipsel-linux-gnu-'


def pack(out):
    if not __debug__:
        raise ValueError('run Python without -O for the uImage checks')
    elf = out / 'kernel/vmlinux'
    symbols = kernel_symbols(elf, CROSS, out / 'kernel/System.map')
    start = symbols['_text']
    entry = symbols['kernel_entry']
    dtb = (out / 'diagnostic.dtb').read_bytes()
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        subprocess.run([CROSS + 'objcopy', '-O', 'binary', elf, tmp / 'raw'], check=True)
        raw = (tmp / 'raw').read_bytes()
        # No UART setup or pin changes. Ignore any stock argv, envp and DTB.
        shim = assemble(CROSS, f"""
            .set noreorder
            .text
            .globl _start
        _start:
            move  $a0, $zero
            move  $a1, $zero
            move  $a2, $zero
            move  $a3, $zero
            lui   $t9, {entry >> 16}
            ori   $t9, $t9, {entry & 0xffff}
            jr    $t9
            nop
        """, ENTRY, tmp, 'entry')
    if not (ENTRY + len(shim) <= start == 0x80100000 <= entry < start + len(raw)
            and start + len(raw) == symbols['__appended_dtb']
            and start + len(raw) + len(dtb) <= symbols['__bss_start']
            and symbols['_end'] < LOAD + 0x03000000):
        raise ValueError('kernel, shim or appended tree outside the V28 memory map')
    payload = (bytes(ENTRY - LOAD) + shim).ljust(start - LOAD, b'\0') + raw + dtb
    image = uimage(gzip.compress(payload, mtime=0), LOAD, ENTRY, 5, 2, 1, 'vmlinux')
    rootfs = (out / 'rootfs.squashfs').read_bytes()
    if not rootfs.startswith(b'hsqs'):
        raise ValueError('expected a SquashFS diagnostic partition')
    if len(image) > 3 << 20 or len(rootfs) > 18 << 20:
        raise ValueError('V28 partition overflow')
    assert check_uimage(image) == (LOAD, ENTRY)
    assert gzip.decompress(image[64:]) == payload
    with (out / 'vmlinux.uImage').open('xb') as f:
        f.write(image)
    print(f'V28: {len(image)} / {3 << 20} bytes, {ENTRY:#x} -> {entry:#x}')


def kit(out):
    # No factory files in this archive. Testers don't need Linux or mkfs.
    name, start, size, _ = PARTS[-1]
    with tempfile.TemporaryDirectory() as tmp:
        fat = Path(tmp) / 'empty.fat'
        subprocess.run(['mkfs.fat', '-C', '--invariant', '-F', '32', '-n', 'USER_DATA',
                        '-h', str(start * 2048), fat, str(size * 1024)], check=True)
        with zipfile.ZipFile(out / 'make-v28-diag2b.pyz', 'x', zipfile.ZIP_DEFLATED) as z:
            z.write(Path(__file__).with_name('image.py'), '__main__.py')
            z.write(out / 'vmlinux.uImage', 'linux')
            z.write(out / 'rootfs.squashfs', 'rootfs')
            z.write(fat, name)


if __name__ == '__main__':
    out = Path(sys.argv[1])
    pack(out)
    kit(out)
