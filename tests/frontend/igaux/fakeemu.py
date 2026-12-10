# stands in for the emulator: holds the command FIFO read-write, as the
# stdin x7-launch gives it, and records what it gets
import os, select, signal, sys, time
root = sys.argv[1]
log = open(root + '/run/game.log', 'a', buffering=1)
terms = []
def term(*_):
    terms.append(1)
    log.write('SIGTERM #%d\n' % len(terms))
signal.signal(signal.SIGTERM, term)
signal.signal(signal.SIGCONT, lambda *_: log.write('SIGCONT\n'))
log.write('start X7_EXTERNAL_MENU=%s\n' % os.environ.get('X7_EXTERNAL_MENU'))
try:
    fd = os.open(root + '/run/x7-emu.cmd', os.O_RDWR | os.O_NONBLOCK)
except OSError:
    fd = -1
def drain():
    if fd >= 0 and select.select([fd], [], [], 0)[0]:
        for line in os.read(fd, 65536).decode().splitlines():
            log.write('command: %s\n' % line)
while True:
    time.sleep(0.01)
    drain()
    if terms:
        time.sleep(float(os.environ.get('SAVE_S', '0.3')))  # "saving"
        drain()
        log.write('exit after %d SIGTERM\n' % len(terms))
        sys.exit(0)