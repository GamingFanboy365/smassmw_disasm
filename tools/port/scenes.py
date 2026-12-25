"""Endings, cutscenes, warps and two-player modes: the port and the emulator side by side.

    python3 -m tools.port.scenes usa                    every scene, four at a time
    python3 -m tools.port.scenes eur --only "smw ending" --save DIR

Each scene starts the game with the same buttons on both sides.  To get to an ending without
playing the whole game, a few bytes of memory are then changed on both sides, the same way the
game itself would set them; from there the game runs by itself.  Two-player scenes get
random buttons on both pads, or "with one controller" on the only one, which
both players then share.  Pictures and memory are compared as in tools.port.levels, and
a scene that is not the same is tried again a few frames later for the same reason.
"""

import argparse
import ctypes as C
import os
import random
import sys
import time
import traceback

import numpy as np

from tools.port.compare import SCRIPTS, TITLE, Pair, parse
from tools.port.fuzz import KEYS
from tools.port.levels import FEW, RETRIES, Pictures, nes1_levels, original_crashes, patch, start

RIGHT = "right*4 -*56 "                         # next game on the game-select screen
KEYS2 = [k for k in KEYS if k not in ("start", "select")]


PLAIN = False
ONE_PAD = "with one controller"


class Scene:
    """Runs a script on a pair.  A step that stops the port ends the scene."""

    def __init__(self, region, name, save, delay=0):
        self.region, self.name, self.save = region, name, save
        self.pair = Pair(region, render=True, options={"snes9x_overscan": "disabled"})
        if PLAIN:
            C.c_int.in_dll(self.pair.port.lib, "hand_check").value = 0
        if ONE_PAD in name:
            self.pair.unplug_second()
        self.pic = Pictures(self.pair, save, "%s-%s" % (region, name))
        self.f, self.shots, self.stop = 0, 0, ""
        self.rnd = random.Random(name)
        self.apart = self.began = 0
        self.dark, self.met = -9, []
        self.pair.emu.watch(0x7E0000, 0x7E1FFF, kind="x", brk=False)
        self.pair.emu.log_start(1 << 16)
        self.wait(delay)

    def poke(self, **bytes_):
        """poke(w100=0x1D): work RAM $0100 on both sides."""
        for a, v in bytes_.items():
            self.pair.emu.wram[int(a[1:], 16)] = self.pair.port.wram[int(a[1:], 16)] = v

    def peek(self, a):
        return self.pair.port.wram[a]

    def step(self, one="", two=""):
        if self.stop:
            return
        err = self.pair.step(one, two)
        if err:
            self.stop = ("the original crashes too: " if original_crashes(self.pair.emu, err, one) else "STOPPED: ") + err
            return
        self.pair.emu.log_array()
        self.meet()
        self.pic.look(self.f)
        self.f += 1

    def meet(self):
        """After a load that ended a frame early on one side, a frame counter or the random
        numbers stay one step apart, and with random buttons the games then go different ways.
        If both wait at the same place in the program and only a few bytes are different, copy the
        original's work RAM.  Counted, with the frame where the difference began and
        whether the screen was off around it (a load)."""
        if not self.name.startswith("smb3"):        # elsewhere it could act halfway through a load
            return
        pair = self.pair
        a, b, _ = pair.view["wram"]
        dark = pair.port.regs[0] & 0x80 or not pair.port.regs[0] & 15
        self.dark = self.f if dark else self.dark
        if pair.same(a, b):
            self.apart = 0
            return
        self.apart += 1
        if self.apart == 1:
            self.began = self.f
        e, c = pair.emu.regs(), pair.port.cpu
        if self.apart >= 8 and not dark and np.count_nonzero(a != b) <= 64 and e["s"] == c[4] \
                and abs(e["pbpc"] - c[6]) < 16:
            self.met.append("%d%s" % (self.began, "" if self.dark >= self.began - 2 else "!"))
            b[:] = a
            self.apart = 0

    def run(self, script, two=""):
        for k in parse(script):
            self.step(k, two)

    def shot(self):
        if not self.stop:
            self.shots += 1
            self.pic.write("shot%02d" % self.shots)

    def wait(self, frames, every=0, press=""):
        """Let it run; `press` is tapped every second."""
        for n in range(frames):
            self.step(press if n % 60 < 3 else "")
            if every and n % every == every - 1:
                self.shot()

    def random(self, frames, two=True, keys=KEYS2, keep=None):
        """Random buttons on both pads.  `keep` is called before each frame."""
        a = b = ""
        na = nb = 0
        for n in range(frames):
            if n == na:
                a, na = self.rnd.choice(keys), n + self.rnd.choice((3, 8, 20, 45))
            if n == nb:
                b, nb = self.rnd.choice(keys), n + self.rnd.choice((3, 8, 20, 45))
            if keep:
                keep(n)
            self.step(a, b if two else "")
            if n % 600 == 599:
                self.shot()


