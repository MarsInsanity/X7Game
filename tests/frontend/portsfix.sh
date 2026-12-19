#!/bin/bash
# portsfix - a fake roms/ports tree for the frontend's tests (ports.sh, the
# right-to-left walk "ports" of rtlwalks.sh), sourced:
#
#   ports_fixture <root> [small]
#
# puts x7-portcfg (x7-sandbox's validator) and x7-thumb, built for the PC
# once per run, where the console has them under <root>, and under
# <root>/share: roms/ports with
#   2048     libretro, starts, red box art (symmetric)
#   gweled   native, starts, blue box art                  (not in small)
#   quake    libretro, starts, its content in a sub-folder (not in small)
#   diablo   native, needs two game files; the setup QR in frogui/port-help
#   armthing an x86-64 program: not for this console
#   broken   bad JSON: damaged                             (not in small)
#   linked   a link to gweled: damaged                     (not in small)
# with the collection's *.sh launchers (each named by its config.json, so
# no port of its own) and a media/ folder beside them.
# Needs REPO and SRC; 1 when x7-portcfg.c or mkelf.py is not there yet.
ports_fixture() {
	local root=$1 small=${2:-} bin
	local check=$REPO/br2-external/package/x7-sandbox/src/x7-portcfg.c
	local mkelf=$REPO/tests/sandbox/mkelf.py

	[ -f "$check" ] && [ -f "$mkelf" ] || return 1
	bin=${X7TEST_WORK:-/tmp}/ports-bin
	mkdir -p "$bin"
	if [ ! -x "$bin/x7-portcfg" ]; then
		gcc -O1 -g -std=gnu11 -Wall -Wextra -Werror \
			-o "$bin/x7-portcfg" "$check" 2>"$bin/x7-portcfg.log" ||
			{ cat "$bin/x7-portcfg.log"; return 1; }
	fi
	if [ ! -x "$bin/x7-thumb" ]; then
		gcc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall \
			-Wextra -Werror -I"$SRC" -o "$bin/x7-thumb" \
			"$SRC/x7thumb.c" 2>"$bin/x7-thumb.log" ||
			{ cat "$bin/x7-thumb.log"; return 1; }
	fi
	mkdir -p "$root/usr/bin" "$root/usr/libexec"
	cp "$bin/x7-portcfg" "$root/usr/bin/"
	cp "$bin/x7-thumb" "$root/usr/libexec/"
	python3 -B - "$root/share" "$mkelf" "$small" <<'EOF'
import json, os, struct, subprocess, sys, zlib
share, mkelf, small = sys.argv[1], sys.argv[2], sys.argv[3] == "small"
P = os.path.join(share, "roms", "ports")
os.makedirs(P, exist_ok=True)

def png(path, w, h, px):
    """px(x, y) -> (r, g, b): a plain RGB PNG, no library"""
    raw = b"".join(b"\0" + b"".join(bytes(px(x, y)) for x in range(w))
                   for y in range(h))
    def chunk(t, d):
        return (struct.pack(">I", len(d)) + t + d +
                struct.pack(">I", zlib.crc32(t + d) & 0xffffffff))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" +
                chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))

def port(pid, name, typ, binary, kind, required=(), content=None,
         art=None, raw=None):
    d = os.path.join(P, pid)
    os.makedirs(d, exist_ok=True)
    subprocess.check_call([sys.executable, mkelf, os.path.join(d, binary),
                           kind])
    if content:
        open(os.path.join(d, content), "w").write("content\n")
    cfg = {"$schema": "./../../docs/info/schemas/config/v1.schema.json",
           "schema_version": 1, "id": pid, "name": name,
           "launcher": name + ".sh",
           "launch": {"type": typ, "binary": binary},
           "required_file_sets": [list(s) for s in required],
           "setup_guide": "docs/setup/%s.md" % pid,
           "setup_guide_url": "https://github.com/tzubertowski/"
                              "TreeFrogUI_PortsCollection/blob/main/"
                              "docs/setup/%s.md" % pid}
    if content:
        cfg["launch"]["content"] = content
    open(os.path.join(d, "config.json"), "w").write(
        raw if raw is not None else json.dumps(cfg, indent=2))
    if art:
        png(os.path.join(d, "boxart.png"), 96, 120, art)
    # the collection's own launcher beside it: never run, never listed (its
    # config.json names it; a config.json that does not parse names nothing,
    # so a damaged port has no launcher here, or it would be a port of its own)
    if raw is None:
        open(os.path.join(P, name + ".sh"), "w").write("#!/bin/sh\nexit 1\n")

red = lambda x, y: (230, 30, 30) if 8 <= x < 88 else (250, 250, 250)
blue = lambda x, y: (30, 60, 230)
port("2048", "2048", "libretro", "2048_libretro.so", "lib",
     content="2048.dat", art=red)
# the user's files: one set of two
port("diablo", "Diablo 1", "native", "devilutionx", "exec",
     required=[["DIABDAT.MPQ", "hellfire/hf.mpq"]])
# an x86-64 program: a port, not for this console
port("armthing", "Arm Thing", "native", "armthing", "x86")
if not small:
    port("gweled", "Gweled", "native", "gweled.mipsel", "exec", art=blue)
    port("quake", "Quake", "libretro", "tyrquake_libretro.so", "lib")
    os.makedirs(os.path.join(P, "quake", "id1"))
    open(os.path.join(P, "quake", "id1", "pak0.pak"), "w").write("pak\n")
    # a trailing comma: damaged, shown under its folder's name
    port("broken", "Broken", "native", "broken", "exec",
         raw='{"schema_version": 1, "id": "broken", "name": "Broken",}\n')
    # a folder that is a link (to a good port): damaged, never followed
    os.symlink("gweled", os.path.join(P, "linked"))
# the labels' folder of the other systems: not a port
os.makedirs(os.path.join(P, "media", "x7"), exist_ok=True)
# the setup help's QR: black and white squares, the same mirrored (the
# right-to-left harness compares the page with its mirror image)
qr = os.path.join(share, "frogui", "port-help")
os.makedirs(qr, exist_ok=True)
png(os.path.join(qr, "diablo.png"), 120, 120,
    lambda x, y: (0, 0, 0) if (int(abs(x - 59.5)) // 12 + y // 12) % 2
    else (255, 255, 255))
EOF
}
