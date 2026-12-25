"""Play every level on the GBA build and on the desktop build and compare their pictures.

    python3 -m tools.port.gba_levels usa smb1               every level, four at a time
    python3 -m tools.port.gba_levels usa smb1 --only "world 1" --save DIR
    python3 -m tools.port.gba_levels usa smw --view --slowest 20        which levels are too slow
    python3 -m tools.port.gba_levels usa smw --view --only "level 1C7" --profile 30     and where the time goes

Both get the same random buttons.  The levels are chosen as in tools.port.levels.  The GBA
shows 160 of the 224 rows; the test moves its view between three fixed places, so that in three frames
every row was compared.  With --view the GBA build chooses the view, as in the game,
and --save keeps its pictures instead.  Work RAM must be the same at the end.
"""

import argparse
import collections
import ctypes as C
import multiprocessing
import os
import random
import sys
import types

import numpy as np

from tools.port import levels
from tools.port.compare import PAD, ROOT, SOUND, Port
from tools.port.fuzz import KEYS
from tools.port.gba import FRAME, build, newer, quiet_library, run, show_profile

TOPS = (64, 0, 32)
SHADE = 3                                       # of 31 steps from dark to light
READY = None


class Gba:
    def __init__(self, region):
        self.out, rom, self.names, sym = build(region, [])
        self.sym = {k: int(v, 16) for k, v in sym.items()}
        lib, source = os.path.join(self.out, "libemulate.so"), os.path.join(ROOT, "port/gba/emulate.c")
        if newer(lib, source):
            run("gcc", "-O2", "-fPIC", "-shared", "-o", lib, source, "-lmgba")
        self.lib = C.CDLL(lib)
        self.lib.gba_read.restype = C.c_uint32
        if self.lib.gba_open(rom.encode()):
            raise SystemExit("mGBA can't open " + rom)
        self.lib.gba_write(self.sym["control"], 0x54455354)
        self.pictures = 0
        self.go, self.px = 0, np.zeros((160, 240), "<u2")

    def view(self, top):
        """A fixed view, or None for the game's own."""
        self.lib.gba_write(self.sym["test_view"], int(top is not None))
        self.lib.gba_write(self.sym["test_view"] + 4, top or 0)

    def step(self, pad):
        """One frame of the game.  Returns an error text if it stopped."""
        self.go += 1
        self.lib.gba_write(self.sym["control"] + 8, pad)
        self.lib.gba_write(self.sym["control"] + 4, self.go)
        n = self.lib.gba_next(self.sym["mailbox"] + 4)
        self.pictures += n
        if n:
            self.lib.gba_picture(self.px.ctypes.data_as(C.c_void_p))
            return None
        return self.message() or "nothing happens"

    def message(self):
        """Why the program stopped."""
        text = (C.c_uint8 * 256)()
        self.lib.gba_block(self.sym["mailbox"] + 12 + 512, 256, text)
        return bytes(text).split(b"\0")[0].decode()

    def trouble(self):
        """Code that a hand-written routine calls must leave the hardware alone: no time passes there."""
        a = self.lib.gba_read(self.sym["used_while_calling"])
        return "called code used $%04X" % a if a else ""

    def times(self):
        a = self.sym["mailbox"]
        k = self.lib.gba_read(a + 4) - 1 & 63
        return self.lib.gba_read(a + 12 + k * 8), self.lib.gba_read(a + 16 + k * 8)

    def wram(self):
        b = (C.c_uint8 * 0x20000)()
        self.lib.gba_block(self.sym["wram"], 0x20000, b)
        return np.frombuffer(b, np.uint8)


def rgb(a):
    return np.stack([(a >> 10 & 31) << 3, (a >> 5 & 31) << 3, (a & 31) << 3], -1).astype("uint8")


def differences(want, got):
    """Pixels that differ; if they are many, only those that are more than a shade off."""
    wrong = int((want != got).sum())
    if wrong > 64:
        wrong = max(1, int((abs(rgb(want).astype(int) - rgb(got)).max(-1) > SHADE * 8).sum()))
    return wrong


