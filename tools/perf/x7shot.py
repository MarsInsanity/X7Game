#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""x7shot - screenshots of the console's screen, over the USB debug shell
(docs/PERF-HARNESS.md section 10).

  x7shot.py [NAME ...]            a PNG of what the screen shows, per name
                                  (none: x7shot-<date>-<time>.png)
  x7shot.py -i                    interactive: Enter takes a shot (type a
                                  name first, or not), q quits
  x7shot.py --every 2 --count 10 [NAME]    a shot every 2 s: NAME-01.png ...
  x7shot.py --every 1 --count 600 --changes walk    10 minutes, keeping only
                                  the shots that differ from the last kept

Options: --out DIR (default: here), --raw (a game the hardware scaler
stretches: its own frame, not the 640x480 screen), --force (overwrite),
--port COMx (default: $X7PERF_PORT, else the only USB serial port), --baud,
the bridge's --bridge-token / --bridge-token-file (WSL), -v.

The console's screen is /dev/fb0: 640x480, RGB565 with two pages while the
frontend or a game runs (32 bits, one page, for the text console at start-up).
The page on screen is the one /sys/class/graphics/fb0/pan points at, so that
page is the one read, and read again if the screen flipped while it was read.
With the GMA's hardware scaling on (a game's 320x240 frame stretched, the
"scale" attribute of 0019-fbdev-hc16xx-gma-hardware-upscaling.patch) the
frame is the top left of the page, and the PNG shows it the way the screen
does: stretched into its window, black around it (the smooth filter is
approximated as bilinear). The bytes go gzip'd and base64'd over the serial
shell (x7perf's Console), so nothing is installed on the console and no
network is needed; the shell must be on (Settings > System > Developer
options > USB debug shell), and child mode closes it.

Needs Python 3.8+ and pyserial, like x7perf.py.
"""
import argparse
import base64
import binascii
import gzip
import os
import re
import struct
import sys
import time
import zlib
from array import array

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import x7perf  # noqa: E402

FB_SYS = "/sys/class/graphics/fb0"
FB_DEV = "/dev/fb0"
SCALE_ATTR = "/sys/bus/platform/devices/1883a000.framebuffer/scale"
SCREEN_W, SCREEN_H = 640, 480		# the panel, every mode (the GMA driver's WIDTH, HEIGHT)
TMP = "/tmp/x7shot.raw"			# one file, overwritten: an interrupted shot leaves no pile
NAME_RE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9._-]{0,99}$")


class ShotError(x7perf.X7PerfError):
    pass


def capture_command(fb_sys=FB_SYS, fb_dev=FB_DEV, scale_attr=SCALE_ATTR, tmp=TMP):
    """The one line the console runs (in a subshell, so nothing it sets or
    any `exit` reaches the login shell): the screen's geometry, then the
    visible page (only the rows a scaled frame uses), read until the page on
    screen is the same before and after, gzip'd and base64'd."""
    q = x7perf.q
    return (
        "(F=%s; T=%s; "
        "S=$(cat \"$F/stride\") && B=$(cat \"$F/bits_per_pixel\") && P0=$(cat \"$F/pan\") "
        "|| { echo X7SHOT-ERR no framebuffer; exit 3; }; "
        "V=$(cat \"$F/virtual_size\" 2>/dev/null); [ -n \"$V\" ] || V=-; "
        "C=$(cat %s 2>/dev/null) || C=none; [ -n \"$C\" ] || C=none; "
        "set -- $C; case $1 in off|none) N=%d ;; *) N=$2 ;; esac; "
        "i=0; while :; do P=$(cat \"$F/pan\"); "
        "dd if=%s of=\"$T\" bs=\"$S\" skip=\"${P#*,}\" count=\"$N\" 2>/dev/null "
        "|| { echo X7SHOT-ERR cannot read %s; rm -f \"$T\"; exit 4; }; "
        "[ \"$(cat \"$F/pan\")\" = \"$P\" ] && break; i=$((i+1)); [ $i -ge 5 ] && break; done; "
        "if command -v gzip >/dev/null 2>&1; then Z=gzip; else Z=raw; fi; "
        "echo \"X7SHOT $B $S $P $V $N $i $Z $C\"; "
        "if [ $Z = gzip ]; then gzip -c \"$T\" | base64; else base64 \"$T\"; fi; "
        "rm -f \"$T\")"
        % (q(fb_sys), q(tmp), q(scale_attr), SCREEN_H, q(fb_dev), q(fb_dev)))


class Frame:
    """A screen as the console sent it: width x height RGB bytes, and how
    it got them."""

    def __init__(self, w, h, rgb, info):
        self.w, self.h, self.rgb, self.info = w, h, rgb, info


def parse_capture(output):
    """The capture command's output -> (header dict, raw page bytes)."""
    lines = output.replace("\r", "").split("\n")
    for k, line in enumerate(lines):
        if line.startswith("X7SHOT-ERR"):
            raise ShotError("the console: %s" % line[len("X7SHOT-ERR"):].strip())
        if line.startswith("X7SHOT "):
            break
    else:
        raise ShotError("no screen came back: %r" % output.strip()[-200:])
    f = line.split()
    # X7SHOT bpp stride pan vsize rows retries gzip|raw scale...
    try:
        hdr = {"bpp": int(f[1]), "stride": int(f[2]),
               "pan": tuple(int(v) for v in f[3].split(",")),
               "vsize": f[4], "rows": int(f[5]), "retries": int(f[6]),
               "packing": f[7], "scale": " ".join(f[8:]) or "none"}
    except (IndexError, ValueError):
        raise ShotError("an unreadable header from the console: %r" % line)
    # frame_from() divides the stride by the bpp: reject a header that
    # would divide by (or near) zero here, not with a Python traceback
    if hdr["bpp"] not in (16, 32):
        raise ShotError("a %d-bit screen: only 16 and 32 bits are known" % hdr["bpp"])
    if hdr["stride"] <= 0:
        raise ShotError("a bad framebuffer stride: %d" % hdr["stride"])
    try:
        data = base64.b64decode("".join(lines[k + 1:]), validate=False)
        if hdr["packing"] == "gzip":
            data = gzip.decompress(data)
    except (binascii.Error, OSError, EOFError, zlib.error) as e:
        raise ShotError("the screen came back damaged (%s): try again" % e)
    want = hdr["stride"] * hdr["rows"]
    if len(data) != want:
        raise ShotError("the screen came back short: %d bytes of %d" % (len(data), want))
    return hdr, data


def _lut565():
    t = []
    for v in range(65536):
        r, g, b = (v >> 11) & 0x1f, (v >> 5) & 0x3f, v & 0x1f
        # as fb.c's write_ppm: the top bits repeated into the low ones
        t.append(bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))))
    return t


