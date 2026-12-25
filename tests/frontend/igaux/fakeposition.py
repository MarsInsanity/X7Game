# stands in for x7-position: records its arguments and, on a save that
# worked, writes the position record a real one leaves so the Game Switcher
# can open on it. X7FE_POSITION_RC makes a save fail (a genuine failure).
# X7FE_POSITION_SAVED is the record's time (a clock set back), and
# X7FE_POSITION_RECORD=cut leaves a picture that does not load.
#   fakeposition.py <share> <x7-position args...>
import os
import struct
import sys

share, *args = sys.argv[1:]
with open(os.environ['X7FE_ROOT'] + '/run/position.args', 'a') as f:
    f.write(' '.join(args) + '\n')
rc = int(os.environ.get('X7FE_POSITION_RC', '0'))
if rc < 0:  # ends by that signal: a killed x7-position, -1 to the frontend
    os.kill(os.getpid(), -rc)
if rc:
    sys.exit(rc)
if not args or args[0] != 'save' or not os.environ.get('X7FE_POSITION_RECORD'):
    sys.exit(0)
try:
    i = args.index('--profile')
    profile = args[i + 1]
    folder, entry = args[-2], args[-1]
except (ValueError, IndexError):
    sys.exit(0)
h = 0xcbf29ce484222325
for b in (profile + '\n' + folder + '\n' + entry).encode():
    h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
key = '%016x' % h
d = share + '/system/positions'
os.makedirs(d, exist_ok=True)
with open(d + '/' + key + '.pos', 'w') as f:
    f.write('profile=%s\nfolder=%s\nentry=%s\nsaved=%s\n'
            % (profile, folder, entry,
               os.environ.get('X7FE_POSITION_SAVED', '1772600000')))
with open(d + '/' + key + '.x7th', 'wb') as f:
    pic = b'X7TH' + struct.pack('<HH', 16, 16) + struct.pack('<H', 0x7BEF) * 256
    f.write(pic[:20] if os.environ['X7FE_POSITION_RECORD'] == 'cut' else pic)
