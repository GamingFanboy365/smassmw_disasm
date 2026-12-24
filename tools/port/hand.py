"""Check the routines rewritten by hand in port/game against the generated code.

    python3 -m tools.port.hand usa                      both games, scripts and random play
    python3 -m tools.port.hand usa smb1 --seconds 20
    python3 -m tools.port.hand usa smbll --levels       random play in every level
    python3 -m tools.port.hand usa smb1 --enemies       with random enemies in random states
    python3 -m tools.port.hand usa smb1 --objects       every level, but made of random objects
    python3 -m tools.port.hand usa smb1 --items         and with random platforms, blocks, Bowsers ...
    python3 -m tools.port.hand usa smb1 --player        with the player in random situations
    python3 -m tools.port.hand usa smb1 --modes         menus, castle scenes, endings

At every call the port runs the routine twice from the same state, by hand and with
the code generated from the ROM.  All of work RAM and save RAM must come out the same, apart
from the free part of the stack, and so must the registers and flags that some caller looks
at afterwards (tools/port/live.py works out which).  The game goes on with the generated
result, so one mistake does not cause others.

"time" is what the original takes on average, in master cycles: the number that belongs into
the routine's ROUTINE(...) line.
"""

import argparse
import concurrent.futures
import ctypes as C
import multiprocessing
import os
import random
import sys
import time
import types

from tools.port import hand_modes, levels
from tools.port.compare import PAD, ROOT, SCRIPTS, Port, parse
from tools.port.fuzz import KEYS, WORLD
from tools.port.live import names

GAMES = ("smb1", "smbll")


class Report(C.Structure):
    _fields_ = [(n, C.c_uint32) for n in ("calls", "wrong", "where", "frame", "regs", "wants", "gives")] \
        + [("cycles", C.c_uint64)]


class Routine(C.Structure):
    _fields_ = [("fn", C.c_void_p), ("name", C.c_char_p), ("generated", C.c_void_p)]


def needs(region):
    with open(os.path.join(ROOT, "build", "port", region, "hand.txt")) as fh:
        return dict(x.split() for x in fh)


class Checked:
    """The port with the check turned on."""

    def __init__(self, region):
        with open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb") as fh:
            self.port = Port(region, fh.read())
        lib = self.port.lib
        C.c_int.in_dll(lib, "ppu_draw").value = 0
        C.c_int.in_dll(lib, "hand_check").value = 1
        self.frame = C.c_uint32.in_dll(lib, "hand_frame")
        self.n = 0

    def step(self, *pads):
        self.frame.value = self.n
        self.n += 1
        return self.port.step(*(sum(PAD[b] for b in buttons.split("+") if b) for buttons in pads))

    def reports(self, where):
        lib = self.port.lib
        count = C.c_uint.in_dll(lib, "num_routines").value
        reports, table = (Report * count).in_dll(lib, "hand_report"), (Routine * count).in_dll(lib, "routines")
        return {table[k].name.decode().split()[0]: (r.calls, r.wrong, r.where, r.frame, r.regs, r.wants, r.gives,
                                                    r.cycles, where) for k, r in enumerate(reports) if r.calls}


# Enemy numbers and states that the game itself uses, for --enemies.
KINDS = [*range(9), *range(10, 19), 20, 27, 28, 29, 30, 31, 0x2E, 0x32, 0x33, 0x33]
STATES = [0, 0, 0, 0, 1, 2, 3, 4, 5, 0x20, 0x22, 0x24, 0x40, 0x80, 0x84, 0xC4]


def surprise(ram, rnd):
    """Puts a random enemy in a random state near the player, and changes a few other things."""
    page, x = ram[0x78], ram[0x219]
    if ram[0x770] != 1 or ram[0x0F] != 8:               # not in a level, or no control
        return
    n, how = rnd.randrange(6), rnd.choice(("near", "near", "foot", "pair", "block"))
    kind, state = rnd.choice(KINDS + [5, 5, 6] * 5 * (how == "block")), rnd.choice(STATES)
    if n == 5 and how != "pair":                        # power-ups have their own slot
        n, kind = 9, 0x2E
    where = page * 256 + x + (rnd.randrange(-90, 130) if how != "foot" else rnd.randrange(-6, 7))
    if where < 0:
        return
    y = rnd.randrange(0x30, 0xD0) if rnd.random() < .5 else ram[0x237] + rnd.randrange(-24, 9) & 255
    if how == "foot":                                   # stomped on, right now
        y, ram[0xA0], ram[0x79D] = min(ram[0x237] + rnd.randrange(8, 24), 255), rnd.choice((2, 4)), 0
    for k in (n, (n + 1) % 5) if how == "pair" else (n,):
        ram[0x10 + k], ram[0x1C + k] = 1, kind
        firebar = 27 <= kind <= 31
        ram[0x29 + k] = 0 if firebar or how == "foot" or kind == 0x33 else state
        ram[0x79 + k], ram[0x21A + k], ram[0xBC + k] = where >> 8, where & 255, rnd.choice((1,) * 15 + (2,))
        ram[0x238 + k], ram[0x481 + k] = y, 0
        ram[0x47 + k], ram[0x490 + k] = rnd.choice((1, 2)), rnd.choice((3, 9))
        ram[0x5E + k] = rnd.randrange(256) if firebar else rnd.choice((0, 8, 0xF8, 0x10, 0x30, 1, 0xFF))
        ram[0xA1 + k] = rnd.randrange(32) if firebar else rnd.choice((0, 0, 1, 2, 3, 0xFD))
        ram[0x43D + k], ram[0x41D + k] = rnd.choice((0, 1, rnd.randrange(0x40, 0xC0))), rnd.randrange(0x40, 0xC0)
        if kind in (4, 13):                             # a plant close to the end of its way
            ram[0x43D + k], ram[0x41D + k] = y + rnd.randrange(-3, 4) & 255, y + rnd.randrange(-3, 4) & 255
        ram[0x402 + k] = rnd.randrange(0x40, 0xC0)
        ram[0x792 + k], ram[0x7A2 + k] = rnd.choice((0, 0, 1, 9)), rnd.choice((0, 1, 2, 10, 11, 14, 15))
        ram[0x388 + k], ram[0x203 + k], ram[0x6CF] = 0x28, rnd.randrange(2), 5
        ram[0x20F + k] = rnd.choice((0, 1, 40))
        kind, state = rnd.choice(((kind, state), (rnd.choice(KINDS), rnd.choice(STATES))))
    if how == "block":                                  # that something has just hit from below
        under = where + 8
        ram[0x500 + (under >> 8 & 1) * 0xD0 + (under >> 4 & 15) + max(0, (y + 24 & 0xF0) - 0x20)] = \
            rnd.choice((0x27, 0x2C))
    ram[0x754], ram[0x756] = rnd.choice(((1, 0), (0, 1), (0, 2)))
    if rnd.random() < .3:
        ram[0x7AF] = rnd.choice((0, 0, 5))              # a star
    if rnd.random() < .2:
        ram[0x6CC], ram[0x76A] = rnd.randrange(2), rnd.randrange(2)
    ram[0x75A] = 99


