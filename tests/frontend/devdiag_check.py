#!/usr/bin/env python3
import re
import sys
from pathlib import Path

LOG = Path(sys.argv[1])
checks = 0
failures = []

def ck(ok, message):
    global checks
    checks += 1
    if not ok:
        failures.append(message)

def text(tag):
    p = LOG / f"{tag}.err"
    return p.read_text(errors="replace") if p.exists() else ""

def draw(tag):
    p = LOG.parent / "shots" / f"{tag}.draw"
    return p.read_text(errors="replace") if p.exists() else ""

def systems(tag):
    out = {}
    for line in text(tag).splitlines():
        if line.startswith("x7fe: devsystem "):
            left, num, value, reason = line.split("|", 3)
            folder = left[len("x7fe: devsystem "):]
            out[folder] = (value, reason)
    return out

def files(tag):
    out = {}
    for line in text(tag).splitlines():
        if line.startswith("x7fe: devfile "):
            left, num, value, reason = line.split("|", 3)
            rel = left[len("x7fe: devfile "):]
            out[rel] = (value, reason)
    return out

def expect_system(tag, folder, value, reason):
    got = systems(tag).get(folder)
    ck(got is not None and got[0] == value and reason in got[1],
       f"{tag} system {folder}: wanted {value} / {reason!r}, got {got!r}")

def expect_file(tag, rel, value, reason):
    got = files(tag).get(rel)
    ck(got is not None and got[0] == value and reason in got[1],
       f"{tag} file {rel}: wanted {value} / {reason!r}, got {got!r}")

pad = text("dg_pad")
ck(pad.count("x7fe: gamepad open devices 1 tested 0/15") == 1,
   "gamepad: first open did not start at 0/15 with one device")
ck(pad.count("x7fe: gamepad open devices 1 tested 4/15") == 1,
   "gamepad: tested state did not persist across visits")
for label, n in (("A", 1), ("FN", 2), ("B", 3), ("X", 4)):
    ck(f"x7fe: gamepad tested {label} {n}/15" in pad,
       f"gamepad: missing {label} test at {n}/15")
ck(pad.count("x7fe: gamepad exit after hold B") == 1,
   "gamepad: a short B did not stay, or a held B did not exit")
ck("x7fe: gamepad progress 350 32" in pad,
   "gamepad: LTR progress did not fill from the left")
ck("x7fe: gamepad progress 558 32" in text("dg_pad_ar"),
   "gamepad: RTL progress did not fill from the right")

pad_all = text("dg_pad_all")
ck(pad_all.count("x7fe: gamepad open devices 1 tested 0/15") == 1,
   "gamepad all-input run: first open did not start at 0/15")
for n, label in enumerate(("L1", "R1", "L2", "R2", "U", "D", "L", "R",
                           "X", "Y", "A", "START", "SELECT", "FN", "B"), 1):
    ck(f"x7fe: gamepad tested {label} {n}/15" in pad_all,
       f"gamepad all-input run: missing {label} at {n}/15")
ck(pad_all.count("x7fe: gamepad open devices 1 tested 15/15") == 1,
   "gamepad all-input run: reopen did not preserve all 15 tests")
ck(pad_all.count("x7fe: gamepad exit after hold B") == 1,
   "gamepad all-input run: held B did not exit exactly once")

pad_fn_edge = text("dg_pad_fn_edge")
ck(pad_fn_edge.count("x7fe: gamepad open devices 1 tested 0/15") == 1,
   "gamepad FN-edge run did not open a fresh tester")
ck("x7fe: gamepad tested FN 1/15" in pad_fn_edge,
   "gamepad: an FN tap between frames was missed")
pad_initial_edge = text("dg_pad_initial_edge")
ck(pad_initial_edge.count("x7fe: gamepad open devices 1 tested 0/15") == 1,
   "gamepad initial-edge run did not open a fresh tester")
ck("x7fe: gamepad tested X 1/15" in pad_initial_edge,
   "gamepad: release and new press between frames left initial X blocked")
ck("Last button: X" in draw("pad_order_fn_x"),
   "gamepad: an earlier deferred FN overwrote a later X")
ck("Last button: FN" in draw("pad_order_x_fn"),
   "gamepad: a later deferred FN did not overwrite an earlier X")
for tag in ("dg_pad_order_fn_x", "dg_pad_order_x_fn"):
    ck("x7fe: gamepad tested FN" in text(tag) and
       "x7fe: gamepad tested X" in text(tag),
       f"gamepad: {tag} did not test both ordered inputs")
