# stands in for a game left through the emulator's own menu: it takes the
# switcher's LOAD_STATE_SLOT 99, then exits by itself - no SIGTERM from the
# frontend, so the game ends on its own as RetroArch's Quit or PCSX4All's
# Exit does. The frontend must keep the switcher entry and its state.
#   nativeexit.py <root> <state pattern>
import os, select, signal, sys, time
root, pattern = sys.argv[1], sys.argv[2]
log = open(root + '/run/game.log', 'a', buffering=1)
terms = []


def term(*_):
    terms.append(1)
    log.write('SIGTERM #%d\n' % len(terms))


signal.signal(signal.SIGTERM, term)
log.write('start X7FE_EMU_NAME=%s X7_SAVE_PROFILE=%s\n'
          % (os.environ.get('X7FE_EMU_NAME', '(unset)'),
             os.environ.get('X7_SAVE_PROFILE', '(unset)')))
fifo = root + '/run/x7-emu.cmd'
info = root + '/run/x7-emu.info'
for f in (fifo, info):
    try:
        os.unlink(f)
    except OSError:
        pass
time.sleep(0.2)                 # the emulator coming up
os.mkfifo(fifo, 0o600)
fd = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
with open(info, 'w') as f:
    f.write('emu=%s\nstate=%s\n'
            % (os.environ.get('X7FE_EMU_NAME', 'retroarch'), pattern))

while True:
    time.sleep(0.01)
    if select.select([fd], [], [], 0)[0]:
        for line in os.read(fd, 65536).decode().splitlines():
            log.write('command: %s\n' % line)
            if line == 'LOAD_STATE_SLOT 99':
                time.sleep(0.2)     # the load, then the menu's Exit/Quit
                if os.environ.get('X7_NATIVE_CRASH'):
                    log.write('native crash (no SIGTERM)\n')
                    os.kill(os.getpid(), signal.SIGKILL)
                log.write('native exit (no SIGTERM)\n')
                sys.exit(0)
    if terms:
        time.sleep(0.3)             # "saving", if the frontend asked to quit
        log.write('exit after %d SIGTERM\n' % len(terms))
        sys.exit(0)
