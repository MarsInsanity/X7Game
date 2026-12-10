#!/usr/bin/env python3
"""The picture fixtures of the thumbnail tests (Pillow; run once, the
files are kept): left half red, right half blue, a white bar across the
middle, so a test can tell the picture came through the right way up and
round.

  shot.png    320x240 RGB, as RetroArch's screenshots
  wide.png    600x200 RGBA (a picture wider than the print)
  tall.png    150x300 grey + alpha (and taller)
  photo.jpg   1600x1200 baseline JPEG
  prog.jpg    400x300 progressive JPEG

and two decompression bombs, tiny files that inflate to big pictures:

  bomb.png    2000x2000 RGBA (4 megapixels, within the pixel bound: the
              decoder's capped heap must stop it), about 16 KB
  bomb8k.png  8000x8000 RGB (past the pixel bound: refused from the header
              before anything is inflated), about 190 KB
"""
import os
import struct
import sys
import zlib

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))


def picture(w, h, mode="RGB"):
    im = Image.new("RGB", (w, h), (220, 30, 30))
    d = ImageDraw.Draw(im)
    d.rectangle([w // 2, 0, w - 1, h - 1], fill=(30, 40, 220))
    d.rectangle([0, h * 9 // 20, w - 1, h * 11 // 20], fill=(255, 255, 255))
    return im.convert(mode)


def chunk(kind, data):
    body = kind + data
    return (struct.pack(">I", len(data)) + body +
            struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF))


def bomb(name, w, h, colour_type, bpp):
    """all zero, every row filter 0: deflate squeezes it to almost
    nothing"""
    z = zlib.compressobj(9)
    row = b"\0" * (1 + w * bpp)
    data = b"".join(z.compress(row) for _ in range(h)) + z.flush()
    png = (b"\x89PNG\r\n\x1a\n" +
           chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, colour_type,
                                      0, 0, 0)) +
           chunk(b"IDAT", data) + chunk(b"IEND", b""))
    with open(os.path.join(HERE, name), "wb") as f:
        f.write(png)


def main():
    bomb("bomb.png", 2000, 2000, 6, 4)
    bomb("bomb8k.png", 8000, 8000, 2, 3)
    picture(320, 240).save(os.path.join(HERE, "shot.png"))
    picture(600, 200, "RGBA").save(os.path.join(HERE, "wide.png"))
    picture(150, 300, "LA").save(os.path.join(HERE, "tall.png"))
    picture(1600, 1200).save(os.path.join(HERE, "photo.jpg"), quality=80)
    picture(400, 300).save(os.path.join(HERE, "prog.jpg"), quality=80,
                           progressive=True)
    return 0


sys.exit(main())
