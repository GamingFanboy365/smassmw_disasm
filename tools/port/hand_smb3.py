"""Check the hand-written routines of Super Mario Bros. 3 against the generated code.

    python3 -m tools.port.hand_smb3 usa                   random play in every level
    python3 -m tools.port.hand_smb3 usa --part 3/10       every tenth level
    python3 -m tools.port.hand_smb3 usa --objects         and with random enemies around the player
    python3 -m tools.port.hand_smb3 usa --map             the eight maps
    python3 -m tools.port.hand_smb3 usa --scenes          title, demo, endings, two players, battle game
    python3 -m tools.port.hand_smb3 usa --shake 300       and each routine from 300 changed states

Every call runs twice from the same state, by hand and with the code generated from the ROM, as in
tools.port.hand.  Work RAM, save RAM and the registers that some caller reads must come out the same.

--shake reaches what play does not: at some calls, a few of the bytes that a routine looks at get other
values, often one of the numbers it compares with, and both versions run from there (port/core/shake.h).

"time" is what the original takes on average, in master cycles.  --times writes it into the ROUTINE(...) lines.
"""

import argparse
import collections
import ctypes as C
import glob
import os
import pickle
import random
import re
import sys
import time
import types

from tools.port import levels
from tools.port.compare import PAD, ROOT, SCRIPTS, parse
from tools.port.fuzz import KEYS, SMB3_START
from tools.port.hand import Checked, needs
from tools.port.live import names

PREFIX = "SMB3_"
SHARED = ("IRQ", "NMI")            # routines of all games whose hand-written version is for this one
SHIELD = 0x553                      # the star: keeps the player alive
# $C4: the player's place in the list of sprites is always $50.
# $55: a vertical level has 15 pages, and the block below the player may be on the next one.
LIMITS = {0x25: 2, 0x9B: 0xFFFF, 0x563: 0xFFFF, 0xDE: 5, 0x55D: 8, 0x566: 9, 0x55: 14, 0xBA: 4, 0x564: 25, 0x70A: 0xFFFF, 0x726: 2, 0x589: 3, 0x727: 9, 0x729: 17, 0x429: 9, 0x1F25: 11,
          0xBB: 7, 0x560: 14,
          0xBC: 0xFE, 0xC4: 0xFFFF, 0xC5: 0xFFFF, 0x350: 0x124}       # bytes that index tables, and how many values they have (0x80 and up: a mask, 0x100: never 0;
                            # 0xFFFF: not changed: the slot whose number is also in X, the kind of level and whether it has slopes)
LIMITS.update((0x661 + n, 9) for n in range(8))
# A stunned or carried object in the last slot would read $1FF9 + 7 = $2000, where nothing answers: then the byte
# that was last on the bus decides, and hand-written code leaves another one there.
LIMITS[0x668] = 3
LIMITS.update((0xC6 + n, 0xFFFF) for n in range(9))         # places in the list of sprites; they overlap
LIMITS.update((0x1F17 + n, 17) for n in range(14))
CMP = ("CMP", "CPX", "CPY", "AND", "BIT", "LDA", "LDY", "LDX")


class ShakeReport(C.Structure):
    _fields_ = [(n, C.c_uint32) for n in ("tried", "wrong", "where", "regs", "wants", "gives")] + [("error", C.c_char * 240)]


def looks_at(region, wanted):
    """{routine: (addresses with a count << 20, numbers in the code)}, with everything it calls."""
    with open(os.path.join(ROOT, "build", region, "trace.pkl"), "rb") as fh:
        d = pickle.load(fh)
    insns, labels = d["tracer"].insns, d["labels"]
    where = {n: p for p, n in labels.items()}
    heads = {p for p in d["routines"]}
    out = {}
    for name in wanted:
        seen, todo, places, values = set(), [(where[name], 0)], collections.Counter(), set()
        while todo:
            p, depth = todo.pop()
            while p in insns and p not in seen:
                seen.add(p)
                i = insns[p]
                o = i.operand
                if i.mode in ("dp", "dpx", "dpy", "abs", "absx", "absy", "absl") and o is not None:
                    a = o & 0x1FFFF if o >> 16 in (0x7E, 0x7F) else o & 0x1FFF if o < 0x2000 else None
                    if o >> 16 == 0x70:
                        a = 0x20000 + (o & 0x1FFF)
                    if a is not None and i.mnem not in ("JSR", "JSL", "JMP", "JML", "STA", "STX", "STY", "STZ"):
                        n = 1 if i.mode in ("dp", "abs", "absl") else 8
                        places[a | n << 20] = max(places[a | n << 20], 4 >> min(depth, 2))
                elif i.mode.startswith("imm") and i.mnem in CMP:
                    values |= {o & 255, o >> 8 & 255} if o > 255 else {o}
                if i.target is not None and i.mnem not in ("JMP", "BRL"):
                    far = i.mnem in ("JSR", "JSL")
                    if not far or depth < 3:
                        todo.append((i.target, depth + far))
                if i.mnem in ("JMP", "BRL", "BRA") and i.target is not None:
                    p = i.target
                    continue
                if i.mnem in ("RTS", "RTL", "RTI", "JMP", "JML", "STP"):
                    break
                p += i.size
        out[name] = [a for a, n in places.items() for _ in range(n)], sorted(values)
    return out