# ---------------------------------------------------------------- SMB1 and The Lost Levels
def castle(game, world, area, page, frames):
    """The end of a castle, from the axe on."""
    def go(s):
        want = "world %d area %d:" % (world, area)
        level = next(v for n, v in nes1_levels(s.pair.emu.rom, game) if n.startswith(want))
        hold = patch(s.pair, s.region, game, level)
        seq = parse(SCRIPTS[game])
        last = max(i for i, k in enumerate(seq) if k == "start")
        hold = {"w%X" % a: v for a, v in hold.items()}
        for i, k in enumerate(seq[:last + 60]):
            if i > last - 40:
                s.poke(**hold)
            s.step(k)
        s.wait(60)
        s.poke(w772=0, w773=0, w75B=page)       # set the area up again from this page, as after losing a life
        for _ in range(600):
            s.step()
            if s.peek(0x772) == 3:
                break
        y = s.peek(0x237)
        while s.peek(0x237) == y and not s.stop:    # the entrance places Mario first
            s.step()
        s.poke(w219=0xCC, w237=0x60)            # Mario above the axe: he falls on it
        for _ in range(200):
            s.step()
            if s.peek(0x770) == 2:
                break
        else:
            s.stop = s.stop or "Mario missed the axe"
        s.shot()
        s.wait(frames, every=300)
    return go


def flagpole(game, digit):
    """The end of World 1-1: the flag, the walk to the castle, the points for the time and fireworks.
    digit: the last one of the clock and of the coins, which decides about the fireworks."""
    def go(s):
        before, enter, _ = start(game)
        for k in before + enter:
            s.step(k)
        s.wait(60)
        for _ in range(3000):
            if s.peek(0x772) == 3 and s.peek(0x0F) == 8:
                s.poke(w237=0x30, wA0=0, w7AE=8)    # through the air, and enemies do nothing
            s.step("right+b" if s.peek(0x772) == 3 else "")
            if s.peek(0x0F) == 4 or s.stop:
                break
        else:
            s.stop = "Mario missed the flagpole"
        s.shot()
        s.poke(w7E9=0, w7EA=3, w7EB=digit, w7DF=digit)
        s.wait(900, every=150)
        if s.peek(0x760) == 0:
            s.stop = s.stop or "the level did not end"
    return go


def two_players(game):
    """Both players take turns: they lose lives until the game is over."""
    def go(s):
        seq = parse(SCRIPTS[game])
        last = max(i for i, k in enumerate(seq) if k == "start")
        for k in seq[:last - 40]:
            s.step(k)
        s.poke(w77A=1)                          # the second line of the title menu
        s.run("-*37 start*4 -*300")
        s.shot()
        s.random(5400)
        s.random(1200, keys=KEYS)
    return go


# ---------------------------------------------------------------- SMB2
def smb2(level, exit_, frames):
    def go(s):
        before, enter, _ = start("smb2")
        for k in before + enter:
            s.step(k)
        s.wait(300)
        s.shot()
        if level is not None:
            s.poke(w533=level, w4E8=level)
        s.poke(w4ED=exit_)
        s.wait(frames, every=600, press="a" if exit_ != 3 or level is None else "")
    return go