def random_objects(run, game, rnd):
    """Makes the rest of the level from random objects, in the port's copy of the cartridge.  The game
    goes on reading there.  Also puts random blocks around the player and keeps the level growing."""
    ram, rom, ll = run.port.wram, memoryview(run.port.rom).cast("B"), game == "smbll"
    if ram[0x770] != 1 or ram[0xFC] not in (4, 0x0E):
        return
    data = levels.at(ram[0xFC] << 16 | ram[0xFB] << 8 | ram[0xFA])
    if rom[data + (ram[0x72C] | ram[0x72D] << 8)] == 0xFD or not hasattr(run, "made") or run.made != data:
        run.made, out, col = data, [], ram[0x726]
        dense = rnd.choice((1, 1, 3, 9))
        long_kinds = [0, 8, 9, 0x10, 0x10, 0x14, *range(0x18, 0x21), 0x28] \
            + ll * [0x0B, 0x0C, 0x11, 0x12, 0x13, 0x30, 0x30, 0x38, 0x38]
        while len(out) < 200:
            if not rnd.randrange(dense):
                col += rnd.choice((1, 1, 2, 3))
            page, col = (0x80, col - 16) if col > 15 else (0, col)
            row = rnd.choice((*range(16), 12, 15, 15, 15, 15))
            if row == 15:
                kind = rnd.choice(long_kinds)
                rows = rnd.randrange(8 if kind == 0x10 else 11)
                out += [col << 4 | 15, rows << 4 | rnd.randrange(16), page | kind << 1]
            elif row == 13:                     # numbers above these do not exist
                out += [col << 4 | 13, page | 0x40 | rnd.randrange(14 if ll else 12)]
            else:
                out += [col << 4 | row, page | rnd.randrange(128)]
        rom[data:data + len(out) + 1] = bytes([b if b != 0xFD else 0xFC for b in out] + [0xFD])
        ram[0x72A], ram[0x72B], ram[0x72C], ram[0x72D] = ram[0x725], 0, 0, 0
        ram[0x1300:0x1305] = [255] * 5             # nothing under way
        ram[0x727], ram[0x741], ram[0x742] = rnd.randrange(16), rnd.randrange(4), rnd.randrange(4)
        ram[0x733], ram[0x743] = rnd.randrange(3), rnd.choice((0, 0, 3))
        ram[0x75D], ram[0x5C], ram[0xBA] = rnd.randrange(2), rnd.randrange(4), rnd.randrange(4)
        ram[0x75F], ram[0x760] = rnd.randrange(8), rnd.randrange(4)
        ram[0x7FB], ram[0x74F] = ll * rnd.choice((0, 0, 1)), rnd.choice((0, 5, 11))
        if not rnd.randrange(8):
            ram[0xDB] = rnd.choice((9, 0x41, 0x45))
    ram[0x73D], ram[0x75A] = 0x20, 99
    if not rnd.randrange(300):
        ram[0xF82] = 1
    if not rnd.randrange(200):
        ram[0x3EE], ram[0x0EE6], ram[0x0EF6] = 0, rnd.randrange(2), rnd.randrange(2) * 16
    if ram[0xEC9] and not rnd.randrange(8):
        ram[0xEC9] = 0
    x, y = (ram[0x78] * 256 + ram[0x219] >> 4) & 31, ram[0x237] + 8 & 0xF0
    for _ in range(3):                          # to touch, to hit, to break
        at = 0x500 + (x >> 4) * 0xD0 + (x + rnd.randrange(-1, 3) & 15) + max(0, y - 0x20 + rnd.choice((0, 0, 32, -32)))
        if at < 0x69F:
            ram[at] = rnd.choice((0xE9, 0xEA, 0xEB, 0xE7, 0x51, 0x52, 0x5B, 0x60, 0x49, 0x4A, 0x54, 0x5A, 0xFC, 0xFD, 0))
    if ram[0xF] == 8 and not rnd.randrange(80):  # the flagpole
        for row in range(2, 10):
            ram[0x500 + (x >> 4) * 0xD0 + (x + 1 & 15) + 16 * row] = 0x2E if ll else 0x29
    ram[0x754] = rnd.randrange(2)
    ram[0x7AF] = 5                              # a star


