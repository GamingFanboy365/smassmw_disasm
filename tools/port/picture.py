"""Compare the port's picture with the emulator's, pixel by pixel.

    python3 -m tools.port.picture usa smb1 [--save DIR]

Plays a script from tools.port.compare on both.  A frame counts only if VRAM
and work RAM agree, because a loading slip makes both show different moments
(those frames are counted as "not in step").  --save writes the first frame of
each stretch of differing pictures: emulator, port and the difference.
"""

import argparse
import ctypes as C
import os

import numpy as np

from tools.port.compare import Pair, parse


def emulator_picture(emu):
    data, w, h, pitch, fmt = emu._last_video
    px = np.frombuffer(data, "<u2").reshape(h, pitch // 2)[:, :w]
    if fmt == 2:                                    # RGB565
        px = (px >> 1 & 0x7FE0) | (px & 31)
    return px


# SMW level tables: address and bytes per level (layer 1, layer 2, sprites, 4 headers)
SMW_TABLES = [(0x35E000, 3), (0x35E600, 3), (0x35EC00, 2),
              (0x35F000, 1), (0x35F200, 1), (0x35F400, 1), (0x35F600, 1)]


def use_smw_level(pair, level):
    """Point all 512 level numbers at one level, in both copies' memory."""
    for rom in (pair.emu.rom, memoryview(pair.port.rom).cast("B")):
        for a, n in SMW_TABLES:
            p = (a >> 16) * 0x8000 + (a & 0x7FFF)
            rom[p:p + n * 512] = bytes(rom[p + level * n:p + level * n + n]) * 512


def rgb(px):
    c = np.dstack([px >> 10 & 31, px >> 5 & 31, px & 31]).astype(np.uint8)
    return c << 3 | c >> 2


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region")
    ap.add_argument("script")
    ap.add_argument("--save")
    ap.add_argument("--smw-level", metavar="HEX", help="make every SMW level this one")
    ap.add_argument("--limit", type=int, default=12, help="stretches to print")
    args = ap.parse_args()
    pair = Pair(args.region, render=True, options={"snes9x_overscan": "disabled"})
    emu, port = pair.emu, pair.port
    if args.smw_level is not None:
        use_smw_level(pair, int(args.smw_level, 16))
    frame = np.ctypeslib.as_array((C.c_uint16 * 256 * 240).in_dll(port.lib, "ppu_frame"))
    (ew, pw, _), (ev, pv, _) = pair.view["wram"], pair.view["vram"]
    ok = unsure = 0
    bad, prev, modes = [], None, set()
    before = True
    shapes = set()
    for f, names in enumerate(parse(args.script)):
        err = pair.step(names)
        if err:
            raise SystemExit("frame %d: %s" % (f, err))
        a = emulator_picture(emu)
        h = port.lib.ppu_height()               # 224, or 239 in EUR
        b = frame[:h]
        a = a[(a.shape[0] - h + 1) // 2:][:h]   # the emulator adds a border to 224
        shapes.add(a.shape[0])
        # The picture shows the state left by the frame before.
        modes.add(port.regs[5] & 7)
        now = np.array_equal(ev, pv) and np.count_nonzero(ew[0x200:] != pw[0x200:]) < 8
        d = a != b if a.shape == b.shape else np.ones(b.shape, bool)
        if not d.any():
            ok += 1
        elif not (now and before):
            unsure += 1
        else:
            if prev != f - 1:
                rows = np.nonzero(d.any(1))[0]
                bad.append((f, int(d.sum()), int(rows[0]), int(rows[-1]), 0))
                if args.save and len(bad) <= args.limit and a.shape == b.shape:
                    from PIL import Image
                    os.makedirs(args.save, exist_ok=True)
                    diff = np.where(d, 0x7FFF, 0).astype(np.uint16)
                    Image.fromarray(rgb(np.hstack([a, b, diff]))).save(
                        os.path.join(args.save, "%s-%s-%05d.png" % (args.region, args.script, f)))
            prev = f
            bad[-1] = bad[-1][:4] + (f - bad[-1][0] + 1,)
        before = now
    if args.smw_level:
        args.script += " level " + args.smw_level
    wrong = sum(s[4] for s in bad)
    print("%s %s: %d frames: %d pictures identical, %d different, %d not in step (%s lines, modes %s)"
          % (args.region, args.script, ok + wrong + unsure, ok, wrong, unsure,
             "/".join(map(str, sorted(shapes))),
             ",".join(map(str, sorted(modes)))))
    for f, n, y0, y1, length in bad[:args.limit]:
        print("  frame %d (+%d): %d pixels, rows %d-%d" % (f, length, n, y0, y1))


if __name__ == "__main__":
    main()
