"""Plays the GBA image as a person would: real buttons, in real time, at the speed it has.

    python3 -m tools.port.gba_play usa
    python3 -m tools.port.gba_play usa --game smw
    python3 -m tools.port.gba_play usa --game smw --two      two players, who pass the GBA back and forth
    python3 -m tools.port.gba_play usa --game smb1 --menus   the file and pause menus with the D-pad, Select, A and Start

The other tests wait for each picture of the game.  This one looks at every picture that the GBA shows, and
reports flicker (one that differs from both the one before and the one after, which are the same), the speed
while playing, whether the game hangs, and whether a save survives switching off.
"""

import argparse
import ctypes as C
import os
import random

import numpy as np

from tools.port.gba_levels import Gba, save_picture

A, B, SELECT, START, RIGHT, LEFT, UP, DOWN = 1, 2, 4, 8, 16, 32, 64, 128
# The number of the game, and the buttons from its title to a level: (button, how long to wait after it).
GAMES = {
    "smb1": (2, [(START, 500)]),
    "smbll": (4, [(START, 500)]),
    "smb2": (6, [(START, 200), (START, 1200)]),
    "smb3": (8, [(START, 400), (START, 900), (RIGHT, 100), (UP, 100), (A, 600)]),
    "smw": (10, [(START, 300), (A, 900), (A, 500), (A, 500), (A, 1500), (RIGHT, 200), (A, 900), (RIGHT, 500),
                 (A, 1500)]),
}
SAVE_CHIP = 0x0E000000
LEFT_OUT = 4 * 3 + 64 * 8 + 256             # in the mailbox, see port/gba/main.c
# Two players: whose turn it is, and bytes of the place of each, in the level or on the map.
TWO = {"smb1": (0x753, (0x219,), (0x219,)), "smb3": (0x726, (0x45, 0x47, 0x90), (0x46, 0x48, 0x90)),
       "smw": (0xDB3, (0x1F17, 0x1F19, 0x94), (0x1F1B, 0x1F1D, 0x94))}


# The pause menu: its cursor, and bytes with the values they have while it waits for a choice.
PAUSE = {"smb1": (0xB77, {0xB75: 1}), "smbll": (0xB77, {0xB75: 1}), "smb2": (0x78E, {0x232: 1, 0x231: 0}), "smb3": (0x28E, {0x28C: 2})}


class Player(Gba):
    def __init__(self, region, save=None):
        super().__init__(region)
        self.lib.gba_write(self.sym["control"], 0)          # no remote control
        for n, v in enumerate(save or b""):
            self.lib.gba_write8(SAVE_CHIP + n, v)
        self.f, self.last, self.flicker, self.folder, self.new = 0, [], [], None, 0
        self.told = ""

    def hold(self, keys, frames):
        self.lib.gba_keys(keys)
        for _ in range(frames):
            self.lib.gba_frame()
            self.lib.gba_picture(self.px.ctypes.data_as(C.c_void_p))
            self.last = self.last[-2:] + [self.px.copy()]
            self.new += len(self.last) > 1 and not np.array_equal(self.last[-1], self.last[-2])
            if len(self.last) == 3 and np.array_equal(self.last[0], self.last[2]) \
                    and not np.array_equal(self.last[0], self.last[1]):
                self.flicker.append(self.f - 1)
            if self.folder and self.f % 60 == 0:
                save_picture(self.px, os.path.join(self.folder, "%05d.png" % self.f))
            self.f += 1
        stopped = self.lib.gba_read(self.sym["mailbox"] + 8)
        trouble = "THE GAME STOPPED: " + self.message() if stopped else self.trouble()
        if trouble != self.told:
            print("  picture %d: %s" % (self.f, trouble))
        self.told = trouble

    def frames(self):
        return self.lib.gba_read(self.sym["mailbox"] + 4)

    def left_out(self):
        """Pictures there was no time for."""
        return self.lib.gba_read(self.sym["mailbox"] + LEFT_OUT)

    def ram(self, a):
        return self.lib.gba_read(self.sym["wram"] + (a & ~3)) >> 8 * (a & 3) & 255

    def save(self):
        b = (C.c_uint8 * 0x2000)()
        self.lib.gba_block(SAVE_CHIP, 0x2000, b)
        return bytes(b)


