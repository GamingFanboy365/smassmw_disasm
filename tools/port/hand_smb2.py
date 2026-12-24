"""Check the hand-written routines of Super Mario Bros. 2 (port/game/smb2_*.c) against the generated code.

    python3 -m tools.port.hand_smb2 usa                 the script "smb2-level", then random play
    python3 -m tools.port.hand_smb2 usa --levels        random play in every area of every level
    python3 -m tools.port.hand_smb2 usa --objects       the same, with random kinds of objects
    python3 -m tools.port.hand_smb2 usa --player        the same, with the player in random situations
    python3 -m tools.port.hand_smb2 usa --rooms         the same, but in the jar or the subspace of each area

How a call is checked: see tools/port/hand.py.
"""

import argparse
import multiprocessing
import random
import sys
import time
import types

from tools.port import levels
from tools.port.compare import SCRIPTS, parse
from tools.port.fuzz import KEYS
from tools.port.hand import Checked, needs
from tools.port.live import names

GAME = "smb2"
# Kinds of object that the areas' own lists contain.
KINDS = [*range(1, 0x47)]


def other_objects(ram, rnd):
    """Turns some objects of the area's list ($1B00: for each page its length, then kind and place) into
    other ones, and lets those that have appeared appear again."""
    at = 0x1B00
    for _ in range(11):
        size = ram[at]
        if not 0 < size < 0x40 or at + size > 0x1BFF:
            return
        for a in range(at + 1, at + size, 2):
            if rnd.random() < .5:
                ram[a] = rnd.choice(KINDS)
            else:
                ram[a] &= 0x7F
        at += size


def situation(ram, rnd):
    """Puts the player into a random situation.  Returns the buttons that belong to it, if any."""
    if ram[0x50] not in (0, 1) or ram[0x628]:
        return None
    what = rnd.choice(("character", "health", "star", "stop", "squat", "speed", "speed", "place", "float", "hurt", "flash", "state"))
    if what == "character":
        ram[0x8F] = rnd.randrange(4)
    elif what == "health":
        ram[0x4C3], ram[0x6C2] = rnd.choice(((0x0F, 1), (0x1F, 0), (0x2F, 0), (0x3F, 0)))
    elif what == "star":
        ram[0x4E1] = rnd.choice((9, 8, 0x20))
    elif what == "stop":
        ram[0x500] = rnd.choice((1, 40, 0xFF))
    elif what == "squat":
        ram[0x4CB] = rnd.choice((0, 0x3C, 0x3B))
        return "down"
    elif what == "speed":
        ram[0x3C], ram[0x46] = rnd.randrange(256), rnd.randrange(256)
    elif what == "place":
        ram[0x32] = rnd.randrange(256)
    elif what == "float":
        ram[0x4C9] = rnd.choice((0, 1, 0x3C))
        return "right+b"
    elif what == "state":                                   # climbs out, comes up, walks away, dies, shrinks
        ram[0x50] = rnd.choice((3, 3, 5, 6, 6, 7, 8))
        ram[0x82] = rnd.choice((0, 0x20, 0x60))
        ram[0x46] = rnd.choice((0x10, 0xF0))
    elif what == "hurt":
        ram[0x85] = rnd.choice((0, 0, 0x20))
    elif what == "flash":
        for n in range(9):
            if rnd.random() < .5:
                ram[0x45C + n] = rnd.choice((1, 9, 0x20))
    return None


def enter_room(ram, rnd):
    """Into the area's jar, or into subspace."""
    if ram[0x50] in (0, 1) and not ram[0x628]:
        if rnd.random() < .5:
            ram[0x50], ram[0x4EF] = 4, 1
        else:
            ram[0x628], ram[0x4B7] = 2, 0x30


def play(run, first, frames, rnd, how):
    err = None
    while not err and run.n < first + frames:
        ram = run.port.wram
        keys = rnd.choice([k for k in KEYS if k != "start" and "select" not in k])
        ram[0x4EE] = 9
        if ram[0x4C3] < 0x1F and rnd.random() < .5:         # stay alive
            ram[0x4C3] = 0x1F
        if how == "objects" and not rnd.randrange(3):
            other_objects(ram, rnd)
        if how == "rooms" and (run.n < first + 10 or not rnd.randrange(8)):
            enter_room(ram, rnd)
        if how == "player":
            keys = situation(ram, rnd) or keys
            if rnd.random() < .1:                           # the choice of buttons, and a test mode
                run.port.sram[6 + rnd.randrange(2)] ^= 1
        for _ in range(rnd.choice((3, 8, 20, 45))):
            err = err or run.step(keys)
    return err


