#!/usr/bin/env python3
"""One x7-launch start on the boot suite's fake console, written down.

  launch-record.py run T OUT N [-e NAME=VALUE]... -- SHELL... -- SCRIPT ARG...
      runs SCRIPT under SHELL with the stubs on PATH and appends to OUT all it
      did: exit status, messages, the program it became (arguments,
      environment, standard files), every file it made, changed or removed,
      and the order of the calls the stubs log
  launch-record.py fingerprint DIR ID AUTHOR ENTRY VERSION ARGS
      an app folder's root fingerprint (docs/APP-PLATFORM.md 2.7)

T is the fake console (new_env in run-tests.sh). In OUT its paths read as the
console's own. Used by launch-matrix.sh.
"""
import hashlib
import os
import re
import signal
import stat
import subprocess
import sys

ROOTS = ('run', 'share', 'boot', 'tmp')
# what a shell puts into the environment by itself (each a little
# differently), and the stubs' PATH
SHELL_VARS = ('PATH', 'PWD', 'OLDPWD', 'SHLVL', '_')
BIG = 64 * 1024


class Names:
    """Paths under T as the console's; the shells' and tools' own words for
    the same error as one."""

    def __init__(self, top):
        self.top = top
        self.moved = [(top + a, b) for a, b in (
            ('/usrshare/', '/usr/share/'), ('/usrlib/', '/usr/lib/'),
            ('/libexec/', '/usr/libexec/'), ('/bin/', '/usr/bin/'),
            ('/sbin/', '/usr/sbin/'))]

    def path(self, s):
        for a, b in self.moved:
            s = s.replace(a, b)
        return s.replace(self.top, '')

    def message(self, s):
        """a line a shell or a tool may have written about an error"""
        s = self.path(s)
        for a, b in self.WORDS:
            s = re.sub(a, b, s)
        return s

    WORDS = (
        (r'(?<=/proc/)\d+(?=/cmdline)', 'PID'),
        # dash "x7-launch: 12: ", BusyBox "x7-launch: line 12: "
        (r'^\S*x7-launch\S*: (exec: )?(?:line )?\d+: (exec: )?', r'shell: \1\2'),
        # GNU's tools give the path they were run by
        (r'^/real/', ''),
        (r"^((?:shell|mkdir|mkfifo|cp|mv|sed|cat|rm|chmod): .*?)\bcan't\b", r'\1cannot'),
        (r'(?<=: )no such file$', 'No such file'),
        (r'(?<=: )nonexistent directory$', 'Directory nonexistent'),
        (r'(?<=: )Path has non-directory component$', 'Not a directory'),
        # (Rust's mkdir, Ubuntu's since 26.04, doesn't name the folder)
        (r"^mkdir: cannot create directory '.*': ", 'mkdir: '),
        (r"^rm: ('.*') is a directory$", r'rm: cannot remove \1: Is a directory'),
        (r"^cp: cannot create regular file '", "cp: cannot create '"),
        # GNU "cat: F: why", BusyBox "cat: can't open 'F': why"
        (r"^(cat|sed): cannot (?:open|read) '?([^':]*)'?: ", r'\1: \2: '),
        (r"^mkfifo: (?:cannot create fifo )?'?([^':]*)'?: ", r'mkfifo: \1: '),
    )

def shown(data):
    """bytes as text lines: control characters escaped, tabs kept"""
    s = data.decode('utf-8', 'backslashreplace')
    return re.sub(r'[\x00-\x08\x0b-\x1f\x7f]', lambda m: '\\x%02x' % ord(m.group()), s)


def tree(top):
    """path -> (kind, mode, bytes, last change) for all that is under the roots"""
    found = {}
    for root in ROOTS:
        base = os.path.join(top, root)
        for d, dirs, files in os.walk(base):
            for f in sorted(dirs + files):
                p = os.path.join(d, f)
                st = os.lstat(p)
                mode = stat.S_IMODE(st.st_mode)
                if stat.S_ISLNK(st.st_mode):
                    found[p] = ('link', 0, os.fsencode(os.readlink(p)), st.st_ctime_ns)
                elif stat.S_ISDIR(st.st_mode):
                    found[p] = ('folder', mode, b'', 0)
                elif stat.S_ISFIFO(st.st_mode):
                    found[p] = ('fifo', mode, b'', st.st_ctime_ns)
                else:
                    with open(p, 'rb') as fh:
                        found[p] = ('file', mode, fh.read(), st.st_ctime_ns)
    return found


def block(out, data, change=lambda s: s):
    if len(data) > BIG:
        out.append('    (%d bytes, sha256 %s)' % (len(data), hashlib.sha256(data).hexdigest()))
        return
    lines = shown(data).split('\n')
    last = lines.pop()
    # (only BusyBox's "rm -f" speaks of a file whose folder is a file)
    lines = [x for x in lines if not re.match(r"rm: can't stat '.*': Not a directory$", x)]
    out.extend('    | ' + change(x) for x in lines)
    if last:
        out.append('    | ' + change(last))
        out.append('    (no line end)')


def read(p):
    with open(p, 'rb') as fh:
        return fh.read()


def access(info):
    """an open file's access from /proc/PID/fdinfo's text"""
    flags = int(re.search(rb'flags:\s*([0-7]+)', info).group(1), 8)
    words = ['read only', 'write only', 'read and write'][flags & 3]
    return words + (', append' if flags & os.O_APPEND else '')


