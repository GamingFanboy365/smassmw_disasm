"""Check Super Mario World's hand-written routines (port/game/smw_*.c) against the generated ones, call by call.

    python3 -m tools.port.hand_smw usa                      random play in every level
    python3 -m tools.port.hand_smw usa --part 1/8           in every eighth level
    python3 -m tools.port.hand_smw usa --wild               the same, with random sprites, power-ups and so on
    python3 -m tools.port.hand_smw usa --only "level 105"
    python3 -m tools.port.hand_smw usa --loads              building all levels
    python3 -m tools.port.hand_smw usa --scenes             title screen, demo, world map, cutscenes, endings

How calls are compared is explained in tools/port/hand.py.  To save time only the first calls
of each routine in each level are all checked, and then one in 16 (--all: every one).
"""

import argparse
import ctypes as C
import multiprocessing
import os
import random
import sys
import types

from tools.port import levels
from tools.port.compare import SCRIPTS, parse
from tools.port.fuzz import KEYS
from tools.port.hand import Checked, needs
from tools.port.live import names

PLAY = [k for k in KEYS if k not in ("start", "select")]
READY = None


def used_sprites(rom):
    """Sprite numbers that appear in the level data, except those that are commands or generators."""
    found = set()
    for n in range(512):
        a = 0x370000 | rom[levels.at(0x35EC00) + 2 * n] | rom[levels.at(0x35EC00) + 2 * n + 1] << 8
        p = levels.at(a) + 1
        while rom[p] != 0xFF and p < len(rom) - 3:
            if rom[p + 2] < 0xC9:
                found.add(rom[p + 2])
            p += 3
    return sorted(found)


def surprise(ram, rnd, sprites):
    """Changes something near the player."""
    if ram[0x100] != 0x14 or ram[0x71]:
        return
    x, y = ram[0x94] | ram[0x95] << 8, ram[0x96] | ram[0x97] << 8
    for _ in range(rnd.choice((1, 1, 2, 4))):
        what = rnd.randrange(12)
        k = rnd.randrange(12)
        if what < 6:                                    # a sprite: new, or of the next kind
            for a in (0xAA, 0xB6, 0xC2, 0x14EC, 0x14F8, 0x1504, 0x1510, 0x151C, 0x1528, 0x1534, 0x1540, 0x154C, 0x1558,
                      0x1564, 0x1570, 0x1588, 0x1594, 0x15AC, 0x15B8, 0x15D0, 0x1626, 0x163E, 0x164A, 0x187B, 0x1FE2):
                ram[a + k] = 0
            at, up = max(0, x + rnd.randrange(-100, 130)), max(0, y + rnd.randrange(-90, 40))
            ram[0x9E + k], ram[0x14C8 + k] = rnd.choice(sprites), 1
            ram[0xE4 + k], ram[0x14E0 + k], ram[0xD8 + k], ram[0x14D4 + k] = at & 255, at >> 8, up & 255, up >> 8
            ram[0x157C + k] = rnd.randrange(2)
        elif what == 6 and ram[0x14C8 + k] == 8:         # in another state
            ram[0x14C8 + k] = rnd.choice((2, 3, 4, 5, 9, 9, 10, 10, 11))
            ram[0x1540 + k] = rnd.choice((0, 1, 16, 31))
            ram[0xB6 + k] = rnd.choice((0, 0x20, 0xE0, 0x30, 0xD0))
        elif what == 7:
            ram[0x19] = rnd.choice((0, 1, 2, 2, 3, 3))
        elif what == 8:
            ram[0x1490] = rnd.choice((0, 0, 40, 255))    # a star
        elif what == 9:
            ram[0x14AD], ram[0x14AE] = rnd.choice(((0, 0), (90, 0), (0, 90)))
        elif what == 10:
            ram[0x7D], ram[0x7B] = rnd.randrange(256), rnd.randrange(0xD0, 0x130) & 255
        else:                                           # an extended sprite, smoke, a bouncing block, a coin
            a, n, kinds = rnd.choice(((0x170B, 8, 18), (0x17C0, 4, 5), (0x17D0, 4, 2), (0x16E1, 6, 16), (0x17F0, 12, 11)))
            k = rnd.randrange(n)
            ram[a + k] = rnd.randrange(1, kinds)
            if a == 0x170B:
                ram[0x171F + k], ram[0x1733 + k], ram[0x1715 + k], ram[0x1729 + k] = x & 255, x >> 8, y & 255, y >> 8


