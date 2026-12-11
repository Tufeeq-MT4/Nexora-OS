#!/usr/bin/env python3
"""Nexora OS wallpaper packer (version 2, full HD).

Put your pictures in the folder  wallpapers/  (png, jpg, jpeg, webp, bmp), then run:   make run
The Makefile calls this script for you.  Or run it by hand:

    python3 make_walls.py wallpapers/*

* Up to 8 pictures, in file-name order.  Tip: name them 01_ocean.jpg, 02_forest.jpg ...
  The words in the file name become the wallpaper names in Settings.
* The best pictures are 1920x1080 or bigger (4K is perfect: it is shrunk to 1920x1080 smoothly).
  A small picture (for example 600 pixels wide) will look soft, no program can invent detail.
* Pictures that are not 16:9 are centre-cropped to fill the screen.

Layout of walls.bin (512-byte sectors): 1 header, 8 x 64 thumbnails (128x72 RGB),
then one 1920x1080 RGB picture per 12150 sectors.
"""
import os, re, struct, sys
from PIL import Image, ImageFilter

FW, FH, TW, TH = 1920, 1080, 128, 72
IMG_SECT, THUMB_SECT = 12150, 64
EXT = ('.png', '.jpg', '.jpeg', '.webp', '.bmp')


def cover(im, w, h):
    im = im.convert('RGB')
    sw, sh = im.size
    s = max(w / sw, h / sh)
    nw, nh = max(w, int(round(sw * s))), max(h, int(round(sh * s)))
    im = im.resize((nw, nh), Image.LANCZOS)
    l, t = (nw - w) // 2, (nh - h) // 2
    return im.crop((l, t, l + w, t + h)), s


def nice_name(path):
    base = os.path.splitext(os.path.basename(path))[0]
    base = re.sub(r'^[0-9]+[ _.\-]*', '', base)
    base = re.sub(r'[_\-]+', ' ', base).strip().title()
    return (base or 'Wallpaper')[:19]


def main():
    paths = [p for p in sys.argv[1:] if p.lower().endswith(EXT)][:8]
    if not paths:
        sys.exit(__doc__)
    out = bytearray(512 * (1 + 8 * THUMB_SECT + len(paths) * IMG_SECT))
    out[0:4] = b'NXWP'
    out[4] = len(paths)
    out[5] = 2
    for i, p in enumerate(paths):
        im = Image.open(p)
        sw, sh = im.size
        full, scale = cover(im, FW, FH)
        if scale > 1.15:                                     # picture is smaller than the screen: a little sharpening helps
            full = full.filter(ImageFilter.UnsharpMask(radius=1.4, percent=60, threshold=2))
            print('  WARNING %s is only %dx%d: it will look soft. Use a 1920x1080 or 4K picture for a sharp result.' % (os.path.basename(p), sw, sh))
        else:
            print('  OK      %s  %dx%d' % (os.path.basename(p), sw, sh))
        thumb, _ = cover(im, TW, TH)
        name = nice_name(p).encode('ascii', 'ignore')[:19]
        out[16 + i * 20:16 + i * 20 + len(name)] = name
        o = 512 * (1 + i * THUMB_SECT)
        t = thumb.tobytes(); out[o:o + len(t)] = t
        o = 512 * (1 + 8 * THUMB_SECT + i * IMG_SECT)
        f = full.tobytes(); out[o:o + len(f)] = f
    open('walls.bin', 'wb').write(out)
    print('walls.bin written: %d wallpapers (%.1f MB)' % (len(paths), len(out) / 1048576.0))


if __name__ == '__main__':
    main()
