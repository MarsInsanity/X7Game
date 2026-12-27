#!/usr/bin/env python3
"""check-paths.py - the contract list test: docs/CONTRACTS.md against the code.

Every name under /run, /boot/x7game and /share/system (and /tmp/x7*) that our
C and shell use must be a row of the table in docs/CONTRACTS.md, with every
file that names it as a writer or a reader. A row has one writer; the ones
that have more are in the exceptions table there, with a reason, and in
FROZEN below, with their writers: neither may get a path or a writer more.

    check-paths.py [--repo DIR]           check
    check-paths.py [--repo DIR] --list    what the code names, by path
    check-paths.py [--repo DIR] --counts  the numbers of the table
    check-paths.py [--repo DIR] --frozen  the lists below, as the table is now

"My branch added a path, a writer, a file": the steps are in
docs/CONTRACTS.md, "When a branch changes something".

What is read (SOURCES and FORK_SOURCES below): the overlay's text files, our
packages' src/, br2-external/common, post-image.sh, the tools whose commands
run on the console, the lines the patches of any package add, and our port in
PCSX4All's fork (X7_PCSX4ALL_SRC, set by tests/lib/fork-src.sh). A
package's patches count as one program ("retroarch patches"); so does
PCSX4All, read from its fork. Comments do not count.

What it follows: shell variables, also over ". /usr/libexec/x.sh" in both
directions; C string macros, also of the headers next to the file and of the
ones it includes from common/; path_of(), snprintf() and the like into a
buffer; pointers and arrays that are given a path in the same file, and a
structure's field, also from another file with the same header; a variable
x7-fe-start and the like export (X7FE_LOG). Of a path put together from a
folder it does not know, the last part ("*/boot-resume", "*.pos") is looked up
in the table; one that is written and can be no row fails (ELSEWHERE).

A writer is a file that makes, changes, renames or removes the path: what C
functions and shell commands do that is in the tables WRITES and SH_WRITES. A
C function or a script's function that is given a path and is in no table
fails: somebody has to say which it is. So does one that puts a path into its
caller's buffer or returns it (FILLS, RETURNS): what the caller then does with
it is seen. What is said there is compared with what the function does.

self-paths.py is this test's own test: a case for each rule.
"""
import ast
import atexit
import fnmatch
import itertools
import os
import re
import shutil
import subprocess
import sys

DOC = "docs/CONTRACTS.md"
SELF = "tests/arch/check-paths.py"

# The paths that have more than one writer, and which. Only ever take away
# from it: a row that has got one writer leaves the exceptions table and this
# list. (--frozen prints it as the table is now.)
FROZEN = {
    "/run/x7-usb-transfer.check":
        "x7-usb-transfer, usbxfer.c",
    "/run/x7-data.state":
        "S05x7data, x7-data.sh",
    "/run/x7-emu.cmd":
        "x7-launch, ingame.c, launch.c, x7-hwmon.c, x7-position.c",
    "/run/x7-emu.info":
        "retroarch patches, PCSX4All, x7-sandbox.c, x7-launch",
    "/run/x7-emu.cheats":
        "retroarch patches, PCSX4All, x7-sandbox.c, x7-launch",
    "/run/x7-emu.app":
        "x7-launch, launch.c",
    "/run/x7-emu.port":
        "x7-launch, launch.c",
    "/run/x7-app.pid":
        "x7-launch, x7-sandbox.c, launch.c",
    "/share/system/positions/<key>.x7th":
        "x7-position.c, x7pos.c",
    "/share/system/logs/switcher.log":
        "launch.c, x7-position.c",
    "/run/x7-boot.state":
        "S00x7boot, S07x7kexec",
    "/boot/x7game/apps/<id>.perms":
        "appperm.c, apps.c, appspage.c",
    "/boot/x7game/devopts":
        "devopts.c, S00x7boot",
    "/share/system/logs":
        "x7-launch, launch.c, x7-position.c",
    "/share/system/retroarch/cache":
        "x7-launch, storscan.c",
    "/share/system/retroarch/logs":
        "x7-launch, storscan.c",
    "/run/x7-display.req":
        "display.c, x7-hwmon.c",
    "/run/x7-display.req.app":
        "x7-sandbox.c, x7-hwmon.c, x7-launch",
    "/boot/x7game/clock":
        "x7-clock, sysclock.c",
    "/run/x7-bootpage":
        "x7-bootpage, x7-say",
    "/run/x7-boot-console.log":
        "x7-initrun, x7-say",
    "/run/x7-asound.conf":
        "S30x7audio, audiomono.c",
    "/run/x7-audio.mode":
        "S30x7audio, audiomono.c",
    "/run/x7-fe-start.count":
        "x7-fe-start, safestart.c",
    "/run/x7-frontend.log":
        "x7-fe-start, safestart.c",
    "/run/x7-usb-charge":
        "x7-usb-transfer, x7-devopts, x7-remoted.c",
    "/run/x7-usb-charge.away":
        "x7-devopts, x7-remoted.c, x7-usb-transfer",
    "/run/x7-bench.lock/":
        "x7-bench, x7pcsx-bench",
    "/boot/x7game/logs":
        "S00x7boot, x7-bugreport",
    "/boot/x7game/logs/bugreport-<date>":
        "x7-bugreport, S99x7done",
}
# The rows whose owner is "unclear: ..." and "outside: ...", and the ones
# marked "soon:". Only ever take away from them, too.
UNCLEAR = set([
    "/run/x7-emu.info",
    "/run/x7-emu.cheats",
    "/share/system/logs/switcher.log",
    "/boot/x7game/clock",
    "/run/x7-usb-charge.away",
])
OUTSIDE = set([
    "/run/x7-emu.log",
    "/share/system",
    "/run",
    "/boot/x7game/usb-net",
    "/run/x7-*",
])
SOON = set([
])
# The libraries that write, and who uses them: what a library writes, each of
# its users writes. A program more here is one more writer.
LIBRARIES = {
    "x7-bootpage": "S07x7kexec, rcS",
    "x7-data.sh": "S05x7data, S10x7folders, x7-datarepair, x7-usb-transfer",
    "x7-initrun": "rcK, rcL, rcS",
    "x7pos.c": "positions.c, x7-position.c",
}
# What a program writes in a folder the test does not know, and that is no
# file of the table: somebody has looked where it is.
ELSEWHERE = {
    "post-image.sh": "*",			# it runs on the PC
    "fileops.c": ".x7files-*-*.tmp",		# a copy, beside where it goes
    "storscan.c": "*.png, .png",		# a game's picture, with the game
    "x7-bench": "*/err.*",			# its own scratch folder
    "x7-sandbox.c":				# in the app's box or folder
        "*.x7-old, *.x7-old*, driver_sf3500.so, keymap.txt, "
        "x7-xdg/retroarch/retroarch.cfg",
    "x7-script.h": ".sh",			# a port's id, no file
    "x7-launch":				# saves, copied to another save folder
        "*/*.srm, */pcsx-card2.mcd, */.x7-copied.*, */.x7-copy",
    "PCSX4All":				# save states, pictures, known_bios[]
        ".*.sav, ./shot-*.ppm, *.bin",
    "retroarch patches":		# cheat files in the core or system folder
        "*/*.cht, */*/*.cht",
}

OVERLAY = "br2-external/board/r36sx/overlay"
PACKAGE = "br2-external/package"
COMMON = "br2-external/common"
IMAGE = "post-image.sh"
# (the files of the console; how to read them); "**": the folders below too
SOURCES = [
    (OVERLAY, "**", "shell"),
    (COMMON, "**.c", "c"),
    (COMMON, "**.h", "c"),
    (COMMON, "**.sh", "shell"),
    (PACKAGE + "/x7-*/src", "*.c", "c"),
    (PACKAGE + "/x7-*/src", "*.h", "c"),
    (PACKAGE + "/x7-*/src", "*", "script"),
    ("br2-external/board/r36sx", IMAGE, "shell"),
    ("tools/emu-perf/device", "*", "shell"),
    # these run on the PC, but the commands in their strings on the console
    ("tools/emu-perf", "*.py", "python"),
    ("tools/perf", "*.py", "python"),
    ("tools/remote", "*.py", "python"),
]
# what a variable of a script is on the console: post-image.sh's $fs is the
# boot partition it fills
PRESET = {IMAGE: {"fs": "/boot"}}
# folders of folders with patches, and the names that are not the folder's
PATCHES = [PACKAGE, "br2-external/board/r36sx/patches"]
PATCH_NAMES = {"linux": "kernel patches"}
# our code in X7 Game's PCSX4ALL fork (root in X7_PCSX4ALL_SRC): the port our
# commits added; no other file of 3fa93ee..8d2b2a4 names a contract path, but
# for src/cheat.c, which only reads in the folder the port gives it
FORK_SOURCES = [
    ("src/port/r36sx", "*.c", "c"),
    ("src/port/r36sx", "*.h", "c"),
]

# C functions that make, change, rename or remove the file an argument names:
# which arguments (from 0). A static one is "file.c:name", with the program's
# name in the table when it is more than one file.
WRITES = {
    "unlink": (0,), "remove": (0,), "rmdir": (0,), "mkdir": (0,),
    "mkfifo": (0,), "mknod": (0,), "truncate": (0,), "creat": (0,),
    "rename": (0, 1), "link": (1,), "symlink": (1,), "mkstemp": (0,),
    "mkostemp": (0,), "mkdtemp": (0,),
    "unlinkat": (1,), "mkdirat": (1,), "mknodat": (1,), "mkfifoat": (1,),
    "renameat": (1, 3), "renameat2": (1, 3), "linkat": (3,),
    "symlinkat": (2,),
    # ours
    "bootfile_write": (0,), "bootfile_remove": (0,), "cfgwrite_file": (0,),
    "gamecount.c:kept_write": (0,),
    "x7-hwmon.c:write_atomic": (0, 1), "x7-hwmon.c:battlog_write": (0, 1),
    "x7-hwmon.c:display_request_file": (1, 2),
    "x7-position.c:log_trim": (0,), "x7-position.c:make_dir": (0,),
    # (the callers give x7emu.c the FIFO: they stay its writers)
    "x7emu_open": (0,), "x7emu_send": (0,),
    "x7pos_put": (0,), "x7pos.c:drop": (0,),
    "x7pos.c:drop_part": (2,),			# (dir, key, extension)
    "security.c:write_whole": (0,), "security.c:take_tmp_copy": (0,),
    "launch.c:swlog_trim": (0,),
    "storscan.c:clear_walk": (1,),
    "x7-sandbox.c:write_at": (1,), "x7-sandbox.c:put_run_file": (0,),
    "x7-sandbox.c:put_real_run": (0,), "x7-sandbox.c:relay_emu_file": (0,),
    "x7-sandbox.c:mkdir_p": (0,),
    "retroarch patches:command_x7_close": (1, 2),
    "PCSX4All:make_dirs": (0,),
    "PCSX4All:x7_cmd_write_info": (0,),
    "PCSX4All:x7_cmd_write_cheats": (0,),
}
# ... that only look at it, or only want its name
READS = {
    "access", "faccessat", "stat", "lstat", "fstatat", "opendir",
    "inotify_add_watch", "chmod", "execve", "execv", "execl", "dlopen",
    "inet_pton",
    "strcmp", "strncmp", "strcasecmp", "strncasecmp", "strlen", "strchr",
    "strrchr", "strstr", "strspn", "strcspn",
    # that print it
    "printf", "fprintf", "T", "OD_LINE", "RARCH_WARN", "x7-position.c:plog",
    "x7-position.c:why", "x7-sandbox.c:fail",
    # ours
    "bootfile_read", "cfgwrite_folder", "x7emu_info_get",
    "gamecount.c:kept_read",
    "x7-hwmon.c:battlog_load_file", "x7-hwmon.c:fg_watch_changed",
    "x7-hwmon.c:for_each_key", "x7-hwmon.c:read_file",
    "x7-position.c:save_picture",
    "x7-remoted.c:read_cs_file", "x7-remoted.c:read_small",
    "x7-sandbox.c:cover", "x7-sandbox.c:open_dir_beneath",
    "batlog.c:changed", "batlog.c:open_file", "ingame.c:open_in",
    "security.c:read_retry", "security.c:read_whole",
    "security.c:sync_dir_of", "storscan.c:abs_of", "switcher.c:pic_load",
    "theme.c:read_line",
    "usbxfer.c:marker_exists",
    "retroarch patches:command_x7_file_is",
    # (the folder, or a name in it: what they do there is seen in them)
    # these change files in it, which are x7pos.c's in the table, and who may
    # call them is in LIBRARIES
    "x7pos_clear", "x7pos_clear_line", "x7pos_drop_unmarked",
    "x7pos_mark_clear", "x7pos_mark_older", "x7pos_note_drop",
    "x7pos_note_save", "x7pos_note_take", "x7pos_record_save",
    "x7pos_emu_save", "x7pos_mark_second",
    # and these only look
    "x7pos_may_be_marked", "x7pos_no_record", "x7pos_note_id",
    "x7pos_record_id", "x7pos_record_read", "x7pos_unmarked",
    "x7pos_emu_read", "x7pos.c:is_second", "positions.c:game_record",
    "x7pos.c:file_id", "x7pos.c:no_file", "x7pos.c:note_names",
    "x7pos.c:note_starts", "x7pos.c:read_small", "x7pos.c:sync_parent",
}
# (open, openat, fopen, freopen: by their flags or mode)

