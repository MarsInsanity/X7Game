# X7 Game app platform

Status: design and research, round 1. Built so far: `x7-sandbox`, `x7-launch --userapp`,
the `apps` user and the X7DATA mount options (section 2.7 says what they do exactly and
where they differ from this design), and the frontend side: the Apps tab scans
`/share/apps/*/app.conf` and launches with `x7-launch --userapp <id>`, the first-run
permission prompt writes `/boot/x7game/apps/<id>.perms` (section 5 says what Settings >
Apps does today). Sections marked **not researched yet** were cut short on purpose;
they are listed in section 10.

Rules that apply to the code this leads to: docs/FRONTEND-HANDOFF.md section 1 (the
owner decides design, GPL-3.0+, no attribution lines, GitHub Actions builds it), C
gnu11 in kernel style with tabs, new code in its own module, never grow main.c.

This document replaces nothing: docs/APPS.md stays the description of the Apps tab and
of the two built-in apps (`/usr/share/x7game/apps/*.app`, `x7-launch --app`).

---

## 0. What exists today (the ground this stands on)

| Piece | File | What matters for apps |
|---|---|---|
| Entries | `/usr/share/x7game/apps/*.app`, read by `apps.c` | `Name`/`Icon`/`Exec`/`Order`, Key=Value, no C table; `Exec` is split on whitespace and appended to `/usr/bin/x7-launch`; icons are build-time masks in `icons_data.h` |
| Launcher | `x7-launch` | `--app retroarch\|pcsx4all` only, refuses while an emulator runs, writes `/run/x7-emu.app` and the command FIFO `/run/x7-emu.cmd`, `X7_EXTERNAL_MENU=1` |
| Frontend while an app runs | `launch_apps.c` (`run_app()`) | frees models/lists/gfx, `fb_release()` (keeps `KD_GRAPHICS` and the last frame, drops the fds), `input_close()`, fork, `wait_game()` watches the raw pad for FN, then `fb_open()` |
| In-app FN menu | `ingame.c` | `game_stop()` SIGSTOPs the child (`:223-250`), `fb_overlay_open()` reads the live page (`fb.c:447`), the menu draws into `gfx_hi` and `fb_overlay_show()` puts it back (`:913`), `SIGCONT` on leave |
| Palette | `theme.h` | `C_BG C_INK C_INK2 C_INK3 C_SURFACE C_ACCENT C_FILL C_ONACC C_SEL C_PANEL C_BORDER`, light and dark |
| Text | `gfx.c` + `font_roboto.h` + `cjkfont.c` + `i18n.c` | 640x480 RGB565, `gfx_text*`, `T()`/`N_()` |
| Keyboard | `kbd.c` | `kbd_open/kbd_key/kbd_draw`, 413 lines, self-contained but pulls `ripple.c`, `lift.c` |
| Child mode | `security.c/h` | `sec_app_visible/sec_app_rule/sec_app_set(id)`, PIN, Block/Allow lists |
| Settings | `sysconf.c` | `/share/system/x7-settings.cfg`, Key=Value, comments and unknown keys preserved |

Sizes that matter: `gfx.c` is the only drawing file that depends on nothing but the
fonts (`#include "gfx.h"`, `cjkfont.h`, `font_roboto.h`). `fb.c` and `input.c` pull
`games.h`/`toast.h` for one or two symbols each — that is the work item for `libx7ui`.

---

## 1. Layout, manifest, install, data

### 1.1 Decision: one folder per app, manifest in Key=Value

```
X7DATA/apps/<id>/
    app.conf            the manifest (Key=Value, same parser style as .app)
    run.sh              or bin/<name>; the entry point
    icon.x7i            optional themed icon (one-colour mask)
    icon.x7c            optional full-colour icon
    ...
X7DATA/appdata/<id>/    the app's own writable home (never inside apps/)
```

`X7DATA` is `/share` (`S05x7data:16`). The app id is the folder name:
`[a-z][a-z0-9._-]{0,30}`, no uppercase, no leading dot, no `..`. A folder whose name
or manifest is invalid is skipped and its reason logged; it never breaks the tab.

**Why Key=Value, not JSON/INI.** The `.app` reader in `apps.c:93-166` is 70 lines and
already handles comments, CRLF, unknown keys and bad lines; a third format would need a
parser and a second set of rules for the same job, on a console where every byte of
code is read by a human. It is also the format the owner's Settings and Security files
already use, so a user who edits one file can edit the others. JSON is rejected (parser,
error messages, no comments); INI sections buy nothing that a `Key.` prefix does not.

### 1.2 Manifest fields

| Key | Required | Meaning |
|---|---|---|
| `Id` | yes | must equal the folder name; a mismatch is a skip (a copied folder renamed on a PC still works if the manifest agrees) |
| `Name` | yes | label, 1..64 bytes UTF-8 |
| `Name.<lang>` | no | `Name.pt-BR=Jogo`; `<lang>` is an `i18n_id()` (`en pt-BR zh-CN ru de it fr es ja ar id tl vi th cnr uk`) |
| `Version` | no | free text, shown in Settings > Apps (usually `1.2`) |
| `Author` | no | free text, shown on the info page and in the root prompt |
| `Description` | no | up to 400 bytes, shown on the info page |
| `Description.<lang>` | no | as `Name.<lang>` |
| `Entry` | yes | relative path inside the folder (`run.sh`, `bin/game`); rejected if it is absolute, contains `..`, or is a symlink |
| `Args` | no | 0..4 arguments, split on whitespace, appended to `Entry` |
| `Type` | no | `sh` or `bin`; omitted: `sh` when `Entry` starts with `#!`, else `bin`. Only used for the icon hint and the docs |
| `Icon` | no | stem of `icon.x7i` (themed mask); missing → the tile's first letter, as today |
| `IconColor` | no | stem of `icon.x7c` (full colour); wins over `Icon` when present and readable |
| `Category` | no | `Game`, `Utility`, `Media`, `Other`; only groups the Settings list later |
| `Permissions` | no | comma-separated list, section 2.3 |
| `Root` | no | `ask` (the app would like root); anything else: no |
| `MinVersion` | no | an X7 Game version; newer than the image → the tile is shown greyed with "Needs a newer X7 Game" and does not start |
| `Order` | no | as today (`apps.c:135-141`) |

Hard caps: `app.conf` ≤ 8 KiB, `Entry` ≤ 120 bytes, no key longer than 32 bytes, one
line per value (no continuations). Anything over is a skip with a log line, the same
policy as `apps.c`.

### 1.3 Icon format: our own, because there is no image decoder

The frontend has **no PNG/JPEG decoder**; icons arrive as masks baked at build time
(`icons.h`: "alpha masks rendered at build time"; `assets/icons/mkicons.py` rasterises
the SVGs into `icons_data.h`). A user app cannot have its PNG decoded on the console
without adding a decoder (~30-50 KiB and CPU work at every Apps-tab draw), so the
manifest points at two small files of our own:

```
icon.x7i:  "X7I1" | u16 w | u16 h | w*h bytes, 8-bit coverage, row-major
icon.x7c:  "X7C1" | u16 w | u16 h | w*h u16 LE, RGB565, row-major
```

Sizes allowed: 32, 48, 64 px (the tile draws 64, a list row 48, a Settings row 32;
the nearest one is scaled by the existing `icon_draw()` path or by a 2x nearest blit —
decide with the owner, the 3D-free approach is nearest). Max 64x64 = 4 KiB mask,
8 KiB colour: trivial to read, and the whole read costs one `open`+`read`.

Themed icon: the mask is blended in `C_ACCENT` on a `C_SURFACE` rounded square, exactly
like `draw_tile()` today (`apps.c:320-325`), so light/dark and the accent come for free.
Full-colour icon: drawn as-is on the same square. The tinting is *not* a runtime
recolour of the colour icon; Android's "themed icons" equivalent is the mask file.

Author tool (host side, in `tools/apps/`): `mkicon.py in.png|in.svg out.x7i [--colour
out.x7c]`, reusing `assets/icons/mkicons.py`'s SVG path rasteriser and a 30-line PNG
reader via Pillow on the PC only. Artists hand in PNGs; the tool converts.

### 1.4 Finding, installing, updating, uninstalling

**Scan.** `apps_init()` gains a second directory: after `/usr/share/x7game/apps/*.app`
it walks `/share/apps/*/app.conf` (`APPS_MAX` goes from 32 to 64). One struct per entry
gains `id`, `path`, `user` (1 for a card app), `flags`. Sort stays `Order`, then name,
then file — a card app with no `Order` lands after the built-ins (`ORDER_NONE` = 1000).

**Install (decision: copy a folder).** The user copies `MyApp/` from a PC into
`X7DATA/apps/`. Nothing runs, nothing parses at copy time; the next `apps_init()` (tab
entered, or after the child exits) shows it. This is the Android "sideload a folder"
equivalent without a package manager, a signature scheme or an extractor running as
root on attacker-supplied tar paths.

A single `.x7app` archive is **recommended against for v1** and kept as a possible v2:
BusyBox has `tar` (`busybox.fragment`, pinned for x7-update), so `.x7app` = `tar.gz`
with `app.conf` at the top would be easy to *write*, but extracting it as root is a
path-traversal and symlink problem (CVE-class, and `tar` has no `--no-absolute-names`
guarantee we control), and doing it as the unprivileged uid needs the sandbox
infrastructure first. When a store or a "download an app" flow exists, install becomes
`x7-sandbox --uid apps --rw /share/apps tar -xzf file.x7app -C /share/apps/<id>` plus a
manifest check before the folder is renamed into place (`<id>.incoming` → `<id>`), so a
half-extracted app never appears. A file named `*.x7app` left in `X7DATA/apps/` is
ignored by the scan and the Settings > Apps page shows it under "Not installed" only
when that page exists (v2).