_LUT = None


def to_rgb(hdr, data, w, h):
    """The top-left w x h of the page as RGB bytes (RGB565 little-endian, as
    fb.c writes it; 32 bits: B, G, R, X)."""
    global _LUT
    bpp, stride = hdr["bpp"], hdr["stride"]
    out = bytearray()
    if bpp == 16:
        if _LUT is None:
            _LUT = _lut565()
        for y in range(h):
            row = array("H", data[y * stride:y * stride + 2 * w])
            if sys.byteorder == "big":
                row.byteswap()
            out += b"".join(_LUT[v] for v in row)
    elif bpp == 32:
        for y in range(h):
            row = data[y * stride:y * stride + 4 * w]
            rgb = bytearray(3 * w)
            rgb[0::3], rgb[1::3], rgb[2::3] = row[2::4], row[1::4], row[0::4]
            out += rgb
    else:
        raise ShotError("a %d-bit screen: only 16 and 32 bits are known" % bpp)
    return bytes(out)


def parse_scale(s):
    """The scale attribute: None when off, else (src_w, src_h, out_w, out_h,
    out_x, out_y, sharp)."""
    f = s.split()
    if not f or f[0] in ("off", "none"):
        return None
    try:
        v = [int(x) for x in f[:6]]
    except ValueError:
        raise ShotError("an unreadable scale setting: %r" % s)
    if len(v) == 2:				# an older driver: the whole screen
        v += [SCREEN_W, SCREEN_H, 0, 0]
    if len(v) != 6:
        raise ShotError("an unreadable scale setting: %r" % s)
    return tuple(v) + (len(f) > 6 and f[6] == "sharp",)