# --items: platforms, Bowser, blocks, power-ups, hammers, everything else that shares the enemies' slots.
def tables(region, game, rom):
    """Blocks that can be hit, and the places where castles send the player back: world, page, height."""
    with open(os.path.join(ROOT, "build", "port", region, "labels.h")) as fh:
        labels = dict(x.split()[1:3] for x in fh if x.startswith("#define"))

    def read(name, n):
        a = int(labels["AT_%s_%s" % (game.upper(), name)], 16)
        a = a >> 1 & 0x3F8000 | a & 0x7FFF
        return rom[a:a + n]
    ll = game == "smbll"
    return (read("BrickQBlockMetatiles", 21) if ll else read("BlockBumpedChk_Limit", 14),
            [read("LoopCmd" + x, 12 if ll else 11) for x in ("World", "Page", "YPos")])


def new_item(ram, rnd, region, game, hit_blocks, mazes, only):
    """Makes one of these things happen near the player."""
    if ram[0x770] != 1 or ram[0x0F] not in (4, 5, 8):
        return
    if ram[0x0F] != 8:                                  # from a pole back into the level
        ram[0x0F], ram[0x28] = 8, 0
    px, py = ram[0x78] * 256 + ram[0x219], ram[0x237]
    n = rnd.randrange(5)

    def put(k, kind, x, y, state=0, high=1):
        ram[0x10 + k], ram[0x1C + k], ram[0x29 + k] = 1, kind, state
        ram[0x79 + k], ram[0x21A + k] = (x >> 8) & 255, x & 255
        ram[0x238 + k], ram[0xBC + k], ram[0x481 + k] = y & 255, high, 0
        ram[0x5E + k] = ram[0xA1 + k] = ram[0x43D + k] = ram[0x41D + k] = ram[0x402 + k] = 0

    def platform():
        kind = rnd.choice((36, 36, 36, 37, 38, 39, 40, 41, 42, 43, 44))
        if rnd.random() < .5:                           # below the feet, beside or above the player
            x, y = px + rnd.randrange(-40, 14), py + rnd.randrange(0x18, 0x24)
        else:
            x, y = px + rnd.randrange(-70, 40), py + rnd.randrange(-12, 32)
        put(n, kind, x, y, high=rnd.choice((1,) * 9 + (0, 2, 3)))
        ram[0x47 + n], ram[0x490 + n], ram[0x3A2 + n] = 0, rnd.choice((4, 5, 6)), rnd.choice((0xFF, 0, 1, n))
        if kind == 36:
            k = (n + 1 + rnd.randrange(4)) % 5
            put(k, 36, x + rnd.choice((-96, 96)), rnd.randrange(0x20, 0xC0), 0xFF)
            ram[0x29 + n], ram[0x47 + k], ram[0x490 + k], ram[0x3A2 + k] = k, 0, 5, 0xFF
            ram[0x47 + n] = rnd.choice((0, 0, 0, 1))
            ram[0x238 + rnd.choice((n, k))] = rnd.choice((y, 0x2C, 0x2D, 0x2E, 0x30))
            ram[0xA1 + n], ram[0x43D + n] = rnd.choice((0, 1, 0xFF)), rnd.randrange(256)
            ram[0x3A2 + n] = rnd.choice((0xFF, n, k))
            if rnd.random() < .4:                       # the player on the low one, the other at the top
                low, high = rnd.choice(((n, k), (k, n)))
                ram[0x238 + high], ram[0x238 + low], ram[0x47 + n] = rnd.choice((0x2B, 0x2C)), py + 0x20 & 255, 0
                ram[0x79 + low], ram[0x21A + low] = (px - 20) >> 8 & 255, px - 20 & 255
                ram[0xBC + n] = ram[0xBC + k] = 1
                ram[0xA0] = 0
        elif kind == 37:
            ram[0x402 + n], ram[0x5E + n] = y - rnd.randrange(-9, 40) & 255, y + rnd.randrange(-20, 20) & 255
        elif kind in (38, 39, 43, 44):
            ram[0xA1 + n], ram[0x43D + n] = rnd.choice(((0xFF, 0x10), (0, 0xF0)))
        else:
            ram[0x5E + n], ram[0xA1 + n] = rnd.choice((0, 14, 5, 0x10)), rnd.randrange(4)
        ram[0xA0] = rnd.choice((0, 1, 0xFE, ram[0xA0]))
        if rnd.random() < .15:
            ram[0x743], ram[0x6CC] = 1, rnd.randrange(2)        # as a cloud
        elif rnd.random() < .5:
            ram[0x743] = 0

    def bowser():
        k = (n + 1) % 5
        x, y = px + rnd.randrange(-60, 120), rnd.choice((0x70, 0x90, 0xA0, 0xB8, 0xDF, 0xE1))
        put(n, 45, x, y, rnd.choice((0, 0, 0, 0, 0x20, 0x23, 0x40)))
        put(k, 45, x + 16, y + 8)
        ram[0x10 + k], ram[0x6CF], ram[0x368] = 0x80 | n, k, n
        ram[0x363], ram[0x364], ram[0x365] = rnd.choice((0, 1, 0x80, 0x81)), rnd.choice((1, 2, 0x20)), rnd.choice((2, 255))
        ram[0x366], ram[0x6DC], ram[0x36A] = x + rnd.randrange(-40, 40) & 255, rnd.choice((0x20, 0x40)), 0
        ram[0x283], ram[0x79C], ram[0x792 + n] = rnd.choice((5, 2, 1, 1, 0)), rnd.choice((0, 5, 0x40)), rnd.choice((0, 1, 9))
        ram[0x14B], ram[0xF4C] = rnd.choice(((0, 0), (20, 0), (0x2F, 0), (6, 2), (6, 9), (7, 3), (8, 1), (8, 40)))
        ram[0x47 + n], ram[0xF4E], ram[0x369] = rnd.choice((1, 2)), rnd.randrange(5), 0
        ram[0x3CB], ram[0x3CA] = rnd.choice((0, 1)), rnd.randrange(0x34)
        ram[0x75F] = rnd.randrange(8 if game == "smb1" else 13)
        ram[0x2FC] = rnd.choice((0, n + 1))
        if game == "smbll":
            ram[0xEC4], ram[0x201] = rnd.randrange(2), rnd.randrange(3)
        if rnd.random() < .7:
            ram[0x283] = rnd.choice((1, 1, 2, 5))
            ram[0x754], ram[0x756] = 0, 2                # only run with the flower
            for j in range(2):                          # and fireballs
                fx = x + rnd.randrange(32)
                ram[0x33 + j], ram[0x83 + j], ram[0x224 + j] = 1, fx >> 8 & 255, fx & 255
                ram[0xC6 + j], ram[0x242 + j], ram[0x68 + j] = 1, y + rnd.randrange(28) & 255, 0x40

    def flame():
        put(n, 21, px + rnd.randrange(-20, 200), py + rnd.randrange(-20, 20))
        ram[0x41D + n], ram[0x43D + n], ram[0xF58 + n] = rnd.randrange(4), rnd.choice((1, 255)), rnd.randrange(24)
        ram[0xF4D], ram[0x490 + n] = rnd.randrange(5), 8

    def block():
        """Into the level, right above the head."""
        ram[0x754], ram[0x756] = rnd.choice(((1, 0), (0, 1), (0, 2)))
        ram[0x714] = rnd.choice((0, 0, 0, 4)) if not ram[0x754] else 0
        ram[0x237] = top = max(py, 0x60) & 0xF0 | rnd.randrange(16)
        low = 0x10 if ram[0x754] or ram[0x714] else 0
        for dx in (0, 8, 16):
            at = 0x500 + (px + dx >> 8 & 1) * 0xD0 + (px + dx >> 4 & 15) + (top & 0xF0) + low - 0x20
            ram[at] = rnd.choice((*hit_blocks, 0x51, 0x52, 0x4C))
            ram[at - 16] = rnd.choice((0, 0, 0xE9 if game == "smb1" else 0xEA))
        ram[0xA0], ram[0x28], ram[0x6BC], ram[0x7AD] = rnd.choice((0xFB, 0xFC)), 1, rnd.randrange(2), rnd.randrange(2)
        ram[0x10 + 9], ram[0x75E] = 0, rnd.choice((ram[0x75E], 99))

    def power_up():
        far = rnd.choice((4, 4, 60))
        put(9, 46, px + rnd.randrange(-far, far), py + rnd.randrange(-far // 2, 20), rnd.choice((1, 5, 16, 17, 0x80, 0x80, 0xC0)))
        ram[0x20C], ram[0x490 + 9] = rnd.randrange(4 if game == "smb1" else 6), 3
        ram[0x5E + 9], ram[0x47 + 9] = rnd.choice((0x10, 0xF0)), rnd.choice((1, 2))
        ram[0x754], ram[0x756] = rnd.choice(((1, 0), (0, 1), (0, 2)))

    def spring():
        put(n, 50, px + rnd.randrange(-8, 8), py + rnd.randrange(16, 40))
        ram[0x5E + n], ram[0x70E], ram[0x78E] = ram[0x238 + n], rnd.randrange(5), rnd.randrange(3)

    def hammers():
        put(n, rnd.choice((5, 5, 45)), px + 40, py)
        ram[0x47 + n] = rnd.choice((1, 2))
        for m in range(9):
            if rnd.random() < .5:
                ram[0x39 + m], ram[0x6AE + m] = rnd.choice((0x81, 0x82, 0x83, 0x90, 1, 2, 0x2F)), n
                ram[0x89 + m], ram[0x22A + m] = px >> 8, px + rnd.randrange(-20, 20) & 255
                ram[0xCC + m], ram[0x248 + m] = 1, py + rnd.randrange(-20, 20) & 255
                ram[0x6E + m], ram[0xB1 + m], ram[0x49C + m] = rnd.choice((0x10, 0xF0)), rnd.choice((0xFE, 0xFF, 0, 4, 5)), 7

    def vine():
        put(9, 47, px + rnd.randrange(-30, 90), rnd.randrange(0x50, 0xE0))
        ram[0x398], ram[0x39A], ram[0x399] = 1, 9, rnd.choice((0, 7, 8, 0x1F, 0x20, 0x5F, 0x60, 0x8F, 0x90))
        ram[0x236] = rnd.choice((0, 0, 1))
        if rnd.random() < .2:
            ram[0x79 + 9] = (px >> 8) - 2 & 255                 # far to the left

    def flag():
        k = 9 if region == "eur" else 5
        put(k, 48, px + rnd.randrange(-300 if rnd.random() < .3 else -8, 8), rnd.choice((0x60, 0xA9, 0xAA, 0xB0)))
        ram[0x0F], ram[0x28], ram[0x10F] = 4, 3, rnd.randrange(6 if game == "smbll" else 5)
        ram[0x70F], ram[0x10D] = 1, rnd.randrange(0x40, 0xB0)
        ram[0x237], ram[0xBB] = rnd.randrange(0x38, 0x98), 1

    def star_flag():
        put(n, 49, px + rnd.randrange(-20, 60), rnd.choice((0x71, 0x72, 0x73, 0x90)))
        ram[0x746], ram[0x6D7], ram[0x7A2 + n], ram[0x7B1] = rnd.choice((0, 2, 2, 3, 3, 4, 5)), rnd.randrange(7), rnd.randrange(2), 0
        for k in range(3):
            ram[0x7E9 + k] = rnd.randrange(3)

    def firework():
        k = (n + 1) % 5
        put(k, 49, px + 40, 0x90, rnd.randrange(3))
        put(n, 22, px + rnd.randrange(-20, 90), rnd.randrange(0x30, 0x90))
        ram[0x5E + n], ram[0xA1 + n], ram[0x6D7] = rnd.randrange(4), rnd.randrange(1, 9), rnd.randrange(1, 4)

    def frenzy():
        """Empty slots get what the game sends again and again; several of them with an enemy that is there."""
        for k in range(5):
            if rnd.random() < .7:
                ram[0x10 + k] = ram[0x1C + k] = 0
        ram[0x6CB] = rnd.choice((18, 20, 21, 22, 23, 23, 24, 0))
        ram[0x79B] = rnd.choice((0, 0, 1))
        put(4, rnd.choice((17, 17, 45, 49, 6)), px + 80, 0x40, 0)
        ram[0x5C], ram[0x6CC] = rnd.choice((0, 1, 3)), rnd.randrange(2)
        ram[0x6D1], ram[0x6D7], ram[0x5D] = rnd.randrange(8), rnd.randrange(1, 4), rnd.choice((0, 8, 0x19, 0x28, 0xE8))
        if rnd.random() < .3:
            ram[0x1C + 4] = 6
        if rnd.random() < .5:
            ram[0x57] = 0                               # stands still

    def new_enemy():
        for k in range(5):
            if rnd.random() < .5:
                ram[0x10 + k] = ram[0x1C + k] = 0
        ram[0x6CD] = rnd.choice((*range(1, 19), *range(27, 48), 53))
        ram[0x76A], ram[0x6CC] = rnd.randrange(2), rnd.randrange(2)

    def maze():
        k = rnd.randrange(11 if game == "smb1" else 12)
        ram[0x75F], ram[0x725] = mazes[0][k], mazes[1][k]
        ram[0x745], ram[0x726], ram[0x237] = 1, 0, rnd.choice((mazes[2][k], mazes[2][k], 0x70))
        ram[0x28], ram[0x6D9], ram[0x6DA], ram[0xEDB] = rnd.choice((0, 0, 1)), rnd.randrange(3), rnd.randrange(3), rnd.choice((0, 0, 0x2A))
        ram[0x10 + n] = 0

    def fireballs():
        ram[0x754], ram[0x756] = 0, 2
        for j in range(2):
            put(j, rnd.choice((0, 2, 3, 5, 6, 7, 8, 12, 13, 14, 15, 17, 45, 21, 36, 4)), px + 30 + 30 * j, py - 8, rnd.choice((0, 0, 2, 0x20)))
            ram[0x33 + j], ram[0x83 + j], ram[0x224 + j] = 1, px + 30 + 30 * j >> 8, px + 34 + 30 * j & 255
            ram[0xC6 + j], ram[0x242 + j], ram[0x68 + j] = 1, py, rnd.choice((0x40, 0xC0))

    def bridge():
        """The player has touched the axe.  Afterwards the game goes on to the next world."""
        bowser()
        ram[0x29 + n], ram[0x770], ram[0x772], ram[0x364] = rnd.choice((0, 0, 0, 0x40)), 2, 0, 1
        ram[0x1C + n] = rnd.choice((45, 45, 45, 6))

    def pieces():
        ram[0x300 + rnd.randrange(13)] = 1
        for k in range(13):
            ram[0x30D + k], ram[0x31A + k], ram[0x327 + k] = rnd.randrange(9), rnd.randrange(256), rnd.randrange(1, 4)
        ram[0x369] = rnd.randrange(14)

    def retainer():
        put(n, 53, px + rnd.randrange(-30, 60), rnd.choice((0x70, 0xB8)))
        ram[0xF4A], ram[0x75F] = rnd.randrange(64), rnd.randrange(8)
        if game == "smbll":
            ram[0xEC4] = rnd.choice((0, 0, 0, 1))

    def splash():
        """Bowser, or who he really was, lands in the lava."""
        for k in range(9):
            if ram[0x1C + k] == 45:
                ram[0x1C + k] = ram[0x10 + k] = 0
        put(n, rnd.choice((45, 0, 2, 6)), px + rnd.randrange(-60, 100), rnd.choice((0xA8, 0xB4, 0xB8, 0xC4)), rnd.choice((0x20, 0x23)))
        ram[0xBA], ram[0x2FC], ram[0x201] = 3, n + 1, 0
        ram[0x2F9] = ram[0x96] = 0
        ram[0x75F] = rnd.randrange(8)

    happens = (platform,) * 5 + (bowser,) * 3 + (block,) * 4 + (
        flame, power_up, power_up, spring, hammers, hammers, vine, flag, star_flag, firework, frenzy, frenzy, frenzy,
        new_enemy, new_enemy, maze, fireballs, fireballs, pieces, bridge, retainer, splash)
    rnd.choice([f for f in happens if only in ("all", f.__name__)])()
    ram[0x747] = rnd.choice((0,) * 12 + (0x20,))
    ram[0x75A] = 99


def no_endless_search(ram):
    """The game looks for the star flag before it starts a firework, for ever if there is none."""
    if ram[0x6CB] == 22 and 49 not in bytes(ram[0x1C:0x26]):
        ram[0x6CB] = 0


def adventure(ram, sram, rnd, game):
    """Puts the player into a random situation: special blocks, pipes, water, the end of a level...
    Returns the buttons that belong to it, if any."""
    if ram[0x770] != 1 or ram[0x772] != 3:              # not in a level
        return
    other = game == "smbll"
    if rnd.random() < .05:                              # the hidden debug controls
        sram[7] = not sram[7]
    if not sram[7] and ram[0xE73]:
        ram[0xE73] = ram[0x716] = 0
    if ram[0x0F] != 8:                                  # busy: sometimes shorten what takes long
        if ram[0x0F] == 5 and rnd.random() < .3:
            ram[0x746] = rnd.choice((0, 4, 5))
        if ram[0x0F] == 7 and ram[0x752] == 2 and rnd.random() < .5:
            ram[0x758], ram[0x399], ram[0x237] = 1, 0x60, rnd.choice((0x98, 0x99, 0xB0))
        if ram[0x0F] == 11 and rnd.random() < .5:
            ram[0x7B1] = 0
        if ram[0x0F] not in (0, 6) and rnd.random() < .15:      # or it might wait for ever
            ram[0x0F], ram[0xBB], ram[0x237], ram[0x747], ram[0x716] = 8, 1, 0x60, 0, 0
            ram[0x723] = ram[0x712] = ram[0x752] = ram[0xE67] = ram[0x70B] = ram[0x3CE] = 0
        return
    ram[0x75A] = 99
    ram[0x754], ram[0x756] = rnd.choice(((1, 0), (0, 1), (0, 2), (0, 2)))
    if rnd.random() < .5:
        ram[0x753] = ram[0xEC2] = rnd.randrange(2)
    what = rnd.choice(("block",) * 5 + ("water", "water", "action", "action", "action", "fall", "state", "state",
                                        "throw", "vine", "wind", "star", "clock", "axe", "climb", "warp"))
    x, y = ram[0x78] * 256 + ram[0x219], ram[0x237]
    if what == "clock":
        ram[0x7E9], ram[0x7EA], ram[0x7EB] = 0, 0, rnd.randrange(2)
        ram[0x110 + rnd.randrange(10)] = rnd.choice((11, 11, 12, 5))
        ram[0x138 + rnd.randrange(10)] = 0x2B
        ram[0x75A] = rnd.choice((99, 0x7F, 0x80))
    elif what in ("axe", "warp", "climb"):              # objects that belong to these
        n = rnd.randrange(5)
        ram[0x10 + n] = 1
        ram[0x1C + n] = {"axe": 0x2D, "warp": 0x34, "climb": 0x2F}[what]
        ram[0x79 + n], ram[0x21A + n], ram[0xBC + n], ram[0x238 + n] = x >> 8, x & 255, 1, 0x60
        ram[0x29 + n] = ram[0x5E + n] = 0
        if what == "warp":
            ram[0x723], ram[0x237] = rnd.randrange(2), 0
    if what in ("block", "axe", "climb") and ram[0xBB] == 1 and 0x30 <= y < 0xC0:
        low = (0x25, 0x28, 0x2D, 0x2E, 0x2F, 0x2F, 0x5C, 0x5F, 0x61, 0x6E, 0x6F, 0x76, 0x77, 0xEA, 0xEA, 0xEB, 0xEB, 0x54) if other else \
            (0x20, 0x23, 0x28, 0x29, 0x2A, 0x2A, 0x62, 0x63, 0x6F, 0x70, 0x75, 0x76, 0xE9, 0xE9, 0xEA, 0xEA, 0x54)
        kind = rnd.choice(low + ((0xFE if other else 0xFD),) * (rnd.random() < .1))
        where = rnd.choice(("feet", "feet", "side", "side", "head", "pipe", "pipe"))
        if what == "axe":
            kind = 0xFE if other else 0xFD
        if what == "climb":
            kind, where = 0x2F if other else 0x2A, "side"
        if where == "side":
            ram[0x219] = x & 0xF0 | rnd.randrange(16)
        if where == "pipe":
            ram[0x219], ram[0x6D6] = x & 0xF0 | 8, rnd.choice((0, 0, 0, 1, 2, 3, 4, 5, 6, 0x80, 0x84))
        x = ram[0x78] * 256 + ram[0x219]
        if what == "climb":
            y = ram[0x237] = rnd.randrange(8, 0x20)
        row = {"feet": y + 32, "pipe": y + 32, "side": y + rnd.choice((8, 24)), "head": y + 2}[where] & 0xF0
        if what == "climb":
            row, ram[0x28] = 0x20, 3
            if rnd.random() < .3:                       # the vine is about to leave the screen
                ram[0x398], ram[0x3AE] = 1, 0xFC
            ram[0x219] = x & 0xF0 | rnd.choice((6, 7, 14, 15, 0))
        if not 0x20 <= row < 0xF0:
            return
        for k, col in enumerate((x + 3 >> 4, x + 12 >> 4)):
            if where == "pipe":
                kind = 0x14 + k + 2 * other
            ram[0x500 + (col >> 4 & 1) * 0xD0 + (col & 15) + row - 0x20] = kind
        if where in ("feet", "pipe"):
            ram[0x237], ram[0xA0], ram[0x28] = row - 32 + rnd.choice((0, 0, 1, 4, 7)), rnd.choice((0, 1)), 0
            if where == "pipe":
                ram[0x5D] = ram[0x716] = 0
                return "down"
        if where == "head":
            ram[0xA0], ram[0x28] = 0xFC, 1
        if rnd.random() < .1:
            ram[0x398], ram[0x3AE] = 1, rnd.choice((0xF9, 0xF0, 0x40))
        if rnd.random() < .2:
            ram[0x7DE] = ram[0x7DF] = ram[0x7EB]
    elif what == "water":
        ram[0x5C], ram[0x704] = 0, 1
        for n in range(5):
            at = max(0, x + rnd.randrange(-60, 40))
            ram[0x26B + n], ram[0x271 + n], ram[0x277 + n] = at >> 8, at & 255, rnd.randrange(16, 80)
        if rnd.random() < .3:                           # pulled off the screen
            ram[0x78], ram[0x219], ram[0x5D] = ram[0x71A], ram[0x71C], 0
            at = max(0, ram[0x78] * 256 + ram[0x219] - 40)
            ram[0x26F], ram[0x275], ram[0x27B] = at >> 8, at & 255, 60
        ram[0x79E], ram[0x747] = rnd.choice((0, 3)), 0
        ram[0x237] = rnd.choice((y, y, 0x12, 0x60, 0xD4))
        ram[0x15E0] = rnd.choice((1, 1, 5)) if ram[0x15E0] else 1
    elif what == "action":
        ram[0x0F] = rnd.choice((1, 2, 3, 4, 5, 5, 7, 7, 9, 10, 12))
        ram[0x747] = rnd.choice((0xFF, 0xF9, 0xF8, 0xF1, 0xCA, 0xC6, 0xC2, 0xC0))
        ram[0x70B], ram[0x6DE], ram[0x28] = 0, rnd.choice((1, 3, 9)), rnd.choice((0, 0, 1, 3))
        ram[0x6D6] = rnd.choice((0, 0, 4))
        ram[0x710], ram[0x752], ram[0x758] = rnd.choice((0, 6, 7)), rnd.randrange(3), rnd.randrange(2)
        ram[0x751] = 0      # not a page of another area: the game looks for an object on it, for ever if it has none
        ram[0x399], ram[0x256] = rnd.choice((0x60, 0x60, 0x30)), rnd.choice((0, 0x20))
        if ram[0x0F] == 7:
            ram[0x237] = rnd.choice((y, 0x20, 0xB0, 0x95, 0xA0, 0x98))
        if ram[0x0F] == 1:
            ram[0xBB], ram[0x237] = rnd.choice(((0, 0xF0), (0, 0xD0), (1, 0x20)))
        if ram[0x0F] == 4 and rnd.random() < .5:
            ram[0x21] = ram[0x25] = 0x30
        if ram[0x0F] == 5:
            door = x + rnd.randrange(-20, 20)
            ram[0x3FA], ram[0x2FD], ram[0x3CC], ram[0x3CD] = rnd.randrange(2), 0, door & 255, door >> 8 & 255
            ram[0x3CF], ram[0x3FB] = rnd.choice((0, 3, 0x29)), rnd.choice((0, 2))
            ram[0x746] = rnd.choice((0, 1, 4, 5, 5))
            ram[0x75C], ram[0x748] = rnd.choice((2, 2, 3, 1)), rnd.choice((0, 15, 40, 99))
            if other and rnd.random() < .5:
                ram[0x75F], ram[0x75C], ram[0x746] = 8, 3, 5
        if other:
            ram[0x2FF] = rnd.random() < .4
    elif what == "fall":
        ram[0xBB] = rnd.choice((2, 2, 3, 4, 5, 6))
        ram[0x759], ram[0x743], ram[0x712], ram[0x7B1] = (rnd.random() < .2), rnd.choice((0, 0, 1)), 0, 0
    elif what == "state":
        ram[0x28], ram[0xA0] = rnd.randrange(4), rnd.choice((0, 0, 1, 3, 0xFD, 0xFF))
        ram[0x791], ram[0x70E] = rnd.choice((0, 0, 5)), rnd.random() < .1
        ram[0x5D] = rnd.choice((0, 8, 0x18, 0x28, 0xE8, 0xD8))
        ram[0x202], ram[0x46] = rnd.choice((1, 2)), rnd.choice((1, 2))
        ram[0x5C] = ram[0x5C] or rnd.randrange(3)
    elif what == "throw":
        ram[0x756], ram[0x754], ram[0x33], ram[0x34] = 2, 0, rnd.choice((0, 1, 2, 0x80)), rnd.choice((0, 1, 2, 0x82))
        ram[0x68], ram[0x69] = rnd.choice((0x40, 0xC0)), rnd.choice((0x40, 0xC0))
        for n in (0, 1):
            at = ram[0x71A] * 256 + ram[0x71C] + rnd.choice((rnd.randrange(256), rnd.randrange(-8, 9), rnd.randrange(240, 262)))
            ram[0x83 + n], ram[0x224 + n] = max(at, 0) >> 8, max(at, 0) & 255
            ram[0x242 + n], ram[0xC6 + n] = rnd.choice((0x10, 0x60, 0x90, 0xC0, 0xC0, 0xF0)), 1
            ram[0xAB + n], ram[0x20D + n] = rnd.choice((2, 0xFD)), rnd.randrange(2)
        ram[0xD], ram[0x714] = 0, rnd.random() < .1
    elif what == "vine":
        ram[0x28], ram[0x480], ram[0x791] = 3, 0xFF, 0
        ram[0x237] = rnd.choice((y, 0x18))
    elif what == "wind" and other:
        ram[0xF04], ram[0x5C] = rnd.choice((0, 1, 1)), rnd.choice((1, 1, 2))
        ram[0x9] = rnd.choice((0, 0x80))
    elif what == "star":
        ram[0x7AF], ram[0x787] = rnd.choice((4, 4, 3, 20, 1)), rnd.choice((0, 1))
        ram[0x7AE] = rnd.choice((0, 8))
        ram[0xE4E], ram[0x723] = rnd.randrange(2), rnd.randrange(2)
        ram[0x755] = rnd.choice((0x40, 0x60, 0x78))
        if rnd.random() < .3:
            ram[0x70B] = 1


def job(region, game, seed, seconds, enemies=False, items=None, player=False):
    """Seed 0 plays the script of tools.port.compare, others press random buttons in a random world."""
    run = Checked(region)
    port, script, err = run.port, parse(SCRIPTS[game]), None
    known = tables(region, game, port.rom)
    end = time.time() + seconds
    rnd = random.Random("%s %d" % (game, seed))
    start = max(k for k, b in enumerate(script) if "start" in b)
    while not err and time.time() < end:
        n = run.n
        if seed and n >= start + 60:
            if not (n - start - 60) % 6000:             # somewhere else every now and then
                port.wram[WORLD[game][0]] = rnd.randrange(WORLD[game][1])
                port.wram[0x75A] = 99
            keys = rnd.choice(KEYS)
            if "start" in keys or "select" in keys:
                keys = ""
            if items:
                new_item(port.wram, rnd, region, game, *known, items)
            elif enemies:
                surprise(port.wram, rnd)
            if player:
                keys = adventure(port.wram, port.sram, rnd, game) or keys
                if port.sram[7]:
                    keys = rnd.choice(("select", "a", "x", "l", "r", "left", "up", "right", "down", "r+left", "r+left",
                                       "r+right", "r+down", "r+up", keys))
            for _ in range(rnd.choice((3, 8, 20, 45, 45, 120) if items else (3, 8, 20, 45))):
                if items:
                    no_endless_search(port.wram)
                err = err or run.step(keys)
        else:
            if seed and n == start - 40:
                port.wram[WORLD[game][0]] = rnd.randrange(WORLD[game][1])
            if n >= len(script):
                break
            err = run.step(script[n])
    return run.n, err, run.reports("%s seed %d" % (game, seed))


def level(name, where, number=0):
    """One level, on a copy of the process that has already come to the start of a game."""
    region, game, run, frames, objects = READY
    both = types.SimpleNamespace(port=run.port, emu=types.SimpleNamespace(rom=bytearray(len(run.port.rom))))
    hold = levels.patch(both, region, game, where)
    if objects:                                         # each background in turn
        hold[0xE65] = number % (34 if game == "smb1" else 71)
    rnd = random.Random("%s %s" % (game, name))
    enter, first, err = levels.start(game)[1], run.n, None
    while not err and run.n < first + len(enter) + frames:
        n = run.n - first
        if n < len(enter):
            for a, v in hold.items():
                run.port.wram[a] = v
            err = run.step(enter[n])
        else:
            keys = rnd.choice([k for k in KEYS if k != "start"])
            if objects:
                random_objects(run, game, rnd)
            for _ in range(rnd.choice((3, 8, 20, 45))):
                err = err or run.step(keys)
    return run.n - first, err, run.reports("%s %s" % (game, name))


def every_level(region, game, frames, objects=False):
    global READY
    run = Checked(region)
    READY = region, game, run, frames, objects
    for k in levels.start(game)[0]:
        run.step(k)
    with multiprocessing.get_context("fork").Pool(4, maxtasksperchild=1) as pool:
        todo = levels.levels(bytes(run.port.rom), region, game)
        yield from pool.starmap(level, [(*x, k) for k, x in enumerate(todo)], chunksize=1)


def mode(region, game, name):
    run = Checked(region)
    err = hand_modes.play(run, region, name, hand_modes.cases(game)[name])
    return run.n, err, run.reports(name)


def every_mode(region, game, only):
    todo = [(region, game, n) for n in hand_modes.cases(game) if only in n]
    with multiprocessing.get_context("fork").Pool(4, maxtasksperchild=1) as pool:
        yield from pool.starmap(mode, todo, chunksize=1)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("game", nargs="*", choices=(*GAMES, []))
    ap.add_argument("--seconds", type=float, default=45)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--levels", action="store_true", help="random play in every level instead")
    ap.add_argument("--enemies", action="store_true", help="random enemies in random states as well")
    ap.add_argument("--objects", action="store_true", help="every level, but made of random objects")
    ap.add_argument("--items", nargs="?", const="all", metavar="WHICH",
                    help="random platforms, blocks, Bowsers and so on as well, or only one kind (see new_item)")
    ap.add_argument("--player", action="store_true", help="the player in random situations as well")
    ap.add_argument("--modes", nargs="?", const="", metavar="NAME",
                    help="menus, castles and endings (tools/port/hand_modes.py), or those with NAME in their name")
    ap.add_argument("--frames", type=int, default=1200, help="in each level")
    args = ap.parse_args()
    games = args.game or GAMES
    each = 4 // len(games)
    jobs = [(args.region, g, (args.seed + k - 1) if k else 0, args.seconds,
             args.enemies, args.items, args.player) for g in games for k in range(each)]
    total, bad, frames, need = {}, 0, 0, needs(args.region)
    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        results = (x for g in games for x in every_mode(args.region, g, args.modes)) if args.modes is not None \
            else (x for g in games for x in every_level(args.region, g, args.frames, args.objects)) \
            if args.levels or args.objects \
            else pool.map(job, *zip(*jobs))
        for n, err, out in results:
            frames += n
            if err:
                where = next(iter(out.values()))[8]
                # Some levels never load like this in the game, and the original stops as well.
                bad += not (args.levels or args.objects)
                print("%s: stopped after %d frames: %s" % (where, n, err.split("\n")[0]))
            for name, r in out.items():
                t = total.setdefault(name, [0, 0, 0, 0, None])
                t[0] += r[0]
                t[1] += r[1]
                t[2] |= r[4]
                t[3] += r[7]
                if r[1] and not t[4]:
                    t[4] = "$%05X is %02X, should be %02X (%s, frame %d)" % (
                        r[2], r[6], r[5], r[8], r[3])
    for name in need:
        if not name.startswith(tuple("SMBLL_" if g == "smbll" else "SMB1_" for g in games)):
            continue
        t = total.get(name)
        if not t:
            print("%-40s never called" % name)
            continue
        regs = "".join(x for x in names(t[2] & 255) if x in need[name].strip("-")) + (" other" if t[2] & 256 else "")
        wrong = bool(t[1] or regs)
        bad += wrong
        print("%-40s %8d calls, time %5d  %s" % (name, t[0], t[3] // t[0], "ok" if not wrong else "WRONG %d %s %s"
                                                 % (t[1], t[4] or "", "registers " + regs if regs else "")))
    print("%d frames, %s" % (frames, "%d PROBLEMS" % bad if bad else "every call the same"))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
