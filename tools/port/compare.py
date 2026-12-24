"""Run the port and the original ROM side by side and compare memory each frame.

    python3 -m tools.port.compare usa --script smb1
    python3 -m tools.port.compare usa --script="-*900 start*4 -*300" --frames 2000

Needs ``make emu`` and ``make port``.  Both get the same buttons on the same
frame.  Where loading takes a frame more on one side, the comparison lines the
two up again and lists the slip.  Work RAM, save RAM and VRAM are compared at the start of every
vertical blank.  Bytes below the stack pointer are skipped: they are leftovers
of finished calls, and depend on where exactly an interrupt fell.

A script is a list of BUTTONS*FRAMES; "-" is no button.
"""

import argparse
import collections
import ctypes as C
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)

TITLE = "-*700 start*4 -*360 "                         # to the game-select screen
PLAY = "right*60 right+b*30 right+b+a*25 right+b*20 "


def game(steps, starts=4, gap=180, plays=12, enter=""):
    """Choose the game `steps` to the right, start a new file, then run and jump."""
    return (TITLE + "right*4 -*56 " * steps + ("start*4 -*%d " % gap) * starts
            + "-*300 " + enter + PLAY * plays + "-*200")


# Super Mario Bros. 2: down from the first door, into the caves and along the level.
SMB2_LEVEL = (
    "up*16 right+y+b*30 y*60 up*60 y*8 up*16 left+y*60 -*16 right+y+b*30 right+y*60 -*8 right*60 "
    "right+y*60 down*8 left+y+b*30 b*16 right+y*8 y*16 -*16 up*30 right+y+b*30 right*16 left+y*60 "
    "right+y*90 down*30 right+y+b*60 right+y*60 up*60 right+y+b*30 down*60 right+y+b*30 right*8 up*16 "
    "b*16 right+y+b*16 right+y*16 right*8 right+y+b*60 right*24 right+y+b*60 right*16 right+y*60 right*60 "
    "right+y*30 right+y+b*90 y*60 left+y+b*16 y*8 -*8 right+y*32 down*30 right+y*16 left*30 -*60 right*16 "
    "left*8 right+y+b*8 down*60 right+y+b*60 right+y*60 up*16 right+y*60 left+y*16 right+y+b*60 right*60 "
    "right+y+b*60 y*60 right+y*60 y*60 right+y+b*16 down*8 left*60 right+y+b*38 left+y+b*60 right+y*16 "
    "down*16 right+y*16 up*60 down*24 right+y+b*8 left*8 right+y+b*16 up*16 right+y+b*32 b*8 -*8 down*60 "
    "right*30 -*30 down*60 right*60 right+y+b*30 right+y*180 -*16 right+y+b*16 right+y*46 right+y+b*30 "
    "up*16 right+y*106 up*16 right+y*60 right+y+b*60 y*16 right+y+b*16 right+y*8 left+y*8 right+y+b*60 "
    "down*30 ")


SCRIPTS = {
    "smb1": game(0), "smbll": game(1), "smb2": game(2, 7), "smb3": game(3, 7), "smw": game(4, 9),
    # Really plays; "smb2" ends in the pause menu.
    "smb2-level": game(2, 5, plays=0, enter=SMB2_LEVEL),
    # From the world map into World 1-1.
    "smb3-level": game(3, 7, 176, enter="right*8 -*50 up*8 -*50 a*4 -*200 "),
    "smw-short": game(4, 9, plays=5),
    # Nobody plays: the title screen, then the demos of the games.
    "demo": "-*6000",
}
PAD = {"b": 0x8000, "y": 0x4000, "select": 0x2000, "start": 0x1000, "up": 0x800,
       "down": 0x400, "left": 0x200, "right": 0x100, "a": 0x80, "x": 0x40, "l": 0x20, "r": 0x10}


# Counters in each game's sound-command routine that wait for the sound CPU to
# answer, and SMW's copy of the last music number.  By running game ($7FFF00).
SOUND = {2: (0x1607, 0x1608, 0x160B, 0x160C, 0x160D), 6: (0x1DEA, 0x1DEC),
         8: (0x1205, 0x120A, 0x120B, 0x120D), 10: (0x1DFF,)}
SOUND[4] = SOUND[2]


class Port:
    """The port as a shared library."""

    def __init__(self, region, rom):
        self.lib = lib = C.CDLL(os.environ.get("PORT_LIB") or os.path.join(
            ROOT, "build", "port", region, "libsmas.so"))
        self.rom = C.create_string_buffer(rom, len(rom))
        lib.snes_error.restype = C.c_char_p
        if lib.snes_init(self.rom, len(rom), region == "eur"):
            raise SystemExit("the port refused the ROM")
        self.wram = (C.c_uint8 * 0x20000).in_dll(lib, "wram")
        self.sram = (C.c_uint8 * 0x2000).in_dll(lib, "sram")
        ppu = (C.c_uint8 * (0x40 + 0x10000 + 0x200 + 0x220)).in_dll(lib, "ppu")
        self.regs = memoryview(ppu).cast("B")[:0x40]
        self.vram = memoryview(ppu).cast("B")[0x40:0x10040]
        self.cpu = (C.c_uint32 * 12).in_dll(lib, "cpu")

    def step(self, pad, pad2=0):
        if self.lib.snes_frame(pad, pad2):
            return self.lib.snes_error().decode()
        if hasattr(self.lib, "sound_frame"):    # the GBA build's sound, see tools/port/gba.py
            self.lib.sound_frame()
        return None

    @property
    def s(self):
        return self.cpu[4]