# functions that put a path into their first argument: which argument it is,
# or "join" (dir, name), "file" (dir, key, extension), "suffix" (path,
# suffix), "format"
INTO = {"path_of": 2, "strcpy": 1, "strncpy": 1, "strlcpy": 1, "stpcpy": 1,
        "memcpy": 1, "copy_str": 2, "strcat": "append", "strncat": "append",
        "strlcat": "append", "tmp_path": 2, "x7_atomic_tmp_path": "suffix", "snprintf": "format",
        "sprintf": "format1", "asprintf": "format1", "path_join": "join",
        "pjoin": "join", "x7pos_path": "file"}
# functions of ours that put one path of the table into an argument: which
# (from 0), and the path. The callers have it in their buffer then
FILLS = {
    "appperm.c:grant_path": (0, "/boot/x7game/apps/<id>.perms"),
    "appperm.c:grant_full": (0, "/boot/x7game/apps/<id>.perms"),
    "positions.c:pos_dir": (0, "/share/system/positions"),
    "positions_thumb_path": (1, "/share/system/positions/<key>.x7th"),
    "x7-position.c:positions_dir": (0, "/share/system/positions"),
    "PCSX4All:config_path": (0, "/share/system/pcsx4all/pcsx4all.cfg"),
}
# ... that return one
RETURNS = {
}
# functions that give the path back: path_env("X7P_EMU_CMD", EMU_CMD)
GIVES = {"path_env", "env_or", "strdup"}
# the names in these lists that are not ours: the C library's and RetroArch's.
# Every other one has to be a function (or a macro) of the code
NOT_OURS = {
    "access", "asprintf", "chmod", "creat", "dlopen", "execl", "execv",
    "execve", "faccessat", "fprintf", "fstatat", "inet_pton",
    "inotify_add_watch", "link", "linkat", "lstat", "memcpy", "mkdir",
    "mkdirat", "mkdtemp", "mkfifo", "mkfifoat", "mknod", "mknodat",
    "mkostemp", "mkstemp", "openat", "opendir", "printf", "remove", "rename",
    "renameat", "renameat2", "rmdir", "snprintf", "sprintf", "stat",
    "stpcpy", "strcasecmp", "strcat", "strchr", "strcmp", "strcpy",
    "strcspn", "strdup", "strlcat", "strlcpy", "strlen", "strncasecmp",
    "strncat", "strncmp", "strncpy", "strrchr", "strspn", "strstr",
    "symlink", "symlinkat", "truncate", "unlink", "unlinkat",
    "RARCH_WARN",
}

# shell: the commands, and the functions of our scripts ("script:name", the
# script that has it), that make, change, rename or remove: "all" their
# arguments, the "first", "second" or "last"
SH_WRITES = {
    "rm": "all", "rmdir": "all", "touch": "all", "mkdir": "all",
    "mkfifo": "all", "mknod": "first", "truncate": "all", "tee": "all",
    "mv": "all", "unlink": "all", "mktemp": "all", "cp": "last",
    "ln": "last", "install": "last",
    "x7-lock.sh:x7_lock_take": "first", "x7-lock.sh:x7_lock_drop": "first",
    "x7-update:copy_checked": "second", "x7-update:put": "second",
    "x7-launch:ra_restart_config": "first", "x7-launch:ra_srm_copy": "second",
    "x7-launch:ra_old_copy": "all",
    "x7-launch:ra_core_options": "second", "x7-launch:ra_core_file": "last",
    "S99x7done:scrub_report": "first",
}
# functions of our scripts that only look at the file, or say its name
SH_READS = {
    "rcL:wait_while",
    "x7-bench:bytes_of", "x7-bench:fail", "x7-bench:jesc",
    "x7-bugreport:die", "x7-bugreport:redact", "x7-bugreport:section",
    "x7-bugreport:show_file",
    "x7-launch:cfg_ok", "x7-launch:reset_say", "x7-launch:ua_bootfile",
    "x7-launch:ua_grants", "x7-launch:ua_refuse", "x7-launch:ua_setting",
    "x7-update:bytes_of", "x7pcsx-bench:fail",
}
# scripts that source a file whose name is only known when they run
SOURCE_ANY = {"x7-initrun", "rcS", "rcK"}	# the start scripts named *.sh

NAME = r"[A-Za-z0-9_.*?+@-]"
PATH_RE = re.compile(
    r"(?<![A-Za-z0-9_./-])(?:/run|/boot/x7game|/share/system|/tmp(?=/x7))"
    r"(?:/" + NAME + r"+)*/?(?![A-Za-z0-9_])")
# a path below a folder the test does not know: "*/x7-emu.cmd"
TAIL_RE = re.compile(
    r"(?<![A-Za-z0-9_./*-])\*(?:/" + NAME + r"+)+(?![A-Za-z0-9_/])")
# a writer's temporary name (and the one a request is taken under) is the
# file itself; "*.x7new" (what an update clears away) is not
TEMP_RE = re.compile(
    r"(?<=[^*/])\.(?:tmp|x7new|new|taken|relay)(?:\.\*)?$")
BESIDE_RE = re.compile(
    r"\?/(?:\*/)*\.?\*?\.(?:tmp|x7new|new|taken|relay)(?:\.\*)?")


def norm(path):
    """One spelling for a path: no temporary suffix, no trailing dot or /."""
    path = re.sub(r"<[^<>]*>", "*", path)
    path = re.sub(r"\*+", "*", path).rstrip("/")
    path = TEMP_RE.sub("", path.rstrip("."))
    # any file of a folder: the folder
    return re.sub(r"(?:/\*)+$", "", path)


def paths_in(text):
    return [norm(m.group(0)) for m in PATH_RE.finditer(text)]


def tails_in(text):
    """The unknown folder's "*/x": as "?/*/x" """
    return ["?/" + norm(m.group(0)) for m in TAIL_RE.finditer(text)
            if telling(m.group(0)) and not PATH_RE.search(m.group(0))]


def loose(value):
    """The tail of a path that is written: also "*/index", whose last part
    says less than telling() asks for."""
    value = re.sub(r"\*+", "*", value)
    if value.startswith("/") or not re.fullmatch("(?:%s|/)+" % NAME, value) or \
            not re.search(r"[A-Za-z0-9]{2}", value.rsplit("/", 1)[-1]) or \
            "/" not in value:
        return []
    return ["?/" + norm(value)]


def telling(path):
    """Is the last part a name that says which file it is? "logs" is not,
    "boot-resume" and "*.pos" are."""
    last = path.rsplit("/", 1)[-1]
    return bool(re.search(r"[a-z0-9]{2}", last) and re.search(r"[-.]", last))


class Seen:
    """What the code names: {path: {file: {"lines": set, "writes": set}}},
    the lines as (file, number)."""

    def __init__(self):
        self.by_path = {}
        self.where = {}		# short name -> path in the repo
        self.unknown = set()	# (function, path, file, line, "C" or "shell")
        # (program, function, argument) that a function writes -> where
        self.helpers = {}
        # (program, function, argument) that is handed on to another
        # function: {(function, argument): where}
        self.passes = {}
        # (program, function, argument, or None: what it returns) that a
        # function puts a path into -> {the path: where}
        self.fills = {}
        # (program, function) that puts one argument into another -> where
        self.copies = {}
        # (program, function) that writes a file whose name it makes of
        # arguments ("%s/%s%s") -> (the arguments, where)
        self.makes = {}
        self.defs = {}		# (program, function) -> is it static?
        self.sh_helpers = {}	# (script:function, argument) -> where
        # (program, name) of every C function, and macro with arguments
        self.names = set()
        self.users = {}		# a sourced or common/ file -> who uses it
        self.makefiles = {}	# folder -> its Make

    def add(self, path, name, line, write=False):
        e = self.by_path.setdefault(path, {}).setdefault(
            name, {"lines": set(), "writes": set()})
        e["lines"].add((name, line))
        if write:
            e["writes"].add((name, line))


# ----------------------------------------------------------------- shell
# what an argument of a function holds, in the function's own lines: "\2" and
# its number, "@" for any
ARG_RE = re.compile("\2([0-9@])")
ASSIGN_RE = re.compile(
    r"(?:^|[\s;(&|{])(?:local\s+|export\s+|readonly\s+)?"
    r"([A-Za-z_][A-Za-z0-9_]*)=(\"[^\"]*\"|'[^']*'|[^\s;|&()]*)")
VAR_RE = re.compile(
    r"\$(?:([A-Za-z_][A-Za-z0-9_]*|[0-9#?!$@*])|"
    r"\{([A-Za-z_][A-Za-z0-9_]*|[0-9])(?::?-([^}]*)|[#%][^}]*)?\})")
REDIR_RE = re.compile(r"(?<![<&=-])>{1,2}\|?\s*[\"']?([^\s\"';|&()]+)")
FOR_RE = re.compile(r"\bfor\s+([A-Za-z_][A-Za-z0-9_]*)\s+in\s+([^;]*)")
FUNC_RE = re.compile(r"^\s*(?:function\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*\(\)")
# words before the command: "if ! rm -f x", "elif mv", "trap 'rm x' EXIT"
LEAD = {"!", "if", "then", "elif", "else", "while", "until", "do", "time",
        "trap", "eval", "exec", "command", "builtin", "nohup", "busybox",
        "env", "setsid"}
LEAD_ARGS = {"nice", "ionice", "timeout", "xargs", "chrt"}
SHELLS = {"sh", "ash", "dash", "bash"}


def strip_shell_comment(line):
    """The line without its comment (a # that starts a word, not quoted)."""
    quote = None
    i = 0
    while i < len(line):
        c = line[i]
        if c == "\\" and quote != "'":
            i += 2
            continue
        if quote:
            if c == quote:
                quote = None
        elif c in "\"'":
            quote = c
        elif c == "#" and (i == 0 or line[i - 1] in " \t;(") :
            return line[:i]
        i += 1
    return line


def shell_lines(text):
    """(line number, text) with comments gone and "\\" lines joined."""
    out, held, start = [], "", 0
    for n, line in enumerate(text.split("\n"), 1):
        line = line.rstrip("\r")
        if not held:
            start = n
        if re.match(r"\s*#", line):
            line = ""
        else:
            line = strip_shell_comment(line)
        if line.endswith("\\"):
            held += line[:-1] + " "
            continue
        out.append((start, held + line))
        held = ""
    if held:
        out.append((start, held))
    return out


