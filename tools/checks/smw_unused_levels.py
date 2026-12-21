"""Emulator check: load unreferenced Super Mario World level data and look at it.

usage: python3 tools/checks/smw_unused_levels.py [baserom_usa.sfc] [outdir] [CONFIG ...]

See docs/unused_and_hidden.md, "Unreferenced level data (Super Mario World)" and
"Unreferenced sprite lists". Starts a new SMW game, stands on Yoshi's House on
the overworld and presses B. When the level loader SMW_LoadLevelPointers
($35:D8B7) runs, the level number $0E is replaced by a donor level whose
entries in the layer 1 ($35:E000), layer 2 ($35:E600) and sprite ($35:EC00)
tables were patched in ROM (in memory only) to point at the data under test.
The donor supplies the rest (secondary header: entrance, scrolling; and, for
layer 1-only levels, the layer 2 background). Bit 7 of its $35:F600 entry is
set so castle/ghost-house levels skip the entrance cutscene.

For each configuration it prints the header, the loaded level mode / size,
and writes (to outdir):
  smw_unused_<name>_map.png   whole level drawn from RAM: Map16 numbers at
                              $7E:C700/$7F:C700 (layer 2 at +$1B00; screen
                              table $30:BA60/$30:BA9C), Map16 tiles via the
                              $0FBE pointers, 8x8 graphics from VRAM and the
                              palette from $0703; sprite-list entries marked
                              with their sprite number.
  smw_unused_<name>_tour.png  in-game screenshots, one per screen, taken with
                              Mario held (invulnerable) in the middle of each
                              screen so the camera and the sprites follow.

CONFIG is  L1[+L2][@SPRITES][/DONOR]  with hex SNES addresses / level number,
or  level:NNN  for an unmodified used level (for comparison). Without CONFIGs
the 17 unreferenced streams are loaded (pairs together), then the 7 sprite
lists with the levels they fit.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

EMPTY_SPRITES = 0x37C3EE
STREAMS = [   # (layer 1, layer 2 or None, donor level, sprite list)
    (0x368063, None, 0x1E1, None),
    (0x3680BD, None, 0x12C, None),
    (0x368138, None, 0x101, None),
    (0x368264, 0x3682EB, 0x1EF, None),
    (0x36839C, None, 0x007, None),
    (0x3683AB, 0x368501, 0x01A, None),
    (0x36853D, None, 0x1FB, None),
    (0x368675, 0x36861B, 0x1F9, None),     # $36:861B = empty layer 2 used by the same-header levels
    (0x36E9FB, None, 0x0CF, None),
    (0x36EAB0, None, 0x0CF, None),
    (0x36EB72, None, 0x0CE, None),
    (0x36EBBE, None, 0x0CE, None),
    (0x36EC7E, None, 0x0CD, None),
    (0x378060, 0x378081, 0x1F9, None),
    (0x3682EB, None, 0x1EF, None),         # second halves of the pairs as layer 1, for comparison
    (0x368501, None, 0x01A, None),
    (0x378081, None, 0x1F9, None),
]
# Unused sprite lists, each with the unused level it fits best: a script scoring
# how many entries sit in an empty Map16 tile ($25) on a solid one, plus the
# sprite positions of level $1A's own list for $37:C3A9.
SPRITE_TESTS = [
    (0x3680BD, None, 0x12C, 0x37C30E),
    (0x36839C, None, 0x007, 0x37C39B),
    (0x368264, 0x3682EB, 0x1EF, 0x37C375),
    (0x3683AB, 0x368501, 0x01A, 0x37C3A9),
    (0x368675, 0x36861B, 0x1F9, 0x37C3FD),
    (0x378060, 0x378081, 0x1F9, 0x37C3FD),
    (0x378060, 0x378081, 0x1F9, 0x37C402),
    (0x36E9FB, None, 0x0CF, 0x37C300),
    (0x368063, None, 0x1E1, 0x37C300),
]

LEVEL_NUM = 0x7E000E


def off(a):
    return ((a >> 16) & 0x7F) * 0x8000 + (a & 0x7FFF)


class Runner:
    def __init__(self, rom):
        self.e = e = Emulator(rom)
        self.rom0 = bytes(e.rom)
        e.run(630)
        e.press("start", 4)
        e.run_until(lambda e: e.u8(0x7E00E0) == 2 and e.u8(0x7E00E1) == 1, 1500)
        while e.u8(0x7E0218) != 4:                    # game ring -> SMW
            e.press("right", 4)
            e.run(60)
        e.run(30)
        e.press("start", 4)
        e.run(60)
        e.press("start", 4)                          # file A (new game)
        for t in range(4000):
            e.step()
            if e.u8(0x7FFF00) == 10 and e.u8(0x7E0100) == 0x0E:
                break
            if t % 90 == 45:
                e.press("start", 4)
        assert e.u8(0x7E0100) == 0x0E, "no overworld"
        e.run(120)
        self.ow = e.save_state()

    def p3(self, table, i):
        o = off(table) + 3 * i
        return self.rom0[o] | self.rom0[o + 1] << 8 | self.rom0[o + 2] << 16

    def load(self, l1, l2, donor, sprites):
        e = self.e
        e.rom[:] = self.rom0                           # undo earlier patches
        e.load_state(self.ow)
        e.write(0x35E000 + 3 * donor, l1.to_bytes(3, "little"))
        if l2 is not None:
            e.write(0x35E600 + 3 * donor, l2.to_bytes(3, "little"))
        e.write(0x35EC00 + 2 * donor, (sprites & 0xFFFF).to_bytes(2, "little"))
        e.write(0x35F600 + donor, e.u8(0x35F600 + donor) | 0x80)   # no entrance cutscene
        e.watch(0x35D8B7, kind="x")                    # SMW_LoadLevelPointers
        e.press("b", 4)
        for _ in range(400):
            if e.step():
                break
        e.unwatch()
        entered = e.u16(LEVEL_NUM)
        e.write(LEVEL_NUM, donor.to_bytes(2, "little"))
        e.watch(0x358A6E, kind="x")                    # LDA [$0A],y: Map16 tile data
        bank = None
        for _ in range(400):
            if e.step() and bank is None:
                bank = e.u8(0x7E000C)
                e.unwatch()
            if e.u8(0x7E0100) == 0x14:
                break
        e.unwatch()
        e.run(60)
        return entered, (bank if bank is not None else 0x2C)


def snes_rgb(c):
    r, g, b = (c & 31) << 3, ((c >> 5) & 31) << 3, ((c >> 10) & 31) << 3
    return (r | r >> 5, g | g >> 5, b | b >> 5)


def tile8(vram, n):
    base = (n & 0x3FF) * 32
    planes = [np.unpackbits(np.frombuffer(vram[base + o:base + o + 16], np.uint8)).reshape(8, 2, 8)
              for o in (0, 16)]
    return (planes[0][:, 0] | planes[0][:, 1] << 1 | planes[1][:, 0] << 2 | planes[1][:, 1] << 3)


def render_layer(e, base, screens, bank, img, mask_out=None):
    vram = bytes(e.vram)
    pal = np.array([snes_rgb(e.u16(0x7E0703 + 2 * i)) for i in range(256)], np.uint8)
    ptrs = [e.u16(0x7E0FBE + 2 * i) for i in range(0x200)]
    lo = e.read(0x7E0000 | base, screens * 0x1B0)
    hi = e.read(0x7F0000 | base, screens * 0x1B0)
    cache, tcache = {}, {}
    for s in range(screens):
        for y in range(27):
            for x in range(16):
                i = s * 0x1B0 + y * 16 + x
                m = lo[i] | (hi[i] & 1) << 8
                if m not in cache:
                    raw = e.read((bank << 16) | ptrs[m], 8)
                    blk = np.zeros((16, 16, 3), np.uint8)
                    msk = np.zeros((16, 16), bool)
                    for k, (dx, dy) in enumerate(((0, 0), (0, 8), (8, 0), (8, 8))):
                        w = raw[2 * k] | raw[2 * k + 1] << 8
                        n = w & 0x3FF
                        if n not in tcache:
                            tcache[n] = tile8(vram, n)
                        t = tcache[n]
                        if w & 0x4000:
                            t = t[:, ::-1]
                        if w & 0x8000:
                            t = t[::-1, :]
                        sub = blk[dy:dy + 8, dx:dx + 8]
                        nz = t != 0
                        sub[nz] = pal[((w >> 10) & 7) * 16 + t[nz]]
                        msk[dy:dy + 8, dx:dx + 8] = nz
                    cache[m] = (blk, msk)
                blk, msk = cache[m]
                X, Y = (s * 16 + x) * 16, y * 16
                img[Y:Y + 16, X:X + 16][msk] = blk[msk]
    return img


def parse_sprites(e, addr):
    hdr = e.u8(addr)
    out, i = [], 1
    while e.u8(addr + i) != 0xFF:
        b0, b1, n = e.read(addr + i, 3)
        out.append(dict(num=n, y=(b0 & 1) << 4 | b0 >> 4, scr=(b0 & 2) << 3 | (b1 & 15),
                        x=b1 >> 4, extra=(b0 >> 2) & 3))
        i += 3
    return hdr, out


def run_config(r, out, name, l1, l2, donor, sprites):
    e = r.e
    hdr = e.read(l1, 5) if l1 else None
    entered, bank = r.load(l1, l2, donor, sprites)
    mode = e.u8(0x7E0100)
    screens = e.u8(0x7E005D)
    f0 = e.u8(0x7E0013)
    e.run(10)
    alive = e.u8(0x7E0100) == 0x14 and e.u8(0x7E0013) != f0
    print(f"[{name}] L1 ${l1:06X}" + (f" L2 ${l2:06X}" if l2 else "") + f" sprites ${sprites:06X} "
          f"donor level ${donor:03X} (entered ${entered:03X})")
    print(f"[{name}]   header {hdr.hex(' ')}: level mode ${e.u8(0x7E1925):02X}, screens $5D={screens}, "
          f"tileset {hdr[4] & 15}, sprite set {hdr[2] & 15}; game mode ${mode:02X} running={alive}; "
          f"Mario start ({e.u16(0x7E0094)},{e.u16(0x7E0096)})")
    screens = max(1, min(screens, 16))
    bg = snes_rgb(e.u16(0x7E0701))                    # backdrop colour
    img = np.zeros((27 * 16, screens * 256, 3), np.uint8)
    img[:] = bg
    if l2 is not None:
        render_layer(e, 0xE200, screens, bank, img)
        img = (img * 0.55 + np.array(bg) * 0.45).astype(np.uint8)   # dim layer 2
    render_layer(e, 0xC700, screens, bank, img)
    pic = Image.fromarray(img)
    if sprites != EMPTY_SPRITES:
        shdr, sl = parse_sprites(e, sprites)
        d = ImageDraw.Draw(pic)
        for s in sl:
            X, Y = (s["scr"] * 16 + s["x"]) * 16, s["y"] * 16
            d.rectangle([X, Y, X + 15, Y + 15], outline=(255, 0, 255))
            d.text((X + 1, Y + 2), f"{s['num']:02X}", fill=(255, 255, 255))
        print(f"[{name}]   sprite list header ${shdr:02X}, {len(sl)} sprites: "
              + " ".join(f"{s['num']:02X}@{s['scr']:X}:{s['x']},{s['y']}" for s in sl))
    if out:
        pic.save(os.path.join(out, f"smw_unused_{name}_map.png"))
    # tour: switch off the camera's horizontal follow ($1411 = 0) and move
    # the camera ($1462) 4 px per frame, so tiles stream in and sprites spawn
    # as usual. Mario is carried along above the top of the level. One shot per screen.
    shots = []
    e.write(0x7E1411, 0)
    e.write(0x7E1412, 0)                               # and the vertical follow
    cam = 0
    wait = 0
    while len(shots) < screens:
        e.write(0x7E1462, cam.to_bytes(2, "little"))
        e.write(0x7E0094, (cam + 128).to_bytes(2, "little"))
        e.write(0x7E0096, (0xFFC0).to_bytes(2, "little"))     # above the top of the level
        e.write(0x7E007B, 0)
        e.write(0x7E007D, 0)
        e.write(0x7E1497, 0x7F)                        # flashing invulnerability
        e.step()
        if e.u8(0x7E0100) != 0x14:
            break
        if cam >= 256 * len(shots):
            wait += 1
            if wait < 20:                              # let sprites appear
                continue
            shots.append(e.image())
            wait = 0
        cam = min(cam + 4, 256 * (screens - 1))
    if out:
        strip = Image.new("RGB", (256 * len(shots), 224))
        for i, im in enumerate(shots):
            strip.paste(im.crop((0, 0, 256, 224)), (256 * i, 0))
        strip.save(os.path.join(out, f"smw_unused_{name}_tour.png"))
    print(f"[{name}]   tour: {len(shots)} screens, camera X {e.u16(0x7E001A)}, game mode ${e.u8(0x7E0100):02X}")


def parse_config(r, c):
    if c.startswith("level:"):
        n = int(c[6:], 16)
        l2 = r.p3(0x35E600, n)
        return f"level{n:03X}", r.p3(0x35E000, n), (None if l2 >> 16 == 0xFF else l2), n, \
            0x370000 | int.from_bytes(r.rom0[off(0x35EC00) + 2 * n:off(0x35EC00) + 2 * n + 2], "little")
    donor = 0x104
    if "/" in c:
        c, dn = c.split("/")
        donor = int(dn, 16)
    sp = EMPTY_SPRITES
    if "@" in c:
        c, s = c.split("@")
        sp = int(s, 16)
    l2 = None
    if "+" in c:
        c, s = c.split("+")
        l2 = int(s, 16)
    l1 = int(c, 16)
    name = f"{l1:06X}" + (f"+{l2:06X}" if l2 else "") + (f"@{sp:06X}" if sp != EMPTY_SPRITES else "")
    return name, l1, l2, donor, sp


def main():
    rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
    out = sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] != "-" else None
    r = Runner(rom)
    configs = [parse_config(r, c) for c in sys.argv[3:]]
    if not configs:
        for l1, l2, donor, sp in STREAMS + SPRITE_TESTS:
            c = f"{l1:06X}" + (f"+{l2:06X}" if l2 else "") + (f"@{sp:06X}" if sp else "") + f"/{donor:X}"
            configs.append(parse_config(r, c))
    for name, l1, l2, donor, sp in configs:
        run_config(r, out, name, l1, l2, donor, sp)


if __name__ == "__main__":
    main()