**Update**: replacing the folder is the update. Settings > Apps shows the version from
the manifest; a card app with the same `Name` and `Author` keeps its non-root grants
(they are the user's choice for that app) but **drops the root grant** (section 2.6).
A different `Name` or `Author` is another app and keeps nothing (2.7).

**Uninstall**: delete `X7DATA/apps/<id>/` and, unless the user ticks "Keep <size> of
app data." in the confirmation (it is unchecked by default, so the data goes too),
`X7DATA/appdata/<id>/`. Built-ins cannot be removed (they are in the read-only
squashfs; the page shows "Part of X7 Game" instead).

### 1.5 App data: `X7DATA/appdata/<id>`, separate on purpose

`data/` inside the app folder would (a) be overwritten by a folder-copy update, (b)
make "Uninstall" and "Clear data" the same destructive action, and (c) put user data
inside a tree the app must otherwise not write. A sibling directory solves all three:
uninstall removes `apps/<id>`; "Clear data" removes `appdata/<id>` and recreates it;
an update never touches it.

The sandbox makes `appdata/<id>` the app's `$HOME` and the only writable path it has
unless storage is granted. It is created at first start, owned by the `apps` group via
the gid mount option (section 2.2), mode from `dmask` (0007 as built, section 2.7).

Per-app quota: none in v1 (exFAT + a 4 MiB `/run`); Settings > Apps shows the size so a
user can see a runaway app. A cap would need `statvfs` on a bind mount, which is not
per-directory — say so rather than pretend.

### 1.6 Built-in apps and user apps in one list

A built-in `.app` keeps its single-file shape and is launched through
`x7-launch --app <id>`; a user app goes through `x7-launch --userapp <id>`. The Apps tab
does not care which: it draws the same tile, with a small badge difference (a card app
gets no badge; section 2.6's root marker is the only one). `apps_count()` and
`apps_key()` in `apps.c` need the id (`entry.file` is a file name; a user app needs
`apps/<id>/app.conf`), so `struct app` carries `id` and the key hashes the id.

---

## 2. Running user apps safely

### 2.1 The kernel and BusyBox facts (evidence)

From `br2-external/board/r36sx/linux.config`:

| Symbol | Value | Line | Consequence |
|---|---|---|---|
| `CONFIG_NAMESPACES` | y | 136 | `unshare(CLONE_NEWNS)` is available; mount namespaces have no separate symbol |
| `CONFIG_UTS_NS` `CONFIG_TIME_NS` `CONFIG_PID_NS` `CONFIG_NET_NS` | y | 137-143 | PID namespace usable (hides the rest of `/proc`) |
| `CONFIG_IPC_NS` | `y` | 140 | every box gets its own SysV IPC (only the ports' button word uses it); x7-sandbox asks for the namespace and runs without where a kernel has none |
| `CONFIG_USER_NS` | not set | 141 | **A root launcher must build the namespace**; an app cannot create its own mounts or a user namespace, which is exactly what we want |
| `CONFIG_MULTIUSER` | y | 178 | setuid/setgid, uids, groups work |
| `CONFIG_SECCOMP` / `CONFIG_SECCOMP_FILTER` | y | 438-439 | a syscall filter is possible later; not used in v1 |
| `CONFIG_SECURITY` | not set | 2529 | DAC only, no LSM; capabilities still work (they are not an LSM) |
| `CONFIG_CGROUPS` | not set | 135 | no per-app memory/CPU caps; no device cgroup either (that is why `/dev` is built by hand) |
| `CONFIG_OVERLAY_FS` | not set | 2374 | no per-app overlay root |
| `CONFIG_DEVTMPFS` + `_MOUNT` | y | 832-833 | `/dev` is devtmpfs, root-owned; device nodes must be re-made per app |
| `CONFIG_TMPFS` | y | 2412 | private `/dev`, `/tmp` possible |
| `CONFIG_MODULES` | not set | 482 | nothing can be loaded; no help from a module later |

From `linux-x7.fragment`: `CONFIG_EXFAT_FS=y`, `CONFIG_VFAT_FS=y`, `CONFIG_NLS_UTF8=y`,
`CONFIG_INPUT_EVDEV=y`, `CONFIG_INPUT_UINPUT=y` (x7-padd), `CONFIG_SQUASHFS_ZLIB/LZ4`.

From `S05x7data:113-117` (the mount that decides everything; these are the lines as they
were when this was written — the image now mounts X7DATA `root:apps` group-writable,
section 2.7):

```
mount -t exfat -o rw,noatime,iocharset=utf8,dmask=0022,fmask=0022 "$PART" /share
mount -t vfat  -o rw,noatime,utf8,umask=022,flush "$PART" /share
```

* No `noexec`, no `nosuid`, no `nodev`: a file on the card can be executed today.
* No `uid=`/`gid=` → everything on X7DATA is **root:root**; `fmask=0022` makes files
  **0755** (the execute bits are already set for everyone), `dmask=0022` dirs 0755.
* exFAT stores no owners and no permission bits: `chmod`/`chown` cannot change what a
  file looks like. **This is the single hardest constraint of the whole design.**

From `/etc/fstab`: `/run` is tmpfs 4 MiB `nosuid,nodev`; `/tmp` tmpfs 24 MiB 1777;
`/dev/shm` 8 MiB 0777. From `S00x7boot:14`: `/boot` is vfat `umask=022`, mounted at boot
and **unmounted only at shutdown** — so it is mounted while apps run, and an app that
is not given `/boot` must not see it.

**BusyBox applets: not researched yet.** The repository has no Buildroot tree
(`scripts/build.sh` clones 2026.02.3 at build time), so `CONFIG_SETPRIV`,
`CONFIG_UNSHARE`, `CONFIG_CHPST`, `CONFIG_RUNSV` could not be read. Two consequences:
the design does not depend on them (section 2.3 is a C launcher), and the build should
pin whichever are wanted in `busybox.fragment` the way it already pins `SETSID`,
`MOUNTPOINT`, `MKFIFO`, `PIDOF` (`busybox.fragment`, "Already on in Buildroot's
default"). Whether `setpriv` (1.36+ has `--bounding-set`, `--securebits`) is present is
a five-minute check on the first build (`grep SETPRIV output/.config`).

### 2.2 The uid problem on exFAT, and the answer

A non-root uid cannot write anything on X7DATA as it is mounted now: every file and
directory is root-owned, and exFAT ignores `chmod`. But a mount namespace alone is not
enough to run an app as root either: uid 0 without capabilities still passes the VFS
"owner" check, so it could rewrite any root-owned file it can see; and with
`CONFIG_USER_NS` off it keeps `CAP_SYS_ADMIN`, so it could mount the raw block device
and read `/boot/x7game/security` or the PIN hash. **Root inside a namespace is rejected.**
So is "root with path checks" (option b in the brief): the app can open `/share/../…`,
`chdir`, `mount`, `ptrace`, or run `/bin/sh` — path checks in the launcher stop nothing
once the process exists.

The workable model, and the one this design uses:

1. **One shared uid/gid for all user apps** (`apps`, uid/gid 1000, no other groups).
   Per-app uids are impossible: the card is a single exFAT mount with one owner.
2. **The card is mounted so the `apps` group may write**:
   `dmask=0027,fmask=0007,gid=1000` (files 0770 root:apps, dirs 0750 root:apps).
   *Built with `dmask=0007` instead (dirs 0770): with 0750 an app cannot create a file in
   its own data folder; section 2.7.*
   Read-only-ness is then enforced by **mount flags**, not by DAC — which is the only
   mechanism exFAT can give us.
3. **Isolation between apps is visibility**: the app's namespace contains only its own
   `appdata/<id>` (read-write), the granted storage areas (read-only or read-write), the
   read-only root, and a hand-built `/dev`. `/share` outside those binds, `/boot` and
   `/run` are covered by empty tmpfs mounts, so they simply do not exist for the app.
4. Therefore: **the boundary protects the system and other apps' data from an app; it
   does not protect one app's granted area from another app that also has it** — that is
   a grant by the user, and saying otherwise would be a lie. This is documented in the
   permission prompt ("other apps you give this folder can read it too").

Risk of the mount-option change (small but real): `fmask=0007` makes every file on the
card writable by group `apps`. The frontend, `x7-hwmon` and the emulators run as root
and are unaffected; a bug that leaves a stray `apps`-group process holding an
open directory would be able to write more than it should. It is the price of exFAT and
must be mentioned in the review. The alternative — keep root and rely on a namespace —
was rejected above.

### 2.3 `x7-sandbox`: the launcher that builds the box (new C program)

`x7-launch --userapp <id>` reads the manifest, the grants and the requested list, then
execs `/usr/bin/x7-sandbox <id>`, which runs as root (the frontend already is; no setuid
bit and no reliance on exFAT's exec or suid flags). Steps, in this order, each failing
closed:

1. Parse the request passed by `x7-launch` (id, entry, args, areas with ro/rw, flags
   for display/input/audio/settings/root). Never trust a path from the environment:
   the manifest's `Entry` is re-validated here.
2. `prctl(PR_SET_NO_NEW_PRIVS, 1)`.
3. `unshare(CLONE_NEWNS)`, then `mount(NULL, "/", NULL, MS_REC|MS_SLAVE, NULL)` so
   nothing propagates back to the console.
4. Cover what must not be seen: `mount -t tmpfs` over `/boot`, `/share`, `/run`, `/tmp`
   (the last then gets a 4 MiB `mode=1777,size=4m,nosuid,nodev` tmpfs; `/run` also empty).
   Bind the read-only root as it is (it is squashfs, already read-only) — no change.
5. `/dev`: `tmpfs` over it (`mode=0755,nosuid,noexec`), then `mknod` exactly what the
   permissions allow, each `0600` owned by uid/gid 1000: `null`, `zero`, `full`,
   `random`, `urandom`, `tty` (always); `fb0` (display); the event nodes the pad uses
   (input); `snd/controlC0`, `snd/pcmC0D0p`, `snd/pcmC0D0c` (audio, `mount --bind` of
   the real `/dev/snd` is *not* enough because the nodes are `0660 root:audio`).
   Device numbers come from `stat()` on the real nodes, never hard-coded. `/dev/shm`:
   1 MiB tmpfs 1777.
6. `/proc`: with `CLONE_NEWPID` a fresh `proc` mount shows only the app's own processes;
   `hidepid=2` is unnecessary then. The app is PID 1 in its namespace, so its own
   `kill(-1)` cannot reach the system.
7. Storage grants: for each area, `mount --bind <real>` at `/share/<area>` (creating the
   mount point inside the private tmpfs), then for read-only `mount(NULL, dst, NULL,
   MS_BIND|MS_REMOUNT|MS_RDONLY|MS_REC)` (kernel 6.19 supports recursive read-only).
   `/share/appdata/<id>` is the one read-write bind always present, plus the storage
   areas granted read-write.
8. If `settings` is granted, bind `/run/x7-display.req`'s *directory* is too dangerous
   (it would expose other request files): instead pass the app `X7_DISPLAY_REQ=/run/x7-display.req`
   and bind only that file (`mount --bind` a file needs the target to exist: create it
   inside a small tmpfs in `/run`). `brightness`/`volume` are also plain ALSA and
   `/sys/class/backlight` — the safe subset is the request-file contract, nothing else.
9. `setgroups(1, {1000})` — the group list is exactly `apps`, no inherited groups;
   `setresgid(1000,1000,1000)`, `setresuid(1000,1000,1000)`; verify by reading back
   `/proc/self/status` (`Uid:`, `Gid:`, `CapEff: 0000000000000000`).
10. `chdir(appdata)`; environment scrubbed to a fixed list: `PATH=/usr/bin:/bin`,
    `HOME`, `TMPDIR`, `LANG`, `X7_APP_ID`, `X7_APP_AREAS=games:ro,saves:rw,…`,
    `X7_UI=/usr/bin/x7ui`. No `LD_*`, no `X7_*` from outside.
11. `execv(entry, argv)`; on failure `_exit(126)` with one line on stderr (which goes to
    `last-game.log`).

If any step fails, exit 125 and print which: the frontend shows "The app could not be
started safely" rather than running it unconfined. There is no fallback path.

Drop `CAP_*` is implicit (non-root). `no_new_privs` also neutralises any suid binary on
the card (`MS_NOSUID` is not set on X7DATA; nothing setuid exists, but this is defence
in depth).

### 2.4 Why not seccomp now

`CONFIG_SECCOMP_FILTER=y` makes a filter possible, and it would be the next step after
the uid+namespace model (deny `mount`, `ptrace`, `bpf`, `kexec`, `unshare`, `setuid`).
It is not in v1 because the syscall list must be tested against every app class (shell,
SDL, RetroArch-like), the MIPS `seccomp` ABI needs the right `AUDIT_ARCH`, and a wrong
filter is a silent crash. It is listed as a follow-up with its own size.

### 2.5 Permissions (Android-like, in the user's words)

| Key | Name shown | Grants | Notes |
|---|---|---|---|
| `storage.games` | Your games | read (+write if chosen) `/share/roms` | read-only is the default choice |
| `storage.saves` | Saves and save states | `/share/saves` | write is meaningful here |
| `storage.photos` | Photos and screenshots | `/share/photos`, `/share/screenshots` | |
| `storage.music` | Music | `/share/music` | |
| `storage.video` | Videos | `/share/videos` | |
| `storage.books` | Books | `/share/books` | |
| `storage.other` | The rest of the card | `/share/downloads`, `/share/userscripts` | never `/share/system` |
| `display` | Draw on the screen | `/dev/fb0`, `KD_GRAPHICS` already set, the framebuffer size | the app owns the screen while it runs |
| `input` | Use the buttons | the raw pad's event nodes (D-pad, A/B/X/Y, L1/R1, SELECT, START) | never the virtual pad (the FN menu grabs and reads it) and never L2/R2: they sit on one device with FN and the volume keys, which no app gets. An app that grabs these nodes also blocks the FN menu; POWER is the way out (2.7) |
| `audio` | Play sound | `/dev/snd/*` | the ALSA mixer comes read-only: the control node is there because alsa-lib's hw open needs it (the box's filter refuses its writes; `settings` owns the volume) |
| `settings` | Change brightness and volume | `/run/x7-display.req` (write), the volume through ALSA | the only system-settings door |
| `root` | Full control of the console | everything, outside the sandbox | section 2.6 |
| `network` | — | **does not exist** | the console has no network hardware (`linux-x7.fragment`: "No network card"); RetroArch's netplay and any downloader cannot work. No row is shown, and a manifest that asks for it gets a note in Settings > Apps instead of a switch |
| `background` | Run in the background | — | **not offered**: there is one screen and ~114 MiB; the frontend waits on the app and cannot run a second one (same rule as "one emulator at a time") |

Storage grant shape: each row has a switch and, when on, a read-only/read-write choice
(one `‹ RO | RW ›` chooser, default RO). That is one extra tap and removes the
"why did my app change my ROM" surprise.

### 2.6 Root: what it means, how it is asked, when it is lost

**What the app gets.** It runs as root, outside the sandbox: the whole file system
including `/boot` (the PIN and child-mode file, the boot config, the kernel), `/dev`
devtmpfs (raw block devices, `/dev/mem`), `mount`, `ptrace` of every process, the ability
to change the PIN, to leave child mode, to brick the card. There is no half-root. That
is the sentence the prompt must carry.

**What the manifest says.** `Root=ask` only *offers* the request. The manifest can never
grant it, and the app cannot change the answer.

**Where the answer lives.** `/boot/x7game/apps/<id>.perms`, one file per app,
Key=Value, written by the frontend (root) with temp+rename, never inside the app folder
and never inside `appdata/`:

```
app=<which app got these: 2.7>
root=1
root_author=<the fingerprint of 2.7: Id, Author, Entry, Version, Args, the app's folder>
root_at=2026-12-09T18:20:11
storage.games=rw
input=1
...
```

`/boot` is chosen over `/share/system` because it survives a pulled or damaged data
card (same reasoning as `security.c`'s header comment) and because no app namespace
contains it — a sandboxed app cannot rewrite its own grants. A root app *can* (it is
root); this is stated in the prompt, and it is why revoking root means "force stop
first".

**The prompt (Apps tab, first start, and the permission row).** Two steps, because one
is not enough for this level:

1. A panel in the app's own colours, no scrolling needed:
   `«Name» by «Author» wants full control of this console.`
   Then three bullets in `C_INK2`, 15 px, wrapped:
   * "It can read, change or delete every file: your games, saves, music, photos."
   * "It can change your PIN, your settings and the console's own software."
   * "Only give this to an app you trust completely. It is not checked by X7 Game."
   Two rows: `Cancel` (default focus) and `Grant full control…`.
2. Only after the first A on `Grant full control…`: a second, smaller confirm whose
   default is Cancel, the word `ROOT` in the accent, and — **if a PIN is set** — the
   existing PIN wheel, because the parent's presence is the point.

`B` anywhere cancels; the app then starts **without** root and its permission row says
"Full control: refused". The prompt is re-shown only when the user taps the row again;
first start does not nag forever (one refusal is remembered, like Android's "don't ask
again" but said in one line).

**Revoking.** Settings > Apps > Permissions > Full control, off. If the app is running,
the switch is disabled with the line "Stop the app first" and the Force stop row next
to it; revoking while it runs cannot take back a capability the process already has. A
root grant is also lost automatically when:
* the app's `Author`, `Entry`, `Version` or `Args` changes, or any file in its folder
  does (the `root_author` fingerprint, 2.7, no longer matches — an update cannot inherit
  root);
* child mode is on (see below);
* the app is uninstalled on the console (the `.perms` file goes with it), or another
  app takes its id (`app=`, 2.7).

**Child mode.** Root is never in effect in child mode: the grant file keeps `root=1`
(the parent's choice is not destroyed by a child's session) but `x7-launch` ignores it
while `sec_child_on()` and starts the app sandboxed. Child mode cannot show the prompt
at all, and a child cannot answer it; the row in Settings > Apps is read-only there.
Turning child mode on while a prompt is still waiting cancels it, as Cancel does:
the app is not asked again, and its permissions can be given later in Settings > Apps.
This also means a root app that is visible in child mode runs with the permissions its
manifest lists — so a root app with no storage permissions shows an empty browser in
child mode. Say it in docs/MAKING-APPS.md.

**The marker.** A root app carries a small filled chip top-right of its tile: a 10 px
`ROOT` label in `C_ONACC` on `C_ACCENT_FILL`, 3 px radius, drawn after the icon, and in
Settings > Apps a shield icon (`ICON_ROOT`, a new mask in `icons_data.h`) next to the
name. No other badge exists, so the chip means one thing. On the tile it is visible in
both themes and at every focus state; the options panel repeats it in its title line
(`RetroArch-style name · ROOT`).

**What root does *not* bypass.** Nothing. It is the one permission whose warning says
"the console's own software can be changed"; the docs and the prompt must not pretend
otherwise.

### 2.7 As built: `x7-launch --userapp`, `x7-sandbox`, the grants file

Code: `br2-external/package/x7-sandbox/` (package, `src/x7-sandbox.c`), `x7-launch`,
`S05x7data`, `data-folders.txt`. Tests: `tests/sandbox/` (run as root for the box part).

**The user and the card.** `x7-sandbox.mk` adds `apps` (uid/gid 1000, no password, no
home, `/bin/false`) to the image's users table. X7DATA is mounted
`gid=1000,dmask=0007,fmask=0007` (exFAT) or `gid=1000,umask=0007` (FAT32): everything is
`root:apps 0770`. **Differs from 2.2**: `dmask=0027` would make directories `0750`, and the
app could then not create a single file in its own `appdata/<id>` (the test suite shows
it on a FAT image with the same masks). What an app may write is decided by the box's
read-only binds, not by these bits, so group-writable directories open nothing new.
`apps` and `appdata` are in `data-folders.txt`, so they exist from the first start.

**What the frontend calls.** `x7-launch --userapp <id>`, exactly like `--app`: the same
memory wait, `last-game.log`, stdin on the command FIFO, `/run/x7-emu.app` (= the id, so
the FN menu takes the short app menu; a user app can never use a built-in's id). For a
child-mode launch it sets `X7_SAVE_PROFILE=child` as for games. Exit status: 2 bad id, 3
not startable (the reason is the log's first line: bad manifest, too new, no X7DATA…), 4
a game or app already runs, 125 the box could not be built (one line in the log naming
the step: show "The app could not be started safely"), 126 the entry could not be
executed, anything else is the app's own. `/run/x7-app.pid` holds the pid the frontend
waits on (x7-launch's, which becomes x7-sandbox's); remove it and `/run/x7-emu.app`
after the wait (the next launch also does).

Signals, because the box has its own PID namespace: **SIGTERM** to the pid (as today)
reaches every process of the app. **Stop/continue: `kill(-pid, SIGSTOP)` and
`kill(-pid, SIGCONT)`** — x7-sandbox starts its own session, so the pid is also the
process group; `kill(pid, SIGSTOP)` alone would stop only x7-sandbox while the app keeps
drawing (this is a change for `ingame.c`'s `game_stop()` when a user app runs). **Force
stop: `kill(-pid, SIGKILL)`**. When the app's main process ends, whatever it started ends
too. At power-off `S90x7games` gives a user app what it gives a game: SIGTERM to the pid
in `/run/x7-app.pid` (only if that is a live x7-sandbox or the root app it became),
SIGCONT to its process group, up to 5 s.

**A grabbed pad blocks the FN menu.** An app with `input` can `EVIOCGRAB` the raw pad;
x7-padd then feeds the virtual pad nothing, so the FN menu may open but no press reaches
it, and x7-hwmon sees no presses (an app that wants to stay awake sends `active=1`,
below). **POWER is the way out**: it is on a device no app gets. FN comes from such a
device too, which is what a second way out can use. **Not built yet** (section 9, item
13), the contract for the frontend: **while a user app runs (`/run/x7-app.pid` is the
child it waits on), FN held
3 s without a break → `kill(-pid, SIGKILL)`** (no SIGTERM first: an app that grabs the
pad may not be listening; it is the "Force stop" of a hung app), then the normal wait and
return path with a toast saying the app was stopped. It applies whether or not the FN
menu is open, and a held FN must not first open the menu in a way that needs another
press to leave. `x7-launch` started from the USB shell is the same box: x7-sandbox,
being a process group leader there, forks once for its session and the first process
waits and passes signals on (SIGCONT to the child's whole session, so S90x7games'
`kill -CONT -<pid>` still wakes a stopped app); the child dies with it
(`PR_SET_PDEATHSIG`, checked with `getppid()` against a death before that), and the box
with the child.

**The manifest check** (x7-launch, before anything starts): `app.conf` regular file, not a
link, ≤ 8 KiB, no NUL, no control character but tab/CR; folder and `apps/` not links;
`Id` = folder name (and no `.` at its end: Windows drops it, so the folder on a PC would
be another); `Name` 1-64 bytes; `Entry` ≤ 120 bytes of plain names
`[A-Za-z0-9._+-]`, none `.`/`..`/empty/starting with `-`, not absolute; `Args` ≤ 4 words of
≤ 256 bytes; keys ≤ 32 bytes; `MinVersion` dotted numbers, newer than `X7_VERSION` →
refused (a `dev` build runs everything). Values are only ever data (no `eval`; the
tests feed `$(…)`, backticks, `;`, globs). x7-sandbox checks the id, Entry and Args again
and opens every path one name at a time without following links.

**The grants file** `/boot/x7game/apps/<id>.perms` (written by the frontend, temp +
rename; Key=Value, `#` comments, last one wins, a link is refused):

```
app=<64 hex>                whose grants these are, below
root=1                      1 = granted; anything else (0, "refused", …) = not
root_author=<64 hex>        the fingerprint below
root_at=2026-12-09T18:20    for the frontend only
storage.games=ro            ro | rw; anything else = not granted
storage.saves=rw            (games saves photos music video books other)
display=1                   1 = granted (also input, audio, settings)
```

`app=` is the SHA-256 of two lines, each ending in `\n`: the manifest's `Name` (not
`Name.<lang>`) and the first 63 bytes of its `Author`. An update keeps both; another app
copied under the same id, after the first was deleted on a PC, does not. When it does
not match, `x7-launch` gives nothing from the file. The frontend reads every card app's
file when it scans them (at start-up, and each time the Apps list is built): it takes
the id off child mode's Allow list (a block stays) and then removes the file, so the
user is asked again; if the security file cannot be saved, the grants file stays for
the next try. A file without `app=` (rc1, rc2, or written by hand) counts, and gets
the line at the same scan.
`appdata/<id>` is not tied and never deleted for this: the new app sees it. An app that
copies `Name` and `Author` passes as the old one; telling those apart needs signed apps,
or asking again at every update.

In effect = listed in the manifest's `Permissions` **and** granted here. The fingerprint
is the SHA-256 (64 lowercase hex digits) of six lines, each ending in `\n`: the Id, the
Author, the Entry, the Version (trimmed manifest values, empty when absent), the Args
words joined by one space, and the digest of the app's folder: the SHA-256 of the list
of every plain file in `apps/<id>/`, one line `<sha256>  <bytes>  <path>` each, paths
relative to the folder, sorted by path as bytes (C locale), each line ending in `\n`.
A folder holding anything but plain files and folders (a link could point anywhere), a
name with a line break (the list could be forged), more than 1000 files or more than
32 MiB has no digest, so no root: it runs boxed and the log says why.

The frontend must write exactly this (`security.c` already has SHA-256); `x7-launch`
holds the reference implementation. It covers 1.4's "a new Version drops root", 2.6's
"a new Author or Entry drops root", other Args, and any changed, added or removed file
of the app. x7-launch reads the whole folder once per start of a root-granted app (at
most 32 MiB). The root prompt can say: "Any change to the app, also an update, takes
full control away again." Root is in effect only with `Root=ask`,
`root=1`, a matching fingerprint and child mode off. Child mode = `X7_SAVE_PROFILE` set
(any value) **or** `/boot/x7game/security`'s last `child=` not `0`, **or** that file
existing but unreadable. In child mode a root app runs boxed with its other grants and
the log says so.

**The request x7-launch passes** (argv, no file: nothing to race or leave behind):

```
x7-sandbox [--area NAME:ro|rw]... [--display] [--input] [--audio] [--settings]
           [--saves-profile WORD] [--root] [--theme light|dark] [--lang ID]
           -- ID ENTRY [ARG]...
```

(The same box runs the ports, with `--port native|libretro` and none of an app's grants:
docs/PORTS-PLAN.md, "The launcher and the box".)

`--theme`/`--lang` carry the frontend's look into the app (x7ui inside the box can read
neither `/boot` nor `/share/system`): x7-launch reads them as the frontend does —
`x7-settings.cfg`'s `theme=`/`language=` when the file can be read (last line wins,
blanks and CR trimmed, `light`/`en` when a key is missing), else the boot copies
`/boot/x7game/theme` (exactly `dark`, else light) and `/boot/x7game/language`. Anything
not in the fixed lists (`light dark`; `en pt-BR zh-CN ru de it fr es ja ar id tl vi th cnr uk`) is the default
in x7-launch and refused by x7-sandbox. They become `X7_THEME` and `X7_LANG`, for boxed
and root apps alike.

`NAME` is an area name from the table in `x7-sandbox.c` (paths never come from the
command line); `--saves-profile` binds `/share/saves-<word>` at `/share/saves` and
`/share/saves-<word>/screenshots` at `/share/screenshots` (where x7-launch puts a
profile's saves and screenshots), so a child's app sees the child's. `/share/photos` stays
the card's.

**The box** (in this order, each step fail-closed with exit 125): `setsid` (or fork,
then `setsid`, see above);
`no_new_privs`; `unshare(NEWNS|NEWPID|NEWNET|NEWIPC)` (the network namespace leaves only a
down `lo`, and keeps abstract sockets away — not in 2.3, cheap; the IPC namespace only
where the kernel has `CONFIG_IPC_NS`, see below); `/` recursive slave;
open the sources *inside* the new mount namespace (the kernel binds only from the
caller's own mounts); tmpfs over `/share` with read-only binds of `apps/<id>` and the
`ro` areas and read-write binds of `appdata/<id>` and the `rw` areas (all
`nosuid,nodev`, not recursive), then `/share` itself read-only; tmpfs over `/boot`
(read-only), `/run` (root's 0755: the app writes nothing there but its own request file
with `settings`/`input`; process 1 keeps the copy of the pill's state in it), `/tmp`
(4 MiB, 1777); a fresh read-only `sysfs` on `/sys` (the box's own: nothing mounted below
the console's `/sys`, such as configfs with the USB gadget, is reachable); a tmpfs `/dev` with `null zero full random urandom tty` + `fb0`
(display) + the pad nodes (input) + `snd/pcmC* timer controlC*` (audio: the
control node comes with the sound, alsa-lib's hw PCM open needs it, but for
an app with `audio` alone a seccomp filter keeps it read-only: a mixer
setting it made would outlive the app), every node `0600 1000:1000` with numbers from `stat()`,
`fd`/`stdin`/`stdout`/`stderr` links and a 1 MiB `/dev/shm`, then `/dev` read-only. Then
process 1 of the namespace (see below) mounts `/proc` and forks the app, which sets
`RLIMIT_CORE=0`, `RLIMIT_NPROC=256` (one app at a time runs as `apps`: a fork bomb stops
there), `oom_score_adj=1000` (out of memory, the app goes before the frontend or
x7-hwmon; it cannot lower that without root), `setgroups({1000})`, `setresgid`/`setresuid(1000)`, reads back
`/proc/self/status` (`Uid`, `Gid`, `Groups`, `CapInh/Prm/Eff/Amb` all zero,
`NoNewPrivs: 1`), `chdir(appdata/<id>)`, closes every fd above 2, and execs
`/share/apps/<id>/<Entry>` with exactly `PATH=/usr/bin:/bin HOME TMPDIR=/tmp LANG`
(only if a plain locale name) `X7_APP_ID X7_APP_DIR X7_APP_AREAS=games:ro,…
X7_UI=/usr/bin/x7ui X7_THEME X7_LANG` (+ `X7_DISPLAY_REQ=/run/x7-display.req` with
`settings` or `input`). A root app gets the same, `X7_APP_ROOT=1`, and every area as
`rw` in `X7_APP_AREAS` (it can reach them all, and x7ui's picker goes by the variable).

**The pill's state** (`/run/x7-overlay.state`, which x7ui reads to draw the volume and
brightness pill during its dialogs): x7-hwmon replaces it with temp + rename, so a bind
of the file would keep the first version forever, and binding the real `/run` would
bring in the command FIFO and the other programs' files; a descriptor handed to the app
would go stale the same way as the bind. So process 1 watches the real `/run` (inotify
on the folder, through the descriptor opened before the cover; only that name counts)
and copies the file's bytes into the box's `/run` with temp + rename, once at the start
and after every replacement. The copy is root's `0644` in root's folder: the app can
read it and nothing more. An app writes that file by replacing it (`>` or a write from the start), never by
appending: only its first 255 bytes are read, so an appended file would keep sending the
old request once it grows past that.

Differences from 2.3, and why:

* **The app is process 2, not 1.** The kernel drops signals to a namespace's process 1
  that it has no handler for, so a shell app as process 1 would never get Exit App's
  SIGTERM. Process 1 is a small root init (x7-sandbox's child): it passes SIGTERM,
  SIGINT, SIGHUP, SIGQUIT, SIGUSR1/2 to every app process, reaps orphans, ends with the
  app (the kernel then kills what is left), and ends when x7-sandbox dies (pipe +
  `PR_SET_PDEATHSIG`).
* **`/dev/tty` exists but leads nowhere**: x7-sandbox's own session has no controlling
  terminal, so the app cannot reach tty1 (`KDSETMODE`, writing to the console).
* **Input** = the raw devices with `BTN_SOUTH`/`BTN_DPAD_UP` and no `BTN_MODE`,
  `KEY_POWER` or volume keys — **not the virtual pad** (the FN menu grabs and reads it).
  **Apps never get L2 and R2**: on this console they are on the directly wired keys'
  device together with FN and VOL+/VOL-, which is left out as a whole (the kernel gives
  no way to hand over part of a device). docs/MAKING-APPS.md must say so: an app's
  controls are the D-pad, A, B, X, Y, L1, R1, SELECT and START.
  An app that `EVIOCGRAB`s what it got cannot take FN from the frontend or power/volume
  from x7-hwmon; it can silence the virtual pad, hence the FN hold above (not built).
* **Requests for x7-hwmon (step 8)**: a bind of the real request file cannot work
  (x7-hwmon deletes it after reading, which leaves the bind on a dead file, and the file
  is root's). The app writes into its own `/run/x7-display.req` (a file in the box, the
  only writable thing in its `/run`); process 1 watches it (inotify, `IN_CLOSE_WRITE`;
  it only reads it, with `O_NONBLOCK`, and never writes or empties it: that would wake
  itself again, and `truncate()` waits up to 45 s for a lease the app may hold on its
  own file; a close that changed neither the bytes nor the time stamp is not relayed),
  takes `brightness=` 10..255 (with `settings`) and `active=1` (with `input`, at most
  once a second: it resets x7-hwmon's idle timers, for an app reading the raw pad), and
  writes them to the real `/run/x7-display.req` with temp + rename (a brightness not yet
  taken by x7-hwmon is written again rather than lost). The display timers are not an
  app's business and are dropped.

What the box does not cover (said here so nobody counts on it):

* **The log is the app's, boxed and capped**: the app's stdout/stderr are a file of its
  own in the box's `/tmp` (`x7-app.log`), not the card's `last-game.log`; the app owns
  it and can write anything into it (also lines that look like x7-launch's) and fill the
  box's own 4 MiB `/tmp`. Process 1 holds the file open too and, when the app ends,
  relays the **last 256 KiB** of it to the real log with a header and a line naming how
  much was cut, so the crash trace at the end survives. A box with no storage grant can
  no longer fill the card's `last-game.log` through the descriptors it inherits, or empty
  it through `/proc/self/fd/1`; a flood only fills the box's own `/tmp`. The relay is a
  cap, not a sanitizer: whatever the app wrote still shows, only bounded. The copy stops
  on a write that fails or makes no progress, so a full or stalled log cannot hang the
  box's exit.
* **Device settings outlive the app**: the framebuffer mode and pan (`FBIOPUT_VSCREENINFO`
  with `display`), the ALSA mixer (writable with `settings` only: `audio` alone
  gets the control node read-only, its state-changing ioctls fail with `EPERM`),
  the pad's evdev settings (`EVIOCSKEYCODE`, `EVIOCSABS`, repeat rate with `input`) stay as
  the app left them; the frontend sets the fb mode again when it comes back, nothing resets
  the others.
* **An IPC namespace of its own** (`CONFIG_IPC_NS=y` since the owner turned it on,
  2026-12-11): x7-sandbox asks for one (`CLONE_NEWIPC`), so SysV shared memory,
  semaphores and message queues (only the ports' button word uses them,
  docs/PORTS-PLAN.md) are the box's and go with it. On a kernel without it a **user app**
  runs without and the log says so (it never relied on it); a **port** is not started.
* **Staying in the process group**: the in-game menu and standby stop an app with
  `kill(-pid, SIGSTOP)`, which cannot be caught, and there is no cgroup freezer. A boxed
  app (not `--root`) runs under a seccomp filter, inherited by what it starts, that makes
  `setsid()` and `setpgid()` fail with `EPERM`, so it cannot leave the group the signal
  goes to. SIGKILL to x7-sandbox (the pid or its group) takes the whole box down: process
  1 has `PR_SET_PDEATHSIG`, and the namespace's process 1 dying kills every process in it.
  Tested with a program that tries (tests/sandbox/esc.c).
* **`/` is a slave mount**: mounts the console makes later appear in the box (under the
  covers they stay unreachable, except below paths the app can see — none of those is
  mounted on), and nothing the box mounts reaches the console.

`--root`: the same checks on id, Entry and Args, the data folder made, the clean
environment (`PATH` with the `sbin` folders, `X7_APP_ROOT=1`), its own session, then the
entry runs as root with no namespace, no binds and no uid change — as a child of
x7-sandbox, which stays the process the frontend waits on (so `/run/x7-app.pid` always
names an x7-sandbox, also when the entry is a script and the app's own process is
`/bin/sh …`). It passes SIGTERM and friends to its whole process group (every process
of the app, as process 1 does in the box), mirrors the app's exit, and kills the app
when it is killed itself (`PR_SET_PDEATHSIG`, which a root app could undo).

---

## 3. `x7ui`: the shell UI library

### 3.1 Shape

Decision: **a static library `libx7ui.a` plus a thin binary `x7ui`**, both built by the
frontend's Makefile as additional targets (`$(PROGRAM)`, `x7ui`, `libx7ui.a`), so there
is one copy of every drawing file and no second build system.

```
libx7ui.a   gfx.c fb.c input.c icons.c cjkfont.c i18n.c theme.c kbd.c ui.c wlist.c
            toast.c ease.c ripple.c lift.c layer.c + x7ui_core.c (new)
x7ui        x7ui_main.c (new): argument parsing, the command set, exit codes
```

The blockers to make this clean are small and known: `fb.c` includes `games.h` for
`path_of()` (one call, replace with a local `snprintf`); `input.c` includes `toast.h`
and `overlay.h` (the test script's toast, and `overlay_poll_now()`) — those two calls
become weak hooks (`__attribute__((weak))`) that the frontend defines as today and
`x7ui` leaves as no-ops; `i18n.c` includes `frame.h`/`toast.h` for the loading screen's
redraw and the language toast (`i18n_init()`); `x7ui` uses `i18n_boot()`-style
initialisation and its own "the setting changed" path. `theme.c` pulls `slide.h` and
`frame.h`; `x7ui` calls a new `theme_set_silent()` that skips the redraw hook.
Estimate: 150-250 lines of refactor in 5 files, no behaviour change for the frontend.

`kbd.c` already needs `ripple/lift/theme`, which are in the list; `wlist.c` needs
`themecards.h` — either drop the wlist dependency in `x7ui` (draw its own rows, 60
lines) or link `themecards.c` too (2 KiB, no state). Prefer linking it.

Size: the binary is what matters, and it is dominated by `font_roboto.h` (2.8 MiB of
source, the seven baked sizes) and `i18n_data.h`. The frontend's own code is ~1.1 MiB of
`.text`-ish source in total; `x7ui`'s must be **≤ 450 KiB and start in ≤ 120 ms**.
Measure both on the device with `ls -l` and `time x7ui msgbox --text hi`; if the font
table is the cost, the fix is a second, smaller font header with only 15/16/20 px (the
sizes `x7ui` uses) — say so with numbers before doing it, not after.

`libx7ui.a` is also what compiled user apps link against (section 4), so it is a
release artifact, not only an implementation detail: its headers (`x7ui.h`) are API.

### 3.2 Command set and contract

`x7ui <command> [options]`, all text UTF-8, all options `--long value`, `--` ends
options. Output on stdout, one answer, newline-terminated; diagnostics on stderr.

| Command | Options | stdout | Exit |
|---|---|---|---|
| `msgbox` | `--title --text [--ok TEXT]` | — | 0 |
| `yesno` | `--title --text [--yes --no] [--default yes\|no]` | — | 0 yes, 1 no |
| `menu` | `--title [--item TEXT]…` (repeatable) | the chosen index, 0-based | 0 chosen, 1 cancelled |
| `list` | `--title --stdin --cols N [--select]` | the chosen line (index with `--index`) | 0, 1 cancelled |
| `input` | `--title [--text --placeholder --max N --password]` | the text | 0 ok, 1 cancelled |
| `password` | `--title [--min 4 --max 6]` | the digits | 0, 1 cancelled (digits only; the wheel-style 4-6 is the frontend's, `x7ui` uses the keyboard) |
| `progress` | `--title [--text] [--max N]`, values from stdin (`0..max`, `-1` = indeterminate, EOF = done) | — | 0 completed, 1 cancelled (B sets a flag, the caller polls) |
| `slider` | `--title --min --max [--value] [--step]` | the value | 0, 1 cancelled |
| `picker` | `--title --area games\|saves\|photos… [--filter *.nes] [--dir PATH] [--save\|--open]` | the chosen path | 0, 1 cancelled, 2 not permitted |
| `toast` | `--text [--ms 2000]` | — | 0 (does not wait for input unless `--wait`) |
| `image` | `--file x.x7c\|.x7i [--title]` | — | 0, 2 unreadable |
| `text` | `--file F [--title]` (scrolls, wraps, 15/16 px) | — | 0, 2 unreadable |
| `wait` | `--text --key A\|any [--ms N]` | the key name | 0, 1 timeout |

Conventions: **B always cancels** (exit 1) except in `msgbox`/`toast`/`image`/`text`
where B is "close" and exits 0; **A confirms**; START is "done" in `input` only.
`SIGTERM`/`SIGINT` leave the screen as it was and exit 130. Every command restores the
previous framebuffer page on exit (`fb_release`'s contract: the frontend left KD_GRAPHICS
and a black frame, so `x7ui` opens `/dev/fb0`, draws, and on exit draws the black frame
back). `x7ui` never calls `fb_release()`; it `fb_close()`s.

`picker` is the only command that must know permissions: it does not read the grant
files (unreadable to it), it uses `X7_APP_AREAS` from the sandbox. An area not in the
variable → exit 2 with "This app may not open your games". `--dir` is relative to the
area root and may not escape it (`realpath` prefix check, since the area is a bind mount
the check is also a mount-boundary check).

`x7ui.sh` (installed `/usr/share/x7game/x7ui.sh`): 

```sh
. /usr/share/x7game/x7ui.sh
msgbox "Saved" "Your game was copied."
if yesno "Delete?" "…"; then rm -f "$f"; fi
name=$(input "Name" "") || exit 1
sel=$(menu "Main" "Play" "Settings" "Quit") || exit 1
printf '%s\n' 10 40 70 | progress "Copying" --max 100
```

Each function is a two-line wrapper (`x7ui msgbox --title "$1" --text "$2"`), so the
script never sees the argument syntax. `set -e`-friendly: they return the exit code.

### 3.3 How it gets the screen and input while the app runs

Exactly as a game does, with one difference: the frontend has already left the screen in
KD_GRAPHICS with a black frame (`fb.h`, `fb_release()`), so `x7ui` opens `/dev/fb0`,
`FBIOGET_VSCREENINFO`, and draws. Input: `/dev/input/event*` directly (the `input.c`
path, `input_open_raw()`), read beside the app **without grabbing**: an `EVIOCGRAB` would
also keep the presses from the frontend's FN watch and from x7-hwmon (volume, power), and
an app waiting on a dialog is not reading its own pad anyway. The
virtual pad (`x7-padd`) is not used by `x7ui`: it is a writable uinput device and an
unprivileged app could forge presses; the raw nodes are also what the frontend's
in-game menu grabs today (`input.c:watch_menu`).

**FN during `x7ui`**: the frontend's `wait_game()` loop still watches the raw pad
(`watch_open`/`watch_read`) and sees FN. It then SIGSTOPs the *whole* app (the child is
`x7-launch`'s exec chain, one process group), draws its own in-app menu over the live
page exactly as over an emulator, and SIGCONTs. `x7ui` needs no FN code; a stopped
process needs nothing. The only rule: `x7ui` must not put the framebuffer into a state
`fb_overlay_open()` refuses (it must not change the var or the pan offset, i.e. no
`FBIOPAN_DISPLAY`, no double buffering — draw into one page, `fb_present`). Say it in
`x7ui.h` because it is a real constraint a canvas-style app would otherwise break.

The FN menu's rows for a user app: Continue, Exit App (SIGTERM, the app's chance to
save), and nothing else — same as `docs/APPS.md`'s in-app menu.

**Translations**: `x7ui`'s own strings ("Yes", "No", "Cancel", "Done", "Select",
"Back", "Not permitted") go through the same `T()` tables: they are added to
`assets/i18n/*.tsv` so the owner's translators cover them, and `x7ui` calls
`i18n_boot()`/`i18n_init()` to pick the language. An app's own strings are the app's
business (a shell app can use `x7ui`'s `--title` with its own text; a compiled app can
call `x7ui_tr()` from `libx7ui.a` to reuse the same tables).

**Cost**: start-up = `open`+`mmap` the fb, `mmap` the CJK font tables (only if a
character needs them — `cjkfont.c` maps the files lazily on first lookup, and they are
file-backed so they can be dropped), read the theme/language from `/share/system` and
`/boot` mirrors. No 3D, no game list, no models. Target: 120 ms to first pixel,
350 KiB text, ≤ 2.5 MiB RSS for a `msgbox` — measured, then tuned.

---

## 4. Compiled apps and the SDK

### 4.1 The SDK is Buildroot's (`make sdk`)

The image is built by a Buildroot external tree (`br2-external/configs/x7game_r36sx_defconfig`,
Buildroot 2026.02.3, glibc, C++ enabled, `-mtune=74kf2_1`, MIPS32r2 hard-float FPXX).
`make -C output sdk` produces `output/images/mipsel-buildroot-linux-gnu_sdk-buildroot.tar.gz`
(Buildroot's standard name; the toolchain tuple is `mipsel-buildroot-linux-gnu`).

* Contents: GCC, binutils, glibc headers/libs for the target, host tools, `relocate-sdk.sh`.
* Size: **not measured yet** — typically 300-600 MiB compressed for a glibc toolchain;
  the exact number goes in this doc after one `make sdk` (and it decides whether the
  release asset is the tarball or a link). Marked open.
* CI: a `sdk` job in `.github/workflows/build.yml` that runs after the image job, uploads
  the tarball with `softprops/action-gh-release` (or `gh release upload`) as
  `x7game-sdk-<version>.tar.gz`, and prints its SHA-256 in the release notes. The SDK
  must be built from the **same commit** as the image, because `libx7ui.a` and the
  headers are part of it. `relocate-sdk.sh` is what makes a downloaded tarball work in
  any directory; docs/MAKING-APPS.md tells the user to run it once.

### 4.2 What an app links against

Three tiers, all optional:

1. **libc only.** A static or dynamic `mipsel` ELF. Dynamic is fine: `/lib` and
   `/usr/lib` are in the read-only squashfs and visible in the sandbox.
2. **`libx7ui.a`** (shipped in the SDK under `.../target/usr/lib/libx7ui.a` plus
   `x7ui.h`): widgets, the framebuffer, the pad, the theme. This is the recommended
   tier: an app that calls `x7ui_menu()` gets X7 Game's look, its translations and its
   FB/KD rules for free.
3. **SDL** — **not shipped**. Adding SDL2 to the image for apps costs flash and RAM
   (`CONFIG_MODULES` is off, everything is resident) and RetroArch/PCSX4All do not use
   it. A port that needs SDL can be statically linked into its own directory on the card
   (x7-launch does not `noexec`, section 2.1). Not researched: whether SDL's fbcon/directfb
   backends behave on this kernel — mark open, not promised.

### 4.3 The screen / input / audio contract for compiled apps

* **Screen**: `/dev/fb0`, 640x480, RGB565 (`var.bits_per_pixel` must be set to 16 and
  read back, as `fb.c:108-170` does), one page or two pages with `FBIOPAN_DISPLAY` for
  an app **without** `display`? No: an app that draws must declare `display`, get
  `/dev/fb0`, and is then free to pan. Because the frontend's FN overlay needs a
  single-page, non-panned state, `x7ui`-using apps stay single-page; a raw app may pan,
  and the FN menu over a panned app is the known limitation (it draws at the pan
  offset it reads, `fb_overlay_open()` reads the pan; a *scaled* app is refused with
  "-1: the scaler is on in a way that cannot be read back", `fb.h`).
  KD_GRAPHICS is already set by the frontend; the app must not set KD_TEXT.
* **Input**: evdev on the pad nodes, `EVIOCG*` for names, and the mapping `K_UP../K_COUNT`
  is `input.h`'s; `libx7ui.a` exports `x7ui_key()` so apps do not re-derive it. The
  virtual pad exists for emulators; apps use the raw nodes so they cannot be spoofed.
* **Audio**: ALSA (`libasound` is in the image for RetroArch/ALSA utils), `/dev/snd/*`
  per permission, volume owned by `x7-hwmon`.
* **Memory**: 114 MiB total. The frontend frees its models/lists/gfx before an app
  (`launch_apps.c`'s `run_app()`, `malloc_trim`) but stays resident (it is 3-6 MiB then, to be
  measured). An app that needs more cannot ask for it: there is no cgroup, no swap
  (`S41x7zram` is zram — check before promising), and the AVP memory only arrives via
  `S40x7ram`. `x7ui` is statically linked so an app pays one copy of the drawing code,
  not a shared library plus its own.
* **Volume pill / FN over a user app**: FN works (SIGSTOP + overlay). The **pill does
  not** appear over a raw app: `x7-hwmon` sends `X7_OSD …` only to an emulator's FIFO
  (`/run/x7-emu.cmd`, `emu_cmd_send()` in `hwmon-osd.c`), and a user app has no such
  channel. Options considered: (a) the frontend draws it over the live app — rejected, it would tear a
  frame or fight a panned page and costs a read of the whole fb at 10 Hz; (b) the
  emulator-style channel — a user app could read the FIFO, but only if it is written to
  loop back; (c) **the app draws it**, via `x7ui_pill_poll()` in `libx7ui.a` (reads
  `/run/x7-overlay.state`, which `x7-hwmon` already writes for every VOL step, and
  draws the 44x180 pill from the owner's spec) — chosen. `x7ui`'s own commands call it
  while they wait; a raw app that wants the pill calls it or does without. `x7ui.sh`
  apps get it inside every dialog, and `x7ui toast`/`wait` cover the idle case poorly;
  docs/MAKING-APPS.md says "the pill appears while your app is in an x7ui dialog".
  This is a UX gap the owner should confirm (open question).

---

## 5. Settings > Apps (as built)

Code: `appspage.c` (list and app page), `appperm.c` (the Permissions page,
shared with the Apps tab's first-start prompt), `appstore.c` (sizes and
removal), the entry in `setpages.c`. Built like the other pages (`wlist`
rows, `nav` push/pop, the shared slide), not a new visual language. The
Settings entry sits **after Customization, before Security** (owner's
order), subtitle "Built-in and card apps"; it uses `ICON_SYSTEM` as a
stand-in, as Memory does, because no new baked icons are added until a
design `document.json` is supplied - there is no `ICON_APPS` or
`ICON_ROOT` mask, and the `ROOT` chip is drawn text (`appicon.c`'s
`app_root_chip()`), on the tile and on the list row of an app whose
manifest asks for root.

* **List** (`pd_apps`): every app in the Apps tab's order. Each row: a
  32 px icon on a tinted square (a card app's own `.x7i`/`.x7c` from its
  folder, a built-in's baked mask, else the app's first letter), `Name`
  at 16 px, `Version · Author` at 12 px `C_INK2`, and the app's total
  size (`apps/<id>` + `appdata/<id>`) at the right in `C_INK3`. A opens
  the app page. There is no X/OPTIONS path here; A is the one path.
* **App page** (`pd_app`), header first: 64 px icon, Name,
  `Version · Author`, and for a card app its `Description` (wrapped,
  15 px, read from `app.conf` on demand). Then the rows:
  1. `Open` — the same first-start gate as the tile
     (`appperm_gate()`), then `x7-launch --userapp <id>` for a card app
     or `--app <id>` for a built-in. With the prompt not answered yet it
     switches to the Apps tab, where the prompt shows
     (`nav_show_apps_tab()`), instead of starting.
  2. `Force stop` — the band's second cell, drawn greyed while
     `app_running()` is false; the cells carry only their labels, no
     subtitle. A calls `app_force_stop()` (`launch.c`): SIGTERM to the whole
     process group and the pid, SIGCONT, then SIGKILL after 3 s if the
     group is still there, and the pid file is removed. In practice
     this is only effective for an app started from the USB shell: while
     the frontend waits on an app it launched itself, Settings cannot be
     reached at all. It is not a revocation path - turning Full control
     off on the Permissions page revokes root (row 3).
  3. `Permissions` — `pd_app_perms` (`appperm.c`), the same row builder
     the first-start prompt uses: one switch per permission the manifest
     asked for (nothing the manifest did not ask for is listed; a
     built-in has no card manifest, so its page has no switches),
     storage switches with a Read only / Read and write choice -
     read-only is the default - and, when the manifest has `Root=ask`,
     the Full control switch last, with the 2.6 warning lines. Turning
     a switch writes the whole `.perms` file at once (read-modify-write,
     so untouched grants survive); turning Full control on goes through
     the 2.6 confirm and, when a PIN is set, the PIN wheel, and turning
     it off revokes root with no second gate. In child mode the rows are
     built disabled.
  4. `Storage & cache` — card apps only (a built-in has no app or data
     folder there, so no row). Subtitle "App size X · Data size Y" for
     `apps/<id>` and `appdata/<id>`. A opens the Clear data
     confirmation (destructive dialog, Cancel focused first): it
     deletes `appdata/<id>` only, recreates the folder, and toasts the
     bytes freed. `Clear cache` is not offered: there is no cache
     convention, and inventing one invites apps to hide data there.
  5. `Uninstall` — card apps only: a destructive confirmation whose one
     checkbox, "Keep <size> of app data.", is unchecked by default (A
     flips it); unchecked, `appdata/<id>` goes too. `apps/<id>` and
     `/boot/x7game/apps/<id>.perms` always go; the Apps tab is rescanned
     and the page pops back to the list. A built-in shows the text row
     "Part of X7 Game" in this place instead.
  6. `Show in child mode` — a switch, changed in place (A or Left/Right):
     changing it saves the rule at once, with no jump to the Security
     page. The two built-in emulators show it disabled, "Not available in
     child mode".
* Sizes (`appstore.c`): allocated bytes, `max(st_blocks * 512, st_size)`
  per regular file, counted `lstat`-only - links, sockets and devices
  count for nothing, nothing on another device is entered, depth and
  entry count are capped (16, 5000). Both the list and the app page
  fill their sizes a time slice (~6 ms) per 200 ms tick, one app at a
  time, showing "Calculating..." until each folder is done ("More
  than X" on the list when a walk was capped); no frame walks a tree.
  Removal shares the same safe walk: `rm_tree()` refuses a link, a
  plain file or a mount at the folder itself and a parent on another
  device, never follows a link inside, and leaves a folder holding a
  link standing (Clear data then recreates the data folder).
* Running state: `/run/x7-app.pid` (written by `x7-launch`, removed by
  `app_force_stop()` and by the next launch's clean-up), checked the
  way `x7-launch`'s `app_running()` checks it: the pid is alive and its
  cmdline ends in `/x7-sandbox` or starts under `/share/apps/` - so a
  reused pid number is not mistaken for an app, and an app that made
  its own session still counts.

---

## 6. docs/MAKING-APPS.md (outline)

Written: [MAKING-APPS.md](MAKING-APPS.md) (samples in `apps-samples/`, kept in step by
`tests/x7ui/guide-check.sh`).

The owner wants this document, ending with an AI prompt. Outline:

1. **What an X7 Game app is** — a folder on the SD card; a script or a compiled binary;
   no network, no background, one screen.
2. **The five-minute app** — `apps/hello/app.conf` + `run.sh` using `x7ui.sh`; a complete
   listing that can be typed.
3. **The manifest**, field by field, with a table copied from 1.2 and the caps.
4. **The UI**: `x7ui.sh` functions and the `x7ui` command line; the exit-code table;
   screenshots of each dialog; the theme and the translations (how to add `Name.pt-BR`).
5. **Icons**: one-colour mask vs full colour, `mkicon.py`, the sizes, what "themed"
   means on this console (accent on surface).
6. **Files**: `appdata/<id>` is yours; the storage permissions and their RO/RW choice;
   what you must not depend on (`/boot`, `/run`, `/share/system`).
7. **Compiled apps**: the SDK, `relocate-sdk.sh`, linking `libx7ui.a`, the screen and pad
   contract (section 4.3), a Makefile, a 60-line C example (`x7ui_menu` + fb).
8. **Permissions**: what each means, what the prompt looks like, that root exists and
   why it is a bad default; the child-mode rules.
9. **Limits**: 114 MiB, no network, no background, no threads promised, the FN menu and
   the volume pill.
10. **Shipping it**: the folder layout a user unzips, where it goes, how the tab finds
    it, how updates work, what "uninstall" deletes.
11. **The AI prompt** (the owner's request): a self-contained block that tells an
    assistant the platform facts, asks for a single `app.conf` + script or a C file, the
    exact `x7ui` calls allowed, the manifest fields, and forbids the things that cannot
    work (network, background, raw `/dev` beyond the permissions). It ends with "test
    it on the console with `x7ui msgbox`" and the three things to check.

---

## 7. What would need a kernel change (and the risk)

| Want | Needs | Risk if changed |
|---|---|---|
| Per-app memory cap | `CONFIG_CGROUPS` (+ memory controller) | `linux-x7.fragment` removed it deliberately ("nothing here uses it"); adding it costs RAM for structures on a 114 MiB box. Not needed for a first version |
| Per-app device isolation via device cgroup | cgroups + a controller | same |
| Per-app overlay root (writable `/usr`) | `CONFIG_OVERLAY_FS` | ~20 KiB resident; not needed if the sandbox builds `/dev` by hand |
| User namespaces (app-created mounts) | `CONFIG_USER_NS` | **do not**: enables unprivileged `mount`/`clone` attack surface on a kernel without an LSM; the root launcher is the safer design |
| SysV IPC isolation | `CONFIG_IPC_NS` | **on** (2026-12-11): a few KiB; each box's SysV IPC is its own |
| seccomp filters | already on (`SECCOMP_FILTER=y`) | no change; only the filter must be right |
| Loop devices / mounting images | already on demand (`BLK_DEV_LOOP_MIN_COUNT=0`) | no change |

Nothing in this design requires a kernel rebuild. That is deliberate: the kernel config
is checked line by line by `scripts/check-kernel-config.sh`, and a one-line fragment
change invalidates every test result on the device.

**Mount-option change** (not a kernel change, but a boot-script change with the same
weight; done, with `dmask=0007` for exFAT too: section 2.7): `S05x7data:113-117` gains `gid=1000,dmask=0027,fmask=0007` (exfat) and
`gid=1000,umask=0007`? Careful: vfat has one `umask` for files and dirs, so a FAT32
card needs `umask=0007` (dirs 0770 — group *write* on dirs; acceptable, the sandbox
still bounds where the app can go) or the app gets read-only storage on FAT32 cards.
Decide with the reviewer; exFAT is the default (`S05x7data:72`) and FAT32 is the
compatibility path.

---

## 8. Implementation plan (independent pieces)

Sizes are for one implementer who knows the tree, and they are estimates, not promises.

| # | Piece | Files | Size | Depends on |
|---|---|---|---|---|
| S1 | **System side**: card scan, manifest parser, `struct app` id/path/flags, `--userapp` in `x7-launch`, `/run/x7-app.pid`, mount-option change in `S05x7data`, `apps_init` reading two directories | `apps.c/h`, `x7-launch`, `S05x7data`, `data-folders.txt` | M (2-3 d) | — |
| S2 | **`x7-sandbox`** (new C): namespace, tmpfs covers, `/dev` mknod, binds, uid drop, env, exec, failure codes; a test script that proves each refusal (`ls /boot` fails, `write /share/roms` fails, `kill(1,-1)` fails) | `x7-sandbox.c`, a package or install rule, `tests/sandbox/` | L (4-6 d) | S1 |
| S3 | **Grants and prompts** (frontend): read/write `/boot/x7game/apps/*.perms`, first-start prompt, permission page, root two-step + PIN, revocation, child-mode inert rule, `root_author` fingerprint | new `appperm.c/h`, `apps.c`, `security.c` hooks | M (3 d) | S1 (S2 for effect) |
| S4 | **`libx7ui.a` + `x7ui`**: refactor the five files (weak hooks), `x7ui_core.c`, the command set, `x7ui.h`, `x7ui.sh`, i18n strings; measure size/start-up | `Makefile`, 5 refactors, `x7ui_*.c`, `assets/i18n/*.tsv` | L (5-7 d) | — (parallel to S1/S2) |
| S5 | **Apps tab + Settings > Apps**: card tiles, root chip, `ICON_ROOT`, the Apps page, Force stop, sizes, Clear data, Uninstall, child-mode link | `apps.c`, new `appspage.c`, `icons_data.h`, `setpages.c` | M (3 d) | S1, S3 |
| S6 | **SDK in CI**: `make sdk` job, install `libx7ui.a`+headers, release asset, checksum, docs link | `.github/workflows/build.yml`, `x7-frontend.mk`, release job | S (1 d + one build) | S4 |
| S7 | **docs**: this file's open questions resolved, `docs/MAKING-APPS.md`, `docs/APPS.md` cross-links | docs | S-M (1-2 d) | S1-S6 |
| S8 | **Icon tools**: `tools/apps/mkicon.py`, the `.x7i`/`.x7c` reader in the frontend, `ICON_ROOT` mask | new tool, `icons.c`, `apps.c` | S (1-2 d) | — |

S2 and S4 have no overlap in files and can run in parallel (S4 needs no sandbox). S1
must land before S3/S5 touch the struct. S6 is blocked by S4's headers being stable.

---

## 9. Decisions taken (and what is still open)

Closed by the build, in the order the questions were asked:

1. **Root prompt and marker (was Q1).** The two-step prompt is built: the
   "wants full control" confirmation with Cancel first, then - when a PIN
   is set - the existing PIN wheel, otherwise a second "Grant full
   control..." confirmation. B or Cancel at any step writes
   `root=refused`. The tile chip says `ROOT` (short, language-neutral),
   drawn as text by `app_root_chip()`, because there is no baked
   `ICON_ROOT` mask - see 3 below.
2. **Volume pill over a raw app (was Q2).** Settled as 4.3c: the pill
   appears inside `x7ui` dialogs (a raw app gets it by calling
   `x7ui_pill_tick()` from `libx7ui`); the frontend does not draw one
   over a live app.
3. **FAT32 cards (was Q3).** Group-write directories: `umask=0007`, as
   built (2.7). Read-write storage works on FAT32 cards too.
4. **`IconColor` full-colour icons (was Q4).** Kept: a card app's
   `IconColor=<stem>` `.x7c` is drawn as-is and wins over its themed
   `.x7i` (`appicon.c`, `apps.c`). No baked icons were added for this -
   and none at all until a design `document.json` is supplied: the
   Settings > Apps entry stands in with `ICON_SYSTEM` (as Memory does),
   and card icons are read from the app's own folder at run time.
5. **Wrapper packages (`.x7app`) (was Q5).** Folder copy only, as
   recommended: the scan walks folders, a stray `*.x7app` file is
   ignored, and there is no extractor.
6. **SDK size and hosting (was Q6).** Still open: it needs one
   `make sdk` to know the size, and the release download remains
   "coming" in docs/MAKING-APPS.md.
7. **Settings > Apps placement (was Q7).** Its own page, **after
   Customization, before Security** in the Settings list (`setpages.c`),
   subtitle "Built-in and card apps". Built (section 5).
8. **One uid for all apps (was Q8).** Accepted as built: one `apps`
   uid, granted folders shared between apps that hold them, said
   plainly in docs/MAKING-APPS.md ("Granted folders are shared").
9. **Child mode and root apps (was Q9).** Confirmed as built: a root
   grant is inert in child mode - the app runs sandboxed with its
   declared permissions, the prompt never shows and the Permissions
   rows are read-only there (2.6, 2.7).

Decisions that fell out of building sections 2.6/2.7 and 5:

10. **Storage default.** A storage switch turned on grants read-only;
    read-write is the Access choice under it (one chooser, RO first).
11. **The grants file's own keys.** `app=` (2.7), `asked=1` (the first-start prompt
    was answered "no", so it does not nag) and `root_at=` (when full
    control was granted) are kept in `<id>.perms` alongside the keys
    `x7-launch` reads; the launcher ignores both, and every write is
    read-modify-write so neither is dropped.
12. **Force stop's reach.** The Settings row only bites on an app
    started from the USB shell: while the frontend waits on an app it
    launched, Settings is out of reach, so there is nothing to press.
    Running is told by `/run/x7-app.pid` plus the sandbox cmdline
    check (section 5).
13. **FN held 3 s.** Still a follow-up, not built: the contract in 2.7
    (FN held 3 s without a break kills a user app's whole group with
    SIGKILL) remains to be implemented in the frontend's wait loop.
    Until then an app that grabs the raw pad also blocks the FN menu:
    POWER (power off) is the way out, or the USB shell.

## 10. Not researched yet

* BusyBox `setpriv`/`unshare`/`chpst` presence in Buildroot 2026.02.3's default config
  (no Buildroot tree in the checkout). The design does not depend on them.
* `make sdk` size and build time; whether `relocate-sdk.sh` works from a
  Windows-extracted tarball.
* `S41x7zram` exact size and whether apps may use swap (checked by reading the script
  next round).
* Measured `x7ui` binary size and start-up time on the device.
* SDL2 on this kernel/fb (not promised; needs a test, if anyone asks).
* Real exFAT behaviour of `mount --bind` + `MS_REMOUNT|MS_RDONLY` on a *file*, and of a
  second mount of the same card — the design avoids both, but the sandbox tests should
  confirm the read-only bind of a directory.