class Test:
    def __init__(self, region, shake, only, seed):
        self.run = Checked(region)
        lib = self.lib = self.run.port.lib
        self.keep, self.region = [], region
        self.need = {n: r for n, r in needs(region).items() if n.startswith(PREFIX) or n in SHARED}
        count = C.c_uint.in_dll(lib, "num_routines").value
        from tools.port.hand import Routine
        self.ids = {}
        for k, r in enumerate((Routine * count).in_dll(lib, "routines")):
            if r.generated and r.name.decode().split()[0] in self.need:
                self.ids[r.name.decode().split()[0]] = k
        if shake:
            for name, (places, values) in looks_at(region, self.need).items():
                if only and not re.search(only, name) or name == "SMB3_Decompress":     # its pointers would lead anywhere
                    continue
                p, v = (C.c_uint32 * len(places))(*places), (C.c_uint8 * len(values))(*values)
                self.keep += [p, v]
                bits = sum(1 << k for k, x in enumerate(names(255)) if x in self.need[name].strip("-"))
                lib.shake_routine(self.ids[name], p, len(places), v, len(values), shake, 6, 5, bits)
            for a, n in LIMITS.items():
                lib.shake_limit(a, n)
            lib.shake_start(seed)

    def shaken(self):
        r = (ShakeReport * 65536).in_dll(self.lib, "shake_report")
        return {n: (r[k].tried, r[k].wrong, r[k].where, r[k].regs, r[k].wants, r[k].gives, r[k].error.decode(errors="replace"))
                for n, k in self.ids.items() if r[k].tried}

    def finish(self, where, err):
        return where, self.run.n, err, self.run.reports(where), self.shaken()


POWER = (0, 0, 1, 1, 2, 3, 3, 4, 5, 6)


def surprise(ram, rnd, objects):
    """Another power-up now and then, and with `objects` a random enemy near the player."""
    if rnd.random() < .15:
        ram[0xBB] = rnd.choice(POWER)
    if rnd.random() < .1:
        ram[0x588], ram[0x578] = 0, rnd.choice((1, 2, 3, 4, 5, 6, 7, 8))
    if rnd.random() < .1:
        ram[0x413] = rnd.choice((0x7F, 0x3F, 0))
    if rnd.random() < .05:
        ram[0x567] = 0x80                       # the blue switch
    if objects:
        for n in {rnd.randrange(5) for _ in range(rnd.choice((1, 1, 2, 3)))}:
            x = ram[0x43] * 256 + ram[0x5E] + rnd.randrange(-100, 130)
            y = ram[0x55] * 256 + ram[0x70] + rnd.randrange(-80, 40)
            if x < 0 or y < 0:
                continue
            ram[0x661 + n], ram[0x671 + n] = 1, rnd.choice(objects)
            ram[0x5F + n], ram[0x44 + n], ram[0x71 + n], ram[0x56 + n] = x & 255, x >> 8, y & 255, y >> 8


def one_level(test, name, where, frames, enter, objects, seed):
    run = test.run
    both = types.SimpleNamespace(port=run.port, emu=types.SimpleNamespace(rom=bytearray(len(run.port.rom))))
    levels.patch(both, test.region, "smb3", where)
    rnd, err = random.Random("%s %d" % (name, seed)), None
    ram = run.port.wram
    shield = rnd.random() < .8
    for k in enter:
        err = err or run.step(k)
    end = run.n + frames
    while not err and run.n < end:
        surprise(ram, rnd, objects)
        keys = rnd.choice([k for k in KEYS if "start" not in k] + ["right+b", "right+b+a", "right+y", "right+y+b", "left+y+b", "up"] * 2)
        for _ in range(rnd.choice((3, 8, 20, 45))):
            if shield:
                ram[SHIELD] = 0xE0
            err = err or run.step(keys)
    return test.finish(name, err)


def one_map(test, world, frames, seed):
    run, err = test.run, None
    rnd = random.Random("map %d %d" % (world, seed))
    start = parse(SMB3_START)
    for n, k in enumerate(start):
        if n == len(start) - 410:
            run.port.wram[0xAC], run.port.wram[0x3FE] = 7, world
        if n == len(start) - 300:
            run.port.wram[0x160] = 0
        err = err or run.step(k)
    while not err and run.n < len(start) + frames:
        keys = rnd.choice(("", "a", "b", "x", "y", "right", "right", "left", "up", "down", "right", "up", "down", "start"))
        for _ in range(rnd.choice((3, 8, 20, 45))):
            err = err or run.step(keys)
    return test.finish("map %d" % (world + 1), err)


