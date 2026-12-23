# stands in for an emulator that is not ready yet: what the frontend and a
# POWER press do before the saved place is loaded. SIGTERM: out, exit 0.
#   lateemu.py <root> <state pattern>
#   LE_INFO    /run/x7-emu.info is written: unset, at once; "never"; "power",
#              once POWER was pressed; "term", once SIGTERM came; a file
#              name, once that file says the frontend has waited too long
#   LE_FIFO    the command FIFO comes this many seconds after the info, or
#              "never" (unset: with it)
#   LE_POWER   do what x7-hwmon does on POWER this many seconds after the
#              start, or at SIGTERM ("term"): leave /run/x7-power-off, and
#              with /run/x7-power-resume there, x7-position save --boot; a
#              file name: once that file says the load was given up, and POWER
#              may save
#   LE_DIE     this many seconds after the start: out, exit 0, unasked (as
#              S90x7games ends a game before it stops the frontend)
#   LE_LINGER  stays this many seconds after SIGTERM
#   LE_RENUMBER before the info: every position record gets another inode
#              number, the same text and time (FAT and exFAT make the
#              numbers up, and they change)
#   LE_KILL    half a second after LOAD_STATE_SLOT 99, SIGKILL the frontend
import glob, os, select, shutil, signal, sys, time
import subprocess
root, pattern = sys.argv[1], sys.argv[2]
log = open(root + '/run/game.log', 'a', buffering=1)
run_file = root + '/run/x7-power-resume'
fifo = root + '/run/x7-emu.cmd'
info = root + '/run/x7-emu.info'
terms = []


def term(*_):
    terms.append(time.monotonic())
    log.write('SIGTERM #%d\n' % len(terms))


signal.signal(signal.SIGTERM, term)
log.write('start\n')
for f in (fifo, info):
    try:
        os.unlink(f)
    except OSError:
        pass

start = time.monotonic()
when_info = os.environ.get('LE_INFO', '')
fifo_after = os.environ.get('LE_FIFO', '0')
power = os.environ.get('LE_POWER', '')
die = float(os.environ.get('LE_DIE', '0'))
linger = float(os.environ.get('LE_LINGER', '0'))
fd = None
info_at = loaded_at = None
powered = False


def said(name, words):
    try:
        with open(name, errors='replace') as f:
            return words in f.read()
    except OSError:
        return False


def power_due():
    if power == 'term':
        return bool(terms)
    if power.startswith('/'):
        # the run file comes a moment after the words
        return said(power, 'the position was not loaded') and \
            os.path.exists(run_file)
    return now - start >= float(power)


def info_due():
    if not when_info:
        return True
    if when_info == 'never':
        return False
    if when_info == 'power':
        return powered
    if when_info == 'term':
        return bool(terms)
    return said(when_info, 'no emulator info after')


def power_press():
    # x7-hwmon's own mark that it is switching off, run file or not
    open(root + '/run/x7-power-off', 'w').close()
    try:
        with open(run_file) as f:
            folder, entry, profile = f.read().splitlines()[:3]
    except (OSError, ValueError):
        log.write('power: no run file\n')
        return
    rc = subprocess.call([root + '/run/fakebin/x7-position', 'save',
                          '--profile', profile, folder, entry, '--boot'],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    log.write('power: saved, exit %d\n' % rc)


def renumber():
    for p in glob.glob(root + '/share/system/positions/*.pos'):
        shutil.copy2(p, p + '.n')   # with its times
        os.rename(p + '.n', p)
        log.write('renumbered\n')


if os.environ.get('LE_RENUMBER'):
    renumber()

while not terms or time.monotonic() - terms[0] < linger:
    time.sleep(0.01)
    now = time.monotonic()
    if power and power_due():
        power = ''
        power_press()
        powered = True
    if info_at is None and info_due():
        with open(info, 'w') as f:
            f.write('emu=retroarch\nstate=%s\n' % pattern)
        info_at = now
    if fd is None and info_at is not None and fifo_after != 'never' and \
            now - info_at >= float(fifo_after):
        os.mkfifo(fifo, 0o600)
        fd = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
    if fd is not None and select.select([fd], [], [], 0)[0]:
        for line in os.read(fd, 65536).decode().splitlines():
            log.write('command: %s\n' % line)
            if line == 'LOAD_STATE_SLOT 99':
                loaded_at = now
    if loaded_at is not None and now - loaded_at >= 0.5:
        loaded_at = None
        log.write('run file after the load: %s\n'
                  % ('yes' if os.path.exists(run_file) else 'no'))
        if os.environ.get('LE_KILL'):
            log.write('the frontend is killed\n')
            os.kill(os.getppid(), signal.SIGKILL)
            sys.exit(0)
    if die and now - start >= die:
        log.write('out, unasked\n')
        break
sys.exit(0)
