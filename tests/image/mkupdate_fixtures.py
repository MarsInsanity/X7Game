#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""mkupdate_fixtures.py - .x7update packages for the image-audit tests.

    python3 tests/image/mkupdate_fixtures.py DIR

Writes into DIR, from one set of member bytes:

  update-good.x7update      manifest, SHA256SUMS, everything right
  update-hash.x7update      rootfs.squashfs edited, SHA256SUMS stale
  update-rootbytes.x7update X7U_ROOT_BYTES is not the squashfs size
  update-nosums.x7update    a file with no line in SHA256SUMS
  update-ghost.x7update     SHA256SUMS names a file the package lacks
  update-kernels.x7update   kernel-a and kernel-b are identical
  update-format.x7update    X7U_FORMAT is 2
  update-unsafe.x7update    a member path with ..
  update-squash.x7update    carries a different squashfs than the
                            separate squashfs-other (the --squashfs test)
  update-nokernel.x7update  no boot/kernel-b.uImage (a required member)
  update-nosquash.x7update  no root/rootfs.squashfs (a required member)
  update-noavp.x7update     no boot/avp.uImage (a required member)
  update-dup.x7update       a SHA256SUMS path listed twice
  update-badpath.x7update   a SHA256SUMS path outside boot/ and root/
  update-norootbytes.x7update
                            the manifest has no X7U_ROOT_BYTES (a
                            required key)

  squashfs-other            a squashfs file that is not the embedded one

The packages are built the way br2-external/board/r36sx/mkupdate.py
builds them (plain tar, everything under x7update/).
"""
import hashlib
import io
import os
import sys
import tarfile

ROOT = b'hsqs' + b'\0' * 32            # the fake rootfs.squashfs


def members(rootfs=ROOT):
	files = {
		'boot/kernel-a.uImage': b'kernel A payload\n',
		'boot/kernel-b.uImage': b'kernel B payload (root=mmcblk0p3)\n',
		'boot/avp.uImage': b'avp\n',
		'boot/Bubbles.scr': b'bubbles\n',
		'boot/dtb.bin': b'dtb\n',
		'boot/xgame-logo.bmp': b'logo\n',
		'boot/README.txt': b'readme\n',
		'boot/VERSION.txt': b'version\n',
		'root/rootfs.squashfs': rootfs,
	}
	manifest = (f'X7U_FORMAT=1\nX7U_BOARD=r36sx\nX7U_VARIANT=plain\n'
	            f'X7U_LAYOUT=2\nX7U_VERSION=dev-test\nX7U_COMMIT=cafe123\n'
	            f'X7U_ROOT_BYTES={len(files["root/rootfs.squashfs"])}\n').encode()
	sums = ''.join(f'{hashlib.sha256(b).hexdigest()}  {p}\n'
	               for p, b in files.items()).encode()
	return manifest, sums, files


def build(path, manifest=None, sums=None, files=None, drop=(), extra=()):
	_m, _s, base = members()
	manifest = manifest if manifest is not None else _m
	sums = sums if sums is not None else _s
	if files is not None:
		base.update(files)
	for p in drop:
		base.pop(p, None)
	with tarfile.open(path, 'w', format=tarfile.USTAR_FORMAT) as tar:
		def add(name, blob, mode=0o644):
			info = tarfile.TarInfo('x7update/' + name)
			info.size, info.mode, info.mtime, info.uname, info.gname = \
				len(blob), mode, 0, 'root', 'root'
			tar.addfile(info, io.BytesIO(blob))
		add('manifest', manifest)
		add('SHA256SUMS', sums)
		for p, b in base.items():
			add(p, b)
		for name, blob in extra:
			add(name, blob)


def main(outdir):
	os.makedirs(outdir, exist_ok=True)

	def w(name, **kw):
		build(os.path.join(outdir, name), **kw)
	w('update-good.x7update')

	_manifest, _sums, files = members()
	rootfs = files['root/rootfs.squashfs']
	# the squashfs edited after the sums were written (same size, one
	# byte: only the stale hash is wrong)
	w('update-hash.x7update',
	  files={'root/rootfs.squashfs': rootfs[:-1] + b'\x01'})
	# the manifest's root size wrong
	w('update-rootbytes.x7update',
	  manifest=members()[0].replace(b'X7U_ROOT_BYTES=36', b'X7U_ROOT_BYTES=99'))
	# VERSION.txt with no line in SHA256SUMS
	sums = members()[1].splitlines()
	sums = b'\n'.join(l for l in sums if b'VERSION.txt' not in l) + b'\n'
	w('update-nosums.x7update', sums=sums)
	# SHA256SUMS names a file the package does not carry
	w('update-ghost.x7update',
	  sums=members()[1] + b'0' * 64 + b'  boot/ghost.bin\n')
	# the two slot kernels identical (mkupdate.py asserts they differ)
	w('update-kernels.x7update',
	  files={'boot/kernel-b.uImage': files['boot/kernel-a.uImage']})
	# a format no x7-update accepts
	w('update-format.x7update',
	  manifest=members()[0].replace(b'X7U_FORMAT=1', b'X7U_FORMAT=2'))
	# a member escaping the package
	w('update-unsafe.x7update',
	  extra=(('../evil', b'x'),))
	# a second squashfs, not the one the package carries
	other = os.path.join(outdir, 'squashfs-other')
	with open(other, 'wb') as fh:
		fh.write(b'hsqs' + b'\xff' * 32)
	embedded = os.path.join(outdir, 'squashfs-embedded')
	with open(embedded, 'wb') as fh:
		fh.write(ROOT)
	w('update-squash.x7update')  # carries the embedded squashfs, so
	# --squashfs embedded passes and --squashfs other fails

	def without(name):
		# the SHA256SUMS of the package minus the line of one member
		return b''.join(l for l in members()[1].splitlines(keepends=True)
		                if name not in l)
	# a required member gone: the audit must say so, not skip its check
	w('update-nokernel.x7update', sums=without(b'kernel-b.uImage'),
	  drop=('boot/kernel-b.uImage',))
	w('update-nosquash.x7update', sums=without(b'root/rootfs.squashfs'),
	  drop=('root/rootfs.squashfs',))
	# a member the console's PKG_FILES requires but the audit's old subset
	# did not name
	w('update-noavp.x7update', sums=without(b'boot/avp.uImage'),
	  drop=('boot/avp.uImage',))
	# one path listed twice (x7-update requires each member once): the
	# dict the audit fills would collapse them
	w('update-dup.x7update',
	  sums=members()[1] + members()[1].splitlines(keepends=True)[0])
	# a path outside boot/ and root/: x7-update would not install it
	w('update-badpath.x7update', files={'etc/evil': b'x'},
	  sums=members()[1] + hashlib.sha256(b'x').hexdigest().encode()
	  + b'  etc/evil\n')
	# a manifest without X7U_ROOT_BYTES: likewise a required key
	w('update-norootbytes.x7update',
	  manifest=b''.join(l for l in members()[0].splitlines(keepends=True)
	                    if not l.startswith(b'X7U_ROOT_BYTES=')))
	print(f'update fixtures in {outdir}')


if __name__ == '__main__':
	main(sys.argv[1] if len(sys.argv) > 1 else 'x7imgupdates')