def children(jobs, count):
    """Runs each job in a copy of this process, `count` at a time."""
    waiting, running = list(jobs), {}
    while waiting or running:
        while waiting and len(running) < count:
            f = waiting.pop(0)
            r, w = os.pipe()
            pid = os.fork()
            if not pid:
                os.close(r)
                try:
                    data = pickle.dumps(f())
                except BaseException as e:          # noqa: B902
                    data = pickle.dumps(("", 0, "error in this tool: %r" % e, {}, {}))
                with os.fdopen(w, "wb") as fh:
                    fh.write(data)
                os._exit(0)
            os.close(w)
            running[pid] = r
        pid, r = next(iter(running.items()))
        with os.fdopen(r, "rb") as fh:
            data = fh.read()
        os.waitpid(pid, 0)
        del running[pid]
        yield pickle.loads(data) if data else ("", 0, "crashed", {}, {})


def write_times(total):
    for f in glob.glob(os.path.join(ROOT, "port/game/smb3_*.c")):
        with open(f) as fh:
            old = fh.read()

        def new(m):
            t = total.get(m[2])
            return m[0] if not t else "%s%s%s%d)" % (m[1], m[2], m[3], max(1, round(t[3] / t[0])))
        text = re.sub(r"^(ROUTINE\()(\w+)(, \w+, )\d+\)", new, old, flags=re.M)
        if text != old:
            with open(f, "w") as fh:
                fh.write(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--part", default="1/1")
    ap.add_argument("--frames", type=int, default=900)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--jobs", type=int, default=1)
    ap.add_argument("--level", help="only levels with this in their name")
    ap.add_argument("--objects", nargs="?", const="0-B3", help="random enemies, of these numbers (hexadecimal, 0-B3 are all of them)")
    ap.add_argument("--map", action="store_true")
    ap.add_argument("--scenes", nargs="?", const="")
    ap.add_argument("--shake", type=int, default=0)
    ap.add_argument("--only", help="shake only routines that match this")
    ap.add_argument("--times", action="store_true")
    ap.add_argument("--quiet", action="store_true", help="list only what is wrong or never called")
    args = ap.parse_args()
    test = Test(args.region, args.shake, args.only, args.seed)
    objects = []
    for part in (args.objects or "").split(","):
        if part:
            lo, _, hi = part.partition("-")
            objects += range(int(lo, 16), int(hi or lo, 16) + 1)
    if args.map:
        jobs = [lambda w=w: one_map(test, w, args.frames * 6, args.seed) for w in range(8)]
    elif args.scenes is not None:
        from tools.port import hand_smb3_scenes
        jobs = hand_smb3_scenes.jobs(test, args.scenes, args.seed)
    else:
        first, enter, _ = levels.start("smb3")
        for k in first:
            test.run.step(k)
        a, b = map(int, args.part.split("/"))
        todo = [x for x in levels.levels(bytes(test.run.port.rom), args.region, "smb3") if not args.level or args.level in x[0]]
        jobs = [lambda x=x: one_level(test, *x, args.frames, enter, objects, args.seed) for x in todo[a - 1::b]]
    began, total, shaken, frames, bad = time.time(), {}, {}, 0, 0
    for where, n, err, reports, shook in children(jobs, args.jobs):
        frames += n
        if err:
            lost = "is not a known entry point" in err
            bad += not lost
            print("%s%s: %s" % (where, " (the original crashes too)" if lost else "", err.split("\n")[0]))
        for name, r in reports.items():
            t = total.setdefault(name, [0, 0, 0, 0, None])
            t[0] += r[0]
            t[1] += r[1]
            t[2] |= r[4]
            t[3] += r[7]
            if r[1] and not t[4]:
                t[4] = "$%05X is %02X, should be %02X (%s, frame %d)" % (r[2], r[6], r[5], r[8], r[3])
        for name, r in shook.items():
            t = shaken.setdefault(name, [0, 0, 0, ""])
            t[0] += r[0]
            t[1] += r[1]
            t[2] |= r[3]
            if r[6] and not t[3]:
                t[3] = ("$%05X is %02X, should be %02X" % (r[2], r[5], r[4]) if r[1] and r[2] < 0xFFFFFFFF else "") + " after " + r[6]
    never = []
    for name, need in test.need.items():
        t, s = total.get(name), shaken.get(name)
        if not t:
            never.append(name.replace(PREFIX, ""))
            continue
        lost = ["".join(x for x in names(m & 255) if x in need.strip("-")) + (" other" if m & 256 else "")
                for m in (t[2], s[2] if s else 0)]
        wrong = t[1] or lost[0] or s and (s[1] or lost[1])
        bad += bool(wrong)
        if wrong or not args.quiet:
            print("%-38s %8d calls, time %5d  %s%s" % (
                name.replace(PREFIX, ""), t[0], t[3] // t[0],
                "ok" if not (t[1] or lost[0]) else "WRONG %d %s %s" % (t[1], t[4] or "", "registers " + lost[0] if lost[0] else ""),
                "" if not s else ", %d changed states%s" % (s[0], " ok" if not (s[1] or lost[1]) else
                                                             " WRONG %d %s%s" % (s[1], "registers %s " % lost[1] if lost[1] else "", s[3]))))
    if never:
        print("never called: " + " ".join(never))
    if args.times:
        write_times(total)
    print("%s: %d routines, %d frames, %.0f s: %s" % (args.region, len(test.need), frames, time.time() - began,
                                                      "%d PROBLEMS" % bad if bad else "every call the same"))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
