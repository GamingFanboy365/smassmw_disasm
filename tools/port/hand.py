"""Check the routines rewritten by hand in port/game against the generated code.

    python3 -m tools.port.hand usa                      both games, scripts and random play
    python3 -m tools.port.hand usa smb1 --seconds 20
    python3 -m tools.port.hand usa smbll --levels       random play in every level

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

from tools.port import levels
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

    def step(self, buttons):
        self.frame.value = self.n
        self.n += 1
        return self.port.step(sum(PAD[b] for b in buttons.split("+") if b))

    def reports(self, where):
        lib = self.port.lib
        count = C.c_uint.in_dll(lib, "num_routines").value
        reports, table = (Report * count).in_dll(lib, "hand_report"), (Routine * count).in_dll(lib, "routines")
        return {table[k].name.decode().split()[0]: (r.calls, r.wrong, r.where, r.frame, r.regs, r.wants, r.gives,
                                                    r.cycles, where) for k, r in enumerate(reports) if r.calls}


def job(region, game, seed, seconds):
    """Seed 0 plays the script of tools.port.compare, others press random buttons in a random world."""
    run = Checked(region)
    port, script, err = run.port, parse(SCRIPTS[game]), None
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
            for _ in range(rnd.choice((3, 8, 20, 45))):
                err = err or run.step(keys)
        else:
            if seed and n == start - 40:
                port.wram[WORLD[game][0]] = rnd.randrange(WORLD[game][1])
            if n >= len(script):
                break
            err = run.step(script[n])
    return run.n, err, run.reports("%s seed %d" % (game, seed))


def level(name, where):
    """One level, on a copy of the process that has already come to the start of a game."""
    region, game, run, frames = READY
    both = types.SimpleNamespace(port=run.port, emu=types.SimpleNamespace(rom=bytearray(len(run.port.rom))))
    hold = levels.patch(both, region, game, where)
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
            for _ in range(rnd.choice((3, 8, 20, 45))):
                err = err or run.step(keys)
    return run.n - first, err, run.reports("%s %s" % (game, name))


def every_level(region, game, frames):
    global READY
    run = Checked(region)
    READY = region, game, run, frames
    for k in levels.start(game)[0]:
        run.step(k)
    with multiprocessing.get_context("fork").Pool(4, maxtasksperchild=1) as pool:
        yield from pool.starmap(level, levels.levels(bytes(run.port.rom), region, game), chunksize=1)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("game", nargs="*", choices=(*GAMES, []))
    ap.add_argument("--seconds", type=float, default=45)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--levels", action="store_true", help="random play in every level instead")
    ap.add_argument("--frames", type=int, default=1200, help="in each level")
    args = ap.parse_args()
    games = args.game or GAMES
    each = 4 // len(games)
    jobs = [(args.region, g, (args.seed + k - 1) if k else 0, args.seconds) for g in games for k in range(each)]
    total, bad, frames, need = {}, 0, 0, needs(args.region)
    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        results = (x for g in games for x in every_level(args.region, g, args.frames)) if args.levels \
            else pool.map(job, *zip(*jobs))
        for n, err, out in results:
            frames += n
            if err:
                where = next(iter(out.values()))[8]
                # Some levels never load like this in the game, and the original stops as well.
                bad += not args.levels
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
        regs = "".join(x for x in names(t[2] & 255) if x in need[name]) + (" other" if t[2] & 256 else "")
        wrong = bool(t[1] or regs)
        bad += wrong
        print("%-40s %8d calls, time %5d  %s" % (name, t[0], t[3] // t[0], "ok" if not wrong else "WRONG %d %s %s"
                                                 % (t[1], t[4] or "", "registers " + regs if regs else "")))
    print("%d frames, %s" % (frames, "%d PROBLEMS" % bad if bad else "every call the same"))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
