"""Menus, castle scenes, endings and other modes for tools.port.hand --modes.

Each case is one of the scenes of tools.port.scenes, or a script of its own, played on the port alone
with a few bytes of memory changed on the way: the other player, another world, a small or
big player, the other ending.
"""

import os
import random
import re
import types

from tools.port import scenes
from tools.port.compare import ROOT, SCRIPTS, parse
from tools.port.levels import at, nes1_levels, patch

MENU = ("", "", "start", "select", "select", "up", "up", "down", "down", "a", "b")
TITLE = ("", "", "", "select", "up", "down", "a", "b", "a+b+l+r", "a+l+r", "left")
PLAY = ("right", "right+y", "right+y+b", "right+b", "", "left", "down", "b", "y")


class Stage:
    """What the scenes need: the port alone, with the check of tools.port.hand."""

    def __init__(self, run, region, name):
        rom = bytearray(run.port.rom)
        self.run_, self.region, self.name, self.stop = run, region, name, ""
        self.pair = types.SimpleNamespace(port=run.port, emu=types.SimpleNamespace(rom=rom))
        self.rnd, self.hook = random.Random(name), None

    def poke(self, **bytes_):
        for a, v in bytes_.items():
            self.run_.port.wram[int(a[1:], 16)] = v

    def save_ram(self, a, v):
        self.run_.port.sram[a] = v

    def peek(self, a):
        return self.run_.port.wram[a]

    def step(self, one="", two=""):
        if not self.stop:
            if self.hook:
                self.hook(self)
            self.stop = self.run_.step(one, two) or ""

    def shot(self):
        pass

    run = scenes.Scene.run
    wait = scenes.Scene.wait
    random = scenes.Scene.random


def castle(game, world, area, page, frames, as_world=None, start=False, ending=None, small=False, **pokes):
    """The end of a castle; as_world: with the scene of another world."""
    def go(s):
        if ending is not None:
            s.save_ram(0x0F, ending)

        def hook(s):
            if s.peek(0x770) == 2 and s.peek(0x772) >= 1:
                s.hook = None
                s.poke(**pokes)
                if small:
                    s.poke(w754=1, w756=0)
                if as_world is not None:
                    s.poke(w75F=as_world)
        s.hook = hook
        scenes.castle(game, world, area, page, frames)(s)
        if start:
            s.wait(600, press="start")
    return go


def tap(s, keys, frames, keep=None, two=False):
    """Random buttons, each for a moment."""
    n = 0
    while n < frames and not s.stop:
        a, b, hold = s.rnd.choice(keys), s.rnd.choice(keys) if two else "", s.rnd.choice((2, 4, 9, 24))
        for _ in range(hold):
            if keep:
                keep(s)
            s.step(a, b)
        n += hold


def to_title(s, game):
    """Up to the title screen, before Start is pressed there."""
    for n, k in enumerate(parse(SCRIPTS[game])):
        s.step(k)
        if n > 600 and s.peek(0x770) == 0 and s.peek(0x772) == 3:
            break
    s.wait(10)


def title(game, idle=0, flags=(), start=False, **pokes):
    """Random buttons on the title screen."""
    def go(s):
        to_title(s, game)
        for a, v in flags:
            s.save_ram(a, v)
        s.poke(**pokes)
        s.wait(idle)
        tap(s, TITLE + ("start",) * 2 * start, 2500, two=True)
    return go


def into_level(s, game):
    for k in parse(SCRIPTS[game]):
        s.step(k)
    s.wait(200)


def pauses(game, choose=("", "up", "down", "select", "select"), **pokes):
    """Pause, move in the menu, and go on; at last save and quit."""
    def go(s):
        into_level(s, game)
        s.poke(**pokes)
        for n in range(12):
            tap(s, PLAY, 60)
            s.wait(20)
            s.run("start*4")
            s.wait(40)
            tap(s, choose, 90, two=True)
            s.poke(wB77=n % 3 == 1 or 2 * (n == 11), **pokes)
            s.wait(5)
            s.step("start", "start")
            s.wait(90)
    return go


def ending_menu(game, kind, **pokes):
    """The menu after an ending."""
    def go(s):
        for n in range(4):
            if n == 0:
                into_level(s, game)
            s.poke(w770=2, w772=13, w1680=kind, wEC4=1, w75F=7 + n % 2, **pokes)
            s.wait(60)
            s.poke(w1680=kind)
            tap(s, MENU[4:], 90, two=True)
            s.poke(wB77=n % 3)
            s.wait(5)
            s.step("start", "start")
            s.wait(300)
            if s.peek(0x770) != 1:
                s.poke(w770=1, w772=0)
                s.wait(400)
    return go


def lives(game, times=3, over=0, frames=700, keys=MENU, **pokes):
    """The player loses a life, or the game: `over` times in a row."""
    def go(s):
        into_level(s, game)
        for n in range(times):
            pokes_now = {k: v[n % len(v)] if isinstance(v, tuple) else v for k, v in pokes.items()}
            s.poke(**pokes_now)
            if over:
                s.poke(w75A=0)
            s.poke(w0F=6)
            if over:
                s.wait(500)
            tap(s, keys, frames, two=True)
    return go


