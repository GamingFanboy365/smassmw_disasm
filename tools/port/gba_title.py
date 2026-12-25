"""The titles and the game selection on the GBA, which are shown without some of their rows (port/gba/view.c, squeeze.c).

    python3 -m tools.port.gba_title usa [--only smb3] [--save FOLDER]

Plays each of them, with its demo, on the GBA build and on the desktop build, and compares every picture with the same rows of
the desktop's.  The main title of the GBA build leaves out "+ Super Mario World" and has "Advance"
instead: those pixels are not compared.  On World's title only BG3, with the logo, leaves out rows, and the demo behind it is shown as it is:
there each pixel is compared with the desktop's where that has the same layer."""

import argparse
import ctypes as C
import multiprocessing
import os

import numpy as np

from tools.port.compare import PAD, ROOT, Port
from tools.port.gba import FRAME, quiet_library
from tools.port.gba_levels import Gba, differences, save_picture

SCREENS = {"title": 0, "select": 0, "smb1": 2, "smbll": 4, "smb2": 6, "smb3": 8, "smw": 10}
LEFT_OUT = [0, *range(56, 83)]                  # sprites, see shorten_title() in controls.c
ADVANCE = np.s_[53:65, 76:163]                  # see add_advance() in squeeze.c
SIDES_AT, ROWS_AT, TEXT_ROWS_AT = 52, 56, 100   # View.sides, View.rows and View.text_rows in port/gba/video.h