def same_ram(gba, port):
    """Without the stack, and what else depends on how fast the sound answers."""
    a, b = gba.wram(), np.ctypeslib.as_array(port.wram)
    return not set(np.nonzero(a != b)[0]) - set(SOUND.get(int(b[0x1FF00]), ())) - set(range(0x100, 0x200))


def save_picture(px, path, want=None):
    """The GBA's picture, or side by side: the desktop's, the GBA's and what differs."""
    from PIL import Image
    a = rgb(px)
    if want is not None:
        a = np.concatenate([rgb(want), a, np.repeat(255 * (want != px)[..., None], 3, 2).astype("uint8")], 1)
    Image.fromarray(a).save(path)


def play(name, where):
    region, game, port, gba, frames, own_view, save, profile = READY
    both = types.SimpleNamespace(port=port, emu=types.SimpleNamespace(rom=bytearray(len(port.rom))))
    before = np.frombuffer(port.rom, np.uint8).copy()
    hold = levels.patch(both, region, game, where)
    after = np.frombuffer(port.rom, np.uint8)
    for a in np.nonzero(before != after)[0]:
        gba.lib.gba_change_rom(int(gba.sym["rom_image"] + a), int(after[a]))
    frame = np.ctypeslib.as_array((C.c_uint16 * (240 * 256)).in_dll(port.lib, "ppu_frame")).reshape(240, 256)
    C.c_int.in_dll(port.lib, "ppu_draw").value = 1
    enter = levels.start(game)[1:]
    keys = [k for k in KEYS if k not in ("start", "select")]
    rnd = random.Random("%s %s" % (game, name))
    buttons = [(k, hold if game != "smb2" or i == len(enter[0]) - 10 else {}) for i, k in enumerate(enter[0])]
    buttons += [("", {})] * enter[1]
    count, bad, worst, cost, k, end, there = collections.Counter(), [], 0, [], 0, len(buttons) + frames, None
    shield = levels.SHIELD.get(game, {})
    while k < end + (levels.SEARCH.get(game, 0) if there is None else 0):
        if k >= len(buttons):
            buttons += [(rnd.choice(keys), shield)] * rnd.choice((3, 8, 20, 45))
        for a, v in buttons[k][1].items():
            port.wram[a] = v
            gba.lib.gba_write8(gba.sym["wram"] + a, v)
        pad = sum(PAD[b] for b in buttons[k][0].split("+") if b)
        top = None if own_view else TOPS[k % 3]
        gba.view(top)
        if profile and there is not None and k == end - profile:
            gba.lib.gba_profile(None)
            gba.pictures = 0
        err, err2 = port.step(pad), gba.step(pad)
        if err or err2:
            return name, there is not None, count, bad, cost, "stopped: %s / %s" % ((err or "").split("\n")[0],
                                                                                    (err2 or "").split("\n")[0])
        if there is None and k > 60 and levels.reached(bytes(port.rom), game, where, port.wram):
            there = k
            end = max(end, k + frames)
        if port.regs[0] & 0x80 == 0:
            cost.append(gba.times())
        k += 1
        file = name.replace(" ", "_").replace(":", "")
        if own_view:
            if save and k % 60 == 0:
                save_picture(gba.px, os.path.join(save, "%s_%05d.png" % (file, k)))
            continue
        want = frame[top:top + 160, 8:248]
        wrong = differences(want, gba.px)
        count["same" if not wrong else "small" if wrong <= 64 else "different"] += 1
        blocky = port.regs[6] > 15 and port.regs[6] & 7
        count["blocky"] += bool(wrong and blocky)
        if wrong and not blocky:
            bad.append((k, wrong))
            if save and wrong > worst * 1.2:
                worst = wrong
                save_picture(gba.px, os.path.join(save, file + ".png"), want)
    if profile:
        path = os.path.join(gba.out, "profile_%s.txt" % name.replace(" ", "_").replace(":", ""))
        gba.lib.gba_profile(path.encode())
        print(name)
        show_profile(path, gba.names, profile, int(os.environ.get("MOST", 40)), gba.pictures)
        sys.stdout.flush()
    return name, there is not None, count, bad, cost, gba.trouble() or ("" if same_ram(gba, port) else "WORK RAM DIFFERS")


