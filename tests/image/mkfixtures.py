#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""mkfixtures.py - the fake firmware rootfs the image-audit tests run on.

    python3 tests/image/mkfixtures.py WORKDIR

Builds, with the host compiler (readelf does not care about the
architecture; the interpreter is set with --dynamic-linker), three trees
under WORKDIR:

  build/  the pieces the rootfs is assembled from (some tests ship the
          other one of a pair the same program was linked against)
  good/   a rootfs that must pass the audit: lib/ld.so.1, a libc with a
          versioned puts and _IO_stdin_used, a versioned libfoo, a
          program and a libretro core that use them (the core also a
          symbol libfoo defines as "unique", as libstdc++ does its
          templates' static members), one weak undefined
          reference nothing provides (weak ones are allowed), systems.txt
          and ports.txt naming exactly what is shipped, executable
          scripts with shebangs, and usr/libexec/x7-bootpage, which the
          boot sources and may stay 0644 without a shebang
  bad/    one file per check, each dropped into a copy of good/ to make
          the audit fail for exactly that one (see run-tests.sh):
            usr/bin/app-needed     NEEDED libgone.so, not shipped
            usr/bin/app-sym        foo3@FOO_1, no provider in the rootfs
            usr/bin/app-strio      no _IO_stdin_used (the 0006 defect)
            usr/bin/app-interp     interpreter /lib/ld.so.9
            usr/bin/script-noexec  a shebang script left 0644
            usr/bin/script-noenv   shebang names an interpreter not shipped
            etc/init.d/S99noshebang  an init script without a shebang
            lib/dupsoname.so       a second file with SONAME libc.so.6

Every fixture ELF is checked with readelf right here: it must have the
dynamic content its test relies on, or the tests would pass for the
wrong reason.
"""
import os
import re
import shutil
import subprocess
import sys

WORK = None
BUILD = None

C = {}

C['libc.c'] = """\
/* the fake libc: SONAME libc.so.6, puts with the version the programs
   reference, _IO_stdin_used in its own version node (glibc's own is
   defined in the base one; the audit checks the name, not the version) */
int puts = 1;
int _IO_stdin_used = 4;
"""

C['libc.map'] = """\
GLIBC_2.2.5 {
	global: puts;
};
GLIBC_PRIVATE {
	global: _IO_stdin_used;
};
"""

C['libfoo.c'] = """\
/* the fake provider library: SONAME libfoo.so, symbols in the FOO_1
   version node; foo3 only in the full one app-sym was linked against */
int foo = 1;
int foo2 = 2;
__asm__(".data; .globl foou; .type foou, %gnu_unique_object; "
	".size foou, 4; foou: .long 5; .text");
#if WITH_FOO3
int foo3 = 3;
#endif
"""

C['core.c'] = """\
/* the fake libretro core: a DSO (no interpreter), NEEDED libfoo and
   libc, both by --no-as-needed so the closure is the tests' own */
__asm__(".symver foo, foo@FOO_1");
__asm__(".symver foou, foou@FOO_1");
extern int foo, foou;
int retro_init(void) { return foo + foou; }
"""

C['app.c'] = """\
/* the fake program: an interpreter, two versioned undefined references
   (the fake libc and libfoo provide them), one weak undefined reference
   nothing provides (allowed), and _IO_stdin_used, which --export-dynamic
   puts in .dynsym; its lack is the 0006 defect */
__asm__(".symver foo, foo@FOO_1");
__asm__(".symver puts, puts@GLIBC_2.2.5");
extern int foo;
extern int puts;
extern int wsym __attribute__((weak));
int _IO_stdin_used = 4;
int main(void) { return foo + puts + (wsym != 0); }
"""

C['app-needed.c'] = """\
/* the bad NEEDED: linked against libgone.so, which the rootfs ships not */
extern int gone;
int _IO_stdin_used = 4;
int main(void) { return gone; }
"""

C['libgone.c'] = """\
int gone = 1;
"""

C['app-sym.c'] = """\
/* the unresolved symbol: linked against the full libfoo (with foo3),
   while the rootfs ships the one without it */
__asm__(".symver foo3, foo3@FOO_1");
extern int foo3;
int _IO_stdin_used = 4;
int main(void) { return foo3; }
"""

C['script.sh'] = "#!/bin/sh\n: ok\n"
C['init.sh'] = "#!/bin/sh\n: ok\n"
C['bootpage.sh'] = "# sourced by rcS, never executed\n: ok\n"

C['systems.txt'] = "# folder  emulators  name\nnes\t\ttest\tTest Core\n"
C['ports.txt'] = "# one setting per line\nclassicube\t\tprivate=maps\n"


def write(path, content, mode=0o644):
	d = os.path.dirname(path)
	if d:
		os.makedirs(d, exist_ok=True)
	with open(path, 'w', newline='\n') as fh:
		fh.write(content)
	os.chmod(path, mode)


def cc(out, source, *extra):
	"""Compile one of the C sources above with the host gcc: the source
	from stdin, the libraries after it (ld resolves a versioned
	reference only when the object that makes it comes first; -x none
	keeps gcc from reading the libraries as C)."""
	cmd = ['gcc', '-x', 'c', '-', '-x', 'none', *extra, '-o', out]
	p = subprocess.run(cmd, input=C[source], capture_output=True, text=True,
	                   errors='replace')
	if p.returncode != 0:
		print(' '.join(cmd), file=sys.stderr)
		print(p.stderr, file=sys.stderr)
		raise SystemExit(1)


def readelf(*args):
	return subprocess.run(['readelf', *args], capture_output=True, text=True,
	                      errors='replace')


def check(path, has=(), has_not=()):
	"""The fixture must have (not have) each named dynamic symbol."""
	p = readelf('--dyn-syms', '-W', path)
	if p.returncode != 0:
		raise SystemExit(f'readelf failed on {path}: {p.stderr}')
	for name in has:
		if not re.search(r'\b' + re.escape(name) + r'(?:@@|@|\b)', p.stdout):
			raise SystemExit(f'fixture error: {path} has no dynamic symbol {name}')
	for name in has_not:
		if re.search(r'\b' + re.escape(name) + r'(?:@@|@|\b)', p.stdout):
			raise SystemExit(f'fixture error: {path} should not have {name}')
	p = readelf('-lW', path)
	interp = re.search(r'Requesting program interpreter: (.*)\]', p.stdout)
	return interp.group(1).strip() if interp else None


def build(work):
	global WORK, BUILD
	WORK, BUILD = work, os.path.join(work, 'build')
	good = os.path.join(work, 'good')
	bad = os.path.join(work, 'bad')
	os.makedirs(BUILD, exist_ok=True)

	# --- the libraries (no libc of their own: -nostdlib keeps the
	# NEEDED closure exactly the names the tests speak of)
	libc = os.path.join(BUILD, 'libc.so.6')
	cc(libc, 'libc.c', '-shared', '-fPIC', '-nostdlib',
	   '-Wl,-soname,libc.so.6', '-Wl,--version-script=' +
	   build_file('libc.map', C['libc.map']))
	check(libc, has=('puts@@GLIBC_2.2.5', '_IO_stdin_used'))
	ship(libc, good, 'lib/libc.so.6')
	# the interpreter itself: the audit only asks that it is there
	write(os.path.join(good, 'lib', 'ld.so.1'), '')

	libs = {}
	for name, d3 in (('libfoo_min.so', '0'), ('libfoo_full.so', '1')):
		libs[name] = os.path.join(BUILD, name)
		globals_line = 'global: foo; foo2; foou;' + (' foo3;' if d3 == '1' else '')
		cc(libs[name], 'libfoo.c', '-shared', '-fPIC', '-nostdlib',
		   f'-DWITH_FOO3={d3}', '-Wl,-soname,libfoo.so',
		   '-Wl,--version-script=' + build_file(f'{name}.map',
		                   f'FOO_1 {{\n\t{globals_line}\n}};\n'))
	check(libs['libfoo_min.so'], has=('foo@@FOO_1', 'foo2@@FOO_1'),
	      has_not=('foo3',))
	if not re.search(r' UNIQUE .* foou@@FOO_1',
	                 readelf('--dyn-syms', '-W', libs['libfoo_min.so']).stdout):
		raise SystemExit('fixture error: foou is not a unique symbol')
	check(libs['libfoo_full.so'], has=('foo3@@FOO_1',))
	# the rootfs ships the one without foo3; both have SONAME libfoo.so
	ship(libs['libfoo_min.so'], good, 'lib/libfoo.so')

	libgone = os.path.join(BUILD, 'libgone.so')
	cc(libgone, 'libgone.c', '-shared', '-fPIC', '-nostdlib',
	   '-Wl,-soname,libgone.so')
	ship(libgone, bad, 'lib/libgone.so')  # never into good/

	# --- the program: NEEDED libc.so.6 + libfoo.so (both satisfy
	# undefined references), interpreter /lib/ld.so.1, weak wsym
	app = os.path.join(BUILD, 'app')
	cc(app, 'app.c', '-nostdlib', '-fPIC', '-Wl,-e,main',
	   '-Wl,--export-dynamic', '-Wl,--dynamic-linker,/lib/ld.so.1',
	   libs['libfoo_min.so'], libc)
	check(app, has=('puts@GLIBC_2.2.5', 'foo@FOO_1', '_IO_stdin_used',
	                'wsym'), has_not=('foo3',))
	assert check(app) == '/lib/ld.so.1'
	ship(app, good, 'usr/bin/app-ok')

	# --- the libretro core: a DSO with the same needs, no interpreter
	core = os.path.join(BUILD, 'core')
	cc(core, 'core.c', '-shared', '-fPIC', '-nostdlib',
	   '-Wl,--no-as-needed', libs['libfoo_min.so'], libc)
	check(core, has=('foo@FOO_1', 'foou@FOO_1'), has_not=('wsym',))
	ship(core, good, 'usr/lib/libretro/test_libretro.so')

	# --- the bad ones: each one defect, on its own
	app_needed = os.path.join(BUILD, 'app-needed')
	cc(app_needed, 'app-needed.c', '-nostdlib', '-fPIC', '-Wl,-e,main',
	   '-Wl,--export-dynamic', '-Wl,--no-as-needed',
	   '-Wl,--dynamic-linker,/lib/ld.so.1', libgone)
	check(app_needed, has=('gone', '_IO_stdin_used'))
	ship(app_needed, bad, 'usr/bin/app-needed')

	app_sym = os.path.join(BUILD, 'app-sym')
	cc(app_sym, 'app-sym.c', '-nostdlib', '-fPIC', '-Wl,-e,main',
	   '-Wl,--export-dynamic', '-Wl,--dynamic-linker,/lib/ld.so.1',
	   libs['libfoo_full.so'], libc)
	check(app_sym, has=('foo3@FOO_1',))
	ship(app_sym, bad, 'usr/bin/app-sym')

	app_strio = os.path.join(BUILD, 'app-strio')
	# the 0006 defect, by the mechanism it had: a version script that
	# makes _IO_stdin_used local, so it stays out of .dynsym and stdio
	# binds to glibc's old libio (real binaries get it exported through
	# the interposition of libc's own _IO_stdin_used)
	script = build_file('exestrio.map',
	                    '{ local: _IO_stdin_used; };\n')
	cc(app_strio, 'app.c', '-nostdlib', '-fPIC', '-Wl,-e,main',
	   '-Wl,--dynamic-linker,/lib/ld.so.1', '-Wl,--version-script=' + script,
	   libs['libfoo_min.so'], libc)
	check(app_strio, has=('puts@GLIBC_2.2.5', 'foo@FOO_1'),
	      has_not=('_IO_stdin_used',))
	ship(app_strio, bad, 'usr/bin/app-strio')

	app_interp = os.path.join(BUILD, 'app-interp')
	cc(app_interp, 'app.c', '-nostdlib', '-fPIC', '-Wl,-e,main',
	   '-Wl,--export-dynamic', '-Wl,--dynamic-linker,/lib/ld.so.9',
	   libs['libfoo_min.so'], libc)
	assert check(app_interp) == '/lib/ld.so.9'
	ship(app_interp, bad, 'usr/bin/app-interp')

	# a second file claiming SONAME libc.so.6 (the duplicate check)
	ship(libc, bad, 'lib/dupsoname.so')

	# --- the scripts, the tables, the sourced file
	write(os.path.join(good, 'bin', 'sh'), '# the shell, as a stub\n')
	write(os.path.join(good, 'etc', 'init.d', 'S01test'), C['init.sh'], 0o755)
	write(os.path.join(good, 'usr', 'bin', 'script-ok'), C['script.sh'], 0o755)
	write(os.path.join(good, 'usr', 'sbin', 'script-sbin'), C['script.sh'],
	      0o755)
	# x7-bootpage: only sourced by the boot, 0644 without a shebang, and
	# the audit's exception list must leave it be
	write(os.path.join(good, 'usr', 'libexec', 'x7-bootpage'),
	      C['bootpage.sh'], 0o644)
	write(os.path.join(good, 'usr', 'share', 'x7game', 'systems.txt'),
	      C['systems.txt'])
	write(os.path.join(good, 'usr', 'share', 'x7game', 'ports.txt'),
	      C['ports.txt'])

	# --- the bad files that are plain text
	write(os.path.join(bad, 'usr', 'bin', 'script-noexec'),
	      C['script.sh'], 0o644)
	write(os.path.join(bad, 'usr', 'bin', 'script-noenv'),
	      '#!/bin/shx\n: ok\n', 0o755)
	write(os.path.join(bad, 'etc', 'init.d', 'S99noshebang'),
	      ': not a shebang\n', 0o755)
	return good, bad


def ship(src, tree, rel):
	"""Copy src into the tree at rel (creating the directories)."""
	dst = os.path.join(tree, rel)
	os.makedirs(os.path.dirname(dst), exist_ok=True)
	shutil.copy(src, dst)
	os.chmod(dst, 0o755)


def build_file(name, content):
	"""A file in build/ (the version scripts), written and returned by
	path (the fixture tree's write() above is a different one)."""
	p = os.path.join(BUILD, name)
	write(p, content)
	return p


def main():
	work = sys.argv[1] if len(sys.argv) > 1 else 'x7imgfixtures'
	good, bad = build(os.path.abspath(work))
	print(f'fixtures in {work}: good/ (must pass), bad/ (one defect each)')


if __name__ == '__main__':
	main()
