"""The title screen on the GBA, which shows the whole picture without some of its rows (port/gba/view.c, title_rows).

    python3 -m tools.port.gba_title usa [--save FILE.png]

Compares every picture from the first light to the game selection with the same rows of the desktop build's."""

import argparse
import ctypes as C
import os
import re

import numpy as np

from tools.port.compare import PAD, ROOT, Port
from tools.port.gba import FRAME, quiet_library
from tools.port.gba_levels import Gba, differences, save_picture

START, END = 1750, 1900


def rows():
    text = open(os.path.join(ROOT, "port/gba/view.c")).read()
    out = [int(x) for x in re.search(r"left_out\[\] = \{(.*?)\}", text, re.S)[1].split(",")]
    first = int(re.search(r"row = (\d+), k = 0", text)[1])
    return [y for y in range(first, 224) if y not in out][:160]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--save", help="the title, or if there is one the worst difference")
    args = ap.parse_args()
    gba = Gba(args.region)
    os.environ["PORT_LIB"] = quiet_library(args.region, gba.out)
    port = Port(args.region, open(os.path.join(ROOT, "baserom_%s.sfc" % args.region), "rb").read())
    frame = np.ctypeslib.as_array((C.c_uint16 * (240 * 256)).in_dll(port.lib, "ppu_frame")).reshape(240, 256)
    gba.view(None)
    shown, bad, worst, cost, keep = rows(), [], 0, [], None
    for k in range(END):
        pad = PAD["start"] if START <= k < START + 6 else 0
        err = port.step(pad) or gba.step(pad)
        if err:
            raise SystemExit("stopped: %s" % err)
        if port.wram[0xE0] or port.wram[0xE1] < 5 or port.regs[0] & 0x80:
            continue
        want = frame[shown][:, 8:248]
        wrong = differences(want, gba.px)
        cost.append(gba.times())
        if wrong:
            bad.append((k, wrong))
        if wrong > worst or not worst and k == 1300:
            worst, keep = wrong, (gba.px.copy(), want.copy())
    print("%d pictures of the title, %d not the same %s; game %.0f%%, picture %.0f%% of a GBA frame, "
          "slowest together %.0f%%" % (len(cost), len(bad), bad[:8], *(np.mean(cost, 0) / FRAME * 100), max(map(sum, cost)) / FRAME * 100))
    if args.save and keep:
        save_picture(keep[0], args.save, keep[1])


if __name__ == "__main__":
    main()