def main():
    global READY
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("game", choices=levels.GAMES)
    ap.add_argument("--only", help="levels whose name has one of these texts, separated by commas")
    ap.add_argument("--frames", type=int, default=600)
    ap.add_argument("--part", default="1/1", metavar="N/M", help="split the work")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--view", action="store_true", help="the build's own view; pictures are not compared")
    ap.add_argument("--profile", type=int, default=0, metavar="N", help="list where the time goes in the last N frames")
    ap.add_argument("--slowest", type=int, default=0, metavar="N", help="list the N levels that take the most time")
    ap.add_argument("--save", help="folder for pictures of the worst differences")
    args = ap.parse_args()
    if args.save:
        os.makedirs(args.save, exist_ok=True)
    gba = Gba(args.region)
    os.environ["PORT_LIB"] = quiet_library(args.region, gba.out)
    with open(os.path.join(ROOT, "baserom_%s.sfc" % args.region), "rb") as fh:
        port = Port(args.region, fh.read())
    C.c_int.in_dll(port.lib, "ppu_draw").value = 0
    for b in levels.start(args.game)[0]:
        pad = sum(PAD[x] for x in b.split("+") if x)
        if port.step(pad) or gba.step(pad):
            raise SystemExit("stopped before the first level")
    READY = args.region, args.game, port, gba, args.frames, args.view, args.save, args.profile
    todo = [x for x in levels.levels(bytes(port.rom), args.region, args.game)
            if not args.only or any(o in x[0] for o in args.only.split(","))]
    n, m = map(int, args.part.split("/"))
    todo = todo[n - 1::m]
    total, costs, clean, slow = collections.Counter(), [], 0, []
    with multiprocessing.get_context("fork").Pool(args.jobs, maxtasksperchild=1) as pool:
        for name, there, count, bad, cost, note in pool.starmap(play, todo, chunksize=1):
            total += count
            costs += cost
            both = np.array(cost[-args.frames:] or [(0, 0)]) / FRAME * 100
            slow.append((both.sum(1).mean(), (both.sum(1) > 100).mean() * 100, *both.mean(0), name))
            clean += not bad and not count["blocky"] and not note
            if bad or count["blocky"] or note or not there:
                print("  %-32s %s  same %d, up to 64 pixels %d, more %d (blocky %d)  %s %s" % (
                    name, "" if there else "NOT REACHED", count["same"], count["small"], count["different"], count["blocky"],
                    " ".join("%d:%d" % x for x in sorted(bad, key=lambda x: -x[1])[:5]), note))
    print("%d levels, %d without any difference; pictures: %d same, %d with up to 64 pixels, %d with more"
          % (len(todo), clean, total["same"], total["small"], total["different"]))
    print("  %d of the different ones are blocky fades (docs/ports.md)" % total["blocky"])
    c = np.array(costs) / FRAME * 100
    for i, what in enumerate(("game and hardware layer", "picture")):
        print("  %-24s average %6.1f%% of a GBA frame, 95 of 100 below %6.1f%%, slowest %6.1f%%"
              % (what, c[:, i].mean(), np.percentile(c[:, i], 95), c[:, i].max()))
    for both, over, a, b, name in sorted(slow, reverse=True)[:args.slowest]:
        print("  %6.1f%% of a GBA frame: %6.1f%% game, %5.1f%% picture; %3.0f%% of the frames take too long  %s" % (both, a, b, over, name))


if __name__ == "__main__":
    sys.exit(main())
