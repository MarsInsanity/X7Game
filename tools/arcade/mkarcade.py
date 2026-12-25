#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""mkarcade.py - the built-in arcade names (arcade_db.h) from the arcade
cores' own driver lists.

An arcade folder without a gamelist.xml shows its zip names ("sf2",
"mslug"). The cores the image ships (libretro-fbalpha2012-cps1, -cps2,
-neogeo and libretro-mame2000) know every set they run: its full
name, year, maker, genre, players and whether it is a BIOS or a clone.
This reads that from their pinned source archives and writes a compact C
table for arcadedb.c.

  mkarcade.py [--dl DIR] [--fetch] -o arcade_db.h   write the table
  mkarcade.py [--dl DIR] [--fetch] --check FILE     exit 1 if FILE is not
                                                    what would be written
  mkarcade.py [--dl DIR] --fetch-only               only get the archives

The archives are Buildroot's (versions and sites from the packages' .mk
files), looked for in --dl, $X7_DL_DIR, $BR2_DL_DIR or ~/.buildroot-dl, in
the <dir>/<package>/<file> layout or flat. --fetch downloads the missing
ones into the first of those. Every archive is checked against the
package's .hash file, or tools/arcade/sources.sha256 when it has none.

Only the drivers in a core's committed driver list count (the core is
built from that list; nothing in its build makes a new one), minus the
entries inside #if blocks (debug and Neo Geo CD, both off in our builds).

Names: FB Alpha writes "Street Fighter II - the world warrior (910522
etc)". A parent shows "Street Fighter II: The World Warrior"; a clone keeps
its region/revision: "Street Fighter II: The World Warrior (910206 USA)".
A clone without one gets its comment, else its set name, and any names
still alike in a core get what tells them apart, so no two are the same.

MAME 2000 (MAME 0.37b5) lists its sets in src/driver.c and defines them with
GAME() and GAMEX() in src/drivers/. The ones MAME itself marks as not
working are left out: they count as not supported. Its genres are those of
the core's own metadata/catver.ini; it says nothing about players.
"""
import argparse
import hashlib
import io
import os
import re
import sys
import tarfile
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
PKG = os.path.join(REPO, "br2-external", "package")
SUMS = os.path.join(HERE, "sources.sha256")

# the cores, in the order a system with several of them looks them up
CORES = ["fbalpha2012_cps1", "fbalpha2012_cps2", "fbalpha2012_neogeo",
         "mame2000"]

# FB Alpha's genre flags as plain genres; with several flags the first of
# this list wins
GENRES = [
    ("GBF_VSFIGHT", "Fighting"),
    ("GBF_SCRFIGHT", "Beat 'em up"),
    ("GBF_HORSHOOT", "Shooter"),
    ("GBF_VERSHOOT", "Shooter"),
    ("GBF_SHOOT", "Shooter"),
    ("GBF_PLATFORM", "Platform"),
    ("GBF_RACING", "Racing"),
    ("GBF_SPORTSFOOTBALL", "Sports"),
    ("GBF_SPORTSMISC", "Sports"),
    ("GBF_PUZZLE", "Puzzle"),
    ("GBF_QUIZ", "Quiz"),
    ("GBF_MAZE", "Maze"),
    ("GBF_BREAKOUT", "Breakout"),
    ("GBF_BALLPADDLE", "Ball & paddle"),
    ("GBF_PINBALL", "Pinball"),
    ("GBF_CASINO", "Casino"),
    ("GBF_MAHJONG", "Mahjong"),
    ("GBF_MINIGAMES", "Mini-games"),
    ("GBF_MISC", "Misc"),
]
GENRE_NAMES = [""] + sorted({g for _, g in GENRES})

# the same for MAME 2000, from the start of its catver.ini's category; the
# first that fits wins, "BIOS" and "Unplayable" stay without one
MAME_GENRES = [
    ("Fighter / Versus", "Fighting"),
    ("Fighter", "Beat 'em up"),
    ("Wrestling", "Fighting"),
    ("Platform / Fighter", "Beat 'em up"),
    ("Platform", "Platform"),
    ("Shooter", "Shooter"),
    ("Maze", "Maze"),
    ("Driving", "Racing"),
    ("Sports", "Sports"),
    ("Puzzle", "Puzzle"),
    ("Quiz", "Quiz"),
    ("Breakou", "Breakout"),            # one "Breakou" in the file
    ("Ball & Paddle", "Ball & paddle"),
    ("Pinball", "Pinball"),
    ("Mahjong", "Mahjong"),
    ("Tabletop / Mahjong", "Mahjong"),
    ("Tabletop", "Misc"),
    ("Multiplay", "Mini-games"),
    ("Misc.", "Misc"),
]

# words a title keeps small unless they start it or follow ':' or '/'
SMALL = {"a", "an", "and", "as", "at", "but", "by", "for", "from", "in",
         "into", "nor", "of", "on", "or", "the", "to", "vs", "vs.", "with"}


def die(msg):
    sys.stderr.write("mkarcade.py: %s\n" % msg)
    sys.exit(1)


# ------------------------------------------------------------- archives

def mk_var(mk, var):
    with open(mk, encoding="utf-8") as f:
        for line in f:
            m = re.match(r"^%s\s*=\s*(.*?)\s*$" % re.escape(var), line)
            if m:
                return m.group(1)
    return None


def core_sources():
    """(package, archive file, url) of each core, from its .mk file"""
    out = []
    for core in CORES:
        pkg = "libretro-" + core.replace("_", "-")
        var = pkg.upper().replace("-", "_")
        mk = os.path.join(PKG, pkg, pkg + ".mk")
        if not os.path.isfile(mk):
            die("no %s" % mk)
        ver = mk_var(mk, var + "_VERSION")
        site = mk_var(mk, var + "_SITE")
        m = re.match(r"^\$\(call github,([^,]+),([^,]+),", site or "")
        if not ver or not m:
            die("%s: no version or github site" % mk)
        name = "%s-%s.tar.gz" % (pkg, ver)
        url = "https://github.com/%s/%s/archive/%s/%s" % (
            m.group(1), m.group(2), ver, name)
        out.append((pkg, name, url))
    return out


def want_hash(pkg, name):
    """the recorded sha256: the package's .hash file, else ours"""
    for f in (os.path.join(PKG, pkg, pkg + ".hash"), SUMS):
        if not os.path.isfile(f):
            continue
        with open(f, encoding="utf-8") as h:
            for line in h:
                w = line.split()
                if len(w) == 3 and w[0] == "sha256" and w[2] == name:
                    return w[1]
    return None


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def dl_dirs(opt):
    dirs = [opt, os.environ.get("X7_DL_DIR"), os.environ.get("BR2_DL_DIR"),
            os.path.expanduser("~/.buildroot-dl")]
    return [d for d in dirs if d]


