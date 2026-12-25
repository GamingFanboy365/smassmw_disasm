"""Endings, flagpoles, menus and random play on the GBA build and the desktop build.

    python3 -m tools.port.gba_scenes usa --only smb1              compare all pictures, four scenes at a time
    python3 -m tools.port.gba_scenes usa --only "smb1 pause" --view --save DIR

The scenes are those of tools.port.scenes, pauses and Save & Quit.  The pictures are compared as in
tools.port.gba_levels; --hurry leaves out up to two pictures in a row, as real play does; --view shows the build's own view instead and saves one picture every 30 frames.
"""

import argparse
import collections
import ctypes as C
import multiprocessing
import os
import random
import types

import numpy as np

from tools.port import scenes
from tools.port.compare import PAD, ROOT, SCRIPTS, Port, parse
from tools.port.gba import quiet_library
from tools.port.gba_levels import FRAME, Gba, TOPS, differences, same_ram, save_picture


READY = None
HURRY = False


class GbaScene(scenes.Scene):
    def __init__(self, region, name, save, own_view):
        self.region, self.name, self.save, self.own_view = region, name, save, own_view
        self.gba = READY                        # a process of its own for each scene, forked before the start
        os.environ["PORT_LIB"] = quiet_library(region, self.gba.out)
        with open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb") as fh:
            self.rom = fh.read()
        self.port = Port(region, self.rom)
        self.before = np.frombuffer(self.port.rom, np.uint8).copy()
        self.pair = types.SimpleNamespace(port=self.port, emu=types.SimpleNamespace(rom=bytearray(self.rom)))
        self.one_pad = scenes.ONE_PAD in name
        C.c_int.in_dll(self.port.lib, "snes_one_pad").value = self.one_pad
        self.frame = np.ctypeslib.as_array((C.c_uint16 * (240 * 256)).in_dll(self.port.lib, "ppu_frame")).reshape(240, 256)
        self.f, self.shots, self.stop = 0, 0, ""
        self.rnd = random.Random(name)
        self.rnd2, self.leave = random.Random(1), 0
        self.count, self.bad, self.cost, self.worst = collections.Counter(), [], [], 0

    def poke(self, **bytes_):
        for a, v in bytes_.items():
            self.port.wram[int(a[1:], 16)] = v
            self.gba.lib.gba_write8(self.gba.sym["wram"] + int(a[1:], 16), v)

    def step(self, one="", two=""):
        if self.stop:
            return
        if not self.f:                          # the level table, if levels.patch has changed it
            now = np.frombuffer(self.port.rom, np.uint8)
            for a in np.nonzero(now != self.before)[0]:
                self.gba.lib.gba_change_rom(int(self.gba.sym["rom_image"] + a), int(now[a]))
        pad, pad2 = (sum(PAD[b] for b in x.split("+") if b) for x in (one, two))
        top = None if self.own_view else TOPS[self.f % 3]
        if HURRY:
            if not self.own_view:
                top = TOPS[self.f // 200 % 3]       # in play it doesn't jump either
            if not self.leave:
                self.leave = self.rnd2.choice((1, 2, 3, 3))
            self.leave -= 1
            pad_bits = (self.leave > 0) << 29
        else:
            pad_bits = 0
        self.gba.view(top)
        err, err2 = self.port.step(pad, pad2), self.gba.step(pad | pad2 >> 4 << 16 | self.one_pad << 28 | pad_bits)
        if err or err2:
            self.stop = "STOPPED: %s / %s" % ((err or "").split("\n")[0], (err2 or "").split("\n")[0])
            return
        self.f += 1
        if pad_bits:
            return
        lit = not self.port.regs[0] & 0x80 and self.port.regs[0] & 15
        if lit:
            self.cost.append(self.gba.times())
        if self.own_view:
            if self.save and lit and self.f % 30 == 0:
                save_picture(self.gba.px, os.path.join(self.save, "%s_%05d.png" % (self.name.replace(" ", "_"), self.f)))
            return
        if self.f <= 30:                        # black; mGBA keeps showing one white line from before
            return
        want = self.frame[top:top + 160, 8:248]
        wrong = differences(want, self.gba.px)
        self.count["same" if not wrong else "small" if wrong <= 64 else "different"] += 1
        blocky = self.port.regs[6] > 15 and self.port.regs[6] & 7
        self.count["blocky"] += bool(wrong and blocky)
        if wrong and not blocky:
            self.bad.append((self.f, wrong))
            if self.save and wrong > self.worst * 1.2:
                self.worst = wrong
                save_picture(self.gba.px, os.path.join(self.save, self.name.replace(" ", "_") + ".png"), want)

    def shot(self):
        pass


def pause(game):
    """Opens and closes the pause menu while playing, and moves through it."""
    def go(s):
        seq = parse(SCRIPTS[game])
        last = max(i for i, k in enumerate(seq) if k == "start")
        for k in seq[:last + 400]:
            s.step(k)
        for n in range(6):
            s.random(100, two=False)
            s.run("start*4 -*40 down*4 -*20 down*4 -*20 up*4 -*10 up*4 -*20 a*4 -*60")
        s.run("start*4 -*40 down*4 -*20 a*4 -*60 start*4 -*40 down*4 -*20 down*4 -*20 a*4 -*600")
    return go


def game_over(game):
    def go(s):
        seq = parse(SCRIPTS[game])
        last = max(i for i, k in enumerate(seq) if k == "start")
        for k in seq[:last + 400]:
            s.step(k)
        s.poke(w75A=0)                          # the last life
        s.poke(w237=0xF0)
        s.wait(900)
        s.run("down*4 -*30 down*4 -*30 up*4 -*30 a*4 -*400")
    return go


def quit_game(script):
    """Save & Quit, back to the title screen and its demo."""
    def go(s):
        seq = parse(SCRIPTS[script])
        last = max(i for i, k in enumerate(seq) if k == "start")
        for k in seq[:last + 400]:
            s.step(k)
        was = s.port.wram[0x1ff00]
        s.run("start*4 -*60 down*4 -*30 down*4 -*30 start*4 -*900")
        if not was or s.port.wram[0x1ff00]:
            s.stop = s.stop or "did not quit: game %d, now %d" % (was, s.port.wram[0x1ff00])
    return go


def one(job):
    region, name, save, own_view = job
    s = GbaScene(region, name, save, own_view)
    ALL[name](s)
    return name, s.f, s.count, s.bad, s.cost, s.stop or s.gba.trouble() or ("" if same_ram(s.gba, s.port) else "WORK RAM DIFFERS")


ALL = scenes.scenes()
for g in ("smb1", "smbll"):
    ALL[g + " game over"] = game_over(g)
for g in ("smb1", "smbll", "smb2", "smb3", "smw"):
    ALL[g + " pause"] = pause(g)
for g in ("smb1", "smbll", "smb2", "smb3"):
    ALL[g + " quit"] = quit_game("smb2-level" if g == "smb2" else g)     # script "smb2" ends in the pause menu


def main():
    global READY, HURRY
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--only", required=True, help="scenes whose name contains one of these, separated by commas")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--hurry", action="store_true", help="leave out some of the pictures")
    ap.add_argument("--view", action="store_true", help="the build's own view; pictures are not compared")
    ap.add_argument("--save", help="folder for pictures")
    args = ap.parse_args()
    HURRY = args.hurry
    if args.save:
        os.makedirs(args.save, exist_ok=True)
    READY = Gba(args.region)
    quiet_library(args.region, READY.out)
    todo = [(args.region, n, args.save, args.view) for n in ALL if any(o in n for o in args.only.split(","))]
    costs = []
    with multiprocessing.get_context("fork").Pool(args.jobs, maxtasksperchild=1) as pool:
        for name, frames, count, bad, cost, note in pool.imap(one, todo, chunksize=1):
            costs += cost
            print("%-26s %5d frames; same %d, up to 64 pixels %d, more %d (blocky %d)  %s %s" % (
                name, frames, count["same"], count["small"], count["different"], count["blocky"],
                " ".join("%d:%d" % x for x in sorted(bad, key=lambda x: -x[1])[:5]), note), flush=True)
    c = np.array(costs) / FRAME * 100
    print("game and hardware layer %.0f%%, picture %.0f%% of a GBA frame on average" % tuple(c.mean(0)))


if __name__ == "__main__":
    main()