def command(text):
    """The words of a command, without what stands before it."""
    words = text.replace('"', "").replace("'", "").split()
    while words:
        w = words[0]
        if re.match(r"[A-Za-z_][A-Za-z0-9_]*=", w) or w in LEAD:
            words.pop(0)
        elif w in LEAD_ARGS:
            words.pop(0)
            while words and re.match(r"-|[0-9]+[smh]?$", words[0]):
                words.pop(0)
        elif w in SHELLS and words[1:2] == ["-c"]:
            del words[:2]
        else:
            break
    return words


class Script:
    """A shell file, and the ones it sources or is sourced by."""

    def __init__(self, text, name):
        self.name = name
        self.sources, self.users = [], []
        self.preset = PRESET.get(name, {})
        # "for f in a b": each line that uses $f, once for each word
        self.lines, loops = [], {}
        for n, line in shell_lines(text):
            m = FOR_RE.search(line)
            if m:
                loops[m.group(1)] = m.group(2).split()
            for m in ASSIGN_RE.finditer(line):
                loops.pop(m.group(1), None)
            more = [line]
            for var, words in loops.items():
                use = re.compile(r"\$(?:%s\b|\{%s\})" % (var, var))
                if use.search(line) and len(words) <= 16:
                    more = [use.sub(lambda _: w.strip("\"'"), x)
                            for x in more for w in words]
            self.lines += [(n, x) for x in more]
        self.assigns = {}	# variable -> [(line, raw value, indentation)]
        self.funcs = {}		# function -> its first and last line
        self.mark = None	# the function whose arguments are told apart
        todo = []
        for n, line in self.lines:
            m = FUNC_RE.match(line)
            depth = len(line) - len(line.lstrip())
            if m:
                self.funcs[m.group(1)] = (n, n)
                if not re.search(r"[})]\s*$", line):
                    todo.append((m.group(1), n, depth))
            elif todo and re.match(r"\s*[})]", line) and \
                    depth <= todo[-1][2]:
                f, at, _ = todo.pop()
                self.funcs[f] = (at, n)
            for m in ASSIGN_RE.finditer(line):
                val = m.group(2)
                if val[:1] in "\"'":
                    val = val[1:-1]
                self.assigns.setdefault(m.group(1), []).append(
                    (n, val, len(line) - len(line.lstrip())))

    def linked(self):
        """The scripts whose variables and functions this one has too: what
        it sources, who sources it, and what those source."""
        out = []

        def down(s):
            for o in s.sources:
                if o is not self and o not in out:
                    out.append(o)
                    down(o)

        def up(s):
            for o in s.users:
                if o is not self and o not in out:
                    out.append(o)
                    up(o)
                    down(o)
        down(self)
        up(self)
        return out

    def value(self, var, n, depth, other):
        """The assignment before line n, else the first one after it. other:
        the one before that, when the two are the arms of an "if" (SYS is
        /share/system, or /tmp/x7-system without a card)."""
        if var in self.preset:
            return self.preset[var]
        if depth > 8:
            return None
        got, own = self.assigns.get(var), None
        if got:
            i = max([i for i, a in enumerate(got) if a[0] <= n] or [0])
            if other and i and got[i][2] and got[i - 1][2] == got[i][2] and \
                    got[i][0] - got[i - 1][0] <= 6:
                i -= 1
            at, val, _ = got[i]
            own = self.expand(val, at - 1 if var in val else at, depth + 1,
                              other)
            if self.mark and not self.mark[0] <= at <= self.mark[1]:
                own = ARG_RE.sub("*", own)
            if own:
                return own
            # (empty first, set for real later: not known here)
            if any(a[1] for a in got if var not in a[1]):
                own = None
        for s in self.linked():
            vals = [a for a in s.assigns.get(var, []) if a[1] and
                    var not in a[1]]
            if vals:
                at, val, _ = vals[min(int(other), len(vals) - 1)]
                return s.expand(val, at, depth + 1, other)
        return own

    def expand(self, s, n, depth=0, other=False):
        def sub(m):
            var = m.group(1) or m.group(2)
            v = self.value(var, n, depth, other) if var[0].isalpha() or \
                var[0] == "_" else None
            if self.mark and (var in "@*" or var.isdigit() and var != "0"):
                # (after a "shift", nobody knows which)
                return "\2" + (var if var.isdigit() and not self.mark[2]
                               else "@")
            if v is None:
                v = m.group(3)
                if v is not None:
                    v = self.expand(v, n, depth + 1, other) \
                        if depth < 8 else v
            return "*" if v is None else v
        return VAR_RE.sub(sub, s)

    def sourced(self):
        """The arguments of the "." commands, as far as they are known."""
        for n, line in self.lines:
            if not re.search(r"(?:^|[\s;&|({])(?:\.|source)\s", line):
                continue
            for cmd in re.split(r"[;|&(){}]", self.expand(line, n)):
                words = command(cmd)
                if len(words) > 1 and words[0] in (".", "source"):
                    yield n, words[1]


def shell_key(script, func, program):
    """The names the lists have for a function a script calls: of the script
    that has it. None: no function, a command."""
    if func in script.funcs:
        return [program(script.name) + ":" + func]
    return sorted({program(o.name) + ":" + func for o in script.linked()
                   if func in o.funcs}) or None


def shell_args(script, func, program, does):
    """Which of its arguments (from 1, "@": any) a script's function writes.
    does: what is known of the others, {name in the lists: arguments}."""
    a, b = script.funcs[func]
    body = [(n, line) for n, line in script.lines if a <= n <= b]
    shift = any(re.search(r"(?:^|[\s;&|{])shift\b", line) for _, line in body)
    out = {}
    script.mark = (a, b, shift)
    try:
        for n, line in body:
            line = FUNC_RE.sub("", line)
            if "$" not in line:
                continue
            full = script.expand(line, n)
            words = [m.group(1) for m in REDIR_RE.finditer(full)]
            for cmd in re.split(r"[;|&(){}`]", REDIR_RE.sub(" ", full)):
                cmd = command(cmd)
                if not cmd:
                    continue
                keys = shell_key(script, cmd[0], program)
                if not keys:
                    words += written(cmd)
                for k in keys or []:
                    got = does.get(k, set())
                    words += cmd[1:] if "@" in got else \
                        [cmd[i] for i in got if i < len(cmd)]
            for w in words:
                # the last part of the path: "$1", "$1.new", "$dir/$1"
                for i in ARG_RE.findall(w.rstrip("/").rsplit("/", 1)[-1]):
                    out.setdefault(i if i == "@" else int(i), n)
    finally:
        script.mark = None
    return out


def check_shell_functions(scripts, program, seen, errors):
    """What somebody has said about a script's function, against what it
    does with its arguments."""
    does, more = {}, True
    while more:
        more = False
        for s in scripts.values():
            for f in s.funcs:
                k = program(s.name) + ":" + f
                got = shell_args(s, f, program, does)
                if set(got) - does.get(k, set()):
                    does.setdefault(k, set()).update(got)
                    more = True
                for i, n in sorted(got.items(), key=str):
                    seen.sh_helpers.setdefault((k, i), (s.name, n))
    have = {program(s.name) + ":" + f for s in scripts.values()
            for f in s.funcs}
    for (k, i), (name, n) in sorted(seen.sh_helpers.items(), key=str):
        what = SH_WRITES.get(k)
        which = "one of its arguments" if i == "@" else "its argument %d" % i
        if k in SH_READS or what and i != "@" and not (
                what in ("all", "last") or
                i == {"first": 1, "second": 2}[what]):
            errors.append(
                "%s:%d: %s() writes the file that is %s, but in %s it is in "
                "%s: put it right there."
                % (seen.where[name], n, k, which, SELF,
                   "SH_WRITES as \"%s\"" % what if what else "SH_READS"))
    for k in sorted((SH_READS | {k for k in SH_WRITES if ":" in k}) - have):
        errors.append("%s in %s has %s, and there is no such function (any "
                      "more): take it out" % (
                          "SH_READS" if k in SH_READS else "SH_WRITES",
                          SELF, k))


def written(words, what=None):
    """The arguments a command changes; what: SH_WRITES' word for a function
    of a script."""
    args = [w for w in words[1:] if not w.startswith("-")]
    what = what or SH_WRITES.get(words[0])
    if what == "all":
        return args
    if what:
        return {"first": args[:1], "second": args[1:2],
                "last": args[-1:]}[what]
    if words[0] == "find" and {"-delete", "rm"} & set(words):
        return args
    if words[0] == "sed" and any(re.match(r"-[a-zA-Z]*i", w) for w in words):
        return args
    if words[0] == "dd":
        return [w[3:] for w in args if w.startswith("of=")]
    return []


def scan_shell(script, seen, env, program=str):
    name = script.name

    def names(text):
        return paths_in(text) + tails_in(text)

    both = [(n, script.expand(line, n), script.expand(line, n, 0, True))
            for n, line in script.lines]
    for n, full in [(n, a) for n, a, _ in both] + \
            [(n, b) for n, a, b in both if a != b]:
        plain = full.replace('"', "").replace("'", "")
        # a folder kept in a variable (RUN=/run) is what the uses of the
        # variable say; the bare folder is no name of its own there
        bare = set()
        for m in ASSIGN_RE.finditer(full):
            val = m.group(2).strip("\"'")
            bare.add(norm(val))
            if m.group(1).startswith("X7") and PATH_RE.fullmatch(val):
                env.setdefault(m.group(1), norm(val))
        found = names(plain)
        for p in found:
            if not (p in ROOTS and p in bare):
                seen.add(p, name, n)
        if not found:
            continue
        for m in REDIR_RE.finditer(full):
            for p in names(m.group(1)):
                seen.add(p, name, n, True)
        for cmd in re.split(r"[;|&(){}`]", REDIR_RE.sub(" ", full)):
            words = command(cmd)
            if not words:
                continue
            keys = shell_key(script, words[0], program)
            for what in {SH_WRITES.get(k) for k in keys} - {None} \
                    if keys else [None]:
                for w in written(words, what):
                    for p in names(w):
                        seen.add(p, name, n, True)
            for k in keys or []:
                if k in SH_WRITES or k in SH_READS:
                    continue
                for w in words[1:]:
                    if PATH_RE.fullmatch(w) or TAIL_RE.fullmatch(w):
                        for p in names(w):
                            seen.unknown.add((k, p, name, n, "shell"))


# --------------------------------------------------------------------- C
C_TOKEN = re.compile(
    r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'|"
    r"[A-Za-z_][A-Za-z0-9_]*|\n|[^\sA-Za-z_]", re.S)
DEFINE_RE = re.compile(
    r"^[ \t]*#[ \t]*define[ \t]+([A-Za-z_][A-Za-z0-9_]*)(?![(A-Za-z0-9_])"
    r"((?:[^\n\\]|\\.|\\\n)*)", re.M | re.S)
# what a parameter holds, for a function's own body: its name and number
PARAM_RE = re.compile("\1(\\w+):([0-9]+)\1")
KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "defined",
            "else", "do", "case"}


def c_tokens(text):
    """[(line, kind, text)]: "s" a string, "i" a name, "p" the rest."""
    out, line = [], 1
    for m in C_TOKEN.finditer(text.replace("\\\r\n", "\\\n")):
        t = m.group(0)
        if t[0] == '"':
            out.append((line, "s", t[1:-1]))
        elif t[0].isalpha() or t[0] == "_":
            out.append((line, "i", t))
        elif t != "\n" and not t.startswith(("/*", "//")):
            out.append((line, "p", t))
        line += t.count("\n")
    return out


def c_text(text):
    """The text without its comments, without the lines only the test builds
    have (X7_HEADLESS) and without the other # lines but #define; as many
    lines as before."""
    text = C_TOKEN.sub(
        lambda m: " " + "\n" * m.group(0).count("\n")
        if m.group(0).startswith(("/*", "//")) else m.group(0),
        text.replace("\r\n", "\n"))
    out, stack, cont = [], [], False
    for line in text.split("\n"):
        was, cont = cont, line.endswith("\\")
        m = re.match(r"\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", line)
        if m:
            what, cond = m.groups()
            if what in ("ifdef", "ifndef", "if"):
                test = re.search(r"\bX7_HEADLESS\b", cond) and \
                    "||" not in cond
                no = what == "ifndef" or re.search(
                    r"!\s*(?:defined\s*\(?\s*)?X7_HEADLESS", cond)
                stack.append((bool(test), not no))
            elif what in ("else", "elif") and stack:
                stack[-1] = (stack[-1][0], not stack[-1][1])
            elif stack:
                stack.pop()
            out.append("")
        elif any(test and arm for test, arm in stack):
            out.append("")
        elif re.match(r"\s*#\s*(?!define\b)[a-z]", line) and not was:
            out.append("")
        else:
            out.append(line)
    return "\n".join(out)