def stretch(src, sw, sh, ow, oh, sharp):
    """src (sw x sh RGB) stretched to ow x oh: nearest for the "sharp"
    (duplicate) mode, bilinear for the filter."""
    out = bytearray(ow * oh * 3)
    if sharp:
        xs = [min(sw - 1, x * sw // ow) * 3 for x in range(ow)]
        for y in range(oh):
            base = min(sh - 1, y * sh // oh) * sw * 3
            o = y * ow * 3
            for x, sx in enumerate(xs):
                out[o + 3 * x:o + 3 * x + 3] = src[base + sx:base + sx + 3]
        return bytes(out)
    fx = [max(0.0, min(sw - 1.0, (x + 0.5) * sw / ow - 0.5)) for x in range(ow)]
    xi = [(int(f), min(sw - 1, int(f) + 1), f - int(f)) for f in fx]
    for y in range(oh):
        fy = max(0.0, min(sh - 1.0, (y + 0.5) * sh / oh - 0.5))
        y0 = int(fy)
        y1, ty = min(sh - 1, y0 + 1), fy - y0
        r0, r1 = y0 * sw * 3, y1 * sw * 3
        o = y * ow * 3
        for x, (x0, x1, tx) in enumerate(xi):
            for c in range(3):
                a = src[r0 + 3 * x0 + c] * (1 - tx) + src[r0 + 3 * x1 + c] * tx
                b = src[r1 + 3 * x0 + c] * (1 - tx) + src[r1 + 3 * x1 + c] * tx
                out[o + 3 * x + c] = int(a * (1 - ty) + b * ty + 0.5)
    return bytes(out)


def frame_from(hdr, data, raw=False):
    """What the screen shows (or, with raw, a scaled game's own frame)."""
    bpp, stride = hdr["bpp"], hdr["stride"]
    page_w = stride * 8 // bpp
    sc = parse_scale(hdr["scale"])
    if sc is None:
        w, h = min(SCREEN_W, page_w), min(SCREEN_H, hdr["rows"])
        return Frame(w, h, to_rgb(hdr, data, w, h), hdr)
    sw, sh, ow, oh, ox, oy, sharp = sc
    if sw > page_w or sh > hdr["rows"] or ow + ox > SCREEN_W or oh + oy > SCREEN_H:
        raise ShotError("a scale setting that does not fit the screen: %r" % hdr["scale"])
    src = to_rgb(hdr, data, sw, sh)
    if raw:
        return Frame(sw, sh, src, hdr)
    big = stretch(src, sw, sh, ow, oh, sharp)
    screen = bytearray(SCREEN_W * SCREEN_H * 3)
    for y in range(oh):
        o = ((oy + y) * SCREEN_W + ox) * 3
        screen[o:o + ow * 3] = big[y * ow * 3:(y + 1) * ow * 3]
    return Frame(SCREEN_W, SCREEN_H, bytes(screen), hdr)


def capture(con, raw=False, timeout=120, **paths):
    """One screenshot from a Console (x7perf): a Frame."""
    r = con.run(capture_command(**paths) + " 2>&1", timeout=timeout)
    if r.status != 0 and "X7SHOT-ERR" not in r.output:
        raise ShotError("the capture failed on the console (status %d): %r" %
                        (r.status, r.output.strip()[-200:]))
    hdr, data = parse_capture(r.output)
    fr = frame_from(hdr, data, raw)
    fr.info = dict(hdr, line_bytes=len(r.output))
    return fr


def write_png(path, w, h, rgb):
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    tmp = path + ".part"
    with open(tmp, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
    os.replace(tmp, path)


def out_path(out_dir, name, force):
    """NAME -> out_dir/NAME.png; never over an existing file without force:
    NAME-2.png, NAME-3.png ..."""
    if name.lower().endswith(".png"):
        name = name[:-4]
    if not NAME_RE.match(name):
        raise ShotError("%r: use letters, digits and . _ - for a name" % name)
    path = os.path.join(out_dir, name + ".png")
    n = 2
    while not force and os.path.exists(path):
        path = os.path.join(out_dir, "%s-%d.png" % (name, n))
        n += 1
    return path


def auto_name():
    return time.strftime("x7shot-%Y%m%d-%H%M%S")


def take(con, path, raw, log, paths=None, same_as=None):
    """A shot into `path`; not written when it is `same_as` (the last one's
    pixels). Returns the pixels, and whether they were written."""
    t0 = time.monotonic()
    fr = capture(con, raw=raw, **(paths or {}))
    if same_as is not None and fr.rgb == same_as:
        return fr.rgb, False
    write_png(path, fr.w, fr.h, fr.rgb)
    note = ""
    if fr.info["retries"]:
        note = ", the screen changed while it was read%s" % (
            " (it may be torn: hold still and take it again)" if fr.info["retries"] >= 5 else "")
    sc = parse_scale(fr.info["scale"])
    if sc:
        note += ", a %dx%d frame scaled to %dx%d" % (sc[0], sc[1], sc[2], sc[3])
    log("%s  %dx%d  %.1f s, %d KB over the line%s" % (
        path, fr.w, fr.h, time.monotonic() - t0, fr.info["line_bytes"] // 1024, note))
    return fr.rgb, True


def build_parser():
    ap = argparse.ArgumentParser(
        prog="x7shot.py",
        description="Screenshots of the X7 Game console over its USB debug shell.")
    ap.add_argument("names", nargs="*", metavar="NAME",
                    help="a PNG per name (default: x7shot-<date>-<time>)")
    ap.add_argument("-i", "--interactive", action="store_true",
                    help="Enter takes a shot (type a name first, or not); q quits")
    ap.add_argument("--every", type=float, metavar="SEC",
                    help="a burst: a shot every SEC seconds (with --count)")
    ap.add_argument("--count", type=int, default=0, help="how many shots in a burst")
    ap.add_argument("--changes", action="store_true",
                    help="a burst keeps only the shots that differ from the last one kept")
    ap.add_argument("--out", default=".", help="the folder for the PNGs (default: here)")
    ap.add_argument("--raw", action="store_true",
                    help="a game the hardware scaler stretches: its own frame, unstretched")
    ap.add_argument("--force", action="store_true", help="overwrite PNGs of the same name")
    ap.add_argument("--port", help="serial port (COMx, /dev/ttyACM0, socket://h:p); "
                    "default $X7PERF_PORT, else the only USB serial port")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--bridge-token", help="the token of `x7perf.py bridge` (WSL)")
    ap.add_argument("--bridge-token-file", help="a file with the bridge's token")
    ap.add_argument("-v", "--verbose", action="store_true")
    # the tests' fake console: other paths for the screen's files
    for opt in ("--fb-sys", "--fb-dev", "--scale-attr"):
        ap.add_argument(opt, help=argparse.SUPPRESS)
    return ap


def main(argv=None):
    p = build_parser()
    a = p.parse_args(argv)
    if a.count < 0:
        p.error("--count must not be negative")
    if a.every is not None and a.every <= 0:
        p.error("--every must be greater than 0")
    if a.every is not None and a.count < 1:
        a.count = 10
    if a.count and a.every is None:
        a.every = 2.0
    if a.interactive and (a.names or a.count):
        sys.exit("x7shot.py: -i takes its names as it goes, not with NAMEs or --count")
    if len(a.names) > 1 and a.count:
        sys.exit("x7shot.py: a burst takes one NAME")
    paths = {k: v for k, v in (("fb_sys", a.fb_sys), ("fb_dev", a.fb_dev),
                               ("scale_attr", a.scale_attr)) if v}
    os.makedirs(a.out, exist_ok=True)
    log = print
    con = x7perf.Console(a.port, a.baud, verbose=a.verbose,
                         bridge_token=a.bridge_token, bridge_token_file=a.bridge_token_file)

    try:
        try:
            con.open()
        except x7perf.ConsoleLost as e:
            raise ShotError("%s\nIs the console plugged in by its OTG port, with "
                            "Settings > System > Developer options > USB debug shell on, "
                            "and no other program (PuTTY) on the port? Child mode "
                            "closes the shell." % e)
        if a.interactive:
            log("Ready. Go to a screen on the console, then press Enter here "
                "(type a name first if you like); q quits.")
            while True:
                try:
                    s = input("shot> ").strip()
                except EOFError:
                    break
                if s.lower() in ("q", "quit", "exit"):
                    break
                try:
                    take(con, out_path(a.out, s or auto_name(), a.force), a.raw, log, paths)
                except ShotError as e:
                    log("x7shot.py: %s" % e)
        elif a.count:
            # numbered by the shots kept; one that fails is reported and the
            # burst goes on (a console that is gone still ends it)
            base = a.names[0] if a.names else auto_name()
            digits = max(2, len(str(a.count)))
            last, kept = None, 0
            for k in range(a.count):
                t0 = time.monotonic()
                try:
                    name = "%s-%0*d" % (base, digits, kept + 1)
                    rgb, wrote = take(con, out_path(a.out, name, a.force), a.raw, log, paths,
                                      last if a.changes else None)
                    if wrote:
                        last, kept = rgb, kept + 1
                except (ShotError, x7perf.ConsoleTimeout) as e:
                    log("x7shot.py: shot %d: %s" % (k + 1, e))
                if k + 1 < a.count:
                    time.sleep(max(0.0, a.every - (time.monotonic() - t0)))
        else:
            for name in a.names or [auto_name()]:
                take(con, out_path(a.out, name, a.force), a.raw, log, paths)
    except (x7perf.X7PerfError, OSError) as e:
        sys.exit("x7shot.py: %s" % e)
    except KeyboardInterrupt:
        sys.exit(130)
    finally:
        con.close()


if __name__ == "__main__":
    main()