class Both:
    def __init__(self, region):
        self.gba = Gba(region)
        os.environ["PORT_LIB"] = quiet_library(region, self.gba.out)
        self.port = Port(region, open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb").read())
        self.frame = np.ctypeslib.as_array((C.c_uint16 * (240 * 256)).in_dll(self.port.lib, "ppu_frame")).reshape(240, 256)
        base = C.addressof((C.c_uint8 * 1).in_dll(self.port.lib, "ppu"))
        self.vram, self.oam = (C.c_uint8 * 0x10000).from_address(base + 0x40), (C.c_uint8 * 0x220).from_address(base + 0x10240)
        self.draw = C.c_int.in_dll(self.port.lib, "ppu_draw")
        self.gba.view(None)
        self.look, self.k = False, 0
        self.count, self.bad, self.cost, self.worst, self.keep, self.known = 0, [], [], -1, None, []

    def text(self):
        """The pixels of the sprites that are left out."""
        out = np.zeros((224, 256), bool)
        for n in LEFT_OUT:
            x, y, t, a = self.oam[n * 4:n * 4 + 4]
            size = 16 if self.oam[0x200 + n // 4] >> (n & 3) * 2 & 2 else 8
            for py in range(size):
                for tx in range(size // 8):
                    at = 0xC000 + ((t | (a & 1) << 8) + tx + py // 8 * 16) * 32 + py % 8 * 2
                    v = self.vram[at] | self.vram[at + 1] | self.vram[at + 16] | self.vram[at + 17]
                    for px in range(8):
                        if v >> 7 - px & 1 and y + py < 224 and x + tx * 8 + px < 256:
                            out[y + py, x + tx * 8 + px] = True
        return out

    def front(self):
        """Where BG3 has something.  Its scroll position is 0 on World's title."""
        reg, v = self.port.regs, np.frombuffer(self.vram, np.uint8)
        maps, tiles = (reg[0x09] >> 2) << 11, (reg[0x0C] & 15) << 13
        cells = v[maps:maps + 0x800].reshape(32, 32, 2).astype(int)
        rows, columns = np.mgrid[1:225, 0:256]                      # the picture begins with line 1
        cell = cells[rows >> 3 & 31, columns >> 3]
        y, x = rows & 7, columns & 7
        y = np.where(cell[..., 1] & 0x80, 7 - y, y)
        x = np.where(cell[..., 1] & 0x40, 7 - x, x)
        at = tiles + ((cell[..., 0] | (cell[..., 1] & 3) << 8) << 4) + y * 2
        return ((v[at & 0xFFFF] | v[at + 1 & 0xFFFF]) >> 7 - x & 1).astype(bool)

    def hold(self, key, frames):
        for _ in range(frames):
            pad = PAD[key] if key else 0
            self.draw.value = self.look
            err = self.port.step(pad) or self.gba.step(pad)
            self.k += 1
            if err:
                raise SystemExit("stopped: %s" % err)
            if self.look and not self.port.regs[0] & 0x80:
                self.compare()

    def compare(self):
        lib, view = self.gba.lib, self.gba.sym["view"]
        rows, text = lib.gba_read(view + ROWS_AT), lib.gba_read(view + TEXT_ROWS_AT)
        if not rows and not text:
            return
        b = (C.c_uint8 * 160)()
        lib.gba_block(rows or text, 160, b)
        left = lib.gba_read(view + 4)                       # View.left
        want, got = self.frame[list(b)][:, left:left + 240].copy(), self.gba.px
        if text:
            top = lib.gba_read(view)
            front = self.front()[:, left:left + 240]
            here, behind = front[list(b)], slice(top, top + 160)
            want = np.where(here, want, self.frame[behind, left:left + 240])
            unknown = ~here & front[behind]                     # the desktop shows BG3 there
            want[unknown] = got[unknown]
            self.known.append(1 - unknown.mean())
        if not self.port.wram[0x1FF00] and not self.port.wram[0xE0]:
            hidden = self.text()[list(b)][:, left:left + 240]
            hidden[ADVANCE] = True
            want[hidden] = got[hidden]
        sides = lib.gba_read(view + SIDES_AT)               # these columns stay black
        if sides:
            want[:, :sides] = want[:, 240 - sides:] = 0
        wrong = differences(want, got)
        self.count += 1
        self.cost.append(self.gba.times())
        if wrong:
            self.bad.append((self.k, wrong))
        if wrong > self.worst:
            self.worst, self.keep = wrong, (got.copy(), want)


def work(region, name, save):
    b, ram = Both(region), None
    ram = b.port.wram
    b.look = name == "title"
    b.hold(None, 1000)
    while ram[0xE0] != 2:
        b.hold("start", 6)
        b.hold(None, 150)
    b.look = name == "select"
    b.hold(None, 500)
    game = SCREENS[name]
    if name == "select":
        for key in ("right", "right", "start", "down", "b", "left", "start"):   # moves, opens and closes the window
            b.hold(key, 6)
            b.hold(None, 100)
    if game:
        while ram[0x218] != game // 2 - 1:
            b.hold("right", 6)
            b.hold(None, 90)
        b.look = True
        while not ram[0x1FF00]:
            b.hold("start", 6)
            b.hold(None, 60)
        b.hold(None, 1200)
        b.hold("start", 6)
        b.hold(None, 100)
        if name == "smb2":                                  # who shall play
            b.hold(None, 200)
            b.hold("right", 6)
            b.hold(None, 60)
    if save and b.keep:
        save_picture(b.keep[0], os.path.join(save, "%s_%s.png" % (name, region)), b.keep[1])
    if not b.count:
        return "%-7s NOTHING was compared: is ROWS_AT right?" % name
    if b.known:
        name += " (%.0f%% of the pixels compared)" % (100 * np.mean(b.known))
    cost = np.array(b.cost) / FRAME * 100
    return "%-7s %5d pictures, %d not the same %s; game %.0f%%, picture %.0f%% of a GBA frame, usually" % (
        name, b.count, len(b.bad), sorted(b.bad, key=lambda x: -x[1])[:5] or "", *np.median(cost, 0))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--only", choices=SCREENS)
    ap.add_argument("--save", help="folder: the picture with the most differences of each, or any if there are none")
    args = ap.parse_args()
    if args.save:
        os.makedirs(args.save, exist_ok=True)
    Gba(args.region)                                        # builds it once
    todo = [(args.region, n, args.save) for n in SCREENS if args.only in (None, n)]
    with multiprocessing.get_context("spawn").Pool(3, maxtasksperchild=1) as pool:
        for one in [pool.apply_async(work, t) for t in todo]:
            print(one.get(), flush=True)


if __name__ == "__main__":
    main()