def c_macros(text):
    """{name: (line, tokens)} of the macros that are only strings and names."""
    out = {}
    for m in DEFINE_RE.finditer(text):
        toks = c_tokens(m.group(2).replace("\\\n", " "))
        toks = [t for t in toks if t[2] not in ("(", ")") or t[1] == "s"]
        if toks and all(k in "si" for _, k, _ in toks):
            out.setdefault(m.group(1), (text.count("\n", 0, m.start()) + 1,
                                        [(k, t) for _, k, t in toks]))
    return out


def splits(toks, sep):
    """The tokens between the sep that are in no brackets."""
    depth, out = 0, [[]]
    for t in toks:
        if t[1] == "p":
            depth += (t[2] in "([{") - (t[2] in ")]}")
            if t[2] == sep and depth == 0:
                out.append([])
                continue
        out[-1].append(t)
    return out


class CFile:
    def __init__(self, text, name, header_macros, env, program=None):
        self.name, self.env = name, env
        self.program = program or name
        text = c_text(text)
        own = c_macros(text)
        self.macros = dict(header_macros)
        self.macros.update(own)
        used = set()
        # the #define lines go: what counts is who uses the macro
        body = DEFINE_RE.sub(lambda m: "\n" * m.group(0).count("\n"), text)
        # strings and string macros side by side are one string
        self.items = []			# (line, kind, text), kind also "S"
        for line, k, t in c_tokens(body):
            v = t if k == "s" else self.macro(t) if k == "i" else None
            if v is None:
                self.items.append((line, k, t))
                continue
            if k == "i":
                used.add(t)
            if self.items and self.items[-1][1] == "S":
                self.items[-1] = (self.items[-1][0], "S",
                                  self.items[-1][2] + v)
            else:
                self.items.append((line, "S", v))
        # a macro nothing uses still names the path (not in a header: there
        # the files that use it do)
        self.unused = []
        if name.endswith(".c"):
            rest = DEFINE_RE.sub("", text)
            for m, (line, _) in own.items():
                if m not in used and not re.search(r"\b%s\b" % m, rest) and \
                        not any(("i", m) in v[1]
                                for v in self.macros.values()):
                    self.unused.append((line, self.macro(m) or ""))
        # the closing bracket of each opening one
        self.close, stack = {}, []
        for i, (_, k, t) in enumerate(self.items):
            if k == "p" and t in "([{":
                stack.append(i)
            elif k == "p" and t in ")]}" and stack:
                self.close[stack.pop()] = i
        self.fields = self.structs()
        self.outer, self.names_outer = {}, self.file_names()
        self.inner = {}
        self.members = {}		# field -> what any structure has in it
        self.others = {}		# ... from the files with the same header
        self.func, self.params = "", {}

    def macro(self, m, depth=0):
        """The string a macro is, None when it is something else."""
        if m not in self.macros or depth > 8:
            return None
        out = ""
        for k, t in self.macros[m][1]:
            v = t if k == "s" else self.macro(t, depth + 1)
            if v is None:
                return None
            out += v
        return out

    def structs(self):
        """{struct: its fields in order}."""
        out, it = {}, self.items
        for i in range(len(it) - 2):
            if it[i][2] == "struct" and it[i + 1][1] == "i" and \
                    it[i + 2][1:] == ("p", "{") and i + 2 in self.close:
                f = []
                for part in splits(it[i + 3:self.close[i + 2]], ";"):
                    ids = [t[2] for t in splits(part, "[")[0] if t[1] == "i"]
                    if ids:
                        f.append(ids[-1])
                out[it[i + 1][2]] = f
        return out

    def file_names(self):
        """The variables outside the functions: they keep their values."""
        out, i, it = set(), 0, self.items
        while i < len(it):
            if it[i][1] == "p" and it[i][2] in "{(":
                i = self.close.get(i, i)
            elif it[i][1] == "i" and i + 1 < len(it) and \
                    it[i + 1][1] == "p" and it[i + 1][2] in "[=;,":
                out.add(it[i][2])
            i += 1
        return out

    # --- the values of variables: sets of strings, "*" for what is unknown
    def put(self, key, vals):
        if "." in key and vals:
            self.members.setdefault(key.split(".")[-1], set()).update(
                {PARAM_RE.sub("*", v) for v in vals})
        if key.split(".")[0] in self.names_outer and \
                key.split(".")[0] not in self.params:
            self.outer.setdefault(key, set()).update(vals)
            return
        had = self.inner.get(key)
        # not used yet: the other arm of an "if"
        if had and not had[1]:
            had[0].update(vals)
        elif vals:
            self.inner[key] = [set(vals), False]
        else:
            self.inner.pop(key, None)

    def get(self, key):
        if key in self.inner:
            self.inner[key][1] = True
            return self.inner[key][0]
        if key in self.outer:
            return self.outer[key]
        # s->cache, filled by another function of the file
        f = key.split(".")[-1]
        return self.members.get(f, set()) | self.others.get(f, set()) \
            if "." in key else set()

    @staticmethod
    def clean(s):
        s = re.sub(r"%[-+ 0#]*[0-9*]*(?:\.[0-9*]+)?(?:hh|h|ll|l|z|j)?"
                   r"[diuxXscp]", "*", s)
        # "system/positions": under /share, which the caller puts before it
        return re.sub(r"^system/", "/share/system/", s)

    @staticmethod
    def key(arg):
        """a, &a, *a, a[..], a.b and a->b as the name of a value."""
        t = [x[2] for x in arg]
        while t and t[0] in ("&", "*"):
            t.pop(0)
        if t and t[-1] == "]" and "[" in t:
            t = t[:t.index("[")]
        t = "".join(t).replace("->", ".")
        return t if re.fullmatch(r"[A-Za-z_]\w*(?:\.\w+)*", t) else None

    def values(self, arg, depth=0):
        """What strings an expression may be."""
        while len(arg) > 1 and arg[0][1:] == ("p", "("):
            inside = splits(arg, "\0")[0]
            d = 0
            for j, t in enumerate(inside):
                if t[1] == "p":
                    d += (t[2] in "([{") - (t[2] in ")]}")
                    if d == 0:
                        break
            if j == len(arg) - 1:
                arg = arg[1:-1]			# (x)
            elif all(t[1] == "i" or t[2] == "*" for t in arg[1:j]):
                arg = arg[j + 1:]		# (char *)x
            else:
                break
        if not arg or depth > 4:
            return set()
        if arg[0][1] == "S" and len(arg) == 1:
            return {self.clean(arg[0][2])}
        arms = splits(arg, "?")
        if len(arms) > 1:
            out = set()
            for a in splits([t for x in arms[1:] for t in x], ":"):
                out |= self.values(a, depth + 1)
            return out
        if arg[0][1] == "i" and len(arg) > 2 and arg[1][1:] == ("p", "("):
            args = splits(arg[2:-1], ",")
            if arg[0][2] in GIVES:
                return self.values(args[-1], depth + 1)
            if arg[0][2] == "getenv" and args[0]:
                p = self.env.get(args[0][0][2])
                return {p} if p else set()
            got = RETURNS.get(self.program + ":" + arg[0][2],
                              RETURNS.get(arg[0][2]))
            return {got} if got else set()
        key = self.key(arg)
        return set(self.get(key)) if key else set()

    def filled(self, how, args):
        """What INTO's functions put into their buffer."""
        if isinstance(how, int):
            return self.values(args[how]) if len(args) > how else set()
        if how == "append":
            old = self.values(args[0]) or {"*"}
            return {a + b for a, b in itertools.islice(itertools.product(
                old, self.values(args[1])), 16)}
        if how == "format1":
            how, args = "format", args[:1] + args[:1] + args[1:]
        vals = [self.values(a) or {"*"} for a in args[2:]]
        if how == "format" and vals:
            out = set()
            if not (len(args[2]) == 1 and args[2][0][1] == "S"):
                return vals[0] - {"*"}
            for pick in itertools.islice(itertools.product(*vals), 16):
                s = pick[0]
                for v in pick[1:]:
                    s = s.replace("*", v.replace("*", "\0"), 1)
                out.add(s.replace("\0", "*"))
            return out
        if how != "format" and len(vals) >= 2:
            slash = "" if how == "suffix" else "/"
            return {p[0] + slash + "".join(p[1:]) for p in
                    itertools.islice(itertools.product(*vals), 16)}
        return set()

    @staticmethod
    def named(value):
        """The paths a value is or holds, "?/..." below an unknown folder."""
        value = PARAM_RE.sub("*", value)
        # a folder and "system/x", which clean() put /share before
        value = re.sub(r"^.*//(?=share/system/)", "/", value)
        got = paths_in(value)
        if got or value.startswith("/") or re.search(r"[^\w.*/+@-]", value):
            return got
        # (a bare word needs its dot: "x7-bench" is a program)
        return ["?/" + norm(value)] if telling(value) and \
            ("/" in value or "." in value) else []

    def assign(self, i):
        """items[i] is a name: when it is given a value here, keep it."""
        it = self.items
        j = i + 1
        while j < len(it) and it[j][1:] == ("p", "[") and j in self.close:
            j = self.close[j] + 1
        if j + 1 >= len(it) or it[j][1:] != ("p", "=") or \
                it[j + 1][1:] == ("p", "="):
            return
        start = i
        while start >= 2 and it[start - 1][1:] == ("p", ".") and \
                it[start - 2][1] == "i":
            start -= 2
        while start >= 3 and it[start - 1][2] == ">" and \
                it[start - 2][2] == "-" and it[start - 3][1] == "i":
            start -= 3
        key = self.key(it[start:i + 1])
        if key is None:
            return
        if it[j + 1][1:] == ("p", "{") and j + 1 in self.close:
            parts = splits(it[j + 2:self.close[j + 1]], ",")
            fields = self.fields.get(it[i - 1][2], []) if i > 1 and \
                it[i - 2][2] == "struct" and it[i + 1][2] != "[" else None
            if fields is None:
                self.put(key, {self.clean(t[2]) for p in parts for t in p
                               if t[1] == "S"})
                return
            for n, p in enumerate(parts):
                f = fields[n] if n < len(fields) else ""
                if len(p) > 3 and p[0][2] == "." and p[2][2] == "=":
                    f, p = p[1][2], p[3:]
                got = self.values(p)
                if f and got:
                    self.put(key + "." + f, got)
            return
        end, d = j + 1, 0
        while end < len(it):
            t = it[end]
            if t[1] == "p":
                if t[2] in ")]}" and d == 0 or t[2] in ";," and d == 0:
                    break
                d += (t[2] in "([{") - (t[2] in ")]}")
            end += 1
        got = self.values(it[j + 1:end])
        if got:
            self.put(key, got)
            # *out = path, out->file = path
            if start and it[start - 1][1:] == ("p", "*") and \
                    it[start - 2][1] != "i" or "." in key:
                self.gives(key, got, it[i][0])

    def gives(self, key, vals, line):
        """The function puts them into what a parameter points to. (A field
        of it: every file with the structure's header knows, see others.)"""
        n = self.params.get(key) if key else None
        if self.seen and n is not None and self.func not in INTO:
            self.given(n, vals, line)

    def given(self, n, vals, line):
        for v in vals:
            if any(int(m.group(2)) != n for m in PARAM_RE.finditer(v)):
                self.seen.copies.setdefault((self.program, self.func),
                                            (self.name, line))
            for p in self.named(v) or loose(PARAM_RE.sub("*", v)):
                self.seen.fills.setdefault(
                    (self.program, self.func, n), {}).setdefault(
                        p, (self.name, line))

    def scan(self, seen):
        # twice: a variable of the file may be set below where it is used
        # (scan() below has done the first one)
        self.walk(seen)
        for line, v in self.unused:
            for p in paths_in(self.clean(v)):
                seen.add(p, self.name, line)

    def walk(self, seen):
        name, it, depth = self.name, self.items, 0
        self.inner, self.seen = {}, seen
        for i, (line, k, t) in enumerate(it):
            if k == "S":
                if seen:
                    for p in self.named(self.clean(t)):
                        seen.add(p, name, line)
                continue
            if k == "p":
                depth += (t == "{") - (t == "}")
                if t == "}" and depth <= 0:
                    depth = 0
                    self.inner, self.params = {}, {}
                continue
            self.assign(i)
            if t == "return" and seen and depth and self.func not in GIVES:
                back = splits(it[i + 1:i + 60], ";")[0]
                self.given(None, self.values(back), line)
            if t in KEYWORDS or i + 1 not in self.close or \
                    it[i + 1][2] != "(":
                continue
            args = splits(it[i + 2:self.close[i + 1]], ",")
            end = self.close[i + 1]
            if depth == 0 and end + 1 < len(it) and it[end + 1][2] == "{":
                # a function: its parameters
                self.func, self.params = t, {}
                if seen:
                    b = i
                    while b and it[b - 1][2] not in (";", "}", ")"):
                        b -= 1
                    seen.defs[(self.program, t)] = \
                        "static" in [x[2] for x in it[b:i]]
                for n, a in enumerate(args):
                    ids = [x[2] for x in splits(a, "[")[0] if x[1] == "i"]
                    if ids:
                        self.params[ids[-1]] = n
                        self.inner[ids[-1]] = [
                            {"\1%s:%d\1" % (t, n)}, True]
                continue
            fills = FILLS.get(self.program + ":" + t, FILLS.get(t))
            if fills and not depth:
                continue			# its declaration
            if t in INTO or fills:
                to = args[fills[0]] if fills and fills[0] < len(args) \
                    else args[0]
                key = self.key(to)
                got = {re.sub("<[^<>]*>", "*", fills[1])} if fills else \
                    self.filled(INTO[t], args)
                if key:
                    self.put(key, got)
                elif to:
                    # behind what is there: path + len
                    key = self.key(splits(to, "+")[0]) or self.key(to[-1:])
                    if key and got:
                        self.put(key, got | set(self.get(key)))
                self.gives(key, got, line)
                if seen:
                    for v in got:
                        for p in self.named(v):
                            seen.add(p, name, line)
                continue
            if t == "getenv" and seen:
                for v in self.values(it[i:self.close[i + 1] + 1]):
                    seen.add(v, name, line)
                continue
            if not seen:
                continue
            write = WRITES.get(self.program + ":" + t, WRITES.get(t))
            if t in ("open", "openat"):
                flags = {x[2] for a in args for x in a}
                write = ((t == "openat"),) if flags & {
                    "O_WRONLY", "O_RDWR", "O_CREAT", "O_TRUNC", "O_APPEND"} \
                    or not flags & {"O_RDONLY", "O_PATH"} else ()
            elif t in ("fopen", "freopen") and len(args) > 1:
                mode = args[1][0][2] if args[1] else "w"
                write = (0,) if mode[:1] != "r" or "+" in mode else ()
            known = write is not None or t in READS or \
                t in GIVES or self.program + ":" + t in READS
            for n, a in enumerate(args):
                for v in self.values(a):
                    # a function that writes the file its parameter names
                    m = PARAM_RE.match(v)
                    if write and n in write and m and "/" not in v:
                        seen.helpers.setdefault(
                            (self.program, m.group(1), int(m.group(2))),
                            (name, line))
                    elif m and v == m.group(0):
                        seen.passes.setdefault(
                            (self.program, m.group(1), int(m.group(2))),
                            {}).setdefault((t, n), (name, line))
                    elif write and n in write and re.fullmatch(
                            "(?:%s)+" % PARAM_RE.pattern.replace("(", "(?:"),
                            v.rsplit("/", 1)[-1]):
                        own = PARAM_RE.findall(v)
                        seen.makes.setdefault(
                            (self.program, own[0][0]),
                            ({int(x) for _, x in own}, (name, line)))
                    if write and n in write:
                        for p in self.named(v) or \
                                loose(PARAM_RE.sub("*", v)):
                            seen.add(p, name, line, True)
                        continue
                    for p in self.named(v):
                        if write and n in write:
                            pass
                        elif not known and " " not in v:
                            seen.unknown.add((t, p, name, line, "C"))