def smb2_subspace(s):
    """Through the first door of 1-1, then into Subspace and back as the potion's door does it: $0628 becomes 2, then 0.
    Subspace is the same screen mirrored, with the fixed colour taken away from BG1."""
    before, enter, _ = start("smb2")
    for k in before + enter:
        s.step(k)
    s.wait(300)
    for _ in range(60):
        if s.peek(0xEB):                        # in the area that scrolls sideways
            break
        s.run("right*8 -*4 up*4 -*30")
    s.wait(200)
    s.run("right*100 -*30")
    s.shot()
    s.poke(w628=2)
    s.wait(200)
    s.shot()
    s.random(400, two=False)
    s.shot()
    s.poke(w628=0)
    s.wait(300)
    s.shot()


# ---------------------------------------------------------------- SMB3
def smb3_title(s):
    seq = parse(SCRIPTS["smb3"])
    presses = [i for i, k in enumerate(seq) if k == "start" and seq[i - 1] != "start"]
    return seq, presses


def smb3_ending(frames):
    """What the game does after the last castle: it leaves the level with $078E set.

    The hidden title menu starts the ending too, but with the screen on.  The console ignores
    writes to video memory while it draws, so the first picture is garbage there; the port accepts
    them and shows the castle (docs/ports.md)."""
    def go(s):
        s.run(TITLE + RIGHT * 3 + "start*4 -*176 start*4 -*120 start*4 -*900 start*4 -*600")
        s.run("right*8 -*50 up*8 -*50 a*4 -*300")       # into World 1-1
        s.shot()
        s.poke(w78E=1, w14=1)
        s.wait(frames, every=300)
        s.run("start*4 -*600")
        s.shot()
    return go


def smb3_players(count, frames):
    """count: the line of the title menu (1 = two players, 2 = battle game)."""
    def go(s):
        s.run(TITLE + RIGHT * 3 + "start*4 -*176 start*4 -*120 start*4 -*900")
        s.poke(w72B=count)
        s.run("-*20 start*4 -*600")
        s.shot()
        if count == 2:
            s.random(frames, keys=KEYS)
            return
        s.run("right*8 -*50 up*8 -*50 a*4 -*200")       # into World 1-1
        s.random(frames, keys=KEYS2 + ["a", "a"])
    return go


def smb3_dies(s):
    """Alone, killed by the first enemy, twice: back to the map each time."""
    s.run(SCRIPTS["smb3"].split("up*")[0])
    for _ in range(2):
        s.run("up*8 -*60 a*4 -*400")
        s.shot()
        s.run("right*500 -*400")
        s.shot()


# ---------------------------------------------------------------- SMW
def smw(frames, press="", every=600, **bytes_):
    """From the overworld to another game mode."""
    def go(s):
        s.run(SCRIPTS["smw"].split("right*60")[0])
        s.shot()
        s.poke(**bytes_)
        s.wait(frames, every=every, press=press)
    return go


def smw_two(s):
    seq = parse(SCRIPTS["smw"].split("right*60")[0])
    for k in seq:
        if s.peek(0x100) == 0x0A and s.peek(0x1FF00) == 10:
            break
        s.step(k)
    s.run("-*30 down*4 -*30 start*4 -*500")
    s.shot()
    s.random(6000, keys=KEYS2 + ["a", "b"] * 2)


