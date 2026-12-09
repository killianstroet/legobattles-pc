#!/usr/bin/env python3
"""Pack edited art back into the game's own files for mods/files/ (2026-12-08).

The runner (lb_mods.cpp, "file replacements") uses any art file found at
<game folder>/mods/files/<path inside the cartridge> instead of the
cartridge's own. This tool makes those files.

SPRITES: an edited indexed PNG (palette mode, the original's size and 16
colours, as exported to "Sprites (indexed, for editing)") becomes the .NCBR it
came from: the original file is unwrapped (tools/lb_comp.py), its pixel data
(4 bpp, linear, the low nibble first) replaced, and it is wrapped again
(comp_encode: store-only LZ11 blocks, decoded by the game like its own).
Several PNGs for one sheet are merged: each contributes the pixels where it
differs from the original (the shared Knight/buildings sheet is edited per
drawing).

    python tools/lb_art_pack.py sprite --extract <out/eur> --sheet Sprites/k_bld_mtd.NCBR \
        --png a.png [--png b.png ...] --out <game>/mods/files

A check refuses a PNG of another size or with pixel values above 15.

--fix-outline: the game's outline is palette slot 15 (black, recoloured by the
game, e.g. yellow when a unit is selected); slot 5 is the dark grey of inner
details and never changes. Redrawn pixels in slot 5 that touch transparency
are moved to slot 15 (2026-12-09: Astra's redesigns had their outlines in 5,
so selected units showed no yellow edge).
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lb_comp   # noqa: E402
import lb_nitro  # noqa: E402

try:
    from PIL import Image
except ImportError:
    sys.exit("Pillow is required: python -m pip install pillow")


def rahc_pixels(data):
    """(offset of the pixel data in `data`, its size, width, height) of a 4 bpp sheet."""
    _fmt, _ver, sections, _end = lb_nitro.parse(data)
    for smag, off, _size in sections:
        if smag != "RAHC":
            continue
        th, tw, bppflag = struct.unpack_from("<HHI", data, off + 8)
        dsize, doff = struct.unpack_from("<II", data, off + 24)
        if bppflag == 4:
            raise SystemExit("an 8 bpp sheet; only 4 bpp sheets are packed")
        return off + 8 + doff, dsize, tw * 8, th * 8
    raise SystemExit("no RAHC section")


def cmd_sprite(a):
    src = os.path.join(a.extract, "nitrofs", a.sheet)
    raw = open(src, "rb").read()
    data = bytearray(lb_comp.unwrap(raw))
    at, size, w, h = rahc_pixels(bytes(data))
    if w * h // 2 != size:
        w = 256
        h = size * 2 // w
    orig = bytearray(w * h)
    for i in range(size):
        b = data[at + i]
        orig[2 * i] = b & 15
        orig[2 * i + 1] = b >> 4
    px = bytearray(orig)
    for p in a.png:
        im = Image.open(p)
        if im.mode != "P":
            raise SystemExit("%s: not an indexed (palette) PNG" % p)
        if im.size != (w, h):
            raise SystemExit("%s: %dx%d, the sheet is %dx%d" % (p, im.size[0], im.size[1], w, h))
        new = bytearray(im.tobytes())
        if max(new) > 15:
            raise SystemExit("%s: uses palette slots above 15" % p)
        if a.fix_outline:
            # The game's outline is slot 15 (the one it recolours, e.g. yellow
            # when selected); slot 5 is the dark grey of inner details. A
            # redrawn pixel in slot 5 that touches transparency (or the sheet's
            # edge) is an outline pixel: it becomes 15. Pixels equal to the
            # original are left as drawn.
            fixed = 0
            for i, v in enumerate(new):
                if v != 5 or orig[i] == 5:
                    continue
                x, y = i % w, i // w
                if any(not (0 <= x + dx < w and 0 <= y + dy < h) or new[(y + dy) * w + x + dx] == 0
                       for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                    new[i] = 15
                    fixed += 1
            print("  %s: %d outline pixels 5 -> 15" % (os.path.basename(p), fixed))
        n = 0
        for i, v in enumerate(new):
            if v != orig[i]:
                px[i] = v
                n += 1
        print("  %s: %d pixels" % (os.path.basename(p), n))
    for i in range(size):
        data[at + i] = (px[2 * i] & 15) | ((px[2 * i + 1] & 15) << 4)
    out = os.path.join(a.out, a.sheet)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    packed = lb_comp.comp_encode(bytes(data)) if lb_comp.is_comp(raw) else bytes(data)
    assert lb_comp.unwrap(packed) == bytes(data)
    open(out, "wb").write(packed)
    print("wrote %s (%d bytes)" % (out, len(packed)))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("sprite")
    s.add_argument("--extract", required=True)
    s.add_argument("--sheet", required=True, help="the path inside the cartridge, e.g. Sprites/k_hrm_w0.NCBR")
    s.add_argument("--png", action="append", required=True)
    s.add_argument("--out", required=True, help="the mods/files folder")
    s.add_argument("--fix-outline", action="store_true",
                   help="redrawn outline pixels in slot 5 become slot 15, the slot the game recolours")
    a = ap.parse_args()
    if a.cmd == "sprite":
        cmd_sprite(a)


if __name__ == "__main__":
    main()