def find_archive(dirs, pkg, name, want, do_fetch):
    """the archive, checked; a damaged one is an error, or with --fetch
    one to download again"""
    for d in dirs:
        for p in (os.path.join(d, pkg, name), os.path.join(d, name)):
            if os.path.isfile(p):
                got = sha256(p)
                if got == want:
                    return p
                if not do_fetch:
                    die("%s: sha256 %s, expected %s" % (p, got, want))
                sys.stderr.write("%s is damaged: fetching it again\n" % p)
    return None


def fetch(d, pkg, name, url, want):
    os.makedirs(os.path.join(d, pkg), exist_ok=True)
    path = os.path.join(d, pkg, name)
    part = path + ".part"
    # a busy server (a 503, a lost connection) gets some patience: a failed
    # download ends a whole release run
    for wait in (2, 10, 30, 60, 120, 0):
        try:
            with urllib.request.urlopen(url, timeout=120) as r, \
                    open(part, "wb") as f:
                while True:
                    block = r.read(1 << 20)
                    if not block:
                        break
                    f.write(block)
            break
        except OSError as e:
            if os.path.exists(part):
                os.unlink(part)
            code = getattr(e, "code", 503)
            if not wait or (code < 500 and code != 429):
                die("could not download %s: %s" % (url, e))
            time.sleep(wait)
    got = sha256(part)
    if got != want:
        os.unlink(part)
        die("%s: sha256 %s, expected %s" % (url, got, want))
    os.replace(part, path)
    sys.stderr.write("fetched %s\n" % name)
    return path


def archives(opt_dl, do_fetch):
    dirs = dl_dirs(opt_dl)
    out = []
    for pkg, name, url in core_sources():
        want = want_hash(pkg, name)
        if not want:
            die("no sha256 for %s (add it to tools/arcade/sources.sha256)"
                % name)
        path = find_archive(dirs, pkg, name, want, do_fetch)
        if not path:
            if not do_fetch:
                die("no %s in %s (--fetch downloads it)"
                    % (name, ", ".join(dirs) or "any download directory"))
            if not dirs:
                die("--fetch needs a directory (--dl or $X7_DL_DIR)")
            path = fetch(dirs[0], pkg, name, url, want)
        out.append(path)
    return out