ck("Last button: X" in draw("pad_plain_x"),
   "gamepad: a plain headless X did not update Last button")
ck("x7fe: gamepad tested X 1/15" in text("dg_pad_plain_x"),
   "gamepad: a plain headless X was not tested")
ck("Last button: X" in draw("pad_plain_after_a"),
   "gamepad: a plain X did not follow an earlier A")
ck("Last button: X" in draw("pad_plain_fn_x"),
   "gamepad: a plain X did not follow an earlier FN")

for folder in ("snes", "psx", "fbneo", "pico8"):
    expect_system("dg_basic_systems", folder, "Shown", "games shown")
expect_system("dg_basic_systems", "megadrive", "Hidden", "no listed emulator")
expect_system("dg_basic_systems", "gb", "Hidden", "ROM folder is empty")
expect_system("dg_basic_systems", "nes", "Hidden", "missing or unreadable")
expect_system("dg_basic_systems", "mame", "Hidden", "no startable games")
expect_system("dg_basic_systems", "fds", "Shown", "games shown")
for folder in ("cps1", "cps2", "ps1", "nds", "cpslink"):
    expect_system("dg_basic_systems", folder, "Hidden", "not listed in systems.txt")

expect_file("dg_psx", "Chrono Cross", "Shown", "Shown as a game folder")
expect_file("dg_psx", "Chrono Cross/game.cue", "Shown", "Start file for game folder Chrono Cross")
expect_file("dg_psx", "Chrono Cross/game.bin", "Grouped", "grouped with Chrono Cross")
expect_file("dg_psx", "Chrono Cross/.hidden", "Hidden", "dotfile")
expect_file("dg_psx", "Chrono Cross/game.sav", "Hidden", "save or memory-card")
expect_file("dg_psx", "Chrono Cross/readme.txt", "Hidden", "non-game filename extension")
expect_file("dg_psx", "Chrono Cross/media", "Hidden", "label and artwork folder")
expect_file("dg_psx", "Chrono Cross/media/cover.png", "Hidden", "enclosing folder")
expect_file("dg_psx", "media", "Hidden", "label and artwork folder")
expect_file("dg_psx", "media/x7", "Hidden", "enclosing folder")
expect_file("dg_psx", "media/x7/art.png", "Hidden", "enclosing folder")
expect_file("dg_cps1", "3wonders.zip", "Hidden", "parent folder is not in systems.txt")
expect_file("dg_cps1", "readme.txt", "Hidden", "non-game filename extension")
expect_file("dg_cpslink", "game.zip", "Hidden", "parent folder is not in systems.txt")
expect_file("dg_pico8", "game.p8.png", "Shown", "startable game")
expect_file("dg_pico8", "image.png", "Hidden", "non-game filename extension")
expect_file("dg_megadrive", "game.bin", "Hidden", "no emulator is installed")
expect_file("dg_fbneo", "redearth.zip", "Shown", "no installed emulator can start")
ck("x7fe: devfiles gb games 0 entries 0 error 0" in text("dg_gb"),
   "empty folder: expected zero entries and no scan error")

ck("x7fe: devfiles psx games 0" in text("dg_oom") and "error 12" in text("dg_oom"),
   "scanner OOM: expected a partial report with ENOMEM")
expect_file("dg_oom", "Chrono Cross/game.cue", "Hidden", "could not be scanned")
expect_file("dg_oom", "Chrono Cross/.hidden", "Hidden", "dotfile")
records = [line.split("\t") for line in draw("diagoom").splitlines()]
title = next((r for r in records if r[0] == "T" and r[-1] == "Chrono Cross"), None)
value = next((r for r in records if r[0] == "T" and r[-1] == "Hidden" and
              int(r[2]) == 99), None)
ck(title is not None and title[2] == "87" and value is not None,
   "directory rows: expected 56 px padding and a vertically centered value")
notices = [line.split("\t") for line in draw("diagoom").splitlines()
           if "Scan incomplete;" in line]
ck(len(notices) == 1, "scanner OOM: expected one drawn notice")
if notices:
    notice = notices[0]
    ck(notice[1] == "10" and notice[2] == "430" and
       int(notice[2]) >= 414 and int(notice[2]) + int(notice[4]) <= 450,
       f"scanner OOM: notice overlaps the crumb, rows or hints: {notice!r}")
    ck(int(notice[3]) > 430 and "Cannot allocate memory" in notice[-1] and
       "alloca..." not in notice[-1],
       f"scanner OOM: notice is still truncated: {notice[-1]!r}")