def script(region, seconds, seed):
    run, err, end = Checked(region), None, time.time() + seconds
    for k in parse(SCRIPTS["smb2-level"]):
        err = err or run.step(k)
        if err or time.time() > end:
            break
    ram, playing, last = run.port.wram, 0, None
    for n in range(3000):                                   # a warp, when the level has been running for a while
        playing = playing + 1 if ram[0x217] & 0x80 else 0
        if last is None and playing == 100:
            ram[0x4ED], last = 4, n + 1300
        err = err or run.step("a" if n % 60 < 6 and last is None else "")
        if n == last:
            break
    rnd = random.Random(seed)
    while not err and time.time() < end:
        err = play(run, run.n, 200, rnd, "")
    return run.n, err, run.reports("script")


def level(name, where):
    region, run, frames, how, seed = READY
    both = types.SimpleNamespace(port=run.port, emu=types.SimpleNamespace(rom=bytearray(len(run.port.rom))))
    hold = levels.patch(both, region, GAME, where)
    rnd = random.Random("%s %s %s" % (GAME, name, seed))
    _, enter, wait = levels.start(GAME)
    first, err = run.n, None
    for n, k in enumerate(enter + [""] * wait):
        if n == len(enter) - 10:
            for a, v in hold.items():
                run.port.wram[a] = v
        err = err or run.step(k)
    err = err or play(run, run.n, frames, rnd, how)
    return run.n - first, err, run.reports(name)


def every_level(args, how):
    global READY
    run = Checked(args.region)
    READY = args.region, run, args.frames, how, args.seed
    for k in levels.start(GAME)[0]:
        run.step(k)
    todo = levels.levels(bytes(run.port.rom), args.region, GAME)
    if args.only:
        todo = [t for t in todo if any(o in t[0] for o in args.only.split(","))]
    n, m = map(int, args.part.split("/"))
    with multiprocessing.get_context("fork").Pool(args.jobs, maxtasksperchild=1) as pool:
        yield from pool.starmap(level, todo[n - 1::m], chunksize=1)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--seconds", type=float, default=45)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--levels", action="store_true", help="random play in every area")
    ap.add_argument("--objects", action="store_true", help="every area with random kinds of objects")
    ap.add_argument("--player", action="store_true", help="every area with the player in random situations")
    ap.add_argument("--rooms", action="store_true", help="every area's jar and subspace")
    ap.add_argument("--frames", type=int, default=600, help="in each area")
    ap.add_argument("--only", help="only levels whose name contains one of these, separated by commas")
    ap.add_argument("--part", default="1/1", metavar="N/M", help="split the work")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--bad", action="store_true", help="list only what is wrong or was never called")
    args = ap.parse_args()
    how = "objects" if args.objects else "player" if args.player else "rooms" if args.rooms else "levels" if args.levels else ""
    total, bad, frames, nothing, need = {}, 0, 0, 0, needs(args.region)
    for n, err, out in every_level(args, how) if how else [script(args.region, args.seconds, args.seed)]:
        frames += n
        if err and how == "rooms" and "is not a known entry point" in err:
            nothing += 1                                    # the game has no jar here: nonsense for a map
            continue
        if err:
            bad += 1
            print("%s: stopped after %d frames: %s" % (next(iter(out.values()))[8], n, err.split("\n")[0]))
        for name, r in out.items():
            t = total.setdefault(name, [0, 0, 0, 0, None])
            t[0] += r[0]
            t[1] += r[1]
            t[2] |= r[4]
            t[3] += r[7]
            if r[1] and not t[4]:
                t[4] = "$%05X is %02X, should be %02X (%s, frame %d)" % (r[2], r[6], r[5], r[8], r[3])
    if nothing:
        print("%d areas left out: no jar there" % nothing)
    never = 0
    for name in need:
        if not name.startswith("SMB2_"):
            continue
        t = total.get(name)
        if not t:
            never += 1
            print("%-40s never called" % name)
            continue
        regs = "".join(x for x in names(t[2] & 255) if x in need[name].strip("-")) + (" other" if t[2] & 256 else "")
        wrong = bool(t[1] or regs)
        bad += wrong
        if wrong or not args.bad:
            print("%-40s %8d calls, time %5d  %s" % (
                name, t[0], t[3] // t[0], "ok" if not wrong else "WRONG %d %s %s" % (
                    t[1], t[4] or "", "registers " + regs if regs else "")))
    print("%d frames, %d calls, %d routines never called, %s" % (
        frames, sum(t[0] for t in total.values()), never, "%d PROBLEMS" % bad if bad else "every call the same"))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