# ------------------------------------------------------------- C sources

def strip_comments(text):
    """C and C++ comments out, strings and characters kept"""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            out.append(" ")
            i = n if j < 0 else j + 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def split_fields(body):
    """the top-level, comma-separated fields of an initializer"""
    fields, cur, depth, i, n = [], [], 0, 0, len(body)
    while i < n:
        c = body[i]
        if c == '"':
            j = i + 1
            while j < n and body[j] != '"':
                j += 2 if body[j] == "\\" else 1
            cur.append(body[i:j + 1])
            i = j + 1
            continue
        if c in "({":
            depth += 1
        elif c in ")}":
            depth -= 1
        if c == "," and depth == 0:
            fields.append("".join(cur).strip())
            cur = []
        else:
            cur.append(c)
        i += 1
    if "".join(cur).strip():
        fields.append("".join(cur).strip())
    return fields


ESC = {"n": "\n", "t": "\t", "\\": "\\", '"': '"', "'": "'", "?": "?"}


def c_string(field):
    """the text of a field that is NULL or "..." "..." (the A strings stop
    at their first \\0); None for NULL"""
    field = field.strip()
    if field in ("NULL", "0"):
        return None
    parts = re.findall(r'L?"((?:[^"\\]|\\.)*)"', field)
    if not parts:
        return None
    raw = "".join(parts)
    out, i = [], 0
    while i < len(raw):
        c = raw[i]
        if c != "\\":
            out.append(c)
            i += 1
            continue
        e = raw[i + 1]
        if e == "0" and not raw[i + 2:i + 3].isdigit():
            break                       # the end of an A string
        if e in "01234567":
            m = re.match(r"[0-7]{1,3}", raw[i + 1:])
            out.append(chr(int(m.group(0), 8)))
            i += 1 + len(m.group(0))
            continue
        if e == "x":
            m = re.match(r"[0-9a-fA-F]+", raw[i + 2:])
            out.append(chr(int(m.group(0), 16)))
            i += 2 + len(m.group(0))
            continue
        out.append(ESC.get(e, e))
        i += 2
    return "".join(out)


def flag_words(field):
    return set(re.findall(r"[A-Z][A-Z0-9_]+", field))


def driver_list(text):
    """the driver variables a committed driverlist registers, without the
    ones inside #if blocks (FBA_DEBUG, WANT_NEOGEOCD: off in our builds)"""
    names, depth = [], 0
    for line in text.splitlines():
        s = line.strip()
        if re.match(r"#\s*if", s):
            depth += 1
        elif re.match(r"#\s*endif", s):
            depth = max(0, depth - 1)
        elif depth == 0:
            m = re.match(r"^DRV\s+(BurnDrv\w+)\s*;", s)
            if m:
                names.append(m.group(1))
    return names


