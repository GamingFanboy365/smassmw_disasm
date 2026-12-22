"""Render SNES planar tile graphics from the ROM to a PNG.

usage: python3 tools/gfx_render.py ROM ADDR LENGTH OUT.png [--bpp 4|2]
           [--pal SOURCE] [--row N] [--width 16] [--scale 2] [--order rows|blocks] [--opaque]

ADDR is a SNES LoROM address (e.g. 02:A000 or 0x02A000), LENGTH in bytes
(hex with 0x or $, or decimal up to 5 digits). Tiles are 8x8, LENGTH / (8 * bpp)
of them, WIDTH (default 16) per row. --order blocks places each run of four
tiles as one 16x16 block (top-left, top-right, bottom-left, bottom-right).

Palette SOURCE (default gray):
  gray                  a gray ramp (colour 0 = black)
  rom:ADDR              16 (or 4) BGR555 words from the ROM at ADDR
  cgram:FILE            a 512-byte CGRAM dump (BGR555 words), with --row N
                        selecting the 16-colour row (sprites are rows 8-15)
  wram:FILE@OFFSET      like cgram: but the dump starts at OFFSET in FILE
Colour 0 is drawn as dark gray (transparent) unless
--opaque is given.
"""
import argparse
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def parse_num(s):
    s = s.strip().replace(":", "")
    if s.startswith("$"):
        return int(s[1:], 16)
    if s.lower().startswith("0x"):
        return int(s, 16)
    if all(c in "0123456789" for c in s) and len(s) < 6:
        return int(s)
    return int(s, 16)


def lorom_offset(addr):
    b, o = (addr >> 16) & 0x7F, addr & 0xFFFF
    if o < 0x8000:
        raise ValueError("not a LoROM ROM address: %06X" % addr)
    return (b << 15) | (o & 0x7FFF)


def bgr555(words):
    out = []
    for w in words:
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        out.append(((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2)))
    return out


def load_palette(src, rom, bpp, row):
    n = 1 << bpp
    if src == "gray":
        return [(i * 255 // (n - 1),) * 3 for i in range(n)]
    if src.startswith("rom:"):
        off = lorom_offset(parse_num(src[4:]))
        raw = rom[off:off + 2 * n]
    else:
        if src.startswith("cgram:"):
            path, base = src[6:], 0
        elif src.startswith("wram:"):
            path, _, o = src[5:].rpartition("@")
            base = parse_num(o)
        else:
            raise SystemExit("unknown palette source " + src)
        data = open(path, "rb").read()
        raw = data[base + row * 32:base + row * 32 + 2 * n]
    words = [raw[i] | raw[i + 1] << 8 for i in range(0, len(raw), 2)]
    return bgr555(words)


def decode_tile(data, bpp):
    """8x8 tile -> list of 64 colour indices (SNES planar: plane pairs interleaved per row)."""
    px = []
    for y in range(8):
        for x in range(8):
            bit = 7 - x
            v = 0
            for p in range(bpp):
                pair, low = p // 2, p % 2
                byte = data[pair * 16 + y * 2 + low]
                v |= ((byte >> bit) & 1) << p
            px.append(v)
    return px


def render(rom, addr, length, bpp, pal, width=16, scale=2, opaque=False, order="rows"):
    from PIL import Image
    off = lorom_offset(addr)
    data = rom[off:off + length]
    tsize = 8 * bpp
    ntiles = len(data) // tsize
    tiles = [decode_tile(data[i * tsize:(i + 1) * tsize], bpp) for i in range(ntiles)]
    if order == "blocks":              # consecutive 16x16 blocks -> 2x2 placement
        placed = {}
        bw = width // 2
        for i in range(ntiles):
            blk, q = divmod(i, 4)
            bx, by = blk % bw, blk // bw
            placed[(bx * 2 + q % 2, by * 2 + q // 2)] = i
    else:
        placed = {(i % width, i // width): i for i in range(ntiles)}
    rows = max(y for _, y in placed) + 1 if placed else 1
    img = Image.new("RGB", (width * 8, rows * 8), (40, 40, 48))
    bg = (40, 40, 48)
    for (tx, ty), i in placed.items():
        for j, v in enumerate(tiles[i]):
            c = pal[v] if (v or opaque) else bg
            img.putpixel((tx * 8 + j % 8, ty * 8 + j // 8), c)
    if scale != 1:
        img = img.resize((img.width * scale, img.height * scale), Image.NEAREST)
    return img


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("rom")
    ap.add_argument("addr")
    ap.add_argument("length")
    ap.add_argument("out")
    ap.add_argument("--bpp", type=int, default=4, choices=(2, 4, 8))
    ap.add_argument("--pal", default="gray")
    ap.add_argument("--row", type=int, default=0)
    ap.add_argument("--width", type=int, default=16)
    ap.add_argument("--scale", type=int, default=2)
    ap.add_argument("--opaque", action="store_true")
    ap.add_argument("--order", default="rows", choices=("rows", "blocks"))
    a = ap.parse_args()
    rom = open(a.rom, "rb").read()
    if len(rom) % 0x8000 == 0x200:
        rom = rom[0x200:]
    pal = load_palette(a.pal, rom, a.bpp, a.row)
    img = render(rom, parse_num(a.addr), parse_num(a.length), a.bpp, pal,
                 a.width, a.scale, a.opaque, a.order)
    d = os.path.dirname(a.out)
    if d:
        os.makedirs(d, exist_ok=True)
    img.save(a.out)
    print("%s: %d x %d px" % (a.out, img.width, img.height))


if __name__ == "__main__":
    sys.exit(main())