def scenes():
    out = {}
    for w, a, page in ((1, 4, 8), (2, 4, 8), (3, 3, 8), (4, 4, 10), (5, 3, 8), (6, 3, 8), (7, 4, 12)):
        out["smb1 castle %d" % w] = castle("smb1", w, a, page, 1500)
    out["smb1 ending"] = castle("smb1", 8, 3, 18, 5000)
    for d in (1, 3, 6, 8):
        out["smb1 flagpole %d" % d] = flagpole("smb1", d)
        out["smbll flagpole %d" % d] = flagpole("smbll", d)
    out["smb1 two players"] = two_players("smb1")
    for w, a, page in ((1, 4, 8), (2, 3, 8), (3, 4, 10), (4, 3, 12), (5, 4, 12), (6, 4, 12), (7, 3, 14), (10, 4, 10)):
        out["smbll castle %s" % "123456789A"[w - 1]] = castle("smbll", w, a, page, 1500)
    out["smbll ending"] = castle("smbll", 8, 3, 24, 6000)
    out["smbll ending of World D"] = castle("smbll", 13, 3, 14, 6000)
    out["smbll two players"] = two_players("smbll")
    out["smb2 ending"] = smb2(0x13, 3, 9000)
    out["smb2 level end"] = smb2(None, 3, 2400)
    out["smb2 warp"] = smb2(None, 4, 2400)
    out["smb2 game over"] = smb2(None, 2, 1800)
    out["smb2 subspace"] = smb2_subspace
    out["smb3 ending"] = smb3_ending(8000)
    out["smb3 lost lives"] = smb3_dies
    out["smb3 two players"] = smb3_players(1, 6000)
    out["smb3 battle game"] = smb3_players(2, 6000)
    for n in range(1, 8):
        out["smw cutscene %d" % n] = smw(3000, w100=0x18, w13C6=n)
    out["smw ending"] = smw(16000, w100=0x1C, w13C6=8)
    out["smw before the ending"] = smw(6000, w100=0x18, w13C6=8)
    out["smw game over"] = smw(1500, every=150, w100=0x16, w143B=0x14, w143C=0xC0, w143D=0xFF, wDBE=0xFF, wDB4=0xFF)
    out["smw two players"] = smw_two
    for g in ("smb1", "smbll", "smb3", "smw"):
        out["%s two players %s" % (g, ONE_PAD)] = out[g + " two players"]
    out["smb3 battle game " + ONE_PAD] = smb3_players(2, 1200)     # not to be had: it buzzes
    return out


def one(region, name, go, save, t):
    """Try number t of a scene.  Returns 0 (done), 1 (try again) or 2 (the port stopped)."""
    s = Scene(region, name, save, t * 7)
    go(s)
    p, note = s.pic, s.stop or s.pic.note()
    differs = not s.stop and (p.wrong > FEW or p.tail > 60)
    if differs and t < RETRIES and not PLAIN:
        return 1
    stopped = bool(s.stop) and "original" not in s.stop
    word = "STOP " if stopped else "crash" if s.stop else "LOOK " if differs else "few  " if p.wrong else "ok   "
    print("%s %s %s: %d pictures, %d different%s, %d not in step%s; slips: %s" % (
        word, region, name, s.f, p.wrong, " (first at %s)" % p.first if p.wrong else "", p.apart,
        "".join("; " + x for x in (note, "try %d" % (t + 1) if t else "") if x),
        " ".join(s.pair.slips) or "none") + ("; put back in step: " + " ".join(s.met) if s.met else ""))
    return 2 if stopped else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--only", help="only scenes whose name contains one of these, separated by commas")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--save", metavar="DIR", help="save pictures on the way, original and port side by side")
    ap.add_argument("--plain", action="store_true", help="as in the game: hand-written routines in their own time. "
                    "Some pictures differ then; this is about scenes that stop")
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args()
    global PLAIN
    PLAIN = args.plain
    todo = [(n, go) for n, go in scenes().items() if not args.only or any(o in n for o in args.only.split(","))]
    if args.list:
        print("\n".join(n for n, _ in todo))
        return
    began, bad, running = time.time(), 0, 0
    for name, go in todo + [(None, None)] * args.jobs:
        while running and (running >= args.jobs or name is None):
            bad += os.wait()[1] != 0
            running -= 1
        if name is None:
            continue
        running += 1
        if os.fork():
            continue
        for t in range(RETRIES + 1):            # one emulator per process
            if os.fork() == 0:
                code = 3
                try:
                    code = one(args.region, name, go, args.save, t)
                except BaseException:
                    traceback.print_exc()
                finally:
                    sys.stdout.flush()
                    os._exit(code)
            code = os.wait()[1] >> 8
            if code != 1:                       # 1: not the same, worth another try
                break
        os._exit(code > 1)
    print("%s: %d scenes, %d stopped or failed (%.0f s)" % (args.region, len(todo), bad, time.time() - began))
    sys.exit(bad > 0)


if __name__ == "__main__":
    main()
