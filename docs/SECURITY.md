# Security: the PIN, child mode and the play time limit

The console is a shared toy. This page is the parent's side of it: a PIN at
start-up (while child mode is off), a child mode that hides part of the
games and the Settings and starts without a PIN, and a
play time allowance - the count stops when no button is pressed, and the
lock stays until a parent starts a new day - with a warning before it runs
out.

The code is `br2-external/package/x7-frontend/src/security.c` (with
`security.h`); the pages that show it are the frontend's, like every other
Settings page. This file is the design: what it stores, how the pieces fit,
and what it honestly cannot do.

## 1. What it is for, and what it is not

**It stops** someone who picks up the console: a child, a younger sibling, a
guest. With child mode off and "Lock at start-up" on they cannot get past
the start-up PIN; with the start-up lock off the console starts open, and
the PIN still guards what it guards (leaving child mode, changing or
removing the PIN, the USB shell). With child
mode on the console starts straight into child mode, no parent needed at
power-on, and they cannot see the systems and games the parent
blocked, cannot open Settings to undo it, cannot leave child mode without
the PIN, and cannot play past the allowance: the lock stays until a parent
enters the PIN and chooses "New day", and a restart hands out at most the
last 30 s of play (5.3) and does not reset the PIN.

**It does not stop** anyone with the SD card, a card reader or the USB
cable. Every part of this lives on the same SD card the games live on:

- The boot partition is a FAT32 partition a PC mounts without a password.
  The PIN is a salted hash, but a 4-digit PIN has 10,000 values; a PC can
  try all of them off the card in minutes (see 3.3). The parent's lists of
  blocked systems, games and apps are plain text there too.
- The USB shell (`x7-console`) is **off by default** (Settings > System >
  Developer options > USB debug shell, which also allows **remote view and
  control** over the cable (REMOTE.md); a missing devopts file or line means
  off (an update never turns it on; 0.4.0-rc1 to 0.5.0-rc2 did, when updating
  from an older version: such a line is switched off once if the file and its
  date show nobody touched it since, and stays otherwise), as does Reset all
  settings, and setting a first PIN or turning child
  mode on turns it off - turning it back on asks for the PIN, and the shell
  scripts refuse it while child mode is on). Once it is on, it gives a root
  login (and the USB network) to anyone who plugs the cable in, except while
  **When connected to a computer** is **Charge only** (for every cable) or
  **Charge only** was chosen for that cable; **Ask** and **USB debugging**
  follow the switch as a missing mirrored line does, and an unknown mirrored
  value fails closed like Charge only. The console is root-only: from that shell the files can be
  read, changed or deleted, and a hidden game can be started with
  `x7-launch` directly. Ending a session does not end what was started from
  it: a process a root user started with `setsid` (detached from the
  session) keeps running after the shell is gone - unplugging the cable or
  the scripts stopping the session does not stop it.
- Pulling the card out removes the games, but it also removes the lock
  files, so the console starts unlocked (and with nothing to play).

So this is a **parental-control and casual lock**, not security against an
adult with a PC and the card. The recovery story is the same fact seen from
the other side: whoever can delete a file on a PC can always get back in
(3.6).

Two smaller, real holes worth knowing:

- The emulators have their own menus. RetroArch's menu can browse the card
  and load any content it finds, PCSX4All can load a disc image, and
  ScummVM's menu can go back to its own list, which has every ScummVM game
  that was started on the console before, a blocked one too. Child
  mode can hide an app (Apps > the app's switch), and the Apps tab goes
  when no app is left; hiding RetroArch also takes away the only way to
  browse the card, and the page says so. A game that *is* allowed still
  runs an emulator that can reach the card: the limit and the hiding are
  about the frontend's lists, not about the emulator.
- The buttons are also read by `x7-hwmon` (for volume, brightness and the
  idle timers). Nothing here depends on that; it is only mentioned so the
  next reader does not expect a second lock there.

## 2. Where the data lives

Two files on the **boot partition** (`/boot/x7game/`, FAT32 "X7GAME",
visible as `X7GAME/x7game/` on a PC):

| File | Holds | Written |
|---|---|---|
| `/boot/x7game/security` | PIN hash + salt, attempts, child mode on/off and its lists, the play allowance | when the parent changes something, on every wrong PIN, when the right PIN clears a count |
| `/boot/x7game/playtime` | this round's played seconds (and the time's-up resume record) | every 30 s of counting, when a game starts or ends, at the warnings, when the count is held (in-game menu, standby), at shutdown |

**Why the boot partition and not X7DATA:** the lock has to be there before
X7DATA is. X7DATA can be missing, unformatted, pulled mid-game or turned
read-only by an exFAT error, and the console must still boot locked and
still know how much was played. The boot partition is the one that must be
present for the console to start at all; the clock, the theme, the language
and the brightness already live there for the same reason. It is also the
partition the recovery story names (the security files to delete, see 3.6).

**How the code knows the partition is there.** `S00x7boot` writes one line to
`/run/x7-boot.state` (a RAM file, nothing on the card): `ok` once `/boot` is
mounted, `mount-failed` on its error path. `sec_init()` reads that marker
before it reads `security`: with the mount failed, a `security` that cannot
be read or opened is never mistaken for "no PIN" — the boot stays locked and
the lock screen says the security settings could not be read. The marker is
the frontend's, and it is read long before the frontend's own start.

Both files are plain ASCII `key=value`, one key per line, written whole to
a temporary file beside the file written (`security.tmp` beside
`security`; not a dot file, so a PC shows it), synced and renamed into
place: a power cut leaves the old file or the new one, never half. A crash
between the write and the rename can leave that temporary file behind. If
`security` is then still there and reads fine, it is the last good file and
the next start deletes the leftover (kept, it could bring an old PIN back
the day the parent deletes `security` on a PC). If `security` is missing,
a whole `security.tmp` is renamed into its place, so the settings are not
lost; a damaged one with a PIN is read for what parses, like a damaged file.
A key this build does not know is
dropped when the file is rewritten; unlike `x7-settings.cfg`, these two
files belong to the program, not to the user. A file that is there but
cannot be read whole - a read error, one too big for this build, a NUL in
it - is damaged: the lines that do parse still load, so the lock does not
fail open over a NUL tail, but the console does not write that file until
the PIN has been entered in this session; what it can only guess at is not
written over the parent's file. Each file has this on its own: a damaged
`playtime` does not stop the settings or the wrong tries being saved, and a
damaged `security` does not stop the play time being counted on the card.

**Unreadable.** Some security files hold nothing to go by, and the boot stays
locked (3.6):

- one that cannot be opened (never mistaken for "no file");
- one with a `pin_` line but no whole pair of `pin_salt` and `pin_hash`, or
  with either of them not decoding;
- one with neither a PIN nor a `child=` line (every build writes `child=`;
  an empty file is one);
- one cut short: it says `has_end=1` and `end=1` is missing (8);
- a damaged one no PIN could be taken from;
- a missing one while `/boot` did not mount.

An open or read error at start-up is tried three more times (over 0.6 s)
first. When `security` is unreadable for what is in it and `security.tmp` is
a whole copy (it ends with a line break, holds `limit_min=`, is not cut short
and its PIN lines are whole), the copy takes the file's place; a copy without
a PIN never replaces a file that has a `pin_` line. A NUL in a damaged file
is read as a line break, so the lines after it are kept.

**A user who never set a PIN is not locked out by anything the console
writes.** A new card has no security file; a file written without a PIN (by
this or an older build, or after "Remove PIN") has `child=` and no `pin_`
line. A `security.tmp` with no `security` that is empty, NUL-filled or cut
short is a first save that never finished (every later save leaves
`security` in place), so there was no PIN: it is deleted.

Exact formats are in section 8.

## 3. The PIN

### 3.1 What is stored

A salted PBKDF2-HMAC-SHA256 hash, never the PIN:

    pin_len=4
    pin_iters=20000
    pin_salt=<32 hex: 16 random bytes from /dev/urandom>
    pin_hash=<64 hex: PBKDF2-HMAC-SHA256(digits, salt, iters), 32 bytes>

`pin_len` and `pin_iters` are stored so a PIN keeps verifying after this
build's constants change; raising the round count later only affects new
PINs. The comparison is constant-time.

**The KDF is in the frontend** (`security.c`): SHA-256, HMAC-SHA256 and
PBKDF2 written out, about 250 lines, with no new dependency. The frontend
links no crypto library (`-lm` only), and forking busybox `sha256sum` for
each round would be far slower and no safer. The implementation is checked
against the published FIPS 180-4, RFC 4231 and RFC 7914 vectors by the
host tests.

### 3.2 The cost, and where 20000 comes from

