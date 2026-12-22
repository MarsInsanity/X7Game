# stands in for a game in which POWER is pressed: it takes the switcher's
# LOAD_STATE_SLOT 99, waits for the frontend's older mark on the place just
# loaded, then saves as x7-position save --boot does (a new record, the mark
# removed, the boot marker) and ends.
#   latepower.py <root> <state pattern> <key>
import os, select, sys, time
root, pattern, key = sys.argv[1:4]
log = open(root + '/run/game.log', 'a', buffering=1)
pos = root + '/share/system/positions/'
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
    f.write('emu=%s\nstate=%s\n'
            % (os.environ.get('X7FE_EMU_NAME', 'retroarch'), pattern))


def put(name, text):
    with open(pos + name + '.tmp', 'w') as f:
        f.write(text)
    os.rename(pos + name + '.tmp', pos + name)


while True:
    time.sleep(0.01)
    if not select.select([fd], [], [], 0)[0]:
        continue
    for line in os.read(fd, 65536).decode().splitlines():
        log.write('command: %s\n' % line)
        if line != 'LOAD_STATE_SLOT 99':
            continue
        end = time.time() + 10
        while not os.path.exists(pos + key + '.stale') and time.time() < end:
            time.sleep(0.01)
        time.sleep(0.2)
        put(key + '.pos', 'profile=main\nfolder=snes\nentry=mario.smc\n'
            'saved=1700000100\n')
        os.unlink(pos + key + '.stale')
        put('boot-resume', key + '\n')
        log.write('POWER saved\n')
        sys.exit(0)
