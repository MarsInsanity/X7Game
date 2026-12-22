# stands in for an emulator that is not ready yet: what the frontend and a
# POWER press do before the saved place is loaded. SIGTERM: out, exit 0.
#   lateemu.py <root> <state pattern>
#   LE_INFO   "never": /run/x7-emu.info is not written; a file name: only
#             once that file says the frontend has waited too long; unset:
#             at once
#   LE_FIFO   the command FIFO comes this many seconds after the info, or
#             "never" (unset: with it)
#   LE_POWER  seconds after the start, do what x7-hwmon does on POWER: with
#             /run/x7-power-resume there, x7-position save --boot
#   LE_KILL   half a second after LOAD_STATE_SLOT 99, SIGKILL the frontend
import os, select, signal, subprocess, sys, time
root, pattern = sys.argv[1], sys.argv[2]
log = open(root + '/run/game.log', 'a', buffering=1)
run_file = root + '/run/x7-power-resume'
fifo = root + '/run/x7-emu.cmd'
info = root + '/run/x7-emu.info'
terms = []


def term(*_):
    terms.append(1)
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
power = float(os.environ.get('LE_POWER', '0'))
fd = None
info_at = loaded_at = None


def said():
    try:
        with open(when_info, errors='replace') as f:
            return 'no emulator info after' in f.read()
    except OSError:
        return False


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


while not terms:
    time.sleep(0.01)
    now = time.monotonic()
    if info_at is None and when_info != 'never' and \
            (not when_info or said()):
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
    if power and now - start >= power:
        power = 0
        power_press()
sys.exit(0)
