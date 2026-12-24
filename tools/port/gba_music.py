"""Compare the GBA build's music player with the console's two sound programs, step by step.

    python3 -m tools.port.gba_music usa             every song and effect of all games
    python3 -m tools.port.gba_music usa --random 20     random requests, from game to game

The originals run on the port's own sound CPU (port/core/spc700.c), the player (port/gba/sound.c, music.c,
effects.c) runs beside it on the PC.  Both get the same requests at the same step of their 2 ms clock.  After every step all
registers of the sound chip, the voices that were started and stopped and the answers to the games must be the same.

Exceptions.  When an effect ends on a voice whose song plays a drum or nothing yet, the program of Super Mario World
loads an "instrument" from the memory of the echo.  The next note loads a real one.  The player doesn't copy that.  Neither what happens (about once in
100 rounds of --random) when a song of that program changes its note bend on a voice that an effect has: the original
then sets the effect's pitch on some other voice.
"""

import argparse
import collections
import ctypes as C
import os
import random
import struct

import numpy as np

from tools.port import gba_sound
from tools.port.compare import ROOT
from tools.port.gba import newer, run

KEY_ON, KEY_OFF = 0x4C, 0x5C


def library(out, original):
    """The original or the player as a shared library."""
    lib = os.path.join(out, "original.so" if original else "player.so")
    watch = os.path.join(ROOT, "port/gba/watch.c")
    if original:
        parts, flags = [watch], ["-DORIGINAL"]
        sources = parts + [os.path.join(ROOT, "port/core/spc700.c")]
    else:
        data = os.path.join(out, "sound_data.s")
        with open(data, "w") as fh:
            fh.write(".section .rodata\n.global sound_data\n.balign 4\nsound_data:\n.incbin \"%s\"\n"
                     ".section .note.GNU-stack,\"\",%%progbits\n" % os.path.join(out, "sound.bin"))
        parts, flags = [watch, data] + [os.path.join(ROOT, "port/gba", f) for f in ("sound.c", "music.c", "effects.c")], []
        sources = parts[:1] + parts[2:] + [os.path.join(ROOT, "port/gba/sound.h"), os.path.join(out, "sound.bin")]
    if newer(lib, *sources):
        run("gcc", "-O2", "-g", "-std=gnu11", "-Wall", "-Wextra", "-fPIC", "-shared", "-Iport/core", "-Iport/gba", "-I" + out,
            *flags, "-o", lib, *parts)
    return C.CDLL(lib)


class Side:
    def __init__(self, out, original):
        self.lib = library(out, original)
        self.events = np.frombuffer((C.c_uint8 * (65536 * 3)).in_dll(self.lib, "events"), np.uint8).reshape(-1, 3)
        self.count = C.c_int.in_dll(self.lib, "event_count")
        self.reg = [0] * 128
        self.reg[0x7D] = 0x4E

    def take(self):
        e = self.events[:self.count.value].tolist()
        self.count.value = 0
        return e