class Pair:
    """The emulator and the port, started alike and given the same buttons."""

    def __init__(self, region, render=False, skip=None, options=None, audio=False):
        import numpy as np
        from tools.emu import Emulator

        self.np = np
        path = os.path.join(ROOT, "baserom_%s.sfc" % region)
        opt = {"snes9x_region": "pal" if region == "eur" else "ntsc", **(options or {})}
        self.emu = Emulator(path, options=opt, render=render, audio=audio)
        with open(path, "rb") as fh:
            self.port = Port(region, fh.read())
        emu, port = self.emu, self.port
        C.c_int.in_dll(port.lib, "ppu_like_snes9x").value = 1     # see port/core/ppu.c
        C.c_int.in_dll(port.lib, "hand_check").value = 2          # see port/core/snes.c
        port.sram[:] = bytes(emu.sram[:0x2000])
        port.wram[:] = bytes(emu.wram)
        self.view = {
            "wram": (np.frombuffer(emu.wram, np.uint8), np.ctypeslib.as_array(port.wram), 0x7E0000),
            "sram": (np.frombuffer(emu.sram, np.uint8)[:0x2000], np.ctypeslib.as_array(port.sram), 0x700000),
            "vram": (np.frombuffer(emu.vram, np.uint8)[:0x10000], np.frombuffer(port.vram, np.uint8), 0)}
        self.skip = np.zeros(0x20000, bool) if skip is None else skip
        self.frame, self.slips = -1, []
        self.apart = 0                              # frames in a row with different work RAM
        self.past = collections.deque(maxlen=4)     # (emulator WRAM, port WRAM) of the last frames

    def same(self, a, b):
        d = (a != b) & ~self.skip
        d[0x100:0x200] = False
        d[list(SOUND.get(int(b[0x1FF00]), ()))] = False
        return not d.any()

    def unplug_second(self):
        self.emu.unplug_second()
        C.c_int.in_dll(self.port.lib, "snes_one_pad").value = 1

    def step(self, names, second=""):
        """One frame on both, with the buttons of pad 1 and 2.  Returns an error text if the port stopped.

        Loading can end a frame earlier on one side.  If one side now is where
        the other was a frame ago, it gets another frame to catch up."""
        self.frame += 1
        pad = sum(PAD[b] for b in names.split("+") if b)
        pad2 = sum(PAD[b] for b in second.split("+") if b)
        self.emu.buttons2 = 0
        for b in second.split("+") if second else ():
            self.emu.buttons2 |= self.emu.mask(b)
        self.emu.step(names or 0)
        err = self.port.step(pad, pad2)
        a, b = self.view["wram"][:2]
        self.apart = 0 if self.same(a, b) else self.apart + 1
        if self.apart >= 3 and not err:
            port_late = self.same(self.past[-1][0], b)
            if port_late or self.same(self.past[-1][1], a):
                self.slips.append("%d%s" % (self.frame, "-" if port_late else "+"))
                if port_late:
                    err = self.port.step(pad, pad2)
                else:
                    self.emu.step(names or 0)
        self.past.append((a.copy(), b.copy()))
        return err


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
    ap.add_argument("--stop", type=int, default=0, help="stop after this many differing frames in a row (0: never)")
    ap.add_argument("--show", type=int, default=2, help="frames of each differing run to print")
    ap.add_argument("--ignore", default="", help="WRAM ranges to skip, e.g. 7E0100-7E01FF")
    args = ap.parse_args()

    import numpy as np

    skip = np.zeros(0x20000, bool)
    for r in args.ignore.split(","):
        if r:
            lo, _, hi = r.partition("-")
            skip[int(lo, 16) - 0x7E0000:int(hi or lo, 16) - 0x7E0000 + 1] = True

    pair = Pair(args.region, skip=skip)
    emu, port, view = pair.emu, pair.port, pair.view
    seq = parse(args.script)
    total = args.frames or len(seq)
    bad = run = sound = 0
    spans = []
    for f in range(total):
        names = seq[f] if f < len(seq) else ""
        err = pair.step(names)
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
        only_sound = list(diff) == ["wram"] and set(diff["wram"][0].tolist()) <= set(
            SOUND.get(port.wram[0x1FF00], ()))
        sound += only_sound
        if not diff or only_sound:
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
        if args.stop and run >= args.stop:
            print("stopped after %d differing frames in a row (original/port shown)" % run)
            return 1
    if run:
        spans.append((total - run, run))
    print("%d frames: %d identical, %d differ in sound-wait counters only, %d with other differences"
          % (total, total - bad - sound, sound, bad))
    print("differing runs (first frame+length): " + (" ".join("%d+%d" % s for s in spans) or "none"))
    print("one-frame slips while loading (- port late, + port early): " + (" ".join(pair.slips) or "none"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
