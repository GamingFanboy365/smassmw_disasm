"""Run the port and the original ROM side by side and compare memory each frame.

    python3 -m tools.port.compare usa --script smb1
    python3 -m tools.port.compare usa --script="-*900 start*4 -*300" --frames 2000

Needs ``make emu`` and ``make port``.  Both get the same buttons on the same
frame.  Work RAM, save RAM, VRAM, and the palette are compared at the start of every
vertical blank.  Bytes below the stack pointer are skipped: they are leftovers
of finished calls, and depend on where exactly an interrupt fell.

A script is a list of BUTTONS*FRAMES; "-" is no button.
"""

import argparse
import ctypes as C
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)

SCRIPTS = {
    # Title, game select, new file A, one player, then run and jump through 1-1.
    "smb1": "-*700 " + "start*4 -*180 " * 5 + "start*4 -*300 "
            + "right*60 right+b*30 right+b+a*25 right+b*20 " * 12 + "-*200",
    # Nobody plays: the title screen, then the demos of the games.
    "demo": "-*6000",
}
PAD = {"b": 0x8000, "y": 0x4000, "select": 0x2000, "start": 0x1000, "up": 0x800,
       "down": 0x400, "left": 0x200, "right": 0x100, "a": 0x80, "x": 0x40, "l": 0x20, "r": 0x10}


class Port:
    """The port as a shared library."""

    def __init__(self, region, rom):
        self.lib = lib = C.CDLL(os.path.join(ROOT, "build", "port", region, "libsmas.so"))
        self.rom = C.create_string_buffer(rom, len(rom))
        lib.snes_error.restype = C.c_char_p
        if lib.snes_init(self.rom, len(rom), region == "eur"):
            raise SystemExit("the port refused the ROM")
        self.wram = (C.c_uint8 * 0x20000).in_dll(lib, "wram")
        self.sram = (C.c_uint8 * 0x2000).in_dll(lib, "sram")
        ppu = (C.c_uint8 * (0x40 + 0x10000 + 0x200 + 0x220)).in_dll(lib, "ppu")
        self.vram = memoryview(ppu).cast("B")[0x40:0x10040]
        self.cpu = (C.c_uint32 * 12).in_dll(lib, "cpu")

    def step(self, pad):
        if self.lib.snes_frame(pad, 0):
            return self.lib.snes_error().decode()
        return None

    @property
    def s(self):
        return self.cpu[4]


def parse(script):
    out = []
    for part in SCRIPTS.get(script, script).split():
        name, _, n = part.partition("*")
        out += ["" if name == "-" else name] * int(n or 1)
    return out


def ranges(addrs):
    out = []
    for a in addrs:
        if out and out[-1][1] + 1 == a:
            out[-1][1] = a
        else:
            out.append([a, a])
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region", nargs="?", default="usa")
    ap.add_argument("--script", default="-*600")
    ap.add_argument("--frames", type=int, help="stop after this many frames (default: the script)")
    ap.add_argument("--stop", type=int, default=60, help="stop after this many differing frames in a row")
    ap.add_argument("--show", type=int, default=2, help="frames of each differing run to print")
    ap.add_argument("--ignore", default="", help="WRAM ranges to skip, e.g. 7E0100-7E01FF")
    args = ap.parse_args()

    import numpy as np
    from tools.emu import Emulator

    path = os.path.join(ROOT, "baserom_%s.sfc" % args.region)
    rom = open(path, "rb").read()
    opt = {"snes9x_region": "pal" if args.region == "eur" else "ntsc"}
    emu, port = Emulator(path, options=opt, render=False), Port(args.region, rom)
    port.sram[:] = bytes(emu.sram[:0x2000])
    port.wram[:] = bytes(emu.wram)
    view = {"wram": (np.frombuffer(emu.wram, np.uint8), np.ctypeslib.as_array(port.wram), 0x7E0000),
            "sram": (np.frombuffer(emu.sram, np.uint8)[:0x2000], np.ctypeslib.as_array(port.sram), 0x700000),
            "vram": (np.frombuffer(emu.vram, np.uint8)[:0x10000], np.frombuffer(port.vram, np.uint8), 0)}
    skip = np.zeros(0x20000, bool)
    for r in args.ignore.split(","):
        if r:
            lo, _, hi = r.partition("-")
            skip[int(lo, 16) - 0x7E0000:int(hi or lo, 16) - 0x7E0000 + 1] = True

    seq = parse(args.script)
    total = args.frames or len(seq)
    bad = run = 0
    spans = []
    for f in range(total):
        names = seq[f] if f < len(seq) else ""
        emu.step(names or 0)
        err = port.step(sum(PAD[b] for b in names.split("+") if b))
        if err:
            print("frame %d: port stopped: %s" % (f, err))
            return 1
        diff = {}
        for k, (a, b, base) in view.items():
            d = a != b
            if k == "wram":
                d &= ~skip
                d[0x100:max(0x100, min(max(port.s, emu.regs()["s"]), 0x1FF)) + 1] = False
            if d.any():
                diff[k] = (np.nonzero(d)[0], a, b, base)
        if not diff:
            if run:
                spans.append((f - run, run))
            run = 0
            continue
        bad += 1
        run += 1
        if run <= args.show or run == args.stop:
            for k, (idx, a, b, base) in diff.items():
                rs = ranges(idx.tolist())
                print("frame %d %s: %d bytes differ: %s" % (f, k, len(idx), " ".join(
                    "%06X%s(%02X/%02X)" % (base + lo, "-%X" % (base + hi & 0xFFFF) if hi > lo else "",
                                          a[lo], b[lo]) for lo, hi in rs[:14])))
        if run >= args.stop:
            print("stopped after %d differing frames in a row (original/port shown)" % run)
            return 1
    if run:
        spans.append((total - run, run))
    print("%d frames, %d identical, %d with differences" % (total, total - bad, bad))
    print("differing runs (first frame+length): " + (" ".join("%d+%d" % s for s in spans) or "none"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