def run(argv):
    top, outfile, n = argv[0], argv[1], argv[2]
    argv = argv[3:]
    extra = []
    while argv[0] == '-e':
        extra.append(argv[1])
        argv = argv[2:]
    assert argv[0] == '--'
    cut = argv.index('--', 1)
    shell, (script, *args) = argv[1:cut], argv[cut + 1:]
    names = Names(top)
    # the cases say /share/...; the script under test has it under T
    real = [re.sub(r'^/share(?=/)', lambda m: top + '/share', a) for a in args]
    env = {'PATH': '%s/stub:%s/real' % (top, top), 'HOME': '/root', 'TERM': 'linux'}
    env.update(e.split('=', 1) for e in extra)

    rec = os.path.join(top, 'lm.rec')
    subprocess.run(['rm', '-rf', rec], check=True)
    os.mkdir(rec)
    events = os.path.join(top, 'events')
    open(events, 'w').close()
    before = tree(top)
    p = subprocess.Popen(shell + [script] + real, env=env, cwd='/', umask=0o022,
                         stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, start_new_session=True)
    try:
        said, err = p.communicate(timeout=60)
        status = str(p.returncode)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        said, err = p.communicate()
        status = 'none: still running after 60 s'
    after = tree(top)
    try:  # nothing it started outlives the case
        os.killpg(p.pid, signal.SIGKILL)
        status += ', something it started still running'
    except ProcessLookupError:
        pass

    out = ['', '## %s: x7-launch%s' % (n, ''.join(' ' + (a if re.fullmatch(r'[\w./,-]+', a, re.A)
                                                        else '[' + shown(os.fsencode(a)) + ']')
                                                 for a in args))]
    if extra:
        out.append('called with: ' + ' '.join(shown(os.fsencode(e)) for e in extra))
    out.append('exit: ' + status)
    for name, data in (('stdout', said), ('stderr', err)):
        if data:
            out.append(name + ':')
            block(out, data, names.message)

    # what it became
    if os.path.exists(rec + '/pid'):
        out.append('exec: ' + names.path(shown(read(rec + '/program'))))
        out.extend('    [%s]' % names.path(shown(a)) for a in read(rec + '/argv').split(b'\0')[:-1])
        out.append('  process: ' + ("x7-launch's own" if read(rec + '/pid').strip() ==
                                    b'%d' % p.pid else 'another one'))
        for i, name in enumerate(('stdin', 'stdout', 'stderr')):
            out.append('  %s: %s (%s)' % (name, names.path(shown(read(rec + '/fd%d' % i)).strip()),
                                          access(read(rec + '/fdinfo%d' % i))))
        out.append('  folder: %s  umask: %s' % (names.path(shown(read(rec + '/cwd')).strip()),
                                                shown(read(rec + '/umask')).strip()))
        out.append('  environment:')
        for e in sorted(read(rec + '/environ').split(b'\0')[:-1]):
            if e.split(b'=', 1)[0].decode('utf-8', 'replace') not in SHELL_VARS:
                out.append('    ' + names.path(shown(e)))
    else:
        out.append('exec: nothing')

    # the files
    lines = []
    for f in sorted(set(before) | set(after)):
        old, new = before.get(f), after.get(f)
        if old == new:
            continue
        name = shown(os.fsencode(names.path(f)))
        name = name.replace('.x7-copy.%d' % p.pid, '.x7-copy.PID')
        if new is None:
            lines.append('  removed %s %s' % (old[0], name))
            continue
        if old and old[:3] == new[:3]:
            lines.append('  written again, as it was: %s %s (%03o)' % (new[0], name, new[1]))
            continue
        what = 'new' if old is None else 'changed'
        lines.append('  %s %s %s%s' % (what, new[0], name,
                                       '' if new[0] == 'link' else ' (%03o)' % new[1]))
        if new[0] in ('file', 'link'):
            data = new[2]
            if f == top + '/run/x7-app.pid' and data == b'%d\n' % p.pid:
                lines.append("    (x7-launch's own pid)")
                continue
            block(lines, data, names.message if f.endswith('/last-game.log') else names.path)
    out.append('files:' if lines else 'files: none touched')
    out.extend(lines)

    # the stubs' log: the order of writes (sync, mv) and the helpers asked
    calls = []
    for line in shown(read(events)).splitlines():
        if line.startswith('sha256 '):  # a pipe's number
            continue
        line = names.path(line)
        if calls and calls[-1][0] == line:
            calls[-1][1] += 1
        else:
            calls.append([line, 1])
    out.append('calls:' if calls else 'calls: none')
    out.extend('  ' + c + (' (%d times)' % k if k > 1 else '') for c, k in calls)
    with open(outfile, 'a', encoding='utf-8') as fh:
        fh.write('\n'.join(out) + '\n')


def fingerprint(argv):
    folder, app, author, entry, version, args = argv
    rows = []
    for d, _, files in os.walk(folder):
        for f in files:
            data = read(os.path.join(d, f))
            rows.append((os.path.relpath(os.path.join(d, f), folder), data))
    rows.sort(key=lambda r: r[0].encode())
    lst = ''.join('%s  %d  %s\n' % (hashlib.sha256(b).hexdigest(), len(b), r) for r, b in rows)
    fields = (app, author, entry, version, args, hashlib.sha256(lst.encode()).hexdigest())
    print(hashlib.sha256(''.join(f + '\n' for f in fields).encode()).hexdigest())


if __name__ == '__main__':
    {'run': run, 'fingerprint': fingerprint}[sys.argv[1]](sys.argv[2:])