def take_turns(p, name, frames=9000):
    """Walks to the right and jumps at random with the only set of buttons.  Reports each turn and how often its player moved."""
    turn, *place = TWO[name]
    rnd, turns = random.Random(name), []
    end = p.f + frames
    while p.f < end:
        t = p.ram(turn) & 1
        at = [p.ram(a) for a in place[t]]
        p.hold(rnd.choice((RIGHT, RIGHT, RIGHT | A, RIGHT | B, UP, LEFT, DOWN)), rnd.choice((8, 20, 40)))
        p.hold(0, 4)
        if rnd.random() < .2:
            p.hold(A, 6)
            p.hold(0, 10)
        if not turns or turns[-1][0] != t:
            turns.append([t, 0])
        turns[-1][1] += t == p.ram(turn) & 1 and at != [p.ram(a) for a in place[t]]
    print("  turns: " + ", ".join("%s moved %d times" % (("Mario", "Luigi")[t], n) for t, n in turns))


def pause_menu(p, name):
    """Moves through the pause menu and chooses with A and with Start.  A that opened nothing must choose nothing."""
    cursor, waits = PAUSE[name]
    bad = []

    def press(key, wait=12):
        p.hold(key, 6)
        p.hold(0, wait)

    def check(what, ok):
        if not ok:
            bad.append(what)

    def is_open():
        return all(p.ram(a) == v for a, v in waits.items())

    for chooses in (START, A):
        press(START, 90)
        check("opens", is_open())
        for key, at in ((DOWN, 1), (UP, 0), (SELECT, 1), (SELECT, 2), (SELECT, 0), (DOWN, 1)):
            press(key)
            check("key %d moves the cursor to %d, not %d" % (key, at, p.ram(cursor)), p.ram(cursor) == at)
        press(UP)
        press(chooses, 90)
        check("closes with key %d" % chooses, not is_open())
    p.hold(A, 4)                                            # held from before: it has to be pressed again
    p.hold(A | START, 6)
    p.hold(A, 90)
    check("stays open while A is still held", is_open())
    p.hold(0, 10)
    check("stays open when A is let go", is_open())
    n = p.frames()
    p.hold(A, 90)
    check("closes with A", not is_open() and p.frames() > n)
    p.hold(0, 10)
    print("  pause menu: %s" % ("; ".join("NOT " + b for b in bad) or "all keys right"))


def play(region, name, save=None, folder=None, two=False, menus=False):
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
    for n in range(9):                                      # the file, and on to the title
        p.hold(A if menus else START, 6)
        p.hold(0, 60)
        if menus and not n:
            for key, at in ((DOWN, 1), (SELECT, 2), (DOWN, 3), (UP, 2)):
                p.hold(key, 6)
                p.hold(0, 30)
                if p.ram(0xD1) != at:
                    print("  FILE MENU: key %d goes to file %d, not %d" % (key, p.ram(0xD1), at))
        if p.ram(0x1FF00):
            break
    p.hold(0, 300)                                          # not longer: Start in the demo only ends that
    for n, (key, wait) in enumerate(way):
        if menus and name == "smb3" and n == 2:                # on the map
            pause_menu(p, name)
        if wait == 600:
            wait = 340                                      # before a Goomba comes
        if two and n == {"smb1": 0, "smb3": 1, "smw": 2}[name]:
            p.hold(DOWN, 6)
            p.hold(0, 30)
        p.hold(key, 6)
        p.hold(0, wait)
    if two:
        take_turns(p, name)
        return None
    if menus and name in PAUSE:
        pause_menu(p, name)
        return None
    game, n, f = p.ram(0x1FF00), p.frames(), p.f
    new, out = p.new, p.left_out()
    for _ in range(3 if name == "smb3" else 12):              # there, the Goomba wins after that
        p.hold(RIGHT | B, 40)
        p.hold(RIGHT | B | A, 22)
    speed = p.frames() - n, p.f - f, p.left_out() - out, p.new - new
    n = p.frames()
    p.hold(0, 300)
    if p.frames() == n:
        print("  THE GAME HANGS")
    if game != wanted:
        print("  NOT %s but game %d" % (name, game))
    print("%s: %d pictures, %d flicker%s" % (region, p.f, len(p.flicker), "  " + str(p.flicker[:8]) if p.flicker else ""))
    print("  game %d: %d frames of the game in %d of the GBA, %d pictures left out, %d different ones" % (game, *speed))
    return p.save()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--game", choices=GAMES, default="smb1")
    ap.add_argument("--two", action="store_true", help="two players (smb1, smb3, smw)")
    ap.add_argument("--menus", action="store_true", help="the file and pause menus")
    ap.add_argument("--save", help="folder: a picture every 60 frames")
    args = ap.parse_args()
    save = play(args.region, args.game, folder=args.save, two=args.two, menus=args.menus)
    if args.two or args.menus and args.game in PAUSE:
        return
    p = Player(args.region, save)
    p.hold(0, 600)                      # the first bytes hold the last choice in the menus
    print("  save after switching off and on: %s" % ("the same" if p.save()[16:] == save[16:] else "DIFFERENT"))


if __name__ == "__main__":
    main()