# ------------------------------------------------------------- Makefiles
class Make:
    """What a src/Makefile builds, and of which files. It reads variables
    ($(X), $(X:.c=.o)), rules, the names in their commands and "%: %.c";
    not the "if"s (both arms count) and not make's functions."""

    def __init__(self, text, files):
        self.vars, self.needs, rule = {}, {}, []
        phony = {"all", "install", "clean"}
        text = re.sub(r"\\\r?\n[ \t]*", " ", text)
        self.any = bool(re.search(r"(?m)^%:\s*%\.c\b", text))
        lines = []
        for line in text.split("\n"):
            if line.startswith("\t"):
                lines.append(line)
                continue
            line = re.sub(r"(^|\s)#.*", "", line)
            m = re.match(r"\s*(?:override\s+|export\s+)*([\w.-]+)\s*"
                         r"(\?|\+|:{1,3})?=(.*)", line)
            if m and m.group(2) == "+":
                self.vars[m.group(1)] = self.vars.get(m.group(1), "") + \
                    " " + m.group(3)
            elif m and not (m.group(2) == "?" and m.group(1) in self.vars):
                self.vars[m.group(1)] = m.group(3)
            elif not m:
                lines.append(line)
        for line in lines:
            line = line[:1] + self.expand(line[1:]) \
                if line.startswith("\t") else self.expand(line)
            m = re.match(r"([^\t:=#][^:=]*)::?([^=]*)$", line)
            if line.startswith("\t"):
                got = [w for w in line.split() if re.search(r"\.[co]$", w)]
            elif m:
                rule = m.group(1).split()
                got = m.group(2).replace("|", " ").split()
                if ".PHONY" in rule:
                    phony |= set(got)
            else:
                continue
            for t in rule:
                self.needs.setdefault(t, set()).update(got)
        self.programs = {}		# file.c -> what is made of it
        for t in set(self.needs).union(*self.needs.values()) - phony:
            if re.search(r"^[.%]|\.[och]$|/", t):
                continue
            for f in self.sources(t, files):
                self.programs.setdefault(f, set()).add(t)

    def expand(self, s, depth=0):
        def sub(m):
            v = self.vars.get(m.group(1), "")
            v = self.expand(v, depth + 1) if depth < 8 else ""
            if m.group(2) is not None:
                a, b = m.group(2), m.group(3)
                v = " ".join(w[:-len(a)] + b if a and w.endswith(a) else w
                             for w in v.split())
            return v
        s = re.sub(r"\$\(([\w.-]+)(?::%?([^=()%]*)=%?([^()]*))?\)", sub, s)
        return re.sub(r"\$\([^()]*\)|\$.", " ", s)

    def sources(self, target, files):
        out, had, todo = set(), set(), [target]
        while todo:
            t = todo.pop()
            if t in had:
                continue
            had.add(t)
            base = t.rsplit("/", 1)[-1]
            if t.endswith(".c"):
                out.add(base)
            elif t.endswith(".o") and base[:-2] + ".c" in files and not any(
                    n.endswith(".c") for n in self.needs.get(t, ())):
                out.add(base[:-2] + ".c")
            elif self.any and t == target and t + ".c" in files:
                out.add(t + ".c")
            todo += self.needs.get(t, ())
        return out


# --------------------------------------------------- python and patches
def scan_python(text, name, seen, env):
    tree = ast.parse(text)
    docs = set()
    for node in ast.walk(tree):
        body = getattr(node, "body", None)
        if isinstance(body, list):
            docs.update(id(b.value) for b in body if isinstance(b, ast.Expr))
    for node in ast.walk(tree):
        if isinstance(node, ast.Constant) and isinstance(node.value, str) \
                and id(node) not in docs:
            tmp = Seen()
            scan_shell(Script(node.value, name), tmp, env)
            for p, files in tmp.by_path.items():
                for e in files.values():
                    seen.add(p, name, node.lineno, bool(e["writes"]))


def named_in(text):
    """The functions a C text has, and its macros with arguments."""
    text = c_text(text)
    return {n for _, n in DEF_RE.findall(text)} | set(MACRO_RE.findall(text))


def scan_patches(repo, folder, name, seen, env):
    """The added lines of a package's patches, less the ones a later patch
    takes away again, read as one C file for each file they change."""
    files = {}
    for patch in sorted(os.listdir(os.path.join(repo, folder))):
        if not patch.endswith(".patch"):
            continue
        cur = None
        for line in read(os.path.join(repo, folder, patch)).split("\n"):
            if line.startswith("+++ "):
                cur = files.setdefault(line[4:].split("\t")[0], [])
            elif cur is None or line.startswith("--- "):
                continue
            elif line.startswith("+"):
                cur.append(line[1:])
            elif line.startswith("-"):
                if line[1:] in cur:
                    cur.remove(line[1:])
    for f, lines in files.items():
        if f.endswith((".c", ".h", ".cpp", ".cc", ".hpp")):
            seen.names |= {(name, n) for n in named_in("\n".join(lines))}
            tmp = Seen()
            # (the line numbers are of no file: 0)
            c = CFile("\n".join(lines), name, {}, env)
            c.walk(None)
            c.scan(tmp)
            for p, got in tmp.by_path.items():
                for e in got.values():
                    seen.add(p, name, 0, bool(e["writes"]))
            seen.unknown |= {(t, p, n, 0, k) for t, p, n, _, k in tmp.unknown}
            for what in ("helpers", "copies", "passes", "fills", "defs",
                         "makes"):
                for k, v in getattr(tmp, what).items():
                    if what == "fills":
                        v = {p: (g, 0) for p, (g, _) in v.items()}
                    getattr(seen, what).setdefault(k, v)


BOX = "x7-sandbox.c"	# the one program that makes boxes
ROOTS = ("/run", "/boot/x7game", "/share/system", "/tmp")


def read(path):
    with open(path, "rb") as f:
        return f.read().decode("utf-8", "replace")


def is_text(path):
    with open(path, "rb") as f:
        return b"\0" not in f.read(8192)


def walk(repo, folder, pattern):
    """The files of a SOURCES line, sorted, paths from the repo's top."""
    deep = pattern.startswith("**")
    pattern = pattern[1:] if deep else pattern
    top = folder.split("*")[0].rsplit("/", 1)[0] if "*" in folder else folder
    out = []
    for d, dirs, files in os.walk(os.path.join(repo, top)):
        rel = os.path.relpath(d, repo).replace(os.sep, "/")
        if "*" not in folder and not deep:
            dirs[:] = []
        elif "*" in folder and not fnmatch.fnmatch(rel, folder):
            continue
        out += [rel + "/" + f for f in files if fnmatch.fnmatch(f, pattern)]
    return sorted(out)


def link_scripts(scripts, seen, errors):
    """Who sources whom."""
    for s in scripts.values():
        for n, arg in s.sourced():
            base = arg.rsplit("/", 1)[-1]
            o = scripts.get(base)
            if o and o is not s:
                if o not in s.sources:
                    s.sources.append(o)
                    o.users.append(s)
                    seen.users.setdefault(base, set()).add(s.name)
            elif "*" in base and s.name not in SOURCE_ANY:
                errors.append(
                    "%s:%d sources a file whose name the test cannot tell "
                    "(%s): write the name out, or add the script to "
                    "SOURCE_ANY in %s" % (seen.where[s.name], n, arg, SELF))