def read_core(path):
    """the drivers of one core archive: dicts, in driver-list order"""
    with tarfile.open(path) as tar:
        members = tar.getmembers()

        def text_of(m):
            data = tar.extractfile(m).read()
            return data.decode("latin-1")

        lists = [m for m in members if re.search(
            r"/src/dep/generated/driverlist[^/]*\.h$", m.name)]
        if len(lists) != 1:
            die("%s: %d driver lists" % (path, len(lists)))
        wanted = driver_list(text_of(lists[0]))
        defs = {}
        neo_text, cache_min = "", None
        for m in members:
            if not m.isfile() or "/src/burn/drv/" not in m.name or \
                    not re.search(r"\.(c|cpp)$", m.name):
                continue
            text = strip_comments(text_of(m))
            if m.name.endswith("/src/burn/drv/neogeo/d_neogeo.cpp"):
                neo_text = text
            for d in re.finditer(
                    r"struct\s+BurnDriver[DX]?\s+(BurnDrv\w+)\s*=\s*\{",
                    text):
                end = text.find("};", d.end())
                if end < 0:
                    continue
                defs.setdefault(d.group(1), text[d.end():end])
        for m in members:
            if m.isfile() and m.name.endswith(
                    "/src/burn/drv/neogeo/neo_romcache.cpp"):
                cache_min = neo_cache_min(text_of(m))
    descs = neo_rom_descs(neo_text) if cache_min else {}
    picks = neo_picks(neo_text) if cache_min else {}
    out, seen = [], set()
    for var in wanted:
        if var in seen or var not in defs:
            if var not in defs:
                die("%s: %s is listed but not defined" % (path, var))
            continue
        seen.add(var)
        f = split_fields(defs[var])
        if len(f) < 17:
            die("%s: %s has %d fields" % (path, var, len(f)))
        flags, genre = flag_words(f[13]), flag_words(f[16])
        rom_cache = 0           # the first start's estimate, s
        if cache_min:
            desc = picks.get(re.sub(r"RomInfo$", "", f[19].strip()))
            if desc in descs:
                z = neo_cache_sizes(c_string(f[0]) or "",
                                    flag_words(f[15]), descs[desc])
                if z and z["alloc"] + z["a"] + z["b"] >= cache_min:
                    rom_cache = neo_first_start_secs(z, flags,
                                                     flag_words(f[15]))
        try:
            players = int(f[14], 0)
        except ValueError:
            players = 0
        out.append({
            "var": var,
            "set": c_string(f[0]) or "",
            "parent": c_string(f[1]) or "",
            "date": c_string(f[4]) or "",
            "full": c_string(f[5]) or "",
            "comment": c_string(f[6]) or "",
            "maker": c_string(f[7]) or "",
            "bios": "BDF_BOARDROM" in flags,
            "clone": "BDF_CLONE" in flags,
            "genre": next((g for flag, g in GENRES if flag in genre), ""),
            "players": max(0, min(players, 255)),
            "rom_cache": rom_cache,
        })
    return out


# ------------------------------------------------------------ MAME 2000

def macro_calls(text, names):
    """(macro, fields) of every call of the macros <names> that starts a
    line of <text> (comments already out)"""
    for m in re.finditer(r"^[ \t]*(%s)\s*\(" % "|".join(names), text, re.M):
        depth, i = 0, m.end() - 1
        while True:
            c = text[i]
            if c == '"':
                i += 1
                while text[i] != '"':
                    i += 2 if text[i] == "\\" else 1
            elif c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        yield m.group(1), split_fields(text[m.end():i])


def read_mame(path):
    """the sets of the MAME 2000 archive that work, as read_core()'s"""
    with tarfile.open(path) as tar:
        text = {}
        for m in tar.getmembers():
            rel = m.name.split("/", 1)[-1]
            if m.isfile() and (rel in ("src/driver.c", "metadata/catver.ini")
                               or re.match(r"src/drivers/\w+\.c$", rel)):
                text[rel] = tar.extractfile(m).read().decode("latin-1")
    for need in ("src/driver.c", "metadata/catver.ini"):
        if need not in text:
            die("%s: no %s" % (path, need))
    cat, section = {}, ""
    for line in text.pop("metadata/catver.ini").splitlines():
        line = line.strip()
        if line.startswith("["):
            section = line
        elif section == "[Category]" and "=" in line:
            k, v = line.split("=", 1)
            cat[k] = v
    # TESTDRIVER() lines are not in the core
    wanted = re.findall(r"^\s*DRIVER\(\s*(\w+)\s*\)",
                        strip_comments(text.pop("src/driver.c")), re.M)
    games = {}
    for rel in sorted(text):
        for macro, f in macro_calls(strip_comments(text[rel]),
                                    ["GAMEX", "GAME"]):
            if len(f) != (10 if macro == "GAMEX" else 9):
                die("%s: %s: %s(%s) has %d fields"
                    % (path, rel, macro, ", ".join(f[:2]), len(f)))
            if f[1] in games and f[1] in wanted:
                die("%s: %s is defined twice" % (path, f[1]))
            games[f[1]] = f
    works = [n for n in wanted if n in games and not (
        len(games[n]) == 10 and
        "GAME_NOT_WORKING" in flag_words(games[n][9]))]
    for n in wanted:
        if n not in games:
            die("%s: %s is listed but not defined" % (path, n))
    out = []
    for n in works:
        year, name, parent, _, _, _, _, maker, full = games[n][:9]
        # a parent that is no set of its own ("0", the Neo Geo "container")
        # makes no clone; one that does not work still names the family
        parent = parent if parent in wanted else ""
        out.append({
            "var": n, "set": name, "parent": parent, "date": year,
            "full": c_string(full) or "", "comment": "",
            "maker": c_string(maker) or "", "bios": False,
            "clone": bool(parent),
            "genre": next((g for start, g in MAME_GENRES
                           if cat.get(n, "").startswith(start)), ""),
            "players": 0, "rom_cache": 0,
        })
    return out


