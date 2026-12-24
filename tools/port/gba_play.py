"""Plays the GBA image as a person would: real buttons, in real time, at the speed it has.

    python3 -m tools.port.gba_play usa
    python3 -m tools.port.gba_play usa --game smw

The other tests wait for each picture of the game.  This one looks at every picture that the GBA shows, and
reports flicker (one that differs from both the one before and the one after, which are the same), the speed
while playing, whether the game hangs, and whether a save survives switching off.
"""

import argparse
import ctypes as C
import os

import numpy as np

from tools.port.gba_levels import Gba, save_picture

A, B, START, RIGHT, LEFT, UP = 1, 2, 8, 16, 32, 64
# The number of the game, and the buttons from its title to a level: (button, how long to wait after it).
GAMES = {
    "smb1": (2, [(START, 500)]),
    "smbll": (4, [(START, 500)]),
    "smb2": (6, [(START, 200), (START, 1200)]),
    "smb3": (8, [(START, 400), (START, 900), (RIGHT, 100), (UP, 100), (A, 700)]),
    "smw": (10, [(START, 300), (A, 900), (A, 500), (A, 500), (A, 1500), (RIGHT, 200), (A, 900), (RIGHT, 500),
                 (A, 1500)]),
}
SAVE_CHIP = 0x0E000000


class Player(Gba):
    def __init__(self, region, save=None):
        super().__init__(region)
        self.lib.gba_write(self.sym["control"], 0)          # no remote control
        for n, v in enumerate(save or b""):
            self.lib.gba_write8(SAVE_CHIP + n, v)
        self.f, self.last, self.flicker, self.folder = 0, [], [], None

    def hold(self, keys, frames):
        self.lib.gba_keys(keys)
        for _ in range(frames):
            self.lib.gba_frame()
            self.lib.gba_picture(self.px.ctypes.data_as(C.c_void_p))
            self.last = self.last[-2:] + [self.px.copy()]
            if len(self.last) == 3 and np.array_equal(self.last[0], self.last[2]) \
                    and not np.array_equal(self.last[0], self.last[1]):
                self.flicker.append(self.f - 1)
            if self.folder and self.f % 60 == 0:
                save_picture(self.px, os.path.join(self.folder, "%05d.png" % self.f))
            self.f += 1

    def frames(self):
        return self.lib.gba_read(self.sym["mailbox"] + 4)

    def ram(self, a):
        return self.lib.gba_read(self.sym["wram"] + (a & ~3)) >> 8 * (a & 3) & 255

    def save(self):
        b = (C.c_uint8 * 0x2000)()
        self.lib.gba_block(SAVE_CHIP, 0x2000, b)
        return bytes(b)


def play(region, name, save=None, folder=None):
    p = Player(region, save)
    p.folder = folder
    p.hold(0, 1700)                                         # logo and title
    p.hold(START, 6)
    p.hold(0, 700)
    for key in (RIGHT, RIGHT, LEFT, LEFT):                  # to other games and back
        p.hold(key, 6)
        p.hold(0, 90)
    wanted, way = GAMES[name]
    for _ in range(wanted // 2 - 1):
        p.hold(RIGHT, 6)
        p.hold(0, 90)
    for _ in range(9):                                      # the file, and on to the title
        p.hold(START, 6)
        p.hold(0, 60)
        if p.ram(0x1FF00):
            break
    p.hold(0, 300)                                          # not longer: Start in the demo only ends that
    for key, wait in way:
        p.hold(key, 6)
        p.hold(0, wait)
    game, n, f = p.ram(0x1FF00), p.frames(), p.f
    for _ in range(12):
        p.hold(RIGHT | B, 40)
        p.hold(RIGHT | B | A, 22)
    speed = p.frames() - n, p.f - f
    n = p.frames()
    p.hold(0, 300)
    if p.frames() == n:
        print("  THE GAME HANGS")
    if game != wanted:
        print("  NOT %s but game %d" % (name, game))
    print("%s: %d pictures, %d flicker%s" % (region, p.f, len(p.flicker), "  " + str(p.flicker[:8]) if p.flicker else ""))
    print("  game %d: %d frames of the game in %d of the GBA" % (game, *speed))
    return p.save()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--game", choices=GAMES, default="smb1")
    ap.add_argument("--save", help="folder: a picture every 60 frames")
    args = ap.parse_args()
    save = play(args.region, args.game, folder=args.save)
    p = Player(args.region, save)
    p.hold(0, 600)                      # the first bytes hold the last choice in the menus
    print("  save after switching off and on: %s" % ("the same" if p.save()[16:] == save[16:] else "DIFFERENT"))


if __name__ == "__main__":
    main()