def scan(repo, program, fork=None):
    """program(file): its name in the table; fork: unpacked PCSX4All source."""
    seen, errors, env = Seen(), [], {}
    makes = seen.makefiles
    done, scripts, python, c_files, headers = set(), {}, [], [], {}
    roots = [(repo, s, program) for s in SOURCES]
    if fork:
        roots += [(fork, s, lambda _: "PCSX4All") for s in FORK_SOURCES]
    for root, (folder, pattern, kind), prog in roots:
        for f in walk(root, folder, pattern):
            if f in done or f.endswith((".md", ".txt", ".png", ".o", ".d")):
                continue
            base = os.path.basename(f)
            if base == "Makefile":
                makes[os.path.dirname(f)] = Make(
                    read(os.path.join(root, f)),
                    set(os.listdir(os.path.dirname(os.path.join(root, f)))))
            if kind == "script" and ("." in base and not base.endswith(".sh")
                                     or base == "Makefile"):
                continue
            if not is_text(os.path.join(root, f)):
                continue
            done.add(f)
            text = read(os.path.join(root, f))
            if kind == "c":
                label = "PCSX4All" if fork and root == fork else base
                c_files.append((f, base, text, prog, label))
                if base.endswith(".h"):
                    headers.setdefault(os.path.dirname(f), {})[base] = (
                        c_macros(c_text(text)), INCLUDE_RE.findall(text))
            elif kind == "python":
                python.append((f, base, text))
            elif base in scripts and ROOT_WORDS.search(text):
                errors.append(TWICE % (seen.where[base], f))
            elif base not in scripts:
                scripts[base] = Script(text, base)
                seen.where[base] = f

    link_scripts(scripts, seen, errors)
    for s in scripts.values():
        # (what a script it sources sources, it has as well)
        todo, had = list(s.sources), [s]
        while todo:
            o = todo.pop()
            if o not in had:
                had.append(o)
                seen.users.setdefault(o.name, set()).add(s.name)
                todo += o.sources
        scan_shell(s, seen, env, program)
    check_shell_functions(scripts, program, seen, errors)
    for f, base, text in python:
        scan_python(text, base, seen, env)
        seen.where.setdefault(base, f)

    shared = {}			# the headers of common/, by name
    for d, hs in headers.items():
        if (d + "/").startswith(COMMON + "/"):
            shared.update(hs)
    # what each library can be asked: the functions its header declares and
    # the ones its .c has for others
    asked = {}
    for f, base, text, _, _ in c_files:
        if (os.path.dirname(f) + "/").startswith(COMMON + "/"):
            text = c_text(text)
            asked.setdefault(base[:-2] + ".h", set()).update(
                CALL_RE.findall(text) if base.endswith(".h") else
                [n for st, n in DEF_RE.findall(text) if "static" not in st])
    files, fields = [], {}
    for f, base, text, prog, label in c_files:
        d = os.path.dirname(f)
        macros = {}
        # the common/ headers it includes, also through others, then its own
        todo, got = INCLUDE_RE.findall(text), set()
        direct = set(todo)
        while todo:
            h = todo.pop()
            here = headers.get(d, {}).get(h) or shared.get(h)
            if here and h not in got:
                got.add(h)
                todo += here[1]
                if h in shared:
                    macros.update(shared[h][0])
        # a user of a library includes its header, or calls it (the header
        # came through another one, or the name is written out by hand)
        plain = c_text(text)
        calls = set(CALL_RE.findall(plain)) - \
            {n for _, n in DEF_RE.findall(plain)}
        for h in asked if not base.endswith(".h") else ():
            if h != base[:-2] + ".h" and (h in direct or asked[h] & calls):
                lib = h[:-2] + ".c"
                lib = lib if any(b == lib for _, b, _, _, _ in c_files) else h
                seen.users.setdefault(lib, set()).add(base)
        for h in sorted(headers.get(d, {})):
            macros.update(headers[d][h][0])
        # the fork's whole port is one program in the table, like a patch series
        c = CFile(text, label, macros, env, prog(base))
        c.walk(None)
        c.has = got | {base}
        files.append((f, base, c))
        if base.endswith(".h"):
            fields[base] = {x for v in c.fields.values() for x in v}
    # what one file puts into a structure's field, the others with the
    # structure's header find there
    held = {}
    for _, _, c in files:
        for h in c.has:
            for x in fields.get(h, set()) & set(c.members):
                held.setdefault((h, x), set()).update(
                    v for v in c.members[x] if c.named(v))
    for f, base, c in files:
        for (h, x), v in held.items():
            if h in c.has:
                c.others.setdefault(x, set()).update(v)
        before = sum(map(len, seen.by_path.values()))
        c.scan(seen)
        if before != sum(map(len, seen.by_path.values())) and \
                seen.where.setdefault(base, f) != f:
            errors.append(TWICE % (seen.where[base], f))
        seen.where.setdefault(base, f)

    for top in PATCHES:
        for folder in sorted(os.listdir(os.path.join(repo, top))) \
                if os.path.isdir(os.path.join(repo, top)) else []:
            f = top + "/" + folder
            if os.path.isdir(os.path.join(repo, f)) and any(
                    x.endswith(".patch")
                    for x in os.listdir(os.path.join(repo, f))):
                name = PATCH_NAMES.get(folder, folder + " patches")
                seen.where[name] = f
                scan_patches(repo, f, name, seen, env)
    for _, base, text, prog, _ in c_files:
        seen.names |= {(prog(base), n) for n in named_in(text)}
    if not seen.by_path:
        errors.append("no paths found under %s: is --repo right?" % repo)
    return seen, errors


INCLUDE_RE = re.compile(r"(?m)^[ \t]*#[ \t]*include[ \t]*[\"<](?:[^\">]*/)?"
                        r"([^\"/>]+)[\">]")
CALL_RE = re.compile(r"\b([A-Za-z_]\w*)\s*\(")
MACRO_RE = re.compile(r"(?m)^[ \t]*#[ \t]*define[ \t]+(\w+)\(")
DEF_RE = re.compile(r"(?m)^([A-Za-z_][^;(){}=]*?)\b(\w+)\s*\([^;{}]*\)\s*\{")
ROOT_WORDS = re.compile("/run|/boot/x7game|/share/system|/tmp/x7")
TWICE = "%s and %s have the same name, and the table goes by file names: " \
    "rename one"


# -------------------------------------------------------------- the table
def cells(line):
    return [c.strip().replace("`", "").replace("\\|", "|")
            for c in re.split(r"(?<!\\)\|", line.strip())[1:-1]]


def box_copies(cell):
    """The readers of a cell that write a copy of the file in an app's box,
    where /run is another folder: "x7-sandbox.c (box copy)"."""
    return [n.strip() for n in
            re.findall(r"([^,()]+)\(box copy[^()]*\)", cell)]


def names(cell):
    """The files of a Writers or Readers cell; what is in () is for people."""
    cell = re.sub(r"\([^()]*\)", "", cell)
    return [n.strip() for n in cell.split(",") if n.strip() not in ("", "-")]


def block(text, which, columns):
    """The table rows between <!-- which:begin --> and <!-- which:end -->."""
    rows, errors, inside, found = [], [], False, False
    for n, line in enumerate(text.split("\n"), 1):
        line = line.strip()
        if line == "<!-- %s:begin -->" % which:
            inside = found = True
            head = True
        elif line == "<!-- %s:end -->" % which:
            inside = False
        elif inside and line.startswith("|"):
            c = cells(line)
            if head or set("".join(c)) <= set("-: "):
                head = False		# the titles, the line under them
                continue
            if len(c) != columns or not all(c):
                errors.append("%s:%d: %d cells, not %d filled ones (an empty "
                              "one is \"-\"): %s" % (DOC, n, len(c), columns,
                                                    c[0] if c else ""))
                continue
            rows.append((n, c))
        elif inside:
            head = True
    if not found or inside:
        errors.append("%s: no \"%s:begin\" ... \"%s:end\" block"
                      % (DOC, which, which))
    return rows, errors


class Row:
    def __init__(self, line, c):
        self.line, self.shown = line, c[0]
        self.tree = c[0].endswith("/")
        self.path = norm(c[0])
        self.owner = c[1]
        self.writers, self.readers = names(c[2]), names(c[3])
        self.files = self.writers + self.readers
        self.copies = box_copies(c[3])
        self.soon = c[4].startswith("soon:")
        self.unclear = self.owner.startswith("unclear")
        self.outside = self.owner.startswith("outside")


def covers(row, path):
    return path == row.path or \
        (row.tree and path.startswith(row.path + "/")) or \
        ("*" in row.path and row.writers and
         fnmatch.fnmatch(path, row.path))


class Parts:
    """The programs that are more than one file: the table names the first."""

    def __init__(self, rows, seen, repo, errors):
        self.of = {}			# file -> the name in the table
        for n, c in rows:
            at, main = "%s:%d" % (DOC, n), c[0]
            files = []
            for pat in names(c[1]):
                got = [f for f in seen.where if fnmatch.fnmatch(f, pat)]
                if not got:
                    errors.append("%s: there is no %s: take it out of the "
                                  "files of %s" % (at, pat, main))
                files += [f for f in got if f not in files]
            if main not in files:
                errors.append("%s: the name of a program is one of its files, "
                              "and %s is not among them" % (at, main))
                continue
            stem = re.sub(r"^x7-|\.[a-z]+$", "", main)
            stem = re.sub(r"\.[a-z]+$", "", stem)
            for f in files:
                if f in self.of:
                    errors.append("%s: %s is a part of %s already"
                                  % (at, f, self.of[f]))
                self.of[f] = main
                if f == main:
                    continue
                why = self.frozen(f) or \
                    self.stranger(f, main, files, stem, seen, repo)
                if why:
                    errors.append(
                        "%s: %s cannot be a part of %s: %s. The files of one "
                        "line are one program, so that a move between them "
                        "changes nothing in the tables; two programs that "
                        "write one file are two writers."
                        % (at, f, main, why))

    @staticmethod
    def frozen(f):
        for table, what in ((FROZEN, "FROZEN"), (LIBRARIES, "LIBRARIES")):
            for p, w in table.items():
                if f in names(w):
                    return "it is a program of its own in %s in %s (%s)" % (
                        what, SELF, p)
        return ""

    @staticmethod
    def stranger(f, main, files, stem, seen, repo):
        if not re.sub(r"^x7-", "", f).startswith(stem):
            return "its name does not begin with \"%s\"" % stem
        if f.endswith((".c", ".h")):
            if os.path.dirname(seen.where[f]) != \
                    os.path.dirname(seen.where[main]):
                return "it is in another folder"
            if re.search(r"(?m)^(?:int\s+)?main\s*\(",
                         c_text(read(os.path.join(repo, seen.where[f])))):
                return "it has a main() of its own"
            own = f[:-2] + ".h"
            d = os.path.dirname(seen.where[f])
            if f.endswith(".c") and own not in files and \
                    os.path.exists(os.path.join(repo, d, own)):
                return "%s says what others may ask it: it is a file of its " \
                    "own (what only the parts share is in one header of " \
                    "theirs)" % own
            made = seen.makefiles[d].programs if d in seen.makefiles else {}
            a, b = made.get(main, set()), made.get(f, set())
            if f.endswith(".c") and main.endswith(".c") and (a != b or not a):
                return "%s/Makefile makes %s of it, and %s of %s" % (
                    d, " and ".join(sorted(b)) or "nothing",
                    " and ".join(sorted(a)) or "nothing", main)
            return ""
        users = seen.users.get(f, set())
        if not users:
            return "no script sources it"
        if users - set(files):
            return "%s sources it too: it is a library" % \
                ", ".join(sorted(users - set(files)))
        return ""

    def name(self, f):
        return self.of.get(f, f)


def merged(files, parts):
    """The files of a path, the parts of a program as one."""
    out = {}
    for f, u in files.items():
        e = out.setdefault(parts.name(f), {"lines": set(), "writes": set()})
        e["lines"] |= u["lines"]
        e["writes"] |= u["writes"]
    return out