class Both:
    def __init__(self, region):
        with open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb") as fh:
            self.rom = fh.read()
        out = os.path.join(ROOT, "build/port/gba", region)
        os.makedirs(out, exist_ok=True)
        gba_sound.write(self.rom, out)
        self.a, self.b = Side(out, True), Side(out, False)
        self.steps, self.bad, self.kinds, self.last = 0, [], collections.Counter(), ()
        self.a.lib.apu_reset()
        self.b.lib.chip_reset()
        self.b.lib.apu_reset()
        self.ports = [0] * 4
        self.time = 0
        blocks = collections.defaultdict(list)
        for name, to, data in gba_sound.uploads(self.rom):
            blocks[name].append((to, data))
        self.uploads = {n: b"".join(struct.pack("<HH", len(d), to) + d for to, d in b) + bytes((0, 0, 0, 5))
                        for n, b in blocks.items()}
        self.what = ""
        self.ram = (C.c_uint8 * 65536).in_dll(self.a.lib, "apu_ram")
        self.world = False

    def begin(self, name):
        """The first upload, to the boot program."""
        self.world = name == "smw"
        self.a.lib.apu_run_to(C.c_uint64(5000))
        self.send(name)
        self.time = self.a.lib.next_step()
        self.take(first=True)

    def send(self, name):
        for s in (self.a, self.b):
            s.lib.upload(self.uploads[name])
        if C.c_int.in_dll(self.b.lib, "lost_answers").value:
            raise SystemExit("%s: the answer to an upload got lost, the game would hang" % name)

    def load(self, name, command=0xFF):
        """An upload later on: $FF to the running program, $F0 to the boot program."""
        self.write(1, command)
        for _ in range(40):
            if self.step(name):
                break
        else:
            raise SystemExit("no upload")
        self.ports = [0] * 4

    def write(self, port, value):
        self.ports[port] = value
        self.a.lib.apu_write(port, value)

    def step(self, upload=None):
        """One step on both sides.  Returns 1 if there was an upload."""
        now, done = self.time, 0
        self.time = self.a.lib.next_step()
        if self.time < 0:
            raise SystemExit("the original hangs")
        ea = self.a.take()
        for port in range(4):
            self.b.lib.set_port(port, self.ports[port])
        for what, port, v in ea:
            if what == ord("i"):
                self.b.lib.set_port(port, v)
        self.b.lib.sound_step(now)
        if not self.time:
            if upload is None:
                raise SystemExit("an upload that nobody asked for")
            self.send(upload)
            self.time, done = self.a.lib.next_step(), 1
            ea += self.a.take()
        self.take(ea)
        return done

    def take(self, ea=None, first=False):
        """Compare what happened."""
        result = []
        for s, e in ((self.a, ea if ea is not None else self.a.take()), (self.b, self.b.take())):
            on = off = 0
            for what, r, v in e:
                if what == ord("c"):
                    if r == KEY_ON:
                        on |= v
                    elif r == KEY_OFF:
                        off |= v
                    else:
                        s.reg[r] = v
            result.append((on, off, [s.lib.apu_read(p) for p in range(4)]))
        self.steps += 1
        a, b = result
        for n in range(8):                  # the exception, see above
            if self.world and not 1 <= self.ram[0xC1 + 2 * n] < 0x80:
                self.b.reg[n * 16 + 4:n * 16 + 8] = self.a.reg[n * 16 + 4:n * 16 + 8]
        diff = ["r%02X:%02X/%02X" % (r, self.a.reg[r], self.b.reg[r]) for r in range(128)
                if self.a.reg[r] != self.b.reg[r] and r & 15 not in (8, 9)]
        if a[2] != b[2]:
            diff.append("answers %s/%s" % (a[2], b[2]))
        if a[0] != b[0]:
            diff.append("on:%02X/%02X" % (a[0], b[0]))
        if a[1] != b[1] and not first:
            diff.append("off:%02X/%02X" % (a[1], b[1]))
        if diff:
            self.bad.append((self.steps, self.what, diff))

    def run(self, seconds):
        for _ in range(int(seconds * 500)):
            self.step()

    def ask(self, port, value, seconds):
        """A request the way the games make it: the number, then 0."""
        self.write(port, value)
        self.run(0.05)
        self.write(port, 0)
        self.run(seconds)


SONGS = {"boot": 2, "smb1": 24, "smb2": 24, "smb3_level": 24, "smb3_map": 24, "smw": 9, "smw_level": 29, "smw_ending": 4}


def songs(rom, name):
    """The numbers of the songs in an upload.  Their list ends where the first of them begins."""
    base = 0x1360 if name.startswith("smw") else 0xC000
    data = next(d for n, to, d in gba_sound.uploads(rom) if n == name and to == base)
    entries, first = [], 0xFFFF
    while len(entries) * 2 + base < first and len(entries) < SONGS[name]:
        entries.append(struct.unpack_from("<H", data, len(entries) * 2)[0])
        if entries[-1] >= base:
            first = min(first, entries[-1])
    return [n + 1 for n, a in enumerate(entries) if base <= a < base + len(data)]


def report(both, name, before):
    bad = both.bad[before[1]:]
    print("%-46s %7d steps, %s" % (name, both.steps - before[0], "all the same" if not bad else "%d DIFFERENT" % len(bad)), flush=True)
    for step, what, diff in bad[:4]:
        print("    step %d, %s: %s" % (step - before[0], what, " ".join(diff[:10])))
    return len(bad)


