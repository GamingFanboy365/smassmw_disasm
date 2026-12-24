"""Which rows of a full screen of the console the GBA can do without (port/gba/view.c).

    python3 -m tools.port.pick_rows usa [--only smb3] [--save FOLDER]

The console has 224 rows, the GBA 160.  Every title keeps the rows that matter most: first the empty ones go, but for a few in
each gap, and then those that are most like the row above, spread evenly.  A row counts as empty or alike only if it is in
all of the pictures taken of that screen.  Prints the lists for view.c."""

import argparse
import ctypes as C
import multiprocessing
import os

import numpy as np

from tools.port.compare import PAD, ROOT, Port

SMALL_TEXT = (*range(127, 135), *range(143, 151), *range(159, 167), *range(183, 191))      # of SMB1 and The Lost Levels
# Name: number of the game (0: the menu), first row, the one after the last, rows that all stay, how many empty rows stay in a gap.
SCREENS = {
    "select": (0, 14, 220, tuple(range(187, 220)), 3),
    "smb1": (2, 36, 217, SMALL_TEXT, 3),
    "smbll": (4, 36, 217, SMALL_TEXT, 3),
    "smb2": (6, 10, 218, tuple(range(174, 184)), 4),
    "players": (6, 15, 207, (*range(78, 88), *range(94, 104), *range(112, 126), *range(143, 176), *range(190, 199)), 5),     # who plays in SMB2
    "smb3": (8, 20, 200, (), 3),
    "smw": (10, 6, 217, tuple(range(191, 200)), 3),
}


class Desktop:
    def __init__(self, region):
        self.port = Port(region, open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb").read())
        self.frame = np.ctypeslib.as_array((C.c_uint16 * (240 * 256)).in_dll(self.port.lib, "ppu_frame")).reshape(240, 256)
        self.draw = C.c_int.in_dll(self.port.lib, "ppu_draw")
        self.draw.value = 0

    def hold(self, key, frames):
        for _ in range(frames):
            err = self.port.step(PAD[key] if key else 0)
            if err:
                raise SystemExit("stopped: %s" % err)

    def picture(self):
        self.draw.value = 1
        self.hold(None, 1)
        self.draw.value = 0
        return self.frame[:224].copy()

    def select(self):
        """From switching on to the game selection."""
        self.hold(None, 1000)
        while self.port.wram[0xE0] != 2:
            self.hold("start", 6)
            self.hold(None, 150)
        self.hold(None, 500)

    def start(self, game):
        while self.port.wram[0x218] != game // 2 - 1:       # the box in the middle
            self.hold("right", 6)
            self.hold(None, 90)
        while not self.port.wram[0x1FF00]:
            self.hold("start", 6)
            self.hold(None, 60)
        if self.port.wram[0x1FF00] != game:
            raise SystemExit("this is game %d, not %d" % (self.port.wram[0x1FF00], game))


def pictures(region, name):
    d, game = Desktop(region), SCREENS[name][0]
    d.select()
    out = []
    if not game:
        for _ in range(5):
            out.append(d.picture())
            d.hold("right", 6)
            d.hold(None, 90)
        return out
    d.start(game)
    d.hold(None, 400)
    if name == "players":
        d.hold("start", 6)
        d.hold(None, 200)
    for _ in range(12):
        out.append(d.picture())
        if name == "players":
            d.hold("right", 6)
        d.hold(None, 60)
    return out


def rgb(a):
    return np.stack([a >> 10 & 31, a >> 5 & 31, a & 31], -1).astype(int)


def pick(shots, first, end, solid, gap):
    a = np.stack([rgb(s) for s in shots])[:, :, 8:248]
    empty = (a == a[:, :, :1]).all((0, 2, 3))
    differ = np.abs(a[:, 1:] - a[:, :-1]).sum((2, 3)).max(0)
    cost = [1e9] + [float(x) for x in differ]
    gone, too_many = [], end - first - 160
    y = first
    while y < end:                                          # the gaps
        z = y
        while z < end and empty[z]:
            z += 1
        gone += list(range(y + gap - gap // 2, z - gap // 2))
        y = z + 1
    while len(gone) > too_many:
        gone.pop(len(gone) // 2)
    rest = [y for y in range(first + 1, end) if y not in gone and y not in solid]
    left = too_many - len(gone)
    if left:                                                # best[n][k]: n rows are left out, the last one is rest[k]
        step = len(rest) / (left + 0.5)
        near, far = max(2, int(step * 0.5)), int(step * 1.7) + 1
        best = [{-1: (0, None)}]
        for n in range(1, left + 1):
            now = {}
            for k, y in enumerate(rest):
                before = [(best[-1][q][0], q) for q in range(k - far, k - near + 1) if q in best[-1]]
                if before:
                    c, q = min(before)
                    now[k] = c + cost[y] + 30 * (k - n * step + step / 2) ** 2, q
            best.append(now)
        k = min((c, k) for k, (c, _) in best[-1].items())[1]
        for n in range(left, 0, -1):
            gone.append(rest[k])
            k = best[n][k][1]
    return sorted(gone)


def work(region, name, save):
    _, first, end, solid, gap = SCREENS[name]
    shots = pictures(region, name)
    out = pick(shots, first, end, solid, gap)
    keep = [y for y in range(first, end) if y not in out]
    if save:
        from PIL import Image
        all_ = np.concatenate([(rgb(s[keep][:, 8:248]) * 8).astype("uint8") for s in (shots[0], shots[len(shots) // 2], shots[-1])], 1)
        Image.fromarray(all_).save(os.path.join(save, "%s_%s.png" % (name, region)))
    return name, first, out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--only", choices=SCREENS)
    ap.add_argument("--save", help="folder for pictures of the result")
    args = ap.parse_args()
    with multiprocessing.Pool(3) as pool:
        todo = [(args.region, n, args.save) for n in SCREENS if args.only in (None, n)]
        for name, first, out in pool.starmap(work, todo, chunksize=1):
            print("%s: from row %d without %d: %s" % (name, first, len(out), ", ".join(map(str, out))))


if __name__ == "__main__":
    main()