def check_libraries(rows, seen, parts, in_table, errors):
    """The sourced files and the ones of common/: who uses them is written
    down once. Returns {library: its users}."""
    users = {}
    for f, us in seen.users.items():
        lib = parts.name(f)
        us = {parts.name(u) for u in us} - {lib}
        if us:
            users.setdefault(lib, set()).update(us)
    listed = {}
    for n, c in rows:
        lib = c[0]
        listed[lib] = set(names(c[1]))
        if lib not in users:
            errors.append("%s:%d: nothing sources or includes %s: take it out"
                          % (DOC, n, lib))
            continue
        for u in sorted(users[lib] - listed[lib]):
            errors.append("%s:%d: %s uses %s now: add it to the line, and "
                          "think of the rows of %s: they are what %s does, too"
                          % (DOC, n, u, lib, lib, u))
        for u in sorted(listed[lib] - users[lib]):
            errors.append("%s:%d: %s does not use %s (any more): take it out"
                          % (DOC, n, u, lib))
    for lib in sorted(users):
        if lib in in_table and lib not in listed:
            errors.append(
                "%s names contract paths and is part of %s: add it between "
                "\"libraries:begin\" and \"libraries:end\" in %s with those as "
                "its users (or, when it is only a piece of that one program, "
                "to its line between \"parts:begin\" and \"parts:end\")"
                % (seen.where.get(lib, lib), ", ".join(sorted(users[lib])),
                   DOC))
    return users


def check_library_users(rows, code, libs, errors):
    """A library that writes: its users are its writers' names, and as frozen
    as they are."""
    writes = {w for r in rows for w in r.writers} | {
        f for files in code.values() for f, u in files.items() if u["writes"]}
    for lib in sorted(set(libs) & writes):
        was = set(names(LIBRARIES.get(lib, "")))
        new, gone = libs[lib] - was, was - libs[lib]
        if lib not in LIBRARIES:
            errors.append(
                "%s is a library now and writes files of the table: put "
                "\"%s\": \"%s\" into LIBRARIES in %s. Only programs that "
                "wrote those files themselves before are to be there."
                % (lib, lib, ", ".join(sorted(new)), SELF))
        elif new:
            errors.append(
                "%s is a new user of %s, which writes files of the table for "
                "%s: that is one more writer of them. Let one of those do it "
                "(a command, a request file). When it only reads with it, say "
                "so in the review and add it to LIBRARIES in %s."
                % (", ".join(sorted(new)), lib, ", ".join(sorted(was)), SELF))
        if gone and lib in LIBRARIES:
            errors.append("%s does not use %s any more, good: take it out of "
                          "LIBRARIES in %s, so that it stays so"
                          % (", ".join(sorted(gone)), lib, SELF))
    for lib in sorted(set(LIBRARIES) - (set(libs) & writes)):
        errors.append("LIBRARIES in %s still has %s, which is no library that "
                      "writes: take it out" % (SELF, lib))


def follow(seen):
    """A function that hands its argument to one that writes the file writes
    it too, over any number of them."""
    more = True
    while more:
        more = False
        for (prog, func, n), to in seen.passes.items():
            if (prog, func, n) in seen.helpers:
                continue
            for (t, m), where in to.items():
                progs = [prog] if (prog, t) in seen.defs else \
                    [q for (q, f), static in seen.defs.items()
                     if f == t and not static]
                if any((q, t, m) in seen.helpers for q in progs):
                    seen.helpers[(prog, func, n)] = where
                    more = True
                    break


def check_functions(seen, parts, tail_of, at, errors, fork=None):
    """What somebody has said about a function, against what it does."""
    def key(prog, func, table):
        return prog + ":" + func if prog + ":" + func in table else func

    for (prog, func, n), where in sorted(seen.helpers.items()):
        write = WRITES.get(key(prog, func, WRITES))
        if n not in write if write is not None else \
                key(prog, func, READS) in READS:
            errors.append(
                "%s: %s() writes the file its argument %d names (from 0), but "
                "in %s it is in %s: put it right there."
                % (at([where]), func, n, SELF, "READS" if write is None else
                   "WRITES with only %s" % ", ".join(map(str, write))))
    for (prog, func), (args, where) in sorted(seen.makes.items()):
        if key(prog, func, READS) in READS:
            errors.append(
                "%s: %s() writes a file whose name it makes of its arguments, "
                "but in %s it is in READS: put it into WRITES, with the "
                "argument that says which file" % (at([where]), func, SELF))
    for (prog, func), where in sorted(seen.copies.items()):
        for table, what in ((READS, "READS"), (WRITES, "WRITES")):
            if key(prog, func, table) in table and func not in INTO:
                errors.append(
                    "%s: %s() puts a path it is given into another argument, "
                    "but in %s it is only in %s: its callers have the path "
                    "then. Put it into INTO." % (at([where]), func, SELF,
                                                 what))

    # a name whose function is gone: a new one of that name would be excused
    there = seen.names | set(seen.defs)
    ours = {n for _, n in there}
    for table, what in ((WRITES, "WRITES"), (READS, "READS"), (INTO, "INTO"),
                        (GIVES, "GIVES")):
        for k in sorted(table):
            if not fork and k.startswith("PCSX4All:"):
                continue
            if tuple(k.split(":")) not in there if ":" in k else \
                    k not in ours and k not in NOT_OURS:
                errors.append("%s in %s has %s, and there is no such function "
                              "(any more): take it out%s" % (
                                  what, SELF, k, "" if ":" in k else
                                  " (the C library's are in NOT_OURS too)"))

    # the ones that put a path of the table into an argument, or return it
    done = set()
    for (prog, func, n), got in sorted(seen.fills.items(), key=str):
        table, what = (RETURNS, "RETURNS") if n is None else (FILLS, "FILLS")
        k = key(prog, func, table)
        said = table.get(k)
        done.add((what, k))
        for p, where in sorted(got.items()):
            p = tail_of.get(p, p)
            if p.startswith("?/"):
                continue		# (check_tails has it)
            if said and (said == p if n is None else said[0] == n) and \
                    norm(said if n is None else said[1]) == p:
                continue
            how = "%s it" % ("returns" if n is None else
                             "puts it into its argument %d, and the callers "
                             "have" % n)
            errors.append(
                "%s: %s() makes the path %s and %s: what they do with it "
                "nobody would see. Put \"%s%s\": %s into %s in %s%s."
                % (at([where]), func, p, how,
                   prog + ":" if seen.defs.get((prog, func)) else "", func,
                   "\"%s\"" % p if n is None else "(%d, \"%s\")" % (n, p),
                   what, SELF, " (it is there for another one)" if said
                   else ""))
    for table, what in ((FILLS, "FILLS"), (RETURNS, "RETURNS")):
        for k in sorted(table):
            if not fork and k.startswith("PCSX4All:"):
                continue
            if (what, k) not in done:
                errors.append("%s in %s has %s, which puts no path anywhere "
                              "(any more): take it out" % (what, SELF, k))


def check_tails(lost, seen, parts, at, errors, fork=None):
    """A file that is written, given to a function nobody has looked at, or
    put into a caller's buffer, in a folder the test does not know, and that
    is no row: it may be a new one."""
    found = {}
    for t, files in lost.items():
        for f, u in files.items():
            if u["writes"]:
                found.setdefault((parts.name(f), t), set()).update(u["writes"])
    for got in seen.fills.values():
        for p, where in got.items():
            if p in lost:
                found.setdefault((parts.name(where[0]), p), set()).add(where)
    # (a function whose body is here writes it or not: follow() knows)
    writes = {(q, f) for q, f, _ in seen.helpers} | set(seen.makes)
    here = {f for _, f in seen.defs}
    for func, p, f, line, kind in seen.unknown:
        if p in lost and (kind == "shell" or func not in here and
                          not f.endswith(" patches") or
                          (parts.name(f), func) in writes or
                          any(g == func and not seen.defs.get((q, g))
                              for q, g in writes)):
            found.setdefault((parts.name(f), p), set()).add((f, line))
    used = set()
    for (f, t), lines in sorted(found.items()):
        # "%s.tmp": beside the file the function was given
        if BESIDE_RE.fullmatch(t):
            continue
        ok = [p for p in names(ELSEWHERE.get(f, ""))
              if fnmatch.fnmatchcase(t[2:], p)]
        used |= {(f, p) for p in ok}
        if not ok:
            errors.append(
                "%s writes %s in a folder the test does not know, and no row "
                "(or more than one) can be that. Under /run, /boot/x7game or "
                "/share/system it needs a row in %s; when it is elsewhere, "
                "add it to ELSEWHERE in %s."
                % (at(lines), t[2:], DOC, SELF))
    for f in sorted(ELSEWHERE):
        if not fork and f == "PCSX4All":
            continue
        for p in names(ELSEWHERE[f]):
            if (f, p) not in used:
                errors.append("ELSEWHERE in %s has %s for %s, which does not "
                              "write it (any more): take it out"
                              % (SELF, p, f))


def check_list(what, listed, frozen, errors, how):
    """A list that may only get shorter: UNCLEAR, OUTSIDE, SOON."""
    for r in listed:
        if r.shown not in frozen:
            errors.append("%s:%d: %s is a new row with \"%s\": %s"
                          % (DOC, r.line, r.shown, what, how))
    for p in sorted(frozen - {r.shown for r in listed}):
        errors.append("%s is not \"%s\" any more: take it out of the list in "
                      "%s, so that it does not come back" % (p, what, SELF))


def check_frozen(rows, exc, libs, errors):
    """(b) one writer, or an exception with a reason and with the writers it
    had. The image's first copy, made on the PC, is no second writer."""
    def many(r):
        return [w for w in r.writers if w != IMAGE]

    by_path = {r.path: r for r in rows}
    frozen = {norm(p): (p, set(names(w))) for p, w in FROZEN.items()}
    excepted = {}
    for n, c in exc:
        p = norm(c[0])
        if p in excepted:
            errors.append("%s:%d: the exception %s is there twice"
                          % (DOC, n, c[0]))
        excepted[p] = n
        r = by_path.get(p)
        gone = "take the exception out, and its line in FROZEN in %s" % SELF
        if r is None:
            errors.append("%s:%d: the exception %s has no row any more: %s"
                          % (DOC, n, c[0], gone))
        elif len(many(r)) < 2:
            errors.append("%s:%d: %s has one writer now: %s"
                          % (DOC, n, c[0], gone))
        elif p not in frozen:
            errors.append(
                "%s:%d: %s is a new exception. The list may only get shorter: "
                "let the owner (%s) do the writing" % (DOC, n, c[0], r.owner))
        if len(c[1]) < 15:
            errors.append("%s:%d: the exception %s needs a reason"
                          % (DOC, n, c[0]))
    for p, (shown, _) in sorted(frozen.items()):
        if p not in excepted:
            errors.append("FROZEN in %s still has %s, which is no exception "
                          "any more: take it out" % (SELF, shown))
    for r in rows:
        have = set(many(r))
        if len(have) < 2:
            continue
        if r.path not in excepted:
            errors.append(
                "%s:%d: %s has %d writers (%s). One program owns a path: let "
                "%s do the writing. The exceptions are the ones there were "
                "when this test came, and may only get fewer."
                % (DOC, r.line, r.shown, len(have), ", ".join(many(r)),
                   r.owner))
        if r.path not in frozen:
            continue
        was = frozen[r.path][1]
        new, gone = have - was, was - have
        # a library that took the place of writers that use it
        libs_new = {w for w in new if gone & libs.get(w, set())}
        if new - libs_new:
            errors.append(
                "%s:%d: %s is a new writer of %s, which has more than one "
                "already (%s). That may only get better: let one of those do "
                "it (a command, a request file)."
                % (DOC, r.line, ", ".join(sorted(new - libs_new)), r.shown,
                   ", ".join(sorted(was))))
        elif new or gone:
            errors.append(
                "%s:%d: %s has fewer writers now, good: write \"%s\" for it in "
                "FROZEN in %s, so that it stays so"
                % (DOC, r.line, r.shown, ", ".join(many(r)), SELF))


