# stands in for the game during POWER: it takes the switcher's slot 99,
# then the fake x7-position writes a fresh position with --boot (as
# x7-hwmon does) before S90's SIGTERM ends the game. The frontend must not
# mark that fresh position older: the next boot resumes it.
#   powersave.py <root> <state pattern> <folder> <entry>
import os, select, signal, subprocess, sys, time
root, pattern, folder, entry = sys.argv[1:5]
log = open(root + '/run/game.log', 'a', buffering=1)
terms = []


def term(*_):
    terms.append(1)
    log.write('SIGTERM #%d\n' % len(terms))


signal.signal(signal.SIGTERM, term)
log.write('start X7_SAVE_PROFILE=%s\n'
          % os.environ.get('X7_SAVE_PROFILE', '(unset)'))
fifo = root + '/run/x7-emu.cmd'
info = root + '/run/x7-emu.info'
for f in (fifo, info):
    try:
        os.unlink(f)
    except OSError:
        pass
time.sleep(0.2)
os.mkfifo(fifo, 0o600)
fd = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
with open(info, 'w') as f:
    f.write('emu=retroarch\nstate=%s\n' % pattern)

saved = False
while True:
    time.sleep(0.01)
    if select.select([fd], [], [], 0)[0]:
        for line in os.read(fd, 65536).decode().splitlines():
            log.write('command: %s\n' % line)
            if line == 'LOAD_STATE_SLOT 99' and not saved:
                saved = True
                # x7-hwmon saves only with the frontend's run file, which
                # is published once the load is done with
                for _ in range(500):
                    if os.path.exists(root + '/run/x7-power-resume'):
                        break
                    time.sleep(0.01)
                else:
                    log.write('power: no run file\n')
                    continue
                tool = root + '/run/fakebin/x7-position'
                rc = subprocess.call([tool, 'save', '--profile', 'main',
                                      folder, entry, '--boot'],
                                     stdout=subprocess.DEVNULL,
                                     stderr=subprocess.DEVNULL)
                log.write('power save (--boot) exit %d\n' % rc)
    if terms:
        time.sleep(0.3)
        log.write('exit after %d SIGTERM\n' % len(terms))
        sys.exit(0)