# ------------------------------------------- the Neo Geo core's ROM cache

# X7 Game's Neo Geo core (X7-Game/fbalpha2012_neogeo) keeps the graphics
# and sound of a big game in a cache file (neo_romcache.cpp): with its
# default setting, when sprites + ADPCM-A + ADPCM-B come to at least
# NEO_CACHE_AUTO_MIN. Its first start builds the file, which the frontend
# says on the launch frame. The sizes are worked out here as LoadRoms()
# in neo_run.cpp does from the driver's ROM list; at e5a3800 they match
# what the core itself computes for every set it loads (314 of them).

def neo_rom_descs(text):
    """name -> [(file, length, type)] of every BurnRomInfo ...RomDesc[]"""
    out = {}
    ent = re.compile(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*(0x[0-9a-fA-F]+|\d+)'
                     r'\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*,([^}]*)\}')
    for m in re.finditer(r"struct\s+BurnRomInfo\s+(\w+)RomDesc\s*\[\s*\]"
                         r"\s*=\s*\{(.*?)\n\s*\}\s*;", text, re.S):
        rows = []
        for e in ent.finditer(m.group(2)):
            # the type's low bits are the number in the flags field (the
            # BRF_ flags are bits 20 and up)
            nums = re.findall(r"\b(0x[0-9a-fA-F]+|\d+)\b", e.group(4))
            rows.append((e.group(1), int(e.group(2), 0),
                         sum(int(t, 0) for t in nums)))
        out[m.group(1)] = rows
    return out


def neo_picks(text):
    """a RomInfo function's name -> the RomDesc of the game's own ROMs"""
    out = {}
    for m in re.finditer(r"STDROMPICKEXT\s*\(\s*(\w+)\s*,\s*(\w+)\s*,",
                         text):
        out[m.group(1)] = m.group(2)
    for m in re.finditer(r"STD_ROM_PICK\s*\(\s*(\w+)\s*\)", text):
        out.setdefault(m.group(1), m.group(1))
    return out


# the sets LoadRoms() gives another ADPCM-A size by name: added, or set
NEO_ADPCMA_ADD = {"kof2k4se": 0x800000, "kf2k4pls": 0x800000,
                  "svcboot": 0x400000, "svcplus": 0x400000,
                  "svcplusa": 0x400000, "svcsplus": 0x400000}
NEO_ADPCMA_SET = {"pbobblenb": 0x380000, "alpham2p": 0x200000,
                  "burningfp": 0x180000, "kotm2p": 0x300000,
                  "sbp": 0x800000, "lasthope": 0x600000}


def neo_cache_sizes(name, hardware, rows):
    """a set's sizes as LoadRoms() works them out: the sprites as read
    ("sprite") and as allocated ("alloc", a power of two of tiles),
    ADPCM-A ("a"), ADPCM-B ("b"), the text ROM ("text"); None for a set
    without sprite ROMs (a BIOS)"""
    def rom(i):
        # STDROMPICKEXT: past the list an empty entry, from 0x80 the BIOS
        return rows[i] if i < len(rows) else ("", 0, 0)

    def find(t):
        off = 0
        while off < 0x80 and (rom(off)[2] & 7) != t:
            off += 1
        if off >= 0x7F:
            return -1, 0
        n = 0
        while (rom(off + n)[2] & 7) == t and off + n < 0x80:
            n += 1
        return off, n

    so, sn = find(3)
    ao, an = find(5)
    bn = find(6)[1]
    if sn == 0:
        return None
    spr = 0
    if "HARDWARE_SNK_SWAPC" in hardware:
        if sn == 2:                     # viewpoint, aof, ssideki
            spr = 0x600000
        if sn == 4 and rom(so + 2)[1] == 0x80000:   # kotm2
            spr = 0x600000
    if spr == 0:
        for i in range(0, sn - 2, 2):   # the gaps of kizuna
            spr = max(spr, rom(so + i)[1])
        spr *= sn - 2
        if name == "kof97oro":
            spr = 0x2400000
        spr += rom(so + sn - 2)[1] * 2
    mask = 1
    while mask < spr:
        mask <<= 1
    mask = (mask >> 7) - 1
    alloc = (mask + 1) << 7 if spr < (mask << 7) else spr
    ti = find(2)[0]
    text = rom(ti)[1] if ti > 0 else 0x80000
    a = b = 0
    if ao >= 0 and name not in NEO_ADPCMA_SET:
        a = rom(ao)[1]
        if an > 1:
            last = rom(ao + an - 1)
            k = 0
            while k < len(last[0]) and last[0][k] not in "-_":
                k += 1
            k += 2 if bn == 0 else 3    # the bank digit after the type
            if k >= len(last[0]):
                die("%s: no bank digit in %s" % (name, last[0]))
            a = a * (ord(last[0][k]) - ord("1")) + last[1]
        if bn:
            b = rom(ao + an)[1] * (bn - 1) + rom(ao + an + bn - 1)[1]
    a = NEO_ADPCMA_SET.get(name, a + NEO_ADPCMA_ADD.get(name, 0))
    return {"sprite": spr, "alloc": alloc, "a": a, "b": b, "text": text}


