#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""image-audit.py - audit the built X7 Game firmware, as a CI step.

    python3 tools/ci/image-audit.py ROOTFS [--update X7UPDATE]
                                     [--squashfs PATH] [--readelf PATH]

ROOTFS is the built root file system: Buildroot's output/target (what
rootfs.squashfs is made from) or an unsquashed root/rootfs.squashfs of an
.x7update. --update audits the update package itself (the tar is extracted
into a temporary directory and removed); --squashfs, when given, must be
the rootfs.squashfs the update was built from (output/images/rootfs.squashfs),
checked to be the very file the update carries. --readelf names the readelf
to parse the ELFs with: the toolchain's cross one (output/host/bin/
*-readelf) reads MIPS; plain readelf parses any architecture too, so the
default "readelf" works everywhere.

Everything here was a hand check of a built image (the review of it); it
stays in CI so the classes it caught cannot come back. The FN-menu save
crash (defect 0006) was one of those: invisible in the source tree, it was
only in the built retroarch, whose version script had made _IO_stdin_used
local, so stdio bound to glibc's old libio at run time.

Checks (each failure is one ERROR line; exit status 1 on any):

1.  Every ELF's DT_NEEDED libraries are in the rootfs, resolved by
    SONAME, with no SONAME shipped twice; the program interpreter
    (PT_INTERP) of every program is /lib/ld.so.1 and exists.
2.  Every non-weak undefined dynamic symbol is defined by a library of
    the file's own NEEDED closure, with the version it asks for - so no
    binary of the image can fail to load or dlopen(RTLD_NOW) on the box.
3.  Every program linked against libc defines _IO_stdin_used: without
    it the 0006 class is back (the old-stdio binding crashes on the
    first stdio call, only visible in the built binary).
4.  Every emulator of usr/share/x7game/systems.txt is installed:
    /usr/lib/libretro/<name>_libretro.so, or usr/bin/pcsx4all - and every
    core shipped is named there, so no core sits unused and no system
    points at a missing one. ports.txt names ports and their data keys
    (private/cwd/home/mkdir/env/args); a port's files live on the data
    partition, not in the image, so its lines are checked for their
    shape only.
5.  The scripts under etc/init.d, usr/bin, usr/sbin and usr/libexec are
    executable and their shebang interpreters exist (and an init script
    without a shebang is one). Files the boot sources with ". " instead
    of running them are on an exception list (SOURCED_ONLY) and may be
    0644.
6.  The .x7update carries every member mkupdate.py writes and its manifest
    every key x7-update reads, and the manifest and SHA256SUMS match its
    files (every file hashed, no file unhashed, X7U_ROOT_BYTES the squashfs
    size), the two slot kernels differ (mkupdate.py asserts they do: slot B
    starts with its own root=), and --squashfs, if given, is byte for byte
    the squashfs the update carries.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

# The program interpreter every executable of this firmware runs with
# (MIPS o32, glibc: /lib/ld.so.1).
INTERP = '/lib/ld.so.1'
# The libc SONAME a program links against here (check 3).
LIBC = 'libc.so.6'
# The symbol glibc's crt defines in every program linked against it;
# a version script that makes it local is the 0006 defect.
STDIN_USED = '_IO_stdin_used'
# What the emulator column of systems.txt can name instead of a core.
EMU_BIN = {'pcsx4all': 'usr/bin/pcsx4all'}
# Files under the script directories that are only sourced (". file")
# by the boot, never executed: they may be 0644 without a shebang.
SOURCED_ONLY = ('usr/libexec/x7-bootpage', 'usr/libexec/x7-initrun')
# The directories a script must be executable in (check 5).
SCRIPT_DIRS = ('etc/init.d', 'usr/bin', 'usr/sbin', 'usr/libexec')
# The keys of ports.txt (the header of the file documents them).
PORT_KEYS = ('cwd', 'home', 'mkdir', 'env', 'args', 'private')
# The members every .x7update must carry - exactly what mkupdate.py writes,
# and what x7-update's PKG_FILES requires (each of them once) - and the keys
# its manifest must set (x7-update reads them): checked up front, so a
# package missing one is an error and no check below quietly skips what it
# cannot find. A subset here let a package pass the audit that the console
# rejects.
UPDATE_MEMBERS = ('manifest', 'SHA256SUMS',
                  'boot/kernel-a.uImage', 'boot/kernel-b.uImage',
                  'boot/avp.uImage', 'boot/Bubbles.scr', 'boot/dtb.bin',
                  'boot/xgame-logo.bmp', 'boot/README.txt',
                  'boot/VERSION.txt', 'root/rootfs.squashfs')