The console's CPU is a 900 MHz MIPS. Generic C SHA-256 on a CPU of that
class costs about 30-40 cycles per byte, so one PBKDF2 round (four 64-byte
compressions, 256 bytes) is roughly 9-10 us, and 20000 rounds about
**0.2 s** (say 0.15-0.3 s until it is measured on the device).

The host timing, for reference, is about 0.96 us per round (a 4 GHz
desktop), i.e. about 10 times faster. `SEC_KDF_ITERS` is a time budget,
not a security number: 0.2 s is what a boot and an unlock can afford
without feeling broken. To check the console once, change a PIN with
`time` around it, or time `security`'s own bench in the test directory on
the device.

Raising it is safe at any time (the stored `pin_iters` wins). Lowering the
constant does not weaken existing PINs.

### 3.3 What a 4-digit PIN means against a PC

At 1 us per round on a PC, one candidate costs 20 ms:

- 4 digits (10,000): the whole space in about 3-4 minutes;
- 6 digits (1,000,000): about 5-6 hours.

That is the honest reason 4 digits is the default: it stops a child, not a
parent's determined colleague. **Six digits is recommended** for a PIN the
parent expects to matter beyond the room; the wheel takes them as easily as
four (the boot screen shows as many slots as the PIN has).

### 3.4 Entering it: the digit wheel

A handheld has a D-pad, A/B, X/Y, START/SELECT, L1/R1, L2/R2 and VOL. A
digit wheel is the same interaction as the console's own pickers (the clock
and the brightness), so it is what a handheld user already knows:

```
                 Enter PIN
        [ 4 ]  [ 2 ]  [ _ ]  [ _ ]
          ^
        D-pad left/right: which digit
        D-pad up/down:     that digit, 0-9, wraps at the ends
        A:                 next digit (on the last: enter)
        START:             enter
        B:                 back one digit, or cancel on the first
        tries left: 5      (and, after too many: "Try again in 0:27")
```

- **Why a wheel and not a keypad grid:** a 3x4 keypad needs two dimensions
  of movement and a visible cursor; a wheel needs one direction at a time
  and shows every digit at once. Holding up/down repeats (the frontend's
  key repeat already does), so 9 is a short press.
- **Why not a button sequence** (press A, B, Y, ...): no progress to show,
  no way to correct a mistake, and short sequences are easy to watch over
  someone's shoulder.
- Digits are **shown, not masked**: the screen is only readable from in
  front, the parent is normally beside the child, and a child who can see a
  typo can fix it instead of failing a try.
- The same wheel page is used for the start-up lock, for the play-time lock
  and for confirming a change in Settings; only the title and the hint row
  change. Layout in the frontend's style: a centred card, the wheel, the
  hint bar. The File Manager's PIN prompt draws the same wheel, length
  cards and status line (pinwheel.c, shared by pinpick.c and libx7ui's
  `x7ui_pinpad`), with the same keys, digits shown and feedback.

**The length is the parent's choice when setting it.** Settings > Security >
Set PIN (or turning child mode on without a PIN, 4.2) first asks "4, 5 or
6 digits?" (three cards, 4 suggested
and already picked), then the wheel shows that many slots, twice (enter,
then again to confirm). A PIN already set keeps its length; changing it
asks again. 4 digits is the suggestion because it is quick to type on a
D-pad; 6 is the one that matters against a PC with the card (3.3).

At start-up the wheel is the whole screen: the Games page is not read or
drawn before the PIN matches. With no PIN set, or with "Lock at start-up"
off, the console starts straight into Games.

**The start-up lock is a setting of its own** (the owner's design): the
security file's `boot_lock=0|1`, written with the other scalars before the
lists (8). It only exists with a PIN; the PIN without it still guards
leaving child mode, changing or removing the PIN, the USB shell and "New
day". Its default when the first PIN is made depends on why it was made:
on from Set PIN or from the switch itself (the parent wants a locked
console), off when the PIN was
made to turn child mode on (child mode starts without the PIN anyway, and
the console should stay open once the parent leaves child mode). A file
without the key - every file written before the switch, or one that lost
the line - keeps the old rule: a PIN locks the start-up (never the open
way). main.c's lock runs when boot_lock=1 and child mode is off, or when the
file cannot be read. The text game list (the fallback when the screen
cannot start, which knows nothing of the PIN) follows the same switch: it
is refused while the start-up lock is on, child mode is on or the file
cannot be read, and opens like a normal start otherwise.

**The start-up PIN is for child mode off only** (the owner's decision).
With child mode on the console is the child's: it starts without the PIN,
straight into child mode - the filtered Games page, or the play-time lock
screen (5.4) when the allowance is used up. A
PIN at every power-on would need a parent at every power-on. The PIN is
then only asked to leave child mode (SELECT, 4) and for what it guards
anyway ("New day", the Security page is out of reach). What the start-up
PIN used to cover in child mode is covered elsewhere: a power cycle gains
at most 30 s of play (5.3), and the lock survives it (5.3). A
security file that cannot be read keeps its own start-up lock (3.6):
whether child mode is on cannot be known then.

### 3.5 Wrong tries and waiting

- Five wrong tries **since the last right PIN** start a cool-down, and
  its length is set by the same count: **30 s, 60 s, 2 min, 4 min,
  10 min**, and 10 min for every failure after that (the wait doubles per
  wrong try past the fifth, capped at 10 min). The screen shows a
  countdown; A does nothing until it reaches zero. The "tries left" count
  on the screen is the card's: five minus the wrong tries on it; after a
  wait one try is taken ("tries left: 1"), and a wrong one waits again.
- On a **damaged** file whose PIN still loads (a NUL in it, `pin_iters` past
  the cap), wrong tries are **not saved**: the console does not write a
  damaged file until the right PIN has been entered. The five tries and the
  wait hold while it runs, but a restart gives the tries back. The right PIN
  lets the next save repair the file. The File Manager does not ask for the
  PIN on such a file (4.1a).
- Otherwise every wrong try is written to the card at once (`fail`), and
  the count
  is **the card's, not a program's**: the frontend, the File Manager
  started again and again, and a restart all add to the same number. Four
  wrong tries, a quit and a start, and one more are the fifth and wait.
  Every PIN check, and every save of the file, first reads the count and
  the wait from the card again, so a try made by the File Manager (the
  frontend stays alive under it) is neither ignored nor written over by the
  frontend's next save; a right PIN entered in either clears both. The
  wait itself is a wall-clock time, so a restart does not skip it - as
  long as the clock is set. With the clock unset (fresh card, first start)
  the wait lives in RAM and a restart does clear it, but the count does
  not: after it each start has one try, which waits again at the next
  level. (Before the File Manager, the trigger was a per-run count and a
  restart gave five more tries; that is gone.)
- A right PIN clears the count (and the stored cool-down).
- A wait never ends more than 10 min from now: a stored end further out (a
  clock set wrongly and then corrected, a hand edit) is pulled in to 10 min
  and runs out like any other.
- Every wrong try costs one 0.2 s KDF, not more, so a child holding A
  cannot burn the battery.

### 3.6 Forgetting the PIN: the recovery

**Delete the security files in `X7GAME/x7game` on a PC**: `security`, and
`security.tmp` if a crash left one beside it. The console then starts with
no PIN, no child mode and no limit; the games are untouched. That is the
whole recovery, and it is deliberate: no reset button, no secret code and no
"forgot PIN" link, because each of those would be a way for the child to get
in too. It also means this file is the one thing to keep a copy of if the
parent ever changes the PIN and forgets it (a copy back restores the old
PIN, lists and limit).

An unreadable security file (2: a card error, a file the console has no right
to open, an empty or half-written one) keeps the start-up lock up - it is
never taken for "no PIN". The lock then shows no wheel, as no PIN can be
checked; it says "Security settings could not be read" and "Delete the
security files in X7GAME/x7game on a PC."

Deleting `X7GAME/x7game/playtime` resets **this round's** play time (the
allowance starts from zero and any lock lifts), which is also useful when
the allowance was reached early by mistake.

A `playtime` file that is there with no valid `played_s=` (empty, cut,
edited) is not "nothing played": child mode's play-time lock goes up. It
does not stay for good: the parent's PIN and "New day", a new allowance, or
deleting the file writes it afresh.

## 4. Child mode

Child mode is on or off, with a PIN (the same PIN as the lock), and it does
five things:

1. **The Settings tab is gone.** It cannot be reached with L1/R1; Games is
   the only tab left.
2. **Apps are chosen one by one.** The parent lists the apps a child may
   use (4.1); the Apps tab disappears only when no app the card has is
   visible. RetroArch, whose menu is the card browser (1), PCSX4All and
   the File Manager are never available in child mode (4.1).
3. **Systems and games are hidden** as the parent chose them (below).
4. **The play time allowance is active** (section 5).
5. **The favorites are the child's own**: the games the parent marked for
   child mode, not the parent's favorites (4.1).

Leaving child mode needs the PIN: on the Games page, **SELECT** opens a
small panel ("Child mode - enter PIN to leave"), and the same PIN page as
the lock is shown. Wrong tries count against the same five, and the same
cool-down applies. Turning child mode **on** needs no PIN (it only makes
the console stricter); turning it **off** always goes through that panel,
never through a Settings switch alone, because Settings is what it hides.

### 4.1 Two ways to describe the list

The parent picks one, and each keeps its own lists, so switching back and
forth loses nothing:

| | **Block selected** (the default) | **Allow selected** |
|---|---|---|
| For | "everything but these few" | "only these" |
| A system is | visible unless the parent blocked it | visible only if the parent allowed it, or if one of its games is allowed |
| A game is | visible unless it is blocked, or its system is | visible if its system is allowed (unless that one game was removed), or if the game itself is allowed |
| A favorite of the child's (below) is | visible, in a blocked system too | visible, whatever is allowed |
| An app is | visible unless the parent blocked it | visible only if the parent allowed it |
| A new game in an allowed system | visible | visible |
| A new game in a blocked / unlisted system | hidden | hidden |
| A new app | visible, except the two built-in emulators (below) | hidden until the parent allows it (same exception) |
| A new system added later | visible | hidden until the parent allows it |

The exception in that last app row is the owner's decision: RetroArch and
PCSX4All, the two built-in emulators, and the File Manager are **never
available in child mode**, whatever the lists say. The Apps page greys their rows out with
"Not available in child mode", the review list does not count them on the
visible side, and `x7-launch` refuses them too (`x7-files` checks a
second time itself). RetroArch's menu is the card browser (4 above), the
File Manager is a root program that sees every file of the console: the
decision is that the child never gets any of them - allowing them in the
lists does not change that.

In **Block selected** a blocked system hides all of its games, and single
games can be blocked inside a system that stays visible.

In **Allow selected** an allowed system shows all of its games; to hide one
of them only (a game the parent considers too hard, or a duplicate), the
parent removes that single game from the review list, and the file records
it as an exception (`allow_hide_game`). A game from a system that is *not*
allowed can be allowed on its own; its system then shows, with only that
game in it.

**The child's favorites** are games the parent marks on the Security page
(4.2). There is one list, the same in both modes, and it has nothing to do
with the favorites in `gamelist.xml`: those are the parent's, child mode does
not show them, and marking a game for the child changes nothing in the
gamelist. In child mode the marked games are the Favorites on Home, have the
star and stand at the top of their system's list. The child cannot change
them.

- A marked game is **always visible**, whatever the lists above say. A
  system that is blocked, or that nobody allowed, shows with its marked
  games alone.
- The mark changes no other list: when it is taken away, the game is what
  the lists say again.
- Off is off: switching a marked game off, or removing it or its system from
  the review list (4.3), takes the mark away too. It would still show
  otherwise.
- A mark is for one game. An entry for a folder that sorts games marks none
  of the games in it. A port cannot be marked, as with the parent's
  favorites.

Apps follow the same shape in both modes, on their own list: Block mode
hides the apps on it, Allow mode shows only the apps on it. The two built-in
emulators are the exception (above): in child mode they are never available,
whatever this shape says. An app is identified by the id it is started with
(the `<id>` of `Exec=x7-launch --app <id>`, or the `.app` file's name
without its extension).

This covers both cases with one rule set: "Block selected" for taking away
a few games, "Allow selected" for when almost everything should go.

**Empty Allow list = nothing visible.** Switching to Allow selected before
choosing anything shows an empty Games page; the Child mode page says so
("Nothing is allowed yet - add systems or games below") and offers a "Start
from all systems, then remove" action (the page calls `sec_system_set()`
for every system the card has, so the file gets one line per system).

