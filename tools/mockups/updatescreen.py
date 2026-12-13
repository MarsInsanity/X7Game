"""The screen while an update installs, 640x480: what x7-update prints at
start-up (S06x7update, x7-update --boot) through x7-say on tty1.

  python tools/mockups/updatescreen.py [OLD [NEW]]

x7-say clears the boot page and prints from the top in the console's own
colours (ESC ] R, ESC [ 0m: grey on black), in the kernel's 8x16 font, 80x30,
wrapping at column 80, the underline cursor after the last line. The lines
are x7-update's own, in the order a normal install prints them (the file
found, checked, x7game/previous emptied, the slot written and checked,
installed, restarting). The update installs before the USB shell starts
(S20x7usb), so x7shot.py cannot take this one from a console.

Writes into tools/mockups/out/posters/ (not in git): update_writing.png (the
new system being written) and update_done.png (installed, restarting). Needs
the 8x16 VGA PSF1 font bootscreen.py uses (out/vga16.psf).
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bootscreen as B  # noqa: E402

GREY = (0xAA, 0xAA, 0xAA)       # the Linux console's colour 7, its default
BLACK = (0, 0, 0)


def lines(old, new, cur="A", nxt="B"):
    f = "x7game-r36sx-%s.x7update" % new
    return ["X7 Game update: " + s for s in (
        "found %s on X7DATA" % f,
        "checking %s: X7 Game %s (installed: %s)" % (f, new, old),
        "update file checked: 9 files OK",
        "x7game/previous emptied: no going back until this update has finished",
        "writing the new system into slot %s (running: slot %s)..." % (nxt, cur),
        "slot %s written and checked" % nxt,
        "installed X7 Game %s in slot %s (previous: %s in slot %s)" % (new, nxt, old, cur),
        "restarting into the new system...",
    )]


def screen(text, font, name):
    rows = []
    for t in text:                       # the console wraps at column 80
        rows += [t[i:i + B.COLS] for i in range(0, len(t), B.COLS)] or [""]
    B.page(BLACK)
    for r, s in enumerate(rows[:B.ROWS]):
        for c, ch in enumerate(s):
            g = font.get(ch)
            if ch == " " or g is None:
                continue
            for j in range(16):
                bits, row = g[j], B.P.scr[r * 16 + j]
                for i in range(8):
                    if bits & (0x80 >> i):
                        row[c * 8 + i] = list(GREY)
    r = len(rows)                        # the cursor: an underline, next line
    if r < B.ROWS:
        for j in (14, 15):
            for i in range(8):
                B.P.scr[r * 16 + j][i] = list(GREY)
    out = os.path.join(B.OUT, "posters")
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, name)
    B.L.png(path, [[tuple(q) for q in row] for row in B.P.scr], False)
    return path


def main(args):
    old = args[0] if args else "0.3.1"
    new = args[1] if len(args) > 1 else "0.4.0-rc1"
    if not os.path.exists(B.FONT_PSF):
        sys.exit("updatescreen.py: put an 8x16 VGA PSF1 font at %s" % B.FONT_PSF)
    font = B.load_psf1(B.FONT_PSF)
    text = lines(old, new)
    print(screen(text[:5], font, "update_writing.png"))
    print(screen(text, font, "update_done.png"))


if __name__ == "__main__":
    main(sys.argv[1:])