UPDATE_KEYS = ('X7U_FORMAT', 'X7U_BOARD', 'X7U_VARIANT', 'X7U_LAYOUT',
               'X7U_VERSION', 'X7U_COMMIT', 'X7U_ROOT_BYTES')


def eprint(*a):
	print(*a, file=sys.stderr)


class Audit:
	def __init__(self, rootfs, readelf):
		self.root = rootfs
		self.readelf = readelf
		self.problems = []

	def error(self, msg):
		self.problems.append(msg)

	# ---- readelf parsing -------------------------------------------------
	def run(self, args, path):
		p = subprocess.run([self.readelf, *args, path], capture_output=True,
			text=True, errors='replace')
		if p.returncode != 0:
			return None
		return p.stdout

	def elf_files(self):
		"""Every regular non-link file whose first four bytes are ELF."""
		out = []
		for dp, _dn, fn in os.walk(self.root):
			for f in sorted(fn):
				p = os.path.join(dp, f)
				if os.path.islink(p) or not os.path.isfile(p):
					continue
				try:
					with open(p, 'rb') as fh:
						if fh.read(4) == b'\x7fELF':
							out.append(p)
				except OSError:
					pass
		return sorted(out)

	@staticmethod
	def _dyn_section(out):
		"""The tags of `readelf -dW`: NEEDED as a list, the rest by name."""
		needed, tags = [], {}
		for m in re.finditer(r'^\s*0x[0-9a-f]+\s+\((\w+)\)\s+(.*)$', out, re.M):
			tag, val = m.group(1), m.group(2)
			if tag == 'NEEDED':
				n = re.search(r'Shared library: \[(.*)\]', val)
				if n:
					needed.append(n.group(1))
			else:
				tags[tag] = val
		return needed, tags

	@staticmethod
	def _interp(out):
		m = re.search(r'Requesting program interpreter: (.*)\]', out)
		return m.group(1).strip() if m else None

	@staticmethod
	def _dyn_syms(out):
		"""(name, version) of the defined and of the undefined dynamic
		symbols, weak ones marked. readelf prints the version of a symbol
		as name@VER (undefined, .gnu.version_r) or name@@VER (defined,
		.gnu.version_d), and the version table index in (...) after it.
		UNIQUE is a global one of which ld.so keeps one copy in the
		process: libstdc++'s templates have their static members so."""
		defs, undefs = [], []
		for line in out.splitlines():
			parts = line.split()
			if len(parts) < 8 or not parts[0].endswith(':'):
				continue
			try:
				int(parts[0][:-1])
			except ValueError:
				continue
			bind, ndx = parts[4], parts[6]
			name = re.sub(r'\s*\(\d+\)$', '', ' '.join(parts[7:]))
			ver = None
			m = re.match(r'^(.*?)@@(\S+)$', name)
			if m:
				name, ver = m.groups()
			else:
				m = re.match(r'^(.*?)@(\S+)$', name)
				if m:
					name, ver = m.groups()
			if not name:
				continue
			if ndx == 'UND':
				undefs.append((name, ver, bind))
			elif bind in ('GLOBAL', 'WEAK', 'UNIQUE'):
				defs.append((name, ver, bind))
		return defs, undefs

	# ---- the ELFs --------------------------------------------------------
	def audit_elfs(self):
		self.elfs = self.elf_files()
		# SONAME -> path, over all the ELF files; the cores of
		# /usr/lib/libretro have no SONAME, their file names stand in.
		self.soname = {}
		self.elfinfo = {}
		for p in self.elfs:
			d = self.run(['-dW'], p)
			if d is None:
				self.error(f'{self.rel(p)}: not readable as an ELF by readelf '
				           f'({self.readelf}); is this the built rootfs?')
				continue
			needed, tags = self._dyn_section(d)
			soname = None
			m = re.search(r'Library soname: \[(.*)\]', tags.get('SONAME', ''))
			if m:
				soname = m.group(1)
			sn = soname or os.path.basename(p)
			if sn in self.soname and self.soname[sn] != p:
				self.error(f'{self.rel(p)}: SONAME {sn} is also claimed by '
				           f'{self.rel(self.soname[sn])}: two copies of one library '
				           'would load one of them only, whichever ld.so finds first')
			self.soname[sn] = p
			# interpreter and the dynamic symbols; -lW and --dyn-syms on
			# the same file (both fail only if readelf failed above)
			l = self.run(['-lW'], p)
			s = self.run(['--dyn-syms', '-W'], p)
			defs, undefs = self._dyn_syms(s) if s is not None else ([], [])
			self.elfinfo[p] = {
				'needed': needed,
				'soname': sn,
				'interp': self._interp(l) if l is not None else None,
				'defs': {(n, v) for n, v, b in defs if b == 'GLOBAL'},
				'prov': {(n, v) for n, v, b in defs},
				'undefs': [(n, v, b) for n, v, b in undefs],
			}
		# providers: who defines a symbol at all, and with which version
		# (a weak definition satisfies an undefined reference too)
		self.prov_any = {}
		self.prov_exact = {}
		for p, i in self.elfinfo.items():
			for n, v in i['prov']:
				self.prov_any.setdefault(n, set()).add(p)
				if v is not None:
					self.prov_exact.setdefault((n, v), set()).add(p)

		# per file: NEEDED closure, interpreter, symbols
		for p, i in self.elfinfo.items():
			rel = self.rel(p)
			# 1. the NEEDED libraries exist (by SONAME) and the closure
			closure, names = self.closure(p, i)
			for lib in i['needed']:
				if self.soname.get(lib) is None:
					self.error(f'{rel}: NEEDED {lib} is not in the rootfs')
			# 1. the interpreter
			if i['interp'] is not None:
				if i['interp'] != INTERP or not self.exists(i['interp']):
					self.error(f'{rel}: interpreter {i["interp"]} is not {INTERP} '
					           'or does not exist in the rootfs')
			# 2. every non-weak undefined symbol, versioned as asked,
			# provided by the file's own closure
			for n, v, b in i['undefs']:
				if b == 'WEAK':
					continue
				if v is not None:
					ok = any(x in closure for x in self.prov_exact.get((n, v), ()))
				else:
					ok = any(x in closure for x in self.prov_any.get(n, ()))
				if not ok:
					self.error(f'{rel}: undefined {n}'
					           + (f'@{v}' if v else '')
					           + ' is not provided by its NEEDED closure '
					   + ', '.join(sorted(names)))
			# 3. _IO_stdin_used in every program linked against libc
			if i['interp'] is not None and LIBC in names:
				if not any(n == STDIN_USED for n, _v in i['defs']):
					self.error(f'{rel}: program linked against {LIBC} does not '
					           f'define {STDIN_USED}: its stdio binds to glibc\'s '
					           'old libio (the 0006 defect; check the version '
					           'script of the link)')
		return len(self.elfs)

	def closure(self, p, i):
		"""The libraries of p and of their own NEEDED, as paths and
		SONAMEs; a library that cannot be resolved is left out (reported
		above) so its symbols are not wrongly marked unresolved."""
		closure, names, queue, seen = set(), set(), list(i['needed']), set()
		while queue:
			sn = queue.pop(0)
			if sn in seen:
				continue
			seen.add(sn)
			lp = self.soname.get(sn)
			if lp is None:
				continue
			names.add(sn)
			if lp in closure:
				continue
			closure.add(lp)
			queue.extend(self.elfinfo[lp]['needed'])
		return closure, names

	def exists(self, abspath):
		return os.path.exists(os.path.join(self.root, abspath.lstrip('/')))

	def rel(self, p):
		return os.path.relpath(p, self.root).replace(os.sep, '/')

	# ---- the core/system tables (check 4) --------------------------------
	def audit_cores(self):
		systems = os.path.join(self.root, 'usr/share/x7game/systems.txt')
		used = set()
		try:
			with open(systems, encoding='utf-8', errors='replace') as fh:
				for ln, line in enumerate(fh, 1):
					line = line.split('#')[0].strip()
					if not line:
						continue
					f = line.split(None, 2)
					if len(f) < 2:
						self.error(f'usr/share/x7game/systems.txt:{ln}: '
						           'not "folder emulators name": ' + line)
						continue
					for emu in f[1].split(','):
						used.add(emu)
						path = EMU_BIN.get(emu, f'usr/lib/libretro/{emu}_libretro.so')
						if not self.exists('/' + path):
							self.error(f'usr/share/x7game/systems.txt:{ln}: emulator '
							           f'{emu} is not installed (no {path})')
		except OSError:
			self.error('usr/share/x7game/systems.txt is not in the rootfs: '
			           'the game list would be empty')
		ldir = os.path.join(self.root, 'usr/lib/libretro')
		if os.path.isdir(ldir):
			for f in sorted(os.listdir(ldir)):
				if not f.endswith('.so') or not os.path.isfile(os.path.join(ldir, f)):
					continue
				core = f[:-len('_libretro.so')] if f.endswith('_libretro.so') else f[:-3]
				if core not in used:
					self.error(f'usr/lib/libretro/{f} is shipped but no system of '
					           'systems.txt uses it (an entry missing there?)')
		# ports.txt: the ports and their data live on the data partition,
		# nothing here maps to an image file - the check is the shape
		ports = os.path.join(self.root, 'usr/share/x7game/ports.txt')
		try:
			with open(ports, encoding='utf-8', errors='replace') as fh:
				for ln, line in enumerate(fh, 1):
					line = line.split('#')[0].strip()
					if not line:
						continue
					f = line.split(None, 1)
					if not re.fullmatch(r'[a-z0-9._-]{1,32}', f[0]):
						self.error(f'usr/share/x7game/ports.txt:{ln}: not a port id '
						           '(1-32 of a-z 0-9 . _ -): ' + f[0])
					if len(f) < 2:
						self.error(f'usr/share/x7game/ports.txt:{ln}: no setting '
						           '(id key=value): ' + line)
						continue
					# one setting per line; a value may hold spaces
					# (args=W W ...), so the key is the first token's
					# key=, not every token's
					key = f[1].split('=', 1)[0]
					if key not in PORT_KEYS:
						self.error(f'usr/share/x7game/ports.txt:{ln}: unknown '
						           f'setting {key}= (x7-launch passes only '
						           + '|'.join(PORT_KEYS) + ')')
		except OSError:
			self.error('usr/share/x7game/ports.txt is not in the rootfs')

	# ---- the scripts (check 5) -------------------------------------------
	def audit_scripts(self):
		n = 0
		for d in SCRIPT_DIRS:
			full = os.path.join(self.root, d)
			if not os.path.isdir(full):
				self.error(f'{d} is not in the rootfs')
				continue
			for dp, _dn, fn in os.walk(full):
				for f in sorted(fn):
					p = os.path.join(dp, f)
					if os.path.islink(p) or not os.path.isfile(p):
						continue
					n += 1
					rel = self.rel(p)
					try:
						with open(p, 'rb') as fh:
							head = fh.read(256)
					except OSError:
						continue
					if head[:2] != b'#!':
						# an init script is run by init: it must start
						# with a shebang (files only sourced are on the
						# exception list; data files are elsewhere)
						if d == 'etc/init.d' and head[:4] != b'\x7fELF' \
								and rel not in SOURCED_ONLY:
							self.error(f'{rel}: init script has no shebang')
						continue
					if rel in SOURCED_ONLY:
						continue
					interp = head.split(b'\n', 1)[0][2:].split()[0].decode(
						'utf-8', 'replace')
					if not os.access(p, os.X_OK):
						self.error(f'{rel}: script is not executable (mode '
						           f'{oct(os.stat(p).st_mode & 0o777)})')
					if not interp.startswith('/'):
						self.error(f'{rel}: shebang "{interp}" is not an absolute '
						           'path: the kernel cannot exec it')
					elif not self.exists(interp):
						self.error(f'{rel}: shebang {interp} is not in the rootfs')
		return n

	# ---- the update package (check 6) ------------------------------------
	def audit_update(self, update, squashfs):
		base = os.path.basename(update)
		with tempfile.TemporaryDirectory(prefix='x7audit-') as tmp:
			try:
				with tarfile.open(update) as tar:
					names = tar.getnames()
					for n in names:
						if n.startswith('/') or '..' in n.split('/'):
							self.error(f'{base}: unsafe member {n}')
							return
						if not n.startswith('x7update/'):
							self.error(f'{base}: member {n} is not '
							           'under x7update/')
							return
					members = {n[len('x7update/'):] for n in names}
					missing = [m for m in UPDATE_MEMBERS if m not in members]
					if missing:
						self.error(f'{base}: no ' + ', '.join(missing)
						           + ' in the package (mkupdate.py writes '
						           + ', '.join(UPDATE_MEMBERS) + ')')
						return
					# manifest and SHA256SUMS are read in memory; the
					# rest is copied out member by member (all plain
					# files, and no path leaves the temp directory) to
					# hash the files themselves
					def member(name):
						return tar.extractfile('x7update/' + name)
					manifest = member('manifest').read().decode(
						'utf-8', 'replace')
					sums = member('SHA256SUMS').read().decode(
						'utf-8', 'replace')
					for m in tar.getmembers():
						if not m.isfile():
							self.error(f'{base}: member '
							           f'{m.name} is not a plain file')
							return
						dst = os.path.join(tmp, m.name)
						os.makedirs(os.path.dirname(dst), exist_ok=True)
						with open(dst, 'wb') as fh:
							shutil.copyfileobj(member(m.name[len('x7update/'):]), fh)
			except (tarfile.TarError, KeyError, EOFError) as ex:
				self.error(f'{base}: not a readable '
				           f'.x7update tar: {ex}')
				return
			# the manifest
			keys = {}
			for line in manifest.splitlines():
				if line.strip():
					k, _, v = line.partition('=')
					if not k.startswith('X7U_') or not v:
						self.error('x7update/manifest: not X7U_KEY=value: ' + line)
					keys[k] = v
			# the keys x7-update reads must all be there, before the
			# checks below look any of them up
			for k in UPDATE_KEYS:
				if not keys.get(k):
					self.error(f'x7update/manifest: no {k} '
					           '(mkupdate.py writes them all)')
			if keys.get('X7U_FORMAT') != '1':
				self.error(f'x7update/manifest: X7U_FORMAT is '
				           f'{keys.get("X7U_FORMAT")!r}, not 1')
			if re.search(r'[^A-Za-z0-9._-]', keys.get('X7U_VERSION', '')
				         + keys.get('X7U_COMMIT', '')):
				self.error('x7update/manifest: bad characters in X7U_VERSION/'
				           'X7U_COMMIT (x7-update matches them in file names)')
			# SHA256SUMS against the files themselves
			hashed = {}
			for ln, line in enumerate(sums.splitlines(), 1):
				f = line.split()
				if len(f) != 2 or not re.fullmatch(r'[0-9a-f]{64}', f[0]):
					self.error(f'x7update/SHA256SUMS:{ln}: not "sha256  path": '
					           + line)
					continue
				# x7-update requires every member once: a second line
				# for one path would let a missing file hide behind it
				if f[1] in hashed:
					self.error(f'x7update/SHA256SUMS:{ln}: {f[1]} is listed '
					           'twice (x7-update requires each file once)')
					continue
				hashed[f[1]] = f[0]
				# x7-update installs only boot/ and root/ members
				if not re.match(r'(boot|root)/', f[1]):
					self.error(f'x7update/SHA256SUMS:{ln}: {f[1]} is not under '
					           'boot/ or root/ (x7-update rejects it)')
			files = {n[len('x7update/'):] for n in names
				     if n not in ('x7update/manifest', 'x7update/SHA256SUMS')}
			for name in sorted(files):
				sha = hashlib.sha256(open(os.path.join(tmp, 'x7update', name),
				                          'rb').read()).hexdigest()
				if name not in hashed:
					self.error(f'x7update/SHA256SUMS: no line for {name}')
				elif hashed[name] != sha:
					self.error(f'x7update/{name}: SHA256SUMS says '
					           f'{hashed[name][:16]}..., file hashes {sha[:16]}... '
					           '(stale or edited package)')
			for name in sorted(set(hashed) - files):
				self.error(f'x7update/SHA256SUMS: hashes {name}, which the '
				           'package does not contain')
			# the root size, the squashfs magic: the member is required,
			# so this runs for every package
			root = os.path.join(tmp, 'x7update/root/rootfs.squashfs')
			size = os.path.getsize(root)
			if 'X7U_ROOT_BYTES' in keys and keys['X7U_ROOT_BYTES'] != str(size):
				self.error(f'x7update/manifest: X7U_ROOT_BYTES is '
				           f'{keys["X7U_ROOT_BYTES"]}, the squashfs is {size}')
			with open(root, 'rb') as fh:
				if fh.read(4) != b'hsqs':
					self.error('x7update/root/rootfs.squashfs: not a squashfs')
			ka, kb = (os.path.join(tmp, 'x7update/boot', f'kernel-{s}.uImage')
			          for s in 'ab')
			# mkupdate.py asserts the two differ: slot B's kernel
			# carries root=/dev/mmcblk0p3, slot A's root=...p2
			if open(ka, 'rb').read() == open(kb, 'rb').read():
				self.error('x7update/boot: kernel-a and kernel-b are '
				           'identical: slot B would boot with slot A\'s root=')
			# the squashfs the build made is the one shipped
			if squashfs is not None:
				a = hashlib.sha256(open(root, 'rb').read()).hexdigest()
				b = hashlib.sha256(open(squashfs, 'rb').read()).hexdigest()
				if a != b:
					self.error(f'{squashfs} is not the squashfs the update '
					           f'carries ({a[:16]}... vs {b[:16]}...): the audited '
					           'rootfs is not the shipped one')