### 4.1a The File Manager and the PIN

`/usr/bin/x7-files` (docs/APPS.md "File Manager") runs as root and links
`security.c`, so the PIN is the one of this document (3). What it adds:

- Its lock is **where a path resolves**, not what the user typed: a folder
  is "outside /share" when its realpath is not `/share` or under it, so a
  link or `..` cannot get round the PIN. It asks once per run (the unlock
  lives in the process only). Every operation re-checks the resolved source
  and destination, and a failed resolution is treated as outside.
- Its PIN prompt is the console's PIN wheel (3.4), the same shared code the
  frontend's PIN pages draw (pinwheel.c, through libx7ui's `x7ui_pinpad`):
  digits only, digits shown (not masked), the number of slots the file's
  `pin_len` says. A wrong try leaves the wheel up with "tries left: N"
  under it, and a cool-down counts down there ("Try again in M:SS") with A
  and START doing nothing until it is over. A file whose `pin_len` line is
  missing or not 4..6 (`sec_pin_len_known()` is 0) leaves the length
  unknown: the pad asks "4, 5 or 6 digits?" first with the wheel's length
  cards (as Set PIN does) and then takes that many, so a 6-digit PIN is not
  locked out by a guess of 4. (The frontend's own wheels still use
  `sec_pin_len()`: with such a file they offer 4.)
- A program that quits and starts again (the File Manager) would give the
  five tries back each time if a wrong try could not be written. When the
  security file is damaged or unreadable, or /boot did not mount,
  `sec_tries_saved()` is 0 (until the PIN is entered in this run) and the File
  Manager treats the console as locked: it says "The security settings cannot
  be saved, so the PIN is not asked here." and does not offer the PIN prompt.
  The same when a save fails *later* in the run (a FAT card remounted
  read-only, a full partition): the wrong try that could not be written
  clears `sec_tries_saved()` (`fail_unsaved`), and the File Manager says
  the same words at once and never asks for the PIN again in that run (it
  stays in /share). Only the File Manager reads `sec_tries_saved()`; the
  frontend's own PIN pages are as they were.
- **No PIN set means no way out of /share.** `sec_pin_set()` is true for an
  unreadable security file too, so a damaged card does not open the system.
  A PIN line that does not decode makes the file unreadable: refused too.
- Wrong PINs and the cool-down are `security.c`'s: five tries, then a
  doubling wait, kept in the security file (`fail`, `fail_until`) and
  counted across programs (3.5): quitting and starting `x7-files` again
  does not give the tries back. The frontend, which stays alive under the
  app, reads the lines again before every PIN check and every save and
  after an app ends (`sec_refresh_fail()`), so neither program loses the
  other's tries.