def surprise_map(ram, rnd):
    """Changes something on the world map."""
    if ram[0x100] != 0x0E:
        return
    what, k = rnd.randrange(9), rnd.randrange(16)
    if what == 8:                                       # things that have happened
        ram[0x1F02 + rnd.randrange(14)] = rnd.randrange(256)
    elif what < 3:                                        # another sprite
        ram[0xDE5 + k] = rnd.choice((0, 3, 5, 6, 7, 8, 9, 10))
        ram[0xDF5 + k] = rnd.choice((0, 0, 1)) if ram[0xDE5 + k] != 7 else rnd.randrange(12)
        ram[0xE05 + k], ram[0xE15 + k], ram[0xE25 + k] = rnd.randrange(2), 0, rnd.choice((0, 20))
    elif what == 3:                                     # near the player
        for a, b in ((0xE35, 0x1F17), (0xE45, 0x1F19)):
            v = (ram[b] | ram[b + 1] << 8) + rnd.randrange(-16, 16) & 0xFFFF
            ram[a + k], ram[a + 0x30 + k] = v & 255, v >> 8
        ram[0x13C1] = rnd.choice((0x49, 0x4A, 0x4B, 0x4E, 0x4F, 0x50))
    elif what == 4:                                     # another part of the map, for drawing only
        ram[0x1F11 + rnd.randrange(2)] = rnd.choice((0, 0, 1, 2, 3, 4, 5, 6))
    elif what == 5:                                     # two players
        ram[0xDB2] = rnd.randrange(2)
        v = (ram[0x1F17] | ram[0x1F18] << 8) + rnd.randrange(-50, 50) & 0xFFFF
        ram[0x1F1B], ram[0x1F1C], ram[0x1F1D], ram[0x1F1E] = v & 255, v >> 8, ram[0x1F19], ram[0x1F1A]
        ram[0xDB5] = rnd.choice((4, 255))
    elif what == 6:
        ram[0xDBA + rnd.randrange(2)] = rnd.choice((0, 0, 4, 6, 8, 10))
    else:
        ram[0x1F13 + 2 * rnd.randrange(2)] = rnd.randrange(0x15)


def play(name, where):
    """One level, on a copy of the process that has already come to the start of the game."""
    region, run, frames, wild, seed = READY
    both = types.SimpleNamespace(port=run.port, emu=types.SimpleNamespace(rom=bytearray(len(run.port.rom))))
    sprites = used_sprites(bytes(run.port.rom))
    levels.patch(both, region, "smw", where)
    rnd, first, err, ram = random.Random("%s %d" % (name, seed)), run.n, None, run.port.wram
    seq = levels.start("smw")[1]
    for k in seq:
        err = err or run.step(k)
    # The first level of a new file begins with a message.
    while not err and ram[0x100] != 0x14 and run.n < first + 2000:
        err = run.step("")
    until = run.n + frames
    while not err and run.n < until:
        key = rnd.choice(PLAY)
        ram[0x13D4] = 0
        if wild:
            surprise(ram, rnd, sprites)
        for _ in range(rnd.choice((3, 8, 20, 45))):
            if not wild or rnd.random() < .5:
                ram[0x1497] = 0x40
            err = err or run.step(key)
    return name, run.n - first, err, run.reports(name)


def loads(name, some):
    """Loads levels one after the other: every screen's exit leads to the next one."""
    region, run, frames, _, seed = READY
    run = Checked(region)
    C.c_uint32.in_dll(run.port.lib, "hand_sample").value = 0
    err, ram = None, run.port.wram
    for k in levels.start("smw")[0] + levels.start("smw")[1]:
        err = err or run.step(k)
    while not err and ram[0x100] != 0x14 and run.n < 6000:
        err = run.step("")
    missed = 0
    for n in some:
        for a in range(32):
            ram[0x19B8 + a], ram[0x19D8 + a] = n & 255, 4 | n >> 8
        ram[0x141A], ram[0x100], ram[0x0DAF], ram[0x71] = 1, 0x0F, 1, 0
        until = run.n + 400
        while not err and ram[0x100] != 0x14 and run.n < until:
            err = run.step("")
        missed += ram[0x100] != 0x14
        for _ in range(3):
            err = err or run.step("")
        if err:                                         # a level that the game does not go to
            return name, run.n, "%s (level %03X)" % (err.split("\n")[0], n), run.reports(name)
    if missed:
        print("%s: %d levels not reached" % (name, missed))
    return name, run.n, err, run.reports(name)