resume = text("dg_resume")
resume_before = draw("resume_before")
resume_after = draw("resume_after")
ck(resume.count("x7fe: devfiles snes games 3 entries 5 error 0") == 2,
   "files resume: expected the initial and resumed file scans")
ck(resume.count("x7fe: devsystems ") == 1,
   "files resume: the systems report was loaded again on B")
ck("1 / 5" in resume_before and "mario.smc" in resume_before,
   "files resume: the initial Files page did not draw")
ck("1 / 5" in resume_after and "mario.smc" in resume_after and
   "No files in this folder" not in resume_after,
   "files resume: the tab round trip lost the file rows")

reorder = text("dg_resume_reorder")
ck(reorder.count("x7fe: devfiles snes games 3 entries 5 error 0") == 2,
   "files reorder: resume did not find the same folder by identity")
ck("x7fe: devfiles psx " not in reorder,
   "files reorder: the stale numeric index scanned PSX instead of SNES")
ck("mario.smc" in draw("reorder_after") and
   "No files in this folder" not in draw("reorder_after"),
   "files reorder: the resumed page did not keep the SNES rows")

loaderror = text("dg_resume_loaderror")
loaderror_draw = draw("loaderror_after")
ck(loaderror.count("x7fe: devfiles snes games 3 entries 5 error 0") == 1,
   "reload failure: Files scanned again after the systems reload failed")
ck("Could not scan this folder" in loaderror_draw and
   "Input/output error" in loaderror_draw,
   "reload failure: EIO was not preserved in the drawn error")
ck("No such file or directory" not in loaderror_draw and
   "No files in this folder" not in loaderror_draw,
   "reload failure: EIO was misreported as a missing or empty folder")

expect_system("dg_meta_systems", "nes", "Shown", "games shown")
expect_system("dg_meta_systems", "gb", "Hidden", "excluded by Customization")
expect_system("dg_meta_systems", "gba", "Shown", "games shown")
expect_file("dg_meta_nes", "show.nes", "Shown", "startable game")
expect_file("dg_meta_nes", "notgame.nes", "Hidden", "marked as not a game")
expect_file("dg_meta_nes", "hidden.nes", "Hidden", "hidden=true")
expect_file("dg_meta_nes", "unscraped.nes", "Hidden", "no gamelist entry")
expect_file("dg_meta_nes", "gamelist.xml", "Hidden", "gamelist metadata")
expect_file("dg_meta_nes", "cat", "Hidden", "no startable game inside")
expect_file("dg_meta_nes", "cat/a.nes", "Hidden", "hidden=true")
expect_file("dg_meta_nes", "cat/b.nes", "Hidden", "hidden=true")
expect_file("dg_meta_nes", "cat2", "Folder", "Category folder")
expect_file("dg_meta_nes", "cat2/c.nes", "Shown", "startable game")
expect_file("dg_meta_gb", "readme.gb", "Hidden", "marked as not a game")
expect_file("dg_meta_gba", "alpha.gba", "Shown", "startable game")

expect_system("dg_deep_systems", "nes", "Hidden", "depth or count limits: 1")
expect_system("dg_deep_systems", "gb", "Shown", "games shown: 1")
ck("x7fe: devskips nes 1 0" in text("dg_deep_nes"),
   "depth cut: the file inspector did not export the cutoff")
expect_file("dg_deep_nes", "a/b/c/d/e", "Hidden", "maximum folder depth")

for rel in ("deep", "deep/d2", "deep/d2/d3"):
    expect_file("dg_deep_psx", rel, "Folder", "Category folder")
expect_file("dg_deep_psx", "deep/d2/d3/d4", "Shown", "Shown as a game folder")
expect_file("dg_deep_psx", "deep/d2/d3/d4/ok.chd", "Shown", "Start file for game folder")
expect_file("dg_deep_psx", "deep/d2/d3/d4/d5", "Hidden", "maximum folder depth")
expect_file("dg_deep_psx", "deep/d2/d3/d4/d5/game.chd", "Hidden", "enclosing folder")