- **The running system is read-only to it.** With the PIN the File Manager
  can open every folder, but not change what is not stored files: no
  write (delete, move, rename, new folder, copy into) in a folder that is
  on `proc`, `sysfs`, `devtmpfs`, `devpts`, `configfs`, `debugfs`,
  `tracefs`, `securityfs`, `cgroup`, `cgroup2` (and `pstore`, `bpf`,
  `mqueue`, `binfmt_misc`, `fusectl`, `efivarfs`, `selinuxfs`, `nsfs`) or
  on the tmpfs mounted at `/run` (the USB flag, pid files), and nothing is
  copied, moved or measured *from* them (a copy of `/proc/kcore` on the
  card). "On" is the folder's device as the kernel's mount table
  (`/proc/self/mountinfo`) names its file system type - not the path it
  was reached by, so a link or `..` changes nothing; the file system's
  magic number is asked only when the table cannot be read or does not
  know the device. A folder that cannot be looked at is refused. The
  refusal is in `fileops.c` itself (`FO_E_SYSFS`), so no caller can skip
  it, and the screen says why ("This is the console's live system, not
  stored files..."). Other tmpfs (`/tmp`, `/dev/shm`) are stored files.
- **A file system mounted read-only takes no write, and says so once.**
  The root (squashfs) is one: its mount table line says `ro`, in the
  mount's own options or in the superblock's after ` - ` (as
  `errors=remount-ro` puts `ro` there while the mount field stays `rw`),
  and `op_ok` in x7files.c shows "This folder is read-only" before
  anything starts, and `fileops.c` refuses with `FO_E_RDONLY` on its own
  (delete, move from or to, copy into, new folder, rename), with one
  error, never one Skip/Cancel question for every file of `/usr`. Size
  and copying *out* of it are reading and go on.
- **The boot partition (`/boot`, FAT, the one mounted there) can be
  changed, after a second warning**: "These files start the console. If you
  change them, it might not start any more. Go on?" (No is the default),
  for every write there; reading and copying out of it asks nothing.
- No shell, no `system()`, no `popen()`; links are never followed in a
  copy, move or delete (fd-relative operations with `O_NOFOLLOW`).
- A PC that holds the card (USB transfer) blocks writes inside `/share`.
### 4.2 The pages

Settings > Security (the PIN is needed to be here when child mode is on -
which is to say the parent has already entered it):

- **Set PIN** while there is none: the length first (4, 5 or 6; 4
  suggested), then the wheel twice (enter, then again to confirm). A PIN
  made here turns "Lock at start-up" on.
- **Change PIN / Remove PIN** once there is one (Change PIN's subtitle:
  "PIN, 4 digits", its own length). Change asks for the current PIN, then
  the length again; it keeps child mode, its lists and the start-up lock -
  the parent's rules are not a leftover of the old PIN. Remove first asks
  "Remove the PIN?" - "Child mode is turned off too, and the console no
  longer locks at start-up." (Cancel / Remove PIN) - then the PIN; the PIN,
  child mode and the start-up lock go together.
- **Lock at start-up**: a switch, active with or without a PIN. On without
  a PIN walks through Set PIN (length, enter, confirm): the lock is on once
  the PIN is confirmed; backing out leaves no PIN and the lock off. Off
  asks for the PIN: it opens the console at power-on, which is the PIN's to
  allow. On with a PIN does not ask: it only adds the lock (as turning
  child mode on asks no PIN), and the parent knows the PIN that undoes it.
  Off keeps the PIN, and child mode works with it as before. With it off and child
  mode off the console is as open as one without a PIN: whoever holds it
  can reach this page and change the rule and the lists (not the PIN, and
  not leave child mode - neither is possible without the PIN).
- **Child mode**: a switch. Turning it on without a PIN makes one first
  (length, enter, confirm), with "Lock at start-up" left off (3.4). Then,
  and whenever a PIN is already there, a question before it goes on: "Turn
  on child mode?" - "To leave child mode, press SELECT on the Games page
  and enter your PIN." (Turn on / Cancel; B cancels). Below it, always:
  - **Block selected / Allow selected**: two radio cards, with one line
    each explaining the rule (4.1). The rule is visible and settable with
    child mode off too: it is what child mode will do, and the parent
    sets it before turning child mode on.
  - **Allowed systems**: every system the card has, with a switch each,
    plus a search field like the Games page. A switch that is on means
    "this system is usable in child mode, with all its games". Off means
    the system is hidden (Block: blocked; Allow: not allowed). A system
    whose switch is off can still be on the Games page: with the child's
    favorites in it, and in Allow mode with a game that was allowed on its
    own; the review list shows exactly that. Switching a system off takes
    the marks of its favorites away (4.1).
  - **Allowed apps**: every `.app` the card has, with a switch each (the
    same switch meaning as the systems). The two built-in emulators are
    greyed, their switches off and inert, with "Not available in child
    mode" (4.1): the parent sees it here, with child mode off, before
    handing the console over. The review list does not show them.
  - **Allowed games**: the review list (4.3), grouped by system. A system
    there opens its games, with a switch each: **A** switches a game, **Y**
    marks it as one of the child's favorites or takes the mark away (4.1).
    A marked game has a star, and its switch is on. The line under the games
    says what the system is in child mode: "Visible", "Hidden", "Allowed",
    or "Only favorites" for a blocked system that shows with its marked
    games alone.
- **Play time**: Off, 30 min, 1 h, 1 h 30, 2 h, 3 h, and a row showing this
  round's usage ("1 h 12 m of the 2 h allowance played"). Under it, always:
  "Only time in games and apps counts" (5.1; the lock screen's own line
  asks a parent to unlock, 5.4). With the Developer options on the list
  ends with **1 min**, to try the limit out; it stays listed while it is
  the one set.
- Two short lines at the bottom: "Forgot the PIN?" and "Delete the
  security files in X7GAME/x7game on a PC." (3.6).

Per-game choices are made on these pages, not in a game's own options panel:
that panel stays about the game (its emulator, its cartridge colour).

The page is `pd_security` in `secpage.c`, and the Settings list opens it -
the "coming soon" placeholder is gone. It follows the Settings pages' look
(rows, switches, cards).

### 4.3 The review list ("what a child can use")

The list the parent needs is **everything** that ends up visible in child
mode, with the ability to remove any of it in place, whatever the mode. It
is built from the card and the lists together, not from the lists alone:

- Walk the systems the card has. For each, show it if
  `sec_system_visible(folder)`.
- Under a shown system, walk its games and show the ones that
  `sec_game_visible(folder, entry)` passes.
- **Apps** are a short list of their own at the top of the page: every
  `.app` the card has that `sec_app_visible(id)` passes.
- Each row has a **Remove** action (X, with the usual confirmation): it
  calls `sec_system_set(folder, 0)`, `sec_game_set(folder, entry, 0)` or
  `sec_app_set(id, 0)`, in the mode child mode currently uses. In Allow
  mode removing the last visible game of a system makes the system
  disappear with it, and removing the last app makes the Apps tab go.
- **Add** is the same page's other half: "Add systems" and "Add apps" (the
  full lists with switches, from 4.2) and "Add games" (pick a system, then
  its games, A to add, A again to remove). All of them write the same
  lists.
- Rows for entries that are **on the list but not on the card** (a game
  deleted after it was blocked, also when its folder stayed for the saves)
  are shown greyed at the end with the same
  Remove action, so a stale entry can be cleaned up; the module's
  `sec_list_count()` / `sec_list_item()` enumerate the stored entries for
  exactly this (`SEC_LIST_SYS`, `SEC_LIST_GAME`, `SEC_LIST_GAME_HIDDEN`,
  `SEC_LIST_APP`, `SEC_LIST_FAV`). A game that is both on a game list and a
  favorite has one row, and Remove takes both entries in one save.
  What Customization hides is on the card: it is never one of these rows,
  nor is a system whose games are all hidden (neither has a row at all until
  it is shown again).
- The list is capped by the card's own size (64 systems, 4096 entries per
  list); a name longer than 340 bytes is skipped rather than cut.

Because the review list is derived, it is always exact: what it shows is
what the Games page will show, including games added to an allowed system
since the parent last looked.

## 5. The play time allowance

### 5.1 What counts

**Only time in a game or an app.** The frontend is a launcher; the minutes
spent looking at the carousel are not what an allowance is about, and
counting them would make a child's saved game end while they are reading a
game's name. Counting starts when the emulator has been launched (`run_game`)
and stops when it exits. An app counts as well (it is screen time too).

