"""Random play in the port, to find anything that makes it stop.

    python3 -m tools.port.fuzz usa smw --seconds 50 --seed 1

Every run starts a new file in one game, moves to a random world or level by
changing memory, and presses random buttons.  Prints each stop with its seed.
"""

import argparse
import ctypes as C
import os
import random
import time

from tools.port.compare import PAD, ROOT, SCRIPTS, Port, parse
from tools.port.picture import SMW_TABLES

KEYS = ["right+b"] * 6 + ["right"] * 3 + ["right+y+b"] * 4 + ["left+b", "left", "down", "up", "a", "b",
        "y", "x", "l", "r", "up+b", "down+b", "down+right", "", "", "start", "start", "select", "up+a"]
# SMB3's hidden start menu (docs/unused_and_hidden.md) is the clean way to its worlds.
SMB3_START = "-*700 start*4 -*360 " + "right*4 -*40 " * 3 + "start*4 -*120 start*4 -*800 start*4 -*400"
WORLD = {"smb1": (0x75F, 8), "smbll": (0x75F, 13), "smb2": (0x635, 7)}


def run(region, rom, game, seed, frames):
    rnd = random.Random("%s %d" % (game, seed))
    port = Port(region, rom)
    C.c_int.in_dll(port.lib, "ppu_draw").value = 0
    port.sram[:] = bytes(len(port.sram))
    if game == "smw":
        level = rnd.randrange(512)
        data = memoryview(port.rom).cast("B")
        for a, n in SMW_TABLES:
            p = (a >> 16) * 0x8000 + (a & 0x7FFF)
            data[p:p + n * 512] = bytes(data[p + level * n:p + level * n + n]) * 512
        where = "level %X" % level
    elif game == "smb3":
        level = rnd.randrange(8)
        where = "world %d" % (level + 1)
    else:
        a, n = WORLD[game]
        level = rnd.randrange(n)
        where = "world %d" % (level + 1)
    start = parse(SMB3_START if game == "smb3" else SCRIPTS[game])
    # up to the world map or the first level, without the running and jumping
    if game != "smb3":
        start = start[:max(n for n, k in enumerate(start) if "start" in k) + 60]
    done = 0
    for n, k in enumerate(start):
        if game in WORLD and n == len(start) - 100:
            port.wram[a] = level
        if game == "smb3" and n == len(start) - 410:
            port.wram[0xAC], port.wram[0x3FE] = 7, level    # menu state, chosen world
        if game == "smb3" and n == len(start) - 300:
            port.wram[0x160] = 0                            # the menu turns debug mode on
        err = port.step(sum(PAD[b] for b in k.split("+") if b))
        done += 1
        if err:
            return done, where, err
    while done < frames:
        pad = sum(PAD[b] for b in rnd.choice(KEYS).split("+") if b)
        for _ in range(rnd.choice((3, 8, 20, 45))):
            err = port.step(pad)
            done += 1
            if err:
                return done, where, err
    return done, where, None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("game", choices=("smb1", "smbll", "smb2", "smb3", "smw"))
    ap.add_argument("--seed", type=int, default=1, help="first seed")
    ap.add_argument("--seconds", type=float, default=50)
    ap.add_argument("--frames", type=int, default=9000, help="per run")
    args = ap.parse_args()
    with open(os.path.join(ROOT, "baserom_%s.sfc" % args.region), "rb") as fh:
        rom = fh.read()
    end = time.time() + args.seconds
    seed, total, stops = args.seed, 0, 0
    while time.time() < end:
        n, where, err = run(args.region, rom, args.game, seed, args.frames)
        total += n
        if err:
            stops += 1
            print("  seed %d, %s, frame %d: %s" % (seed, where, n, err))
        seed += 1
    print("%s %s: %d runs, %d frames, %d stops" % (args.region, args.game, seed - args.seed, total, stops))


if __name__ == "__main__":
    main()