def neo_cache_bytes(name, hardware, rows):
    """what the core compares with NEO_CACHE_AUTO_MIN: the sprites as
    allocated + ADPCM-A + ADPCM-B; None for a BIOS"""
    z = neo_cache_sizes(name, hardware, rows)
    return None if z is None else z["alloc"] + z["a"] + z["b"]


# The first start of a cached set, from pressing A to the game, in X7
# Game's RetroArch on the R36SX with a card that writes 7 MB/s and reads
# 9 MB/s, per MB of the cache file (the sprites as allocated and the
# samples). The fast build (CanStream() in neo_romcache.cpp) decodes each
# ROM once in memory and writes it once: Metal Slug X (76 MB) 18 s, KOF '98
# (82 MB) 22 s, the CMC-encrypted KOF 2000 (82 MB) 40 s with its
# decryption. Bootlegs, hacks, the SWAPC/SWAPV boards and the 96 MB PCB
# set go through the file's mapping instead: KOF '98 that way 61 s, KOF
# 2000 92 s. A faster card takes less.
NEO_SECS_PER_MB = {(False, False): 0.27, (True, False): 0.49,
                   (False, True): 0.74, (True, True): 1.12}


def neo_first_start_secs(z, flags, hardware):
    """the estimate shown on the launch frame, in seconds, to the nearest 5
    (the row keeps it in 5 bits, in steps of 5 s)"""
    cmc = bool(hardware & {"HARDWARE_SNK_CMC42", "HARDWARE_SNK_CMC50"})
    slow = bool(flags & {"BDF_BOOTLEG", "BDF_HACK"}) or \
        bool(hardware & {"HARDWARE_SNK_SWAPC", "HARDWARE_SNK_SWAPV"}) or \
        z["alloc"] > 0x4000000 or z["text"] > 0x80000
    mb = (z["alloc"] + z["a"] + z["b"]) / float(1 << 20)
    secs = mb * NEO_SECS_PER_MB[(cmc, slow)]
    return min(155, max(5, 5 * int((secs + 2.5) // 5)))


def neo_cache_min(text):
    """NEO_CACHE_AUTO_MIN of neo_romcache.cpp; None without it"""
    m = re.search(r"#\s*define\s+NEO_CACHE_AUTO_MIN\s+\(?\s*(\d+)\s*"
                  r"(?:<<\s*(\d+))?\s*\)?", text)
    if not m:
        return None
    return int(m.group(1)) << int(m.group(2) or 0)


# ----------------------------------------------------------------- names

def title_case(base):
    """'Street Fighter II - the world warrior' ->
    'Street Fighter II: The World Warrior'"""
    base = re.sub(r"\s+-\s+", ": ", base.strip())
    out, start = [], True
    for w in base.split(" "):
        letters = [c for c in w if c.isalpha()]
        # (not the letters of "3rd", "64th." and "1930's")
        if letters and w == w.lower() and not (not start and w in SMALL) \
                and not re.match(r"\d+(st|nd|rd|th|'?s)\b", w):
            i = next(k for k, c in enumerate(w) if c.isalpha())
            w = w[:i] + w[i].upper() + w[i + 1:]
        out.append(w)
        start = w.endswith(":") or w == "/"
    return " ".join(out)


def split_name(full):
    """the title and its trailing "(...)" groups joined: ('Street Fighter
    II - the world warrior', '910206 USA')"""
    quals = []
    s = full.strip()
    while s.endswith(")"):
        depth, i = 0, len(s) - 1
        while i >= 0:
            if s[i] == ")":
                depth += 1
            elif s[i] == "(":
                depth -= 1
                if depth == 0:
                    break
            i -= 1
        if i <= 0:
            break
        quals.insert(0, s[i + 1:-1].strip())
        s = s[:i].rstrip()
    return s, ", ".join(q for q in quals if q)


def names_for(drivers):
    """(base, qual) per driver; base + " (qual)" is unique in the core"""
    rows = []
    for d in drivers:
        base, qual = split_name(d["full"])
        base = title_case(base) or d["set"]
        if d["bios"] and not qual:
            qual = "BIOS"
        shown = qual if (d["clone"] or d["bios"]) else ""
        if d["clone"] and not shown:
            shown = d["comment"].strip() or d["set"]
        rows.append({"base": base, "qual": qual, "shown": shown, "d": d})

    def display(r):
        return r["base"] + (" (%s)" % r["shown"] if r["shown"] else "")

    for _ in range(4):
        groups = {}
        for r in rows:
            groups.setdefault(display(r).lower(), []).append(r)
        clash = [g for g in groups.values() if len(g) > 1]
        if not clash:
            break
        for g in clash:
            for r in g:
                # first what the name itself says, then the set name
                if r["qual"] and r["shown"] != r["qual"] and \
                        r["qual"] not in r["shown"]:
                    r["shown"] = (r["shown"] + ", " if r["shown"] else "") \
                        + r["qual"]
                elif r["d"]["set"] not in r["shown"]:
                    r["shown"] = (r["shown"] + ", " if r["shown"] else "") \
                        + r["d"]["set"]
    else:
        die("names still alike after 4 rounds")
    return [(r["base"], r["shown"]) for r in rows]


# ----------------------------------------------------------------- table

def year_of(date):
    return int(date[:4]) if re.match(r"^\d{4}", date) else 0


def c_literal(s):
    """a C string literal, safe to put next to another one: no hex
    escapes, octal ones always three digits"""
    out = []
    for b in s.encode("utf-8"):
        c = chr(b)
        if c in '"\\?':
            out.append("\\" + c)
        elif 32 <= b < 127:
            out.append(c)
        else:
            out.append("\\%03o" % b)
    return '"' + "".join(out) + '"'


def build(paths):
    rows = []
    for ci, path in enumerate(paths):
        drivers = read_mame(path) if CORES[ci] == "mame2000" \
            else read_core(path)
        # one set name once: the BIOS where the core has two (the Neo Geo
        # core also has its "MVS system" under the BIOS's name)
        by_set = {}
        for d in drivers:
            o = by_set.get(d["set"])
            if o is None or (d["bios"] and not o["bios"]):
                by_set[d["set"]] = d
        drivers = [d for d in drivers if by_set[d["set"]] is d]
        for d, (base, qual) in zip(drivers, names_for(drivers)):
            if len(base) + len(qual) + 3 > 127:
                die("%s: name too long: %s" % (d["set"], base))
            rows.append((ci, d, base, qual))
    rows.sort(key=lambda r: (r[0], r[1]["set"].encode()))

    pool, offs = [], {}

    def off(s):
        if s not in offs:
            offs[s] = sum(len(p.encode("utf-8")) + 1 for p in pool)
            pool.append(s)
        return offs[s]

    off("")
    table = []
    for ci, d, base, qual in rows:
        # struct arcade_db_row's order (render()): the offsets and the
        # year, then the bytes, so a row has no holes
        table.append((off(d["set"]), off(base), off(qual),
                      off(d["parent"]), off(d["maker"]), year_of(d["date"]),
                      ci, GENRE_NAMES.index(d["genre"]), d["players"],
                      (1 if d["bios"] else 0) | (2 if d["clone"] else 0) |
                      (4 | d["rom_cache"] // 5 << 3 if d["rom_cache"]
                       else 0)))
    size = sum(len(p.encode("utf-8")) + 1 for p in pool)
    off_t = "uint16_t" if size < 65536 else "uint32_t"
    return rows, pool, table, size, off_t


def render(paths):
    rows, pool, table, size, off_t = build(paths)
    names = [os.path.basename(p) for p in paths]
    o = []
    o.append("/* Generated by tools/arcade/mkarcade.py from the arcade "
             "cores' driver lists:")
    for n in names:
        o.append(" *   %s" % n)
    o.append(" * Do not edit; run the script again when a core's "
             "version changes. */")
    o.append("#ifndef X7_ARCADE_DB_H")
    o.append("#define X7_ARCADE_DB_H")
    o.append("")
    o.append("#include <stdint.h>")
    o.append("")
    o.append("#define ARCADE_DB_ROWS %d" % len(table))
    o.append("#define ARCADE_DB_POOL %d" % size)
    o.append("#define ARCADE_BIOS 1")
    o.append("#define ARCADE_CLONE 2")
    o.append("#define ARCADE_ROM_CACHE 4")
    o.append("/* a set with a ROM cache: its first start's estimate, "
             "seconds */")
    o.append("#define ARCADE_CACHE_SECS(flags) (((flags) >> 3) * 5)")
    o.append("typedef %s arcade_off_t;" % off_t)
    o.append("")
    o.append("struct arcade_db_row {")
    o.append("\tarcade_off_t set, base, qual, parent, maker;"
             "\t/* into the pool */")
    o.append("\tuint16_t year;\t\t/* 0 unknown */")
    o.append("\tuint8_t core;\t\t/* arcade_db_cores[] */")
    o.append("\tuint8_t genre;\t\t/* arcade_db_genres[] */")
    o.append("\tuint8_t players;\t/* 0 unknown */")
    o.append("\tuint8_t flags;\t\t/* ARCADE_BIOS, ARCADE_CLONE, "
             "ARCADE_ROM_CACHE */")
    o.append("};")
    o.append("")
    o.append("static const char *const arcade_db_cores[] = {")
    for c in CORES:
        o.append('\t"%s",' % c)
    o.append("};")
    o.append("")
    o.append("static const char *const arcade_db_genres[] = {")
    for g in GENRE_NAMES:
        o.append("\t%s," % c_literal(g))
    o.append("};")
    o.append("")
    o.append("/* every string once, each ended by its NUL; the + 1 is the NUL the")
    o.append(" * compiler puts after the whole literal (unused) */")
    o.append("static const char arcade_db_pool[ARCADE_DB_POOL + 1] =")
    for p in pool:
        o.append("\t%s \"\\0\"" % c_literal(p))
    o.append(";")
    o.append("")
    o.append("/* sorted by core, then set name (strcmp order) */")
    o.append("static const struct arcade_db_row arcade_db_rows"
             "[ARCADE_DB_ROWS] = {")
    for t in table:
        o.append("\t{ %d, %d, %d, %d, %d, %d, %d, %d, %d, %d }," % t)
    o.append("};")
    o.append("")
    o.append("#endif")
    # (each string brings its own "\0"; the array has one byte more for the
    # compiler's NUL after the literal: declared without it, GCC 15 warns
    # -Wunterminated-string-initialization, an error under -Werror)
    stats = "%d sets (%d with a ROM cache), a string pool of %d bytes " \
        "(%s offsets)" % (len(table), sum(1 for t in table if t[9] & 4),
                          size, off_t)
    return "\n".join(o) + "\n", rows, stats


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--dl", help="the download directory")
    ap.add_argument("--fetch", action="store_true",
                    help="download the archives that are missing")
    ap.add_argument("--fetch-only", action="store_true",
                    help="only download and check the archives")
    ap.add_argument("-o", "--output", help="write the table here")
    ap.add_argument("--check", metavar="FILE",
                    help="exit 1 when FILE differs from the table")
    ap.add_argument("--list", action="store_true",
                    help="print core, set and name of every row")
    a = ap.parse_args()

    paths = archives(a.dl, a.fetch or a.fetch_only)
    if a.fetch_only:
        return 0
    text, rows, stats = render(paths)
    sys.stderr.write("mkarcade.py: %s\n" % stats)
    if a.list:
        for ci, d, base, qual in rows:
            print("%s\t%s\t%s%s" % (CORES[ci], d["set"],
                                    base + (" (%s)" % qual if qual else ""),
                                    "\trom cache, %d s" % d["rom_cache"]
                                    if d["rom_cache"] else ""))
    if a.output:
        tmp = a.output + ".tmp"
        with open(tmp, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        os.replace(tmp, a.output)
    if a.check:
        try:
            with open(a.check, encoding="utf-8") as f:
                old = f.read()
        except OSError:
            old = None
        if old != text:
            sys.stderr.write("mkarcade.py: %s is not up to date: run "
                             "tools/arcade/mkarcade.py -o %s\n"
                             % (a.check, a.check))
            return 1
        sys.stderr.write("mkarcade.py: %s is up to date\n" % a.check)
    return 0


if __name__ == "__main__":
    sys.exit(main())