def scene(name, how):
    region, run, frames, wild, seed = READY
    run = Checked(region)
    C.c_uint32.in_dll(run.port.lib, "hand_sample").value = 200
    rnd, err, ram = random.Random("%s %d" % (name, seed)), None, run.port.wram
    seq = parse(SCRIPTS["demo"])[:5200] if how == "demo" else parse(SCRIPTS["smw"].split("right*60")[0])
    if how == "demo":
        for k in parse(SCRIPTS["smw"])[:1540] + [""] * 4000:
            err = err or run.step(k)
        return name, run.n, err, run.reports(name)
    for k in seq:
        err = err or run.step(k)
    if how == "map":
        ram[0x100] = 0x0B
        for a in range(0x1EA2, 0x1F02):                 # every path is open
            ram[a] |= 0x8F
        ram[0x109] = 0
        until = run.n + frames * 5
        while not err and run.n < until:
            if ram[0x100] == 0x14 and rnd.random() < (.7 if wild else .1):
                ram[0x100] = 0x0B                       # back to the map
            key = rnd.choice(("left", "right", "up", "down", "left", "right", "up", "down", "a", "", "start", "select"))
            if wild and key in ("start", "select"):     # these may lead back to the choice of games
                key = ""
            if wild:
                surprise_map(ram, rnd)
            for _ in range(rnd.choice((3, 20, 45))):
                err = err or run.step(key)
    else:
        for a, v in how[0].items():
            ram[a] = v
        for n in range(how[1]):
            err = err or run.step(how[2] if n % 60 < 3 else "")
    return name, run.n, err, run.reports(name)


def scenes():
    out = [("map", "map"), ("title and demo", "demo")]
    out += [("cutscene %d" % n, ({0x100: 0x18, 0x13C6: n}, 2400, "")) for n in range(1, 9)]
    out += [("ending", ({0x100: 0x1C, 0x13C6: 8}, 15000, "")),
            ("game over", ({0x100: 0x16, 0x143B: 0x14, 0x143C: 0xC0, 0x143D: 0xFF, 0xDBE: 0xFF, 0xDB4: 0xFF}, 1500, "start"))]
    return out


def main():
    global READY
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--only", help="levels or scenes with one of these in their name, separated by commas")
    ap.add_argument("--part", default="1/1", metavar="N/M")
    ap.add_argument("--frames", type=int, default=900, help="in each level")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--wild", action="store_true")
    ap.add_argument("--scenes", action="store_true")
    ap.add_argument("--loads", action="store_true", help="only load every level")
    ap.add_argument("--all", action="store_true", help="check every call")
    ap.add_argument("--quiet", action="store_true", help="list only routines with problems or without calls")
    args = ap.parse_args()
    run = Checked(args.region)
    C.c_uint32.in_dll(run.port.lib, "hand_sample").value = 0 if args.all else 100
    READY = args.region, run, args.frames, args.wild, args.seed
    if args.scenes:
        todo, work = scenes(), scene
    elif args.loads:
        every = [n for _, n in levels.smw_levels(bytes(run.port.rom))]
        todo, work = [("loads %d" % k, every[k::16]) for k in range(16)], loads
    else:
        for k in levels.start("smw")[0]:
            if run.step(k):
                raise SystemExit("stopped before the first level")
        todo, work = levels.smw_levels(bytes(run.port.rom)), play
    if args.only:
        todo = [t for t in todo if any(o in t[0] for o in args.only.split(","))]
    n, m = map(int, args.part.split("/"))
    total, bad, frames, need, stops = {}, 0, 0, needs(args.region), 0
    with multiprocessing.get_context("fork").Pool(args.jobs, maxtasksperchild=1) as pool:
        for name, count, err, out in pool.starmap(work, todo[n - 1::m], chunksize=1):
            frames += count
            if err:
                stops += 1
                print("%s: stopped after %d frames: %s" % (name, count, err.split("\n")[0]))
            for routine, r in out.items():
                t = total.setdefault(routine, [0, 0, 0, 0, None])
                t[0] += r[0]
                t[1] += r[1]
                t[2] |= r[4]
                t[3] += r[7]
                if r[1] and not t[4]:
                    t[4] = "$%05X is %02X, should be %02X (%s, frame %d)" % (r[2], r[6], r[5], r[8], r[3])
    for name in need:
        if not name.startswith("SMW_"):
            continue
        t = total.get(name)
        if not t:
            print("%-40s never called" % name)
            continue
        regs = "".join(x for x in names(t[2] & 255) if x in need[name].strip("-")) + (" other" if t[2] & 256 else "")
        wrong = bool(t[1] or regs)
        bad += wrong
        if wrong or not args.quiet:
            print("%-40s %8d calls, time %5d  %s" % (name, t[0], t[3] // t[0], "ok" if not wrong else "WRONG %d %s %s"
                                                     % (t[1], t[4] or "", "registers " + regs if regs else "")))
    print("%d frames, %d stops, %s" % (frames, stops, "%d PROBLEMS" % bad if bad else "every call the same"))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
