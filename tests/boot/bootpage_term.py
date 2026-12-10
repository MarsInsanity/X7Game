#!/usr/bin/env python3
"""The boot page's bytes on an 80x30 Linux console (the subset the page and
x7-say use), for tests/boot and for a picture of the page.

  bootpage_term.py STREAM --text        the 30 rows as text
  bootpage_term.py STREAM --colours     one line per row: the colour of each
                                        cell (hex digit of the palette slot,
                                        '.' for a blank)
  bootpage_term.py STREAM --check       exit 1 on anything the page must not
                                        do: write past column 80, scroll,
                                        an unknown sequence, palette 0 or 7
  bootpage_term.py STREAM --png OUT --font PSF[.gz]
                                        a 640x480 picture with an 8x16 PSF
                                        font (console-setup's Lat15-VGA16)

Handled: ESC ] P n rrggbb, ESC ] R, ESC [ ... m (0, 1, 22, 30-37, 39),
ESC [ row ; col H, ESC [ 2 J, ESC [ ? 25 l/h, printable ASCII, \\r, \\n.
Bold makes colours 0-7 the bright 8-15, as fbcon does.
"""
import gzip
import struct
import sys
import zlib

COLS, ROWS = 80, 30
VGA = [0x000000, 0xAA0000, 0x00AA00, 0xAA5500, 0x0000AA, 0xAA00AA, 0x00AAAA,
       0xAAAAAA, 0x555555, 0xFF5555, 0x55FF55, 0xFFFF55, 0x5555FF, 0xFF55FF,
       0x55FFFF, 0xFFFFFF]


class Console:
    def __init__(self):
        self.pal = list(VGA)
        self.grid = [[(' ', 7) for _ in range(COLS)] for _ in range(ROWS)]
        self.row = self.col = 0
        self.fg = 7
        self.bold = False
        self.cursor = False
        self.errors = []
        self.pal_set = set()

    def colour(self):
        return self.fg + 8 if self.bold and self.fg < 8 else self.fg

    def sgr(self, params):
        for p in (params.split(';') if params else ['0']):
            p = int(p or 0)
            if p == 0:
                self.fg, self.bold = 7, False
            elif p == 1:
                self.bold = True
            elif p == 22:
                self.bold = False
            elif 30 <= p <= 37:
                self.fg = p - 30
            elif p == 39:
                self.fg = 7
            else:
                self.errors.append('SGR %d' % p)

    def put(self, ch):
        if self.col >= COLS:
            self.errors.append('past column 80 on row %d' % self.row)
            return
        self.grid[self.row][self.col] = (ch, self.colour())
        self.col += 1

    def newline(self):
        if self.row == ROWS - 1:
            self.errors.append('scrolled')
            self.grid = self.grid[1:] + [[(' ', 7) for _ in range(COLS)]]
        else:
            self.row += 1
        self.col = 0

    def feed(self, data):
        i, n = 0, len(data)
        while i < n:
            c = data[i]
            if c == 0x1B:
                if data[i + 1:i + 2] == b']':
                    if data[i + 2:i + 3] == b'R':
                        self.pal = list(VGA)
                        i += 3
                        continue
                    if data[i + 2:i + 3] == b'P':
                        spec = data[i + 3:i + 10].decode('ascii', 'replace')
                        slot, rgb = int(spec[0], 16), int(spec[1:], 16)
                        if slot in (0, 7):
                            self.errors.append('palette %d changed' % slot)
                        self.pal[slot] = rgb
                        self.pal_set.add(slot)
                        i += 10
                        continue
                    self.errors.append('ESC ] %r' % data[i + 2:i + 4])
                    i += 2
                    continue
                if data[i + 1:i + 2] == b'[':
                    j = i + 2
                    while j < n and not (0x40 <= data[j] <= 0x7E):
                        j += 1
                    params, final = data[i + 2:j].decode('ascii'), chr(data[j])
                    i = j + 1
                    if final == 'm':
                        self.sgr(params)
                    elif final == 'H':
                        r, _, c2 = params.partition(';')
                        self.row = int(r or 1) - 1
                        self.col = int(c2 or 1) - 1
                        if not (0 <= self.row < ROWS and 0 <= self.col < COLS):
                            self.errors.append('cursor at %s' % params)
                    elif final == 'J' and params == '2':
                        self.grid = [[(' ', 7) for _ in range(COLS)] for _ in range(ROWS)]
                    elif final in 'lh' and params == '?25':
                        self.cursor = final == 'h'
                    else:
                        self.errors.append('ESC [ %s%s' % (params, final))
                    continue
                self.errors.append('ESC %r' % data[i + 1:i + 2])
                i += 2
                continue
            if c == 0x0A:
                self.newline()
            elif c == 0x0D:
                self.col = 0
            elif 0x20 <= c < 0x7F:
                self.put(chr(c))
            else:
                self.errors.append('byte 0x%02x' % c)
            i += 1

    def text(self):
        return [''.join(ch for ch, _ in row).rstrip() for row in self.grid]

    def colours(self):
        return [''.join('.' if ch == ' ' else '%x' % col for ch, col in row).rstrip('.')
                for row in self.grid]


def load_psf(path):
    data = open(path, 'rb').read()
    if path.endswith('.gz'):
        data = gzip.decompress(data)
    if data[:2] == b'\x36\x04':			# PSF1
        size = data[3]
        return [data[4 + k * size:4 + (k + 1) * size] for k in range(256)], 8, size
    if data[:4] == b'\x72\xb5\x4a\x86':		# PSF2
        hsize, _, count, csize, h, w = struct.unpack('<6I', data[8:32])
        return [data[hsize + k * csize:hsize + (k + 1) * csize] for k in range(count)], w, h
    raise SystemExit('not a PSF font: ' + path)


def png(path, w, h, rgb):
    raw = b''.join(b'\0' + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def render(con, out, font):
    glyphs, gw, gh = load_psf(font)
    W, H = COLS * gw, ROWS * gh
    px = bytearray(W * H * 3)
    bg = con.pal[0]
    for k in range(W * H):
        px[3 * k:3 * k + 3] = bytes(((bg >> 16) & 255, (bg >> 8) & 255, bg & 255))
    for r in range(ROWS):
        for c in range(COLS):
            ch, col = con.grid[r][c]
            fg = con.pal[col]
            g = glyphs[ord(ch)]
            for y in range(gh):
                bits = g[y]
                for x in range(gw):
                    if bits & (0x80 >> x):
                        o = 3 * ((r * gh + y) * W + c * gw + x)
                        px[o:o + 3] = bytes(((fg >> 16) & 255, (fg >> 8) & 255, fg & 255))
    if con.cursor:		# an underline cursor, as fbcon's default
        fg = con.pal[7]
        for y in (gh - 2, gh - 1):
            for x in range(gw):
                o = 3 * ((con.row * gh + y) * W + con.col * gw + x)
                px[o:o + 3] = bytes(((fg >> 16) & 255, (fg >> 8) & 255, fg & 255))
    png(out, W, H, px)


def main(argv):
    if len(argv) < 3:
        raise SystemExit(__doc__)
    con = Console()
    con.feed(open(argv[1], 'rb').read())
    mode = argv[2]
    if mode == '--text':
        print('\n'.join(con.text()))
    elif mode == '--colours':
        print('\n'.join(con.colours()))
    elif mode == '--check':
        for e in con.errors:
            print('bootpage_term: ' + e)
        return 1 if con.errors else 0
    elif mode == '--png':
        render(con, argv[3], argv[argv.index('--font') + 1])
    else:
        raise SystemExit(__doc__)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