def part(game, world, area, page, frames=900, **pokes):
    """Plays a level from some page on; world 0: an area that only a pipe or vine leads to."""
    def go(s):
        want = "world %d area %d:" % (world, area) if world else "area %02X" % area
        level = next(v for n, v in nes1_levels(s.pair.emu.rom, game) if n.startswith(want))
        hold = patch(s.pair, s.region, game, level)
        seq = parse(SCRIPTS[game])
        last = max(i for i, k in enumerate(seq) if k == "start")
        for i, k in enumerate(seq[:last + 60]):
            if i > last - 40:
                s.poke(**{"w%X" % a: v for a, v in hold.items()})
            s.step(k)
        s.wait(60)
        s.poke(w772=0, w773=0, w75B=page, **pokes)
        s.wait(200)
        tap(s, PLAY, frames, keep=lambda s: s.poke(w7AF=9, w75E=99))
    return go


def address(region, label):
    with open(os.path.join(ROOT, "build", "port", region, "labels.h")) as fh:
        return int(re.search(r"#define AT_%s (\w+)" % label, fh.read())[1], 16)


def warp_text(game, w, a, p, **pokes):
    """The end of a level, where a warp zone stands in for the flagpole."""
    def go(s):
        rom = memoryview(s.pair.port.rom).cast("B")

        def hook(s):
            if s.peek(0x772) == 3 or s.peek(0x773):
                s.poke(**pokes)
            if s.peek(0xFC) not in (4, 0x0E):
                return
            k = at(s.peek(0xFC) << 16 | s.peek(0xFB) << 8 | s.peek(0xFA))
            while rom[k] != 0xFD:
                if rom[k] & 15 == 13 and rom[k + 1] & 0x7F == 0x41:         # the flagpole
                    rom[k + 1] += 4
                k += 3 if rom[k] & 15 == 15 else 2
        s.hook = hook
        part(game, w, a, p)(s)
    return go


def demo(game, **pokes):
    """Without a chosen file the title screen shows a demo."""
    def go(s):
        def hook(s):
            if s.peek(0x770) == 0:
                s.poke(w1FB05=0xFF, w1FB06=0xFF, **pokes)
        s.hook = hook
        to_title(s, game)
        s.wait(6000)
        tap(s, TITLE, 400)
    return go


# Areas with colours or music of their own, and a few others.
LOOKS = {"smb1": (0, 9, 0x0C, 0x19, 0x1A, 0x1B, 0x21, 1, 5), "smbll": (0x17, 0x26, 0x37, 0x39, 0x3B, 0x3D, 7, 1, 5)}