Two stretches inside a game are **not play** and are not counted (the
owner's decision): **the in-game FN menu** while it is up, and **standby**
(x7-hwmon stops the game; the frontend sees it in `/run/x7-display.state`).
The frontend holds the count for them (`sec_play_hold()`): the play up to
the press or the standby counts, with any warning or the limit it reaches
- reaching the limit then means no menu, FN is dropped - and counting goes
on from where the game continues. Nothing can be dodged this way: the menu
and the standby only stop the clock, the banners and the limit still come
at the same played time, after the stay. A child who keeps the menu up
forever simply does not play. The Security page says it under the Play
time row: **"Only time in games and apps counts"**.

**Idle stops the count too** (the owner's decision). In a game or an app,
with no button pressed for 180 s (`SEC_IDLE_MS`) the count stops: it runs
exactly up to the last press plus 180 s - not up to the moment the stop is
noticed - and goes on from the next press. Every button counts as a press:
the D-pad and the sticks (as buttons), FN, VOL, POWER - any press of the
child's. The frontend feeds each press in (`sec_press()`), and the tick
counts up to `last press + 180 s` and no further, so a child who puts the
console down simply stops playing - and the banners and the limit, which
fire on played time, come later on the clock after the idle, exactly as
after a menu stay.

The count is `CLOCK_MONOTONIC` time (the frontend's `now_ms()`), in one
second ticks from the loop that already waits for the game. That loop is
also where the limit acts, so nothing has to be added to `x7-hwmon`: the
frontend is alive while a game runs (it forks and waits), and the emulator
is its child.

Two honest gaps:

- A game started **from the USB shell** (not through the frontend) is not
  counted, because no frontend is waiting on it.
- If the frontend is killed while a game runs, or the power is cut (POWER
  held 7 s, the battery pulled), the time since the last write (at most
  30 s) is lost. A restart picks the count up from the card and, in child
  mode, asks no PIN (3.4): a power cycle buys at most those 30 s, and
  costs a boot.

Counting and writing stop entirely when the allowance is off or child mode
is off, so an ordinary console never writes `playtime` at all.

### 5.2 The rule: the lock stays until the "New day"

The parent sets an **allowance** (30 min, 1 h, ...). Only time in games and
apps counts toward it (5.1: not the launcher, not the FN menu, not standby,
not idle). When it is used up the console **locks**: the Time's-up save and
exit happen (5.5), and the lock screen comes up. The lock **stays** (the
owner's decision): no waiting lifts it, no standby, no restart - a
powered-off console adds nothing, and a console that boots with the
allowance used up shows the same lock screen at once (3.4). Only the
parent lifts it: the PIN on that screen does not lift it by being there -
it opens the **"New day"** action instead, which resets the played counter
at once and starts a fresh allowance. The lock screen says plainly what
the child can verify: **"Ask a parent to unlock"** - there is no countdown
to wait out (5.4).

**No clock or date is used at all for this.** There is no "today", no
midnight reset and no day key in the file: the counter runs on the
monotonic clock the frontend passes in, so setting the date forward or
back changes nothing, and a console that was never given a date works
exactly like one that was.

One exception, and it is a different subsystem: the PIN's cool-down (3.5)
is a wall-clock time, because a cool-down a restart could clear would be
no cool-down at all. The play time never reads the wall clock.

### 5.3 Persistence

`played_ms` is kept in memory and written to `playtime` **every 30 s of
counting**, when a game starts and when it ends, at each warning and at the
limit, when the count is held (the in-game menu, standby), at a clean
shutdown. Child mode starts without a
PIN (3.4), so a hard power-off is the cheap way to try for more time; 30 s
is what it can gain, and each try costs a boot. The writes stay small: one
`playtime` of under 100 bytes, written whole (temp file, sync, rename), about
120 times an hour of play plus a few per game - nothing while no allowance
is in force. A reboot reloads the counter: a lock that was up when the
power went off is up again at once (the start-up shows the lock screen, no
PIN needed), with the play counted up to the last write - and the lock
stays until the parent's "New day". A round that completed stays completed.
A file from before the lock stopped lifting itself may still hold `rest_s`
and `rest_need_s`: they are parsed and ignored, and the next write drops
them. There is no way to
reset it but the parent's "New day", setting a new allowance, or deleting
the file on a PC.

### 5.4 Warnings

The tick reports `SEC_WARN_10` when ten minutes are left, `SEC_WARN_2` at
two minutes (each once per round), and `SEC_OVER` at zero.

- **On the frontend's pages**: a toast ("10 minutes of play time left"), the
  usual look.
- **In a game**: the frontend writes one line to the emulator's command
  FIFO (`/run/x7-emu.cmd`, the same channel the in-game menu and the
  volume/brightness pills use):

      X7_OSD timer <minutes left>

  The emulator (which already draws `X7_OSD volume|brightness <percent>`)
  draws a timer banner over the game for a few seconds and carries on;
  nothing is stopped, nothing is saved, and the game does not know it
  happened. `sec_play_banner()` builds the line from the tick's events
  (`10`, `2` - or `1` when a game starts with a minute or less left - and
  `0` at the limit), so the thresholds live in one place.
  A number of minutes is all the banner needs: no words to translate at
  the emulator.

**At zero**: the same line goes with 0, and the game is saved and closed as
5.5 describes - a state into the "Time's up" slot, a short wait, then
`SIGTERM` (which writes the saves and config and never skips the save: only
one is ever sent). Then the frontend returns to its own screen and shows
the **lock screen**: "Play time is over for today", the line "Ask a parent
to unlock", and "Enter the PIN to start a new day". B on that screen does
not leave it (there is nothing behind it).

The lock stays until the parent acts (5.2). The parent's PIN on that
screen does **not** lift it - being present is not a new round - it opens
the **"New day"** action instead, which resets the played counter at once
(5.2). Child mode starts without a PIN (3.4): when the allowance is used
up, the start-up goes straight to this lock
screen, with the play as it was last written.

### 5.5 Time's up: the save, the exit, and the resume

The lock must not cost the child their progress, and it must not let the
game keep running. So the exit is: save a state into a slot of its own, wait
for it to be on the card, then the clean exit - and the next start of that
game picks it up once.

**The slot is 10.** The in-game menu uses 1..9 and its quick save is slot
0, so 10 is the first number that belongs to nobody. RetroArch's command
channel takes 0..999 and names the file from `runloop_get_savestate_path()`
(so slot 10 is an ordinary numbered state); PCSX4All's channel takes 0..9
today, and its state files are `<disc id>.<n>.sav` - the number is already
free-form, so its parse cap becomes 99 (one line in its command channel;
the in-game menu keeps its 1..9). Neither emulator has an "auto" state, so
a numbered slot is the way.

**At the limit**, in `wait_game()` when the tick reports `SEC_OVER`:

1. write `X7_OSD timer 0` (5.4) - the timer banner;
2. work out the state path for slot 10 from the emulator's `state=`
   pattern (`/run/x7-emu.info`; in child mode it is under
   `/share/saves-child/...`, 6.2) with `x7emu_state_path(pattern, 10)`, and
   `unlink()` that one file - it is the dedicated slot, so "a file is
   there" then means "this save wrote it", and no user state is touched;
3. send `SAVE_STATE_SLOT 10` on the command FIFO;
4. each loop iteration (about twice a second) call
   `sec_wait_state(path, start, now_ms())`: 0 keep waiting, 1 the file is
   there, 2 five seconds passed. Leave when (1 and at least
   `SEC_LIMIT_BANNER_MS` (2 s) have passed, so the banner is seen) or on
   2. A save that does not confirm still exits: the child does not get to
   keep playing because the card was slow; it is logged, and the usual
   `SIGTERM` still flushes the in-game SRAM and the emulator's config;
5. on 1, `sec_resume_note(folder, entry, path)` - the record the next start
   reads;
6. `game_quit(&g)` (one SIGTERM: saves what it saves, then leaves), and the
   lock screen from 5.4.

Neither emulator finishes a save instantly: RetroArch's state task runs on
the next frame and PCSX4All writes beside the file and renames it when
complete, so the wait is a real one. 5 s is generous for a few hundred
kilobytes on X7DATA.

**Next start in child mode**, if `sec_resume_pending(folder, entry)`:

- In `start_game()` the launch stage already knows (the record is on the
  card, the game's folder and entry are at hand), so the toast
  "Continuing where you left off" goes up with the launch animation, before
  the emulator takes the screen.
- The load itself needs content up: in `wait_game()`, as soon as
  `/run/x7-emu.info` exists (the emulator writes it once its save folders
  and pattern are known), send `LOAD_STATE_SLOT 10` on the FIFO, then call
  `sec_resume_done(folder, entry)`. The record is cleared whether or not
  the emulator took the load: a state that cannot be read is not tried
  again every start, and the child lands in a new game instead of a loop.
- In the in-game menu's **Load** page the state shows as an extra row,
  **"Time's up"**, until it is overwritten (a later time's-up save replaces
  it; loading it in the menu is allowed like any other state).

The record lives in the playtime file (`resume_folder`, `resume_entry`,
`resume_state`), so it survives a restart; it is cleared when the state is
loaded, when the file is gone (deleted in Storage or by the menu), or when
a new time's-up save replaces it. While child mode is off the record is
ignored (the parent's session never loads the child's state) but kept, so
the child picks it up when child mode comes back. The whole thing only
ever happens in child mode, because only child mode has a limit.

This is a convenience, not a rescue: if the card is full or pulled, the
state is not written, the game still exits, and the child starts fresh
next time (the SRAM saves the emulator flushed are still there).

**A power cut during the save's wait** (the 5 s of step 4): the limit is
already on the card - reaching it writes `playtime` at once - so the next
start is the lock screen, the allowance used up. The record of step 5 is
written only once the state file is there; cut before that, there is no
record, and the next start of the game is a fresh one (the state, if the
emulator got it written, still shows as the Load page's "Time's up" row).
No record ever points at a state that was not there.

## 6. Saves in child mode

Child mode uses **its own saves and save states for every game, starting
fresh**. The parent's saves are never read and never written while child
mode is on, and a child's progress never lands in the parent's files: a
child cannot overwrite a parent's late-game state by pressing Save, and a
parent cannot lose the child's progress by loading their own.

### 6.1 One switch, in the environment

The frontend has one fact to pass down: `sec_save_profile()` returns
`"child"` while child mode is on and `""` otherwise. `launch_play.c` puts it in
the game's environment, next to the existing `X7_EXTERNAL_MENU=1`:

```c
	setenv("X7_SAVE_PROFILE", sec_save_profile(), 1);
```

`x7-launch` reads it once and turns it into directories. Nothing in the
emulator is patched: both already take their save locations from
configuration or environment.

### 6.2 The folders

`/share/saves-child/` mirrors the normal layout one level down:

| What | Normal | Child mode |
|---|---|---|
| RetroArch battery saves | `/share/saves` | `/share/saves-child` |
| RetroArch save states | `/share/saves` | `/share/saves-child` |
| RetroArch screenshots | `/share/screenshots` | `/share/saves-child/screenshots` |
| PCSX4All memory cards | `/share/saves/psx/memcards` | `/share/saves-child/psx/memcards` |
| PCSX4All save states | `/share/saves/psx/states` | `/share/saves-child/psx/states` |

How `x7-launch` gets there:

- **RetroArch** takes `savefile_directory`, `savestate_directory` and
  `screenshot_directory` from its config. `x7-launch` writes the three lines
  for the child profile to `/run/x7-profile.cfg` (RAM) and passes it after
  the fixed append config, as
  `--appendconfig "/usr/share/x7game/retroarch-fixed.cfg|/run/x7-profile.cfg"`
  (RetroArch loads `|`-separated files in order, so the profile's values
  win; the fixed file stays read-only and is used alone for normal
  launches):

      savefile_directory = "/share/saves-child"
      savestate_directory = "/share/saves-child"
      screenshot_directory = "/share/saves-child/screenshots"

- **PCSX4All** already reads `PCSX4ALL_SAVE_DIR` (its default is
  `/share/saves/psx`), with `memcards/` and `states/` under it:

      PCSX4ALL_SAVE_DIR=/share/saves-child/psx

- The directories are made (`mkdir -p`) before the emulator starts, the
  same way the normal ones are. With X7DATA missing they go under
  `/tmp/x7-system/saves-child` like every other save.

Everything else stays shared: BIOS, cheats, the emulator config, the game
list, and the cartridge labels. Only saves, states and screenshots move.

### 6.3 What the frontend shows

- The **FN menu** needs nothing new. It reads the emulator's save-state
  pattern from `/run/x7-emu.info`, and that pattern is built from the
  savestate directory the emulator was given, so Save/Load, the slot list
  and the quick save (slot 0) all point into the child folders in child
  mode. The dates it shows are the child's files' dates.
- **Storage** counts `/share/saves-child` as a "Child mode" row inside the
  Saves category (a sub-total, not a new top-level category). The row
  opens a drill-down like the other save rows:
  - the child's saves **by game**, the most first. X on a game gives
    **"Delete its saves"** and **"Delete its save states"**, the child's
    copies only;
  - A on a game lists its files: its saves, then its states **newest
    first**. A "Time's up" state (5.5) is just one of them. Each file can be
    deleted on its own, and a state takes its picture with it;
  - "Saves of no game": the child's screenshots and the saves that match no
    game, counted and shown;
  - at the end, **"Delete all child mode saves"**, with a confirmation that
    names the file count and the size. It deletes every file under
    `/share/saves-child` (saves, states, screenshots). The folder itself
    stays, and the folders in it go once they are empty (`x7-launch`
    makes them again before the next child-mode game).

  Every one of these deletes only ever touches `/share/saves-child`. They
  never follow or remove a link, and they refuse a `saves-child` that is
  itself a link. They are the parent's: Storage is inside Settings, which
  child mode hides, and the delete actions also refuse while
  `sec_child_on()` is true.
- **Deleting a game** (Storage or the Game page, with or without its saves)
  keeps every save, the parent's and the child's alike: the game's own
  "Delete the game, saves and states" removes the parent's saves and states
  only. The child's copies of a game go from Storage › Saves › Child mode.

### 6.4 Leaving child mode

Nothing is merged and nothing is deleted. Turning child mode off switches
the profile back to `""`; the next game reads and writes the parent's
files, and `/share/saves-child` stays on the card (visible in Storage, and
in a PC's file manager) for the next time child mode is on. A parent who
wants that space back uses Storage › Saves › Child mode: a game's saves
or states, a single file, or "Delete all child mode saves" (a PC works
too). When the "Time's up" state (5.5) is among the files deleted,
Storage clears its resume record (`sec_resume_done()`), so the child's
next start of that game is a fresh one rather than a wait for a missing
state. Turning child mode on again resumes whatever child saves are
still there.

This is not a security boundary: the child's files are ordinary files on
the same card, and a game the parent plays in normal mode *could* be given
the child folder by editing the config by hand. It is there so the two
people using the console do not step on each other's progress, which is
what the rest of child mode is for too.

## 7. No change to x7-hwmon

None is needed, and none was made. The frontend is the parent of the game
and is waiting on it in `wait_game()`; that loop already ticks, already
watches the buttons for FN, and can already stop the game cleanly
(`game_quit()`), so it is the natural owner of the count and of the limit's
action. `x7-hwmon` still owns everything it owns today (buttons, backlight,
idle timers, power-off) and neither knows nor needs to know about child
mode.

## 8. Files, exactly

`/boot/x7game/security` (all lines optional; a missing file is "no PIN,
child mode off, no limit"):

```
version=2
has_end=1
pin_len=4
pin_iters=20000
pin_salt=00112233445566778899aabbccddeeff
pin_hash=<64 hex>
fail=0
fail_until=0
child=0
mode=block
boot_lock=1
limit_min=120
block_sys=nes
block_sys=snes
block_game=nes/Super Mario Bros.nes
block_game=psx/Final Fantasy, Disc 1/cue.cue
allow_sys=gb
allow_game=psx/Metal Gear Solid.cue
allow_hide_game=gb/Zelda.gb
fav_game=psx/Rayman.chd
block_app=retroarch
allow_app=pcsx4all
end=1
```

- The order above is the write order: scalars first, lists last, then
  `end=1`. A file that says `has_end=1` and lacks `end=1` was cut short and
  is not used (2): a list cut off would otherwise read as a shorter list.
- rc1 and rc2 wrote `version=1` and neither line. Their files stay valid and
  become version 2 at the next save, not at start-up. Both read a version 2
  file (they skip the lines they do not know). If one of them saves it again
  it keeps `version=2` and drops `has_end` and `end`, which is why the rule
  hangs on `has_end`, not on the number.
- `child` is 1 or 0; any other value that is not empty counts as child mode.
- `mode` is `block` or `allow`; each mode writes only its own list keys
  (`fav_game` belongs to both).
- `boot_lock` is the "Lock at start-up" switch (3.4): 1 or 0, meaningful
  only with a PIN. A file without it reads as 1 when it has a PIN (the rule
  before the switch existed).
- `block_sys` / `allow_sys` values are `/share/roms` folder names.
- `*_game` values are `<folder>/<entry>`, where entry is the game's file
  name or, for a game in a sub-folder, the sub-folder's name - the same key
  the gamelist uses. A game inside a folder that only sorts games (a
  category, USER-GUIDE.md "Sorting games into folders") has its path below
  the system's folder as the entry, folders and all (`psx/Platformers/
  Rayman.chd`, `psx/Platformers/Tomb Raider`); the key of a game at the top
  level is unchanged. A key longer than 255 bytes is not listed (the game is
  skipped at the scan, which counts it).
  An entry for a folder **covers everything below it**: `block_game=psx/
  Metal Gear Solid` (the key the parent made when the folder was one game)
  still blocks the discs once the folder became a category, and
  `block_game=psx/Platformers` blocks every game in `Platformers` at any
  depth. The check looks for the key itself, then for each parent of it
  (`a/b/c.chd`: `a/b/c.chd`, `a/b`, `a`; at most four lookups, the system
  level is not one). In allow mode the order is: a `hide` entry on the game
  or on any parent hides it, then `allow_sys`, then an `allow_game` entry
  on the game or a parent shows it; what no entry names is hidden. A
  list that cannot be read, or a key that does not fit, is hidden, never
  shown. (`allow_game=psx/Metal Gear Solid` therefore allows every disc in
  it, wider than "the one the old scan started"; hide a disc to take it
  out.)
  On the Security page a system's games list shows such an entry as a row of
  its own, "<folder> (all games)" (a stored entry that is a folder, not a
  game, and has games below it on the card): X removes it. Switching a game
  on that such an entry covers takes the entry apart: each other game it
  covered gets an entry of its own (a block in Block mode, a hide in Allow
  mode when the system or a parent is allowed), then the folder's entry
  goes, and the game is on. Those other games keep their favorite marks. An
  `allow_game` entry of a folder hides nothing and stays as it is.
- `fav_game` values are the child's favorites (4.1), written like `*_game`
  values, but each is that one game: a folder's key covers nothing. New in
  0.6.0-rc3. An older version skips these lines, and drops them when it
  saves the file.
- `block_app` / `allow_app` values are app ids (the `<id>` of
  `Exec=x7-launch --app <id>`, or the `.app` file's name without its
  extension).
- `fail` is the count of wrong tries since the last right PIN: five start
  the cool-down, and its level comes from the same number (3.5), so a
  restart or another program does not restore the tries. A file without
  the line is a count of 0. `fail_until` is a wall time and is written
  only when the clock is set.
- `limit_min` is 0 (off) or 1..1440; the Settings page offers 0, 30, 60,
  90, 120 and 180 minutes, and 1 with the Developer options on.

`/boot/x7game/playtime`:

```
played_s=1234
resume_folder=nes
resume_entry=Super Mario Bros.nes
resume_state=/share/saves-child/nes/Super Mario Bros.state10
```

`played_s` is the seconds played this round. A whole second,
capped at a year's worth on reading (a number past it is not valid, 3.6).
The three `resume_` lines are the time's-up state waiting for its one
resume (5.5); they are absent when there is none. A file from before the
lock stopped lifting itself may still hold `rest_s` and `rest_need_s`:
they are parsed and ignored (5.3), and the next write drops them.

`/run/x7-boot.state` (a RAM file, not on the card; written by `S00x7boot`):

```
ok
```

or `mount-failed`. `sec_init()` reads it before `security` (2, "How the code
knows the partition is there"); a file that is not one of the two is treated
as the mount having failed.

## 9. Code and its API

`security.h` is the whole interface; there is no drawing or pad reading in
it:

- read/write the state: `sec_init()`, `sec_pin_set()`, `sec_child_on()`,
  `sec_set_pin()`, `sec_remove_pin()`, `sec_verify_pin()`, `sec_wait_s()`,
  `sec_tries_left()`, `sec_pin_valid()`, `sec_pin_len()`
- what is shown: `sec_settings_allowed()`, `sec_native_menu_allowed()`,
  `sec_system_visible(folder)`, `sec_game_visible(folder, entry)`,
  `sec_app_visible(id)`, `sec_save_profile()`
- child mode's lists: `sec_mode()`, `sec_mode_set()`,
  `sec_system_rule()/sec_system_set()`, `sec_game_rule()/sec_game_set()`,
  `sec_game_list_off()`, `sec_game_fav()/sec_game_fav_set()`,
  `sec_app_rule()/sec_app_set()`, `sec_list_count()/sec_list_item()`,
  `sec_list_remove()`, `sec_child_set()`
- play time: `sec_limit_min()`, `sec_limit_set()`,
  `sec_play_start()/sec_play_tick()/sec_play_stop()`, `sec_play_hold()`,
  `sec_press()`, `sec_play_left_s()`,
  `sec_limit_locked()`, `sec_play_used_s()`,
  `sec_new_day()`, `sec_play_flush()`, `sec_play_banner()`
- time's up (5.5; the slot and its file: `X7EMU_LIMIT_SLOT`,
  `x7emu_state_path()` of `common/x7emu.h`): `sec_wait_state()`,
  `sec_resume_note()`, `sec_resume_pending()`, `sec_resume_state()`,
  `sec_resume_done()`
- the KDF, exposed for the test vectors: `sec_sha256*()`,
  `sec_hmac_sha256()`, `sec_pbkdf2_sha256()`
- the tests' clock and view: `sec_clock_override()`, `sec_test_writable()`

### 9.1 The hooks the pages need (existing files, not changed here)

`Makefile`: add `security.c` to `SOURCES`, `security.h` to `HEADERS`, and

```make
security.o: security.c security.h
```

`app.h`: one more state,

```c
	ST_LOCK,	/* the PIN wheel before anything else */
```

`main.c`: `#include "security.h"`, then after `i18n_boot()` and before the
dirty check / `load_games()`:

```c
	sec_init();
	if (sec_pin_set())
		state = ST_LOCK;
```

and in `handle_key()`, before anything else:

```c
	if (state == ST_LOCK) {
		lock_key(k);		/* the wheel; on success:
					 * state = ST_HOME; load_games(); */
		return;
	}
```

`nav.c`: the tab switch must skip what is hidden. In `switch_tab()` and in
`nav_key()`'s L1/R1 handling, step over a tab the mode hides:

```c
	if (!sec_settings_allowed() && to == TAB_SETTINGS)
		to = (to + dir + TAB_COUNT) % TAB_COUNT;	/* one more step */
	if (!apps_any_visible() && to == TAB_APPS)
		to = (to + dir + TAB_COUNT) % TAB_COUNT;
```

`apps.c`: add `apps_any_visible()` (walk `apps[]`, 0 when none passes
`sec_app_visible(app_id)`), and in the grid skip a tile the mode hides:

```c
	if (!sec_app_visible(id))
		continue;
```

`games.c` callers (Home's system list and a system's game list): skip what
the mode hides when the lists are filled:

```c
	if (!sec_system_visible(games_get(i)->folder))
		continue;
	...
	if (!sec_game_visible(s->folder, entry))
		continue;
```

`launch.c`: refuse to start a game or an app, and count the time
(`launch_play.c`). In
`exec_game()` and `exec_app()`, beside `X7_EXTERNAL_MENU=1`:

```c
	setenv("X7_SAVE_PROFILE", sec_save_profile(), 1);
```

In `start_game()` / `start_app()`:

```c
	if (sec_limit_locked() || !sec_game_visible(s->folder, entry)) {
		set_toast(T("Play time is over for today."));
		return;
	}
```

in `wait_game()`: start the count before the loop, tick it in the loop (it
runs about twice a second), stop it after, and send the banner line on the
same FIFO the in-game menu uses:

```c
	static char line[48];

	sec_play_start(now_ms());
	for (;;) {
		int events;
		...
		events = sec_play_tick(now_ms());
		if (sec_play_banner(line, sizeof(line), events))
			write_to_emu_fifo(line);	/* already whole lines */
		if (events & SEC_OVER)
			limit_save_and_exit(&g, folder, entry);
		/* the resume needs content up (5.5) */
		if (!resumed && emu_info_ready()) {
			if (sec_resume_pending(folder, entry)) {
				x7emu_state_path(line, sizeof(line),
						 state_pattern,
						 X7EMU_LIMIT_SLOT);
				write_to_emu_fifo("LOAD_STATE_SLOT 10\n");
			}
			sec_resume_done(folder, entry);
			resumed = 1;
		}
		...
	}
	sec_play_stop(now_ms());
```

(`state_pattern` is the `state=` line of `/run/x7-emu.info`; "the info is
ready" is just that file being there with a `state=` line. The load goes
out once per launch.)

The 5.5 sequence, `limit_save_and_exit()` in this sketch, is `limit_reached()`
and `limit_wait()` in `launch_play.c`. It needs about this:

```c
	static char path[RESUME_PATH_MAX];

	x7emu_state_path(path, sizeof(path), state_pattern,
			 X7EMU_LIMIT_SLOT);
	unlink(path);				/* the dedicated slot only */
	write_to_emu_fifo("SAVE_STATE_SLOT 10\n");
	start = now_ms();
	for (;;) {
		r = sec_wait_state(path, start, now_ms());
		if (r == 1 && now_ms() - start >= SEC_LIMIT_BANNER_MS)
			break;			/* the banner was seen */
		if (r == 2) {
			fprintf(stderr, "x7-frontend: the time's-up "
				"state did not appear\n");
			break;			/* out anyway */
		}
		nap the loop as usual;
	}
	if (r == 1)
		sec_resume_note(folder, entry, path);
	game_quit(&g);
```

and in `start_game()`, before the launch stage, for the toast:

```c
	if (sec_resume_pending(s->folder, entry))
		set_toast(T("Continuing where you left off"));
```

`ingame.c`: draw the *Native Menu* row only when
`sec_native_menu_allowed()` (the file browser the Apps tab no longer is),
and in its Load page add the slot 10 row when that file exists:

```c
	/* the time's-up state has its own row in Load */
	if (m->page == PAGE_LOAD && state_file_ok(X7EMU_LIMIT_SLOT))
		row with T("Time's up"), loading it as LOAD_STATE_SLOT 10
```

`x7-launch` (the shell script): read `X7_SAVE_PROFILE` after the emulator
name is known, and for `child`

- RetroArch: build the append config under `/run` (the fixed file plus
  `savefile_directory`, `savestate_directory`,
  `screenshot_directory` = `/share/saves-child[/screenshots]`) and pass
  that as `--appendconfig`;
- PCSX4All: `PCSX4ALL_SAVE_DIR=/share/saves-child/psx` in its environment;
- `mkdir -p` the folders first (`/tmp/x7-system/saves-child...` when
  `/share` is not mounted), next to where it already makes
  `/share/saves`.

`storscan` / the Storage page and the game-delete dialog: the Saves
category adds a "Saves (child)" sub-total from `/share/saves-child`, and
the delete confirmation's extra line removes the same base names there
(6.3). No security API is involved; the path is fixed.

`secpage.c`: the page described in 4.2 - done (G5). The `setpages.c`
placeholder is gone; the Settings list opens `pd_security` from
`secpage.c`.

## 10. Open questions for the owner

1. **Console time counting toward the allowance too** (not only games and
   apps). The allowance deliberately counts only play - and not even all
   of it: the FN menu, standby and idle do not count (5.1) - because the
   launcher is not what an allowance is for. Say the word if the whole
   console should count.
2. **"Start from all systems"** for the first switch to Allow selected:
   wanted, or is an empty list and a bit of ticking fine?

## 11. The remote control over the USB cable (x7-remoted)

The PC remote view and control (docs/REMOTE-PLAN.md) is a second way in,
and it is **root-equivalent**: it presses the console's buttons. Whoever
drives the pad drives the console - START on the play-time lock screen,
the PIN wheel's digits, the child-mode exit panel. Treat it everywhere
below as the USB shell's equal, because it is.

**One switch, the shell's.** There is no separate remote option: the
daemon runs exactly while `x7-devopts usb_shell` says on and child mode
says off. That is off by default (a missing or invalid devopts line is
off, 1); turning it on asks for the PIN, setting a first PIN or turning
child mode on closes it, and turning it back on asks again - everything
1 says about the shell's switch applies to this unchanged, because it is
the same switch. One knob, one document.

**Refused in child mode, twice, failing closed.** The daemon keeps the
shell's `child_mode()` reading in C: any `child=` other than empty or 0
is child mode, and a file that is not a plain readable file, one that is
empty or has `pin_` lines without a whole salt and hash (2), or that
cannot be parsed, counts as child mode too (a `security.tmp` a crash left
in its place is read for its `child=`) - and a devopts check that fails for any reason counts
as off. A PC that connects while child mode is on gets no session. The
gate is re-read every 30 s and whenever `x7-usb-shell apply` wakes the
daemon (SIGUSR1, the same wake the shell's waiting instance gets), so a
switch change closes an open listener within seconds and drops its
client; the shell's session-end (`apply`, and the watcher backstop) ends
the remote client with it. The PC-side scripts fail closed the same way:
no banner, no session, and a connection that ends makes the viewer
release every button it held before anything else.

**Unreachable from apps and ports.** The daemon listens on 10.77.0.2:5001
bound to usb0 only, and accepts a connection only from the PC's 10.77.0.1
- nothing on another interface reaches it, and nothing inside the
sandboxed apps does either (their network namespace has no route to
10.77.0.2, and /run has no daemon socket to find). There is no socket or
FIFO for the daemon: the only way in is the cable's network.

**Seen while it works.** The daemon writes `/run/x7-remote.state`
holding exactly `off`, `listening` or `connected`; the state file holds
no client address. The frontend draws a small dot in the header's
corner while it says `connected` - a person holding the console can see
the cable is watching. The dot is the frontend's only (1: over a game,
the console's own picture covers it in v1).

**No remote session sits in counted time.** The injected pad is a raw
device like the real one, so an injected press feeds `sec_press()`
exactly as a physical press does (5.1). But remote control is refused
in child mode - the gate never opens there (above) - so no remote
session sits in counted time and no injected press can land in one.
A remote launch is likewise uncounted: it is the daemon's TCP LAUNCH
running `x7-launch`, and the frontend does not start it - the same
exemption a game started from the shell has (5.1).

**What it still does not stop** (the same honesty as 1): the cable's
owner is a parent's PC; the gate's threat model is a child or a guest
with the console, and the card remains the master key.

## 12. "Use USB to": Transfer files and Charge only

The OTG port can give a computer X7DATA as a USB drive. This is a physical
action: someone has to hold the console, connect the cable and answer the
dialog. The dialog comes up only on Home, with no panel, game or other page
open. The start-up PIN lock (3.4) owns the screen before Home: the dialog is
not asked behind it, and nothing is shown or said while the lock is up.

**What Transfer files exposes.** X7DATA - games, saves, BIOS, music and
photos - is unmounted here and handed to the computer as a drive (Windows,
macOS, Linux, no drivers). Only X7DATA: X7GAME, which holds the security
file and the PIN hash (2), is never offered. While the computer has it the
console cannot use it. Whoever can reach Home and connect the cable can
read, copy or change everything in X7DATA this way, but the lock files are
not among it. That is the same honesty as 1: the cable's owner is not what
this is meant to stop, and the card remains the master key. A drive the
computer did not close cleanly is offered the usual X7DATA check and repair
when the console takes it back (USER-GUIDE.md, "X7DATA was not closed
cleanly").

**Child mode.** Transfer files never runs in child mode. The dialog does
not appear there and the start is refused. Turning child mode on while a
transfer is up ends the transfer and brings X7DATA back. This is the same
fail-closed rule the USB shell and the remote follow (1, 11).

**Charge only.** For this cable connection the USB debug shell, its USB
network and the remote control stay off even when the developer option is
on (1, 11). The setting itself is not changed; unplugging the cable ends
it. Set as **When connected to a computer > Charge only** it is mirrored
on the boot partition (`usb_connect=charge` in `x7game/devopts`) and keeps
the shell and network off from boot. **Ask** and the other standing values
(`files`, `debug`, or a missing line) leave the shell and network following
the USB debug shell switch, as before; a per-cable **Charge only** stays
off until the cable is out (`/run/x7-usb-charge`). An unknown `usb_connect`
value fails closed like `charge`.

## 13. Ports: what a launcher-script port sees and can write

A port is code from the card, run as `apps` (uid and gid 1000, never as
root), in the box of `x7-sandbox` (PORTS-PLAN.md, "The launcher and the
box"). A port with a `config.json` sees and writes its own folder and its
save folder, and nothing else of the card. A **launcher script**
(`roms/ports/<Name>.sh` with no `config.json` of its own: PORTS-PLAN.md,
"Launcher scripts") has no folder of its own, and the TreeFrogUI card it
expects is a view of more of the card, so what it can reach is written down
here:

* **Writes:** only its own `sdcard` folder inside its own save folder
  (`saves/ports/<id>.sh/sdcard`, of the child's profile in child mode),
  which is `/mnt/sdcard` in the box, and that save folder itself (the same
  files at their real path). Both are `nosuid,nodev,noexec`. The box's own
  4 MiB `/tmp` (the only place a script can run a program it wrote). Nothing
  of the games, the other ports, `saves` of another port, `bios`, `system`,
  `/boot` or the system.
* **Reads:** every game and every port's files (`/share/roms`, read-only at
  `/mnt/sdcard/roms`, not recursive, `nosuid,nodev`). Not `saves` (the
  other ports' and the games'), `bios`, `system` or `/boot` (the PIN
  hash and the security file).
  A launcher script in child mode is a port of the system `ports` like any
  other: blocked or allowed by `ports/<id>.sh`.
* **The mount points** (`roms`, `cubegm` and its two files) are inside the
  folder the port can write, so the port can leave anything there before
  the next start. Root makes them without following a link (nothing is made
  where a link points), removes a wrong kind only when it is an empty file
  or folder and moves anything else aside as `<name>.x7-old` (never
  deleting or replacing anything, a link moved as a link), and mounts through
  the descriptor of what it opened: a path the port changed afterwards is
  never mounted, and what a port leaves there by accident cannot keep it from
  starting again. A port that deliberately fills every aside name
  (`<name>.x7-old` ... `.x7-old9`) next to a wrong entry blocks only its own
  start, with the reason in the log, and nothing else.
* **The script itself** is read-only in the box and is checked at the start
  (a plain file, at most 64 KiB, not a link; its id is recomputed, and the
  `x7-sandbox` that runs it takes no argument, folder, setting or private
  folder from outside). Its working directory and `HOME` are the card's.
* **No `LD_PRELOAD`, and a daemon of ours:** the button word is served by
  `cubevol`, a program of the image run as the same unprivileged user, a
  segment of the box's own IPC namespace (no segment of the system's is
  there).
  `cubevol` is a subreaper: it stays until what the script started has
  ended after an Exit Game (a request from the console, not a signal the
  script sends it), so a port can save; the console's SIGKILL, a few seconds
  after the SIGTERM, ends everything that does not.
* **The same as every port:** the namespaces, the seccomp filter (no
  `setsid`/`setpgid`), no network, a read-only `/sys`, the virtual pad only,
  the frontend's Exit Game and SIGKILL, and nothing of the console's lock
  files.

**What it does not stop** (the same honesty as 1): a script port can read any
game or other port's files on the card (they are not secret) and fill the
card's free space through its own save folder.