# stands in for the emulator in the Security scenarios (g3core.sh). As
# x7-launch does, it clears /run/x7-emu.* first, then makes the command FIFO
# and writes /run/x7-emu.info (state=<pattern>); it holds the FIFO
# read-write, as the stdin x7-launch gives the emulator, and records what it
# gets. SAVE_STATE_SLOT <n> writes that state file (the pattern with n), as
# the emulator's save would. One SIGTERM: a short "save", then out.
#   secemu.py <root> <state pattern>
import os, select, signal, sys, time
root, pattern = sys.argv[1], sys.argv[2]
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
time.sleep(0.2)                 # the emulator coming up
os.mkfifo(fifo, 0o600)
fd = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
# X7FE_NO_INFO: stand in for the window just after launch, before the
# emulator has written /run/x7-emu.info (a FN tap can beat that first write)
if not os.environ.get('X7FE_NO_INFO'):
    with open(info, 'w') as f:
        f.write('emu=%s\n' % os.environ.get('X7FE_EMU_NAME', 'retroarch'))
        # X7FE_NO_STATES: an emulator that cannot save any
        if not os.environ.get('X7FE_NO_STATES'):
            f.write('state=%s\n' % pattern)
        # X7FE_CHEATS: the cheats= line (the cheat file the emulator uses)
        if os.environ.get('X7FE_CHEATS'):
            f.write('cheats=%s\n' % os.environ['X7FE_CHEATS'])
    # X7FE_CHEAT_LIST: the game's cheats, "<on>:<name>;<on>:<name>..."
    if os.environ.get('X7FE_CHEAT_LIST'):
        with open(root + '/run/x7-emu.cheats', 'w') as f:
            for i, c in enumerate(os.environ['X7FE_CHEAT_LIST'].split(';')):
                f.write('%d\t%s\t%s\n' % (i, *c.split(':', 1)))


def drain():
    if not select.select([fd], [], [], 0)[0]:
        return
    for line in os.read(fd, 65536).decode().splitlines():
        log.write('command: %s\n' % line)
        w = line.split()
        if len(w) == 2 and w[0] == 'SAVE_STATE_SLOT':
            path = root + pattern.replace('%d', w[1])
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'w') as f:
                f.write('state %s\n' % w[1])


while True:
    time.sleep(0.01)
    drain()
    if terms:
        time.sleep(0.3)         # "saving"
        drain()
        log.write('exit after %d SIGTERM\n' % len(terms))
        sys.exit(0)