def main():
	ap = argparse.ArgumentParser(description=__doc__,
		formatter_class=argparse.RawDescriptionHelpFormatter)
	ap.add_argument('rootfs', help='the built rootfs (output/target or an '
		            'unsquashed rootfs.squashfs)')
	ap.add_argument('--update', metavar='X7UPDATE',
		help='the .x7update to audit (manifest, SHA256SUMS, kernels)')
	ap.add_argument('--squashfs', metavar='PATH',
		help='the rootfs.squashfs built alongside the update: checked to be '
		     'byte for byte the one the update carries')
	ap.add_argument('--readelf', default=os.environ.get('X7_READELF', 'readelf'),
		help='the readelf to use (default: $X7_READELF or readelf; the '
		     'toolchain\'s cross one is at output/host/bin/*-readelf)')
	a = ap.parse_args()
	if not os.path.isdir(a.rootfs):
		eprint(f'ERROR: {a.rootfs} is not a directory')
		return 2
	if shutil.which(a.readelf) is None and not os.path.isfile(a.readelf):
		eprint(f'ERROR: no readelf {a.readelf}')
		return 2
	# a --squashfs that is not there, or given without an update to compare
	# it with, would skip the comparison silently: both are caller errors
	if a.squashfs and not a.update:
		eprint('ERROR: --squashfs names the squashfs of an update: give '
		       '--update too')
		return 2
	if a.squashfs and not os.path.isfile(a.squashfs):
		eprint(f'ERROR: no squashfs {a.squashfs}')
		return 2
	au = Audit(a.rootfs, a.readelf)
	n_elf = au.audit_elfs()
	au.audit_cores()
	n_scripts = au.audit_scripts()
	if a.update:
		if not os.path.isfile(a.update):
			eprint(f'ERROR: no update file {a.update}')
			return 2
		au.audit_update(a.update, a.squashfs)
	if au.problems:
		eprint(f'image-audit: {len(au.problems)} problem(s) in {a.rootfs}:')
		for p in au.problems:
			eprint('ERROR: ' + p)
		return 1
	print(f'image-audit: OK: {n_elf} ELF files, {n_scripts} scripts'
	      + (f', {os.path.basename(a.update)}' if a.update else '')
	      + ' checked')
	return 0


if __name__ == '__main__':
	sys.exit(main())