def print_frozen(rows, exc, libs):
    excepted = {norm(c[0]) for _, c in exc}
    print("FROZEN = {")
    for r in rows:
        if r.path in excepted:
            print("    \"%s\":\n        \"%s\"," % (
                r.shown, ", ".join(w for w in r.writers if w != IMAGE)))
    print("}")
    for what, got in (("UNCLEAR", [r for r in rows if r.unclear]),
                      ("OUTSIDE", [r for r in rows if r.outside]),
                      ("SOON", [r for r in rows if r.soon])):
        print("%s = set([" % what)
        for r in got:
            print("    \"%s\"," % r.shown)
        print("])")
    print("LIBRARIES = {")
    for _, c in libs:
        if any(c[0] in r.writers for r in rows):
            print("    \"%s\": \"%s\"," % (c[0], ", ".join(names(c[1]))))
    print("}")


def main(argv):
    repo = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
    if "--repo" in argv:
        repo = argv[argv.index("--repo") + 1]
    repo = os.path.normpath(repo)
    text = read(os.path.join(repo, DOC))
    tables, wrong = {}, []
    for which, columns in (("parts", 2), ("libraries", 2), ("paths", 6),
                           ("exceptions", 3)):
        tables[which], e = block(text, which, columns)
        wrong += e

    def program(f):
        return next((c[0] for _, c in tables["parts"]
                     if any(fnmatch.fnmatch(f, p) for p in names(c[1]))), f)

    fork = os.environ.get("X7_PCSX4ALL_SRC")
    if fork is None:
        got = subprocess.run(
            ["bash", os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                  "../lib/fork-src.sh"), "pcsx4all",
             "check-constants, check-paths and data_check"],
            capture_output=True, text=True)
        said = got.stdout.strip()
        if got.returncode not in (0, 1):
            print(said or "FAIL: fork-src.sh: " + got.stderr.strip())
            return 1
        if got.returncode:
            print(said)		# no archive: everything but PCSX4All is checked
            fork = ""
        else:
            fork = said
            atexit.register(shutil.rmtree, fork, ignore_errors=True)
    seen, errors = scan(repo, program, fork)
    if fork:
        seen.where.setdefault("PCSX4All", "src/port/r36sx/port.c")
    errors += wrong
    if "--list" in argv:
        for p in sorted(seen.by_path):
            print(p.replace("?/", "(an unknown folder)/"))
            for f, e in sorted(seen.by_path[p].items()):
                print("    %-20s %s%s" % (
                    f, ",".join(str(n) for _, n in sorted(e["lines"])),
                    "  WRITES " + ",".join(
                        str(n) for _, n in sorted(e["writes"]))
                    if e["writes"] else ""))
        return 0

    parts = Parts(tables["parts"], seen, repo, errors)
    exc = tables["exceptions"]
    rows = [Row(n, c) for n, c in tables["paths"]]
    if "--frozen" in argv:
        print_frozen(rows, exc, tables["libraries"])
        return 0
    by_path = {}
    for r in rows:
        if r.path in by_path:
            errors.append("%s:%d: %s is there twice (line %d)"
                          % (DOC, r.line, r.shown, by_path[r.path].line))
        by_path[r.path] = r

    # the paths below an unknown folder: the one row they can be
    tail_of, lost = {}, {}
    for t in [p for p in seen.by_path if p.startswith("?/")]:
        files = seen.by_path.pop(t)
        want = t[2:].split("/")[::-1]
        hit = []
        for r in rows:
            have = r.path.split("/")[::-1]
            if telling(r.path) and len(want) <= len(have) and (
                    want[0] == have[0] or have[0] == "*" + want[0]) and \
                    all(a in ("*", b) for a, b in
                        zip(want[1:], have[1:])):
                hit.append(r)
        if len(hit) == 1:
            path = hit[0].path
        elif not hit and re.fullmatch(r"x7-[a-z0-9-]+\.[a-z0-9.]+", want[0]) \
                and not re.search(r"\.(?:so|sh|c|h|py|cfg\.in)$", want[0]):
            # "x7-new.state" for openat() in a folder held open: /run's
            path = "/run/" + want[0]
        else:
            lost[t] = files
            continue
        tail_of[t] = path
        for f, u in files.items():
            for w in ("lines", "writes"):
                for g, n in u[w]:
                    seen.add(path, g, n, w == "writes")
    code = {p: merged(files, parts) for p, files in seen.by_path.items()}

    def row_of(path):
        got = [r for r in rows if covers(r, path)]
        return max(got, key=lambda r: (r.path == path, len(r.path))) \
            if got else None

    def at(lines):
        f, n = min(lines)
        w = seen.where.get(f, f)
        return "%s:%d" % (w, n) if n else w

    in_table = {f for r in rows for f in r.files} | \
        {f for files in code.values() for f in files}
    libs = check_libraries(tables["libraries"], seen, parts, in_table, errors)

    # (a) every path is a row, every file that names it is in the row
    for p in sorted(code):
        files = code[p]
        row = row_of(p)
        # "rm -f /run/x7-emu.*" removes every one of them
        hit = [r for r in rows if "*" in p and r is not row and
               fnmatch.fnmatch(r.path, p)]
        for r in hit:
            for f, u in sorted(files.items()):
                if u["writes"] and f not in r.writers:
                    errors.append(
                        "%s changes %s, so also %s, but %s:%d does not "
                        "have %s among its writers."
                        % (at(u["writes"]), p, r.path, DOC, r.line, f))
        if hit and row is None and all(u["writes"] for u in files.values()):
            continue
        if row is None:
            for f, u in sorted(files.items()):
                errors.append(
                    "%s names %s, which is not in %s. Add a row for it between "
                    "\"paths:begin\" and \"paths:end\": its owner, %s as a %s, "
                    "every other writer and reader, the format, and what a "
                    "reader does when it is missing or broken."
                    % (at(u["lines"]), p, DOC, f,
                       "writer" if u["writes"] else "writer or a reader"))
            continue
        for f, u in sorted(files.items()):
            if u["writes"] and f in row.copies and f == BOX:
                continue
            if u["writes"] and f not in row.writers:
                if set(row.writers) & libs.get(f, set()):
                    how = "It is a library: when the work of %s moved there, " \
                        "put it in the cell in their place (in place of each " \
                        "that does not do it by itself any more)." % ", ".join(
                            sorted(set(row.writers) & libs[f]))
                elif row.writers and f != IMAGE:
                    how = "Its owner is %s: let that program do it (a " \
                        "command, a request file). A second writer is not " \
                        "taken, also when it is written down." % row.owner
                else:
                    how = "Add it to the Writers cell."
                errors.append(
                    "%s writes (or removes) %s, but %s:%d does not have %s "
                    "among its writers%s. %s"
                    % (at(u["writes"]), p, DOC, row.line, f,
                       " (only among its readers)" if f in row.readers else "",
                       how))
            elif f not in row.files:
                errors.append(
                    "%s names %s, but %s:%d does not list %s. Add it to the "
                    "Readers cell. (Does it make, change or remove the file? "
                    "Then let the owner, %s, do it.)"
                    % (at(u["lines"]), p, DOC, row.line, f, row.owner))

    follow(seen)
    check_tails(lost, seen, parts, at, errors, fork)
    check_functions(seen, parts, tail_of, at, errors, fork)

    # a function that is given a path, and nobody has said what it does
    told = set()
    for func, p, f, line, kind in sorted(seen.unknown):
        p = tail_of.get(p, p)
        if p.startswith("?/") or (func, f) in told:
            continue
        told.add((func, f))
        lists = ("WRITES", "READS") if kind == "C" else \
            ("SH_WRITES", "SH_READS")
        errors.append(
            "%s: %s() is given %s, and the test does not know what it does "
            "with it. Add it to %s in %s when it makes, changes, renames or "
            "removes the file, %selse to %s%s."
            % (at([(f, line)]), func, p, lists[0], SELF,
               "to INTO when it puts it into another argument, "
               if kind == "C" else "", lists[1] + (
                   "" if kind == "C" else " as \"%s\"" % func),
               " (\"%s:%s\" for a static one)" % (parts.name(f), func)
               if kind == "C" else ""))
    # the table says nothing the code does not: a listed file names the
    # path, a pattern of it, a folder it is in, or a file in that folder
    def named(f, r):
        for p, files in code.items():
            if f in files and (covers(r, p) or r.path.startswith(p + "/")
                               and p not in ROOTS
                               or p.startswith(r.path + "/")
                               and r.path not in ROOTS
                               or "*" in p and fnmatch.fnmatch(r.path, p)):
                return True
        return False

    for r in rows:
        left = [f for f in r.files
                if (fork or f != "PCSX4All") and not named(f, r)]
        if r.soon and not left:
            errors.append("%s:%d: %s is marked \"soon:\", but it is there: "
                          "take the mark away, and its line in SOON in %s"
                          % (DOC, r.line, r.shown, SELF))
        elif r.soon:
            print("note: %s:%d: %s is marked \"soon:\", and %s does not name "
                  "it yet" % (DOC, r.line, r.shown, ", ".join(left)))
        for f in left if not r.soon else []:
            # where has it gone? a library this file uses, another file
            now = sorted({g for p, files in code.items() if covers(r, p)
                          for g in files} - set(r.files))
            took = [g for g in now if f in libs.get(g, set())]
            if took:
                how = "%s, which it uses, names it now: put that in the cell " \
                    "in its place" % " and ".join(took)
            elif now:
                how = "%s does now. Has the work moved there? Then put that " \
                    "in its place, else take %s out" % (", ".join(now), f)
            else:
                how = "Take it out only when %s does not touch the file any " \
                    "more: when it still does, by a way the test does not " \
                    "see (a new helper, a file that is not scanned), teach " \
                    "the test that way%s" % (f, "" if len(left) <
                                             len(r.files) else
                                             ". Nothing else names it: a row "
                                             "goes when its file is gone from "
                                             "the console, not before")
            errors.append("%s:%d: %s is listed for %s, but does not name it "
                          "(any more). %s." % (DOC, r.line, f, r.shown, how))
        for f in sorted({f for f in r.files if r.files.count(f) > 1}):
            errors.append("%s:%d: %s is listed twice for %s (a writer that "
                          "also reads is a writer)" % (DOC, r.line, f, r.shown))
        for f in sorted({f for f in r.files if parts.name(f) != f}):
            errors.append("%s:%d: %s is a part of %s: the table has only that "
                          "name" % (DOC, r.line, f, parts.name(f)))
        if r.owner not in r.writers and not r.unclear and not r.outside:
            errors.append(
                "%s:%d: the owner of %s is \"%s\", which is not one of its "
                "writers: name the one that is" % (DOC, r.line, r.shown,
                                                   r.owner))

    check_library_users([r for r in rows if not r.soon], code, libs, errors)
    check_frozen(rows, exc, libs, errors)
    check_list("unclear:", [r for r in rows if r.unclear], UNCLEAR, errors,
               "one program owns a file: decide which")
    check_list("outside:", [r for r in rows if r.outside], OUTSIDE, errors,
               "that is for a file none of our programs makes. When that is "
               "so, add it to OUTSIDE in %s, and say it in the review" % SELF)
    check_list("soon:", [r for r in rows if r.soon], SOON, errors,
               "a row comes with the code that uses it")

    if "--counts" in argv:
        print("%d paths, %d writers and %d readers listed (%d different "
              "programs or files), %d exceptions, %d with an unclear owner, "
              "%d from outside, %d soon" % (
                  len(rows), sum(len(r.writers) for r in rows),
                  sum(len(r.readers) for r in rows),
                  len({f for r in rows for f in r.files}), len(exc),
                  sum(r.unclear for r in rows), sum(r.outside for r in rows),
                  sum(r.soon for r in rows)))
        return 0
    for e in errors:
        print("FAIL: " + e)
    if errors:
        print("check-paths: %d problem%s" % (len(errors),
                                             "s" if len(errors) > 1 else ""))
        return 1
    print("ok: %d paths, every file that names one is listed; %d have more "
          "than one writer, all of them named exceptions"
          % (len(rows), len(exc)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