def everything(region, seconds, only):
    total = [0, 0]
    for name in SONGS:
        if only and only not in name:
            continue
        world = name.startswith("smw")

        def start():
            both = Both(region)
            both.begin("smw" if world else "boot")
            both.load("smw_samples" if world else "menu")
            if name not in ("boot", "smw"):
                both.load(name)
            return both

        def finish(both, title, before):
            total[0] += both.steps - before[0]
            total[1] += report(both, title, before)
        both = start()
        for n in songs(both.rom, name):
            before = both.steps, len(both.bad)
            both.what = "song $%02X" % n
            both.ask(2, n, seconds)
            finish(both, "%s, song $%02X" % (name, n), before)
        both = start()
        before = both.steps, len(both.bad)
        for port, last in ((0, 0x2A if world else 0x43), (3, 0x2A if world else 0x4E)):
            for n in range(1, last):
                if n % 8 == 1:
                    both.ask(2, 1 + n // 8 % 4, 0.3)
                both.what = "effect port %d $%02X" % (port, n)
                both.ask(port, n, 0.5 if n % 3 else 1.5)
        finish(both, name + ", effects over songs", before)
        before = both.steps, len(both.bad)
        for port, v, t in ((2, 1, 2), (1, 1, 0.2), (1, 1, 0.6), (1, 4, 0.1), (1, 4, 0.5), (1, 1, 0.1), (1, 4, 0.5), (1, 2, 3), (2, 2, 3),
                           (1, 3, 1), (1, 2, 1), (1, 0x10, 6), (2, 3, 2), (1, 0x20, 1), (1, 0x10, 1), (2, 0xF1, 1), (2, 0xF2, 1),
                           (0, 0x11, 1.5), (3, 1, 0.5), (0, 0x12, 1.5), (0, 0xFF, 6), (0, 5, 0.5), (2, 1, 4), (2, 0x80, 4),
                           (2, 4, 2), (2, 0xF0, 1), (2, 5, 2), (0, 3, 0.02), (1, 1, 0.02), (3, 5, 0.02), (3, 1, 2), (2, 2, 3)):
            if world and port == 2 and v > 0x80:
                continue
            both.what = "port %d $%02X" % (port, v)
            both.ask(port, v, t)
        finish(both, name + ", jump, wind, drums, pause, hurry, fade", before)
    print("%d steps, %d different" % tuple(total))
    return total[1]


def wander(region, rounds):
    """Any requests at any time, from game to game."""
    pick = random.Random(1)
    both = Both(region)
    both.begin("boot")
    world, bad, now = False, 0, "boot"
    for n in range(rounds):
        before = both.steps, len(both.bad)
        both.run(0.1)                           # an effect cut off in its first 30 ms would leave the original confused
        if pick.random() < 0.3:                 # to the other program
            both.load("boot" if world else "smw", 0xF0)
            world = both.world = not world
            now = "smw" if world else "boot"
        name = pick.choice(("smw_samples", "smw_level", "smw_ending") if world else ("menu", "smb1", "smb2", "smb3_level", "smb3_map"))
        both.load(name)
        now = name if name in SONGS else now    # the others are only samples
        for _ in range(60):
            port = pick.choice((0, 0, 1, 2, 3, 3))
            value = pick.randrange(1, 0x2B if world else (0x44, 0, 0, 0x4F)[port]) if port in (0, 3) else 1
            if (port, value) in ((3, 0x2B), (3, 0x13), (0, 6)) and not world:
                value = 1                       # there are no such effects: the original would play its own variables
            if port == 1 and not world:
                value = pick.choice((1, 4, 0x10, 0x20))
            elif port == 1:
                value = pick.randrange(1, 5)
            elif port == 2:
                value = pick.choice(songs(both.rom, now))
            if pick.random() < 0.1:
                value = {0: 0xFF, 2: pick.choice((0x80, 0x80 if world else pick.choice((0xF0, 0xF1, 0xF2, 0xF3))))}.get(port, value)
            both.what = "port %d $%02X" % (port, value)
            both.write(port, value)
            both.run(pick.choice((0.004, 0.02, 0.02)))
            both.write(port, 0)
            both.run(pick.choice((0.01, 0.02, 0.1, 1)))
        bad += report(both, "random requests, round %d" % (n + 1), before)
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--only", default="", help="only one upload: smb1, smb3_map, smw_level ...")
    ap.add_argument("--seconds", type=float, default=40, help="of each song")
    ap.add_argument("--random", type=int, default=0, metavar="ROUNDS")
    args = ap.parse_args()
    if args.random:
        raise SystemExit(bool(wander(args.region, args.random)))
    raise SystemExit(bool(everything(args.region, args.seconds, args.only)))


if __name__ == "__main__":
    main()