def looks(game):
    """The same place as another area, in other worlds, with the entrances and scores of other levels."""
    def go(s):
        into_level(s, game)
        for n in range(16):
            area, clouds, world = LOOKS[game][n % 9], s.rnd.randrange(4) == 0, s.rnd.choice((0, 2, 3, 4, 9))
            s.poke(wDB=area, wF26=n % 5, w743=clouds, w710=s.rnd.randrange(8), w75F=world,
                   wE65=0 if n % 4 else area, w254=n % 5 == 4, wEDF=0,
                   w96=n % 6 == 1, w2F8=n % 2, w753=n // 2 % 2)
            s.poke(w758=n % 3 == 0, w752=s.rnd.randrange(3))
            first = n % 2 and s.peek(0x772) == 3
            if first:
                s.poke(w772=2)                          # enter again as it is
            s.wait(60)
            for k in range(6):
                s.poke(w7CE=9, w7CF=9, w7D0=9, w7D1=9, w7D2=9, w7D3=9, w7D4=9, w7D5=9, w149=1 + k, w148=9)
                tap(s, PLAY, 30)
                s.poke(wDB=area, wF26=n % 5, w75E=99)
            if n % 4 == 3:
                s.poke(w772=0, w773=0, w75F=world)
                s.wait(200)
    return go


def loops(game, w, a, p):
    """A castle whose repeating parts send the player back, whatever the way."""
    def go(s):
        g = game.upper() + "_"
        rom = bytes(s.pair.port.rom)
        world, page = (at(address(s.region, g + n)) for n in ("LoopCmdWorld", "LoopCmdPage"))

        def hook(s):
            if s.peek(0x770) == 1 and s.peek(0x772) == 3 and s.rnd.random() < .05:
                n = s.rnd.randrange(page - world)
                times = rom[at(address(s.region, g + "LoopCmdCount")) + n] if game == "smbll" else 3
                s.poke(w745=1, w726=0, w75F=rom[world + n], w725=rom[page + n], w6DA=times - 1, w6D9=0)
        s.hook = hook
        part(game, w, a, p, 600)(s)
    return go


def cases(game):
    """Name and what to do."""
    out = {n: go for n, go in scenes.scenes().items() if n.startswith(game + " ")}
    smb1 = game == "smb1"
    luigi = {"w753": 1, "w77A": 1}
    where = (1, 4, 8) if smb1 else (1, 4, 8)
    for w in range(13):
        if w != 7 and (w < 9 or not smb1):
            out["%s scene of world %d, Luigi" % (game, w + 1)] = castle(game, *where, 1300, as_world=w,
                                                                    small=w % 2, **luigi)
    last = (8, 3, 18) if smb1 else (8, 3, 24)
    out[game + " ending, Luigi, small"] = castle(game, *last, 3600, start=True, small=True, **luigi)
    out[game + " ending, second quest"] = castle(game, *last, 3600, start=True, w7FC=1)
    for kind in (0, 1):
        for w in (7, 8, 12):
            out["%s ending %d in world %d" % (game, kind, w + 1)] = castle(
                game, *last, 3600, as_world=w if smb1 or w != 8 else None, start=True, ending=kind,
                small=w == 8, **(luigi if w == 7 else {}))
    two = {"w77A": 1, "w761": 2}
    out[game + " title"] = title(game)
    out[game + " title, demo"] = title(game, idle=3800)
    out[game + " title, other demo"] = title(game, idle=3800, w7FB=1)
    out[game + " title, start"] = title(game, start=True)
    out[game + " title, file of two players"] = title(game, idle=900, w1FB06=1, w1FB05=0)
    out[game + " title, flag 2"] = title(game, idle=600, start=True, flags=((0x1FF2, 1),))
    out[game + " title, flag 6"] = title(game, start=True, flags=((0x1FF6, 1),))
    out[game + " pauses"] = pauses(game)
    out[game + " pauses, two players"] = pauses(game, **two)
    for kind in (1, 4, 0x10):
        out["%s menu after ending %d" % (game, kind)] = ending_menu(game, kind)
        out["%s menu after ending %d, two players" % (game, kind)] = ending_menu(game, kind, **two)
    out[game + " lives"] = lives(game, 5, w75A=(3, 12, 120, 9, 100), w7FC=(0, 1), w71A=(3, 7, 9), w75C=(0, 1, 2, 3))
    out[game + " lives, two players"] = lives(game, 5, w761=(2, 0, 200), w77A=1, w7FC=(0, 1), w781=1, wE4F=(0, 1))
    out[game + " time up"] = lives(game, 4, w759=1, w77A=(0, 1, 1, 1), w761=(2, 2, 255), w753=(0, 0, 1), w781=(0, 1))
    out[game + " worlds"] = lives(game, 13, frames=300, w75F=tuple(range(9 if smb1 else 13)), w75C=(0, 1),
                                  w7FB=(0, 0, 1), w76A=(0, 0, 1))
    out[game + " game over"] = lives(game, 3, over=1)
    out[game + " game over, two players"] = lives(game, 4, over=1, w77A=1, w761=(2, 2, 255), w753=(0, 1))
    out[game + " game over, two players without lives"] = lives(game, 2, over=1, w77A=1, w761=255)
    out[game + " game over in world 9"] = lives(game, 2, over=1, w75F=8)
    out[game + " file"] = lives(game, 2, over=1, wF03=1)
    for w, a, p in ((1, 2, 9), (4, 2, 4), (4, 2, 10), (4, 4, 2), (7, 4, 1), (7, 4, 6), (8, 3, 5), (2, 2, 3),
                    (5, 1, 3)) if smb1 else \
            ((1, 2, 8), (3, 0, 8), (5, 2, 6), (3, 4, 2), (6, 4, 1), (6, 4, 5), (8, 3, 5), (3, 2, 2), (9, 1, 1)):
        out["%s world %d area %d from page %d" % (game, w, a, p)] = part(game, w, a, p)
    for n, (world, second, water) in enumerate(((1, 0, 0), (0, 0, 1), (2, 0, 1), (4, 0, 1), (4, 0, 0), (6, 0, 1), (3, 1, 1))):
        out["%s warp zone %d" % (game, n)] = warp_text(game, 1, 0, 10 if smb1 else 9, w75F=world, w7FB=second,
                                                            **({} if smb1 else {"w5C": water}))
    if smb1:                                    # Mario's own world is no place for this object
        del out["smb1 warp zone 1"]
    out[game + " title, game's own demo"] = demo(game)
    out[game + " title, second demo"] = demo(game, w7FB=1)
    if not smb1:
        out["smbll title, start after a world"] = title(game, start=True, wF03=1)
        out["smbll World 9 without a warp"] = castle(game, *where, 1300, as_world=7, wF2B=1)
    out[game + " looks"] = looks(game)
    out[game + " other looks"] = looks(game)
    for w, a, p in ((4, 4, 2), (7, 4, 1)) if smb1 else ((3, 4, 2), (6, 4, 1)):
        out["%s loops in world %d" % (game, w)] = loops(game, w, a, p)
    return out


def play(run, region, name, go):
    s = Stage(run, region, name)
    go(s)
    return s.stop