a, b, c = "a" * 90, "b" * 90, "c" * 100
expect_file("dg_deep_psx", a, "Folder", "Category folder")
expect_file("dg_deep_psx", f"{a}/{b}", "Shown", "Shown as a game folder")
expect_file("dg_deep_psx", f"{a}/{b}/{c}.chd", "Shown", "Start file for game folder")
x, y, z = "x" * 90, "y" * 90, "z" * 90
expect_file("dg_deep_psx", f"{x}/{y}/{z}", "Hidden", "path is too long")
expect_file("dg_deep_psx", f"{x}/{y}/{z}/game.chd", "Hidden", "enclosing folder")
expect_file("dg_deep_psx", "linkgame", "Shown", "Shown as a game folder")
expect_file("dg_deep_psx", "linkcat", "Hidden", "symbolic link")
expect_file("dg_deep_psx", "linkrom.chd", "Shown", "startable game")
expect_file("dg_deep_psx", "broken", "Hidden", "symbolic link")
expect_file("dg_deep_psx", "linktrack.bin", "Grouped", "disc track or grouped data")
expect_file("dg_deep_psx", "Track 1.wav", "Folder", "Category folder")
expect_file("dg_deep_psx", "Track 1.wav/one.chd", "Shown", "startable game")
expect_file("dg_deep_psx", "backup.ips", "Hidden", "no startable game inside")

expect_file("dg_j2me", "game.jar", "Shown", "startable game")
expect_file("dg_j2me", "game.jad", "Grouped", "sidecar or patch data")
expect_file("dg_j2me", "other.jad", "Shown", "startable game")
expect_file("dg_dos", "game.zip", "Shown", "startable game")
expect_file("dg_dos", "readme.bin", "Hidden", "game data")
expect_file("dg_snes", "Game.sfc", "Shown", "startable game")
expect_file("dg_snes", "Game.ips", "Shown", "startable game")
expect_file("dg_snes", "Solo.bin", "Shown", "startable game")

expect_system("dg_ports_unplaced", "ports", "Hidden", "no startable games")
ck(text("dg_ports_unplaced").count("x7fe: x7-portcfg --list") == 1,
   "unplaced Ports: the inspector ran the validator again")
expect_system("dg_ports_placed", "ports", "Shown", "games shown: 1; startable before filters: 1")
ck(text("dg_ports_placed").count("x7fe: x7-portcfg --list") == 1,
   "placed Ports: the system page ran the validator again")
expect_file("dg_ports_files", "badport/config.json", "Shown", "no installed emulator can start")
ck(text("dg_ports_files").count("x7fe: x7-portcfg --list") == 2,
   "Ports files: expected the boot scan and the explicit Files scan")

ck("x7fe: devfiles nes games 105 entries 105 error 0" in text("dg_large_nes"),
   "large file list: expected all 105 entries")
selections = re.findall(r"^x7fe: devfilesel (\d+)/(\d+)$", text("dg_large_nes"), re.M)
ck(bool(selections) and selections[-1] == ("104", "105"),
   f"large file list: last selection was {selections[-1] if selections else None}")
ck("x7fe: devfiles nes games 8192 entries 8201 error 0" in text("dg_nest"),
   "nested cap: expected 8192 games and all 8201 walked entries")
ck("x7fe: devskips nes 3 3" in text("dg_nest"),
   "nested cap: expected three scanner skips and three matched paths")
expect_file("dg_nest", "cat/nest", "Folder", "Category folder")
expect_file("dg_nest", "cat/nest/game8191.nes", "Shown", "startable game")
expect_file("dg_nest", "cat/nest/game8192.nes", "Hidden", "nested-game limit of 8192")
expect_file("dg_nest", "zz", "Hidden", "nested-game limit of 8192")
expect_file("dg_nest", "zz/nest", "Hidden", "nested-game limit of 8192")
expect_file("dg_nest", "zz/nest/overflow.nes", "Hidden", "nested-game limit of 8192")
expect_file("dg_nest", "zz-1", "Hidden", "nested-game limit of 8192")
expect_file("dg_nest", "zz-1/g", "Hidden", "nested-game limit of 8192")
expect_file("dg_nest", "zz-1/g/two.nes", "Hidden", "nested-game limit of 8192")

count = re.search(r"^x7fe: devsystems (\d+)$", text("dg_full_systems"), re.M)
ck(count is not None and int(count.group(1)) > 100,
   "large system list: expected more than 100 systems")
expect_system("dg_full_systems", "extra99", "Hidden", "system list is full")
expect_file("dg_full_extra", "game.rom", "Hidden", "system list is full")

ck("x7fe: devloaderror 2" in text("dg_root_systems"),
   "ROM-root failure: expected an ENOENT partial-report warning")
expect_system("dg_root_systems", "snes", "Hidden", "missing or unreadable")
expect_system("dg_ports_missing", "ports", "Hidden", "missing or unreadable")
expect_system("dg_ports_empty", "ports", "Hidden", "ROM folder is empty")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    print(f"devdiag checks: {checks - len(failures)}/{checks} passed")
    sys.exit(1)
print(f"devdiag checks: {checks}/{checks} passed")
