"""Load every level of a game in the port and in the emulator and compare them.

    python3 -m tools.port.levels usa smb1               every level, four at a time
    python3 -m tools.port.levels usa smw --only 105,1F6 --save DIR
    python3 -m tools.port.levels usa smb3 --part 1/4    the first quarter

Both copies start a new file.  Shortly before the first level loads, the game's level
table is changed in memory (never on disk), so that the level is the wanted one.
Then both get the same random buttons.  Where a game has a timer that protects the player,
it is kept running, to get further.

Each test goes on until the wanted level has been played for the given time, and says
"NOT REACHED" if it never loaded.

Pictures are compared as in tools.port.picture.  A loading slip can leave a
free-running counter one off for good, so a level that is not the same is tried again
with the start a few frames later.  A real fault would show every time.
The last try leaves the player unprotected: writing the protection timer from outside
while the game is in the middle of a frame can itself cause a difference.

"few" are levels with equal memory where at most ten pictures differ.  The usual reason:
the game rewrites a scroll or window table while the picture is being drawn, and which
line gets the new value depends on a few microseconds.

"crash" are test combinations that no real game reaches or that need something set up
first: the original, too, jumps to the same address outside its program.
"""

import argparse
import ctypes as C
import os
import random
import re
import sys
import time

import numpy as np

from tools.port.compare import ROOT, SCRIPTS, Pair, parse, ranges
from tools.port.fuzz import KEYS, SMB3_START
from tools.port.picture import emulator_picture, rgb, use_smw_level, SMW_TABLES

GAMES = ("smb1", "smbll", "smb2", "smb3", "smw")
# world number, areas per world, table of area numbers, first list of each type, lists
NES1 = {"smb1": (8, 0x04C11C, 0x04C124, 36, 0x04C148, 34),
        "smbll": (13, 0x0EC499, 0x0EC4A6, 58, 0x0EC4EC, 71)}
# first level of each world, last area of each level
SMB2 = {"usa": (0x11C9B4, 0x11CF30), "eur": (0x11CA7E, 0x11CFFA)}
RETRIES = 3
FEW = 10                                        # pictures


def at(addr):
    return (addr >> 16) * 0x8000 + (addr & 0x7FFF)


def nes1_levels(rom, game):
    worlds, first, areas, count, types, lists = NES1[game]
    first, areas = rom[at(first):at(first) + worlds], rom[at(areas):at(areas) + count]
    out, seen = [], set()
    for n, a in enumerate(areas):
        w = max(k for k in range(worlds) if first[k] <= n)
        out.append(("world %d area %d: %02X" % (w + 1, n - first[w], a & 0x7F), (w, n - first[w], a)))
        seen.add(a & 0x7F)
    # the areas only pipes and vines lead to
    start = sorted((rom[at(types) + t], t) for t in range(4))
    for (lo, t), (hi, _) in zip(start, start[1:] + [(lists, 0)]):
        out += [("area %02X" % (t << 5 | k), (0, 0, t << 5 | k))
                for k in range(min(hi - lo, 32)) if t << 5 | k not in seen]
    return out


def smb2_levels(rom, region):
    last = at(SMB2[region][1])
    return [("level %d-%d area %d" % (level // 3 + 1, level % 3 + 1, area), (level, area))
            for level in range(20) for area in range(rom[last + level] + 1)]


def smb3_levels(rom):
    """Everything on the maps, and the areas their pipes and doors lead to.  Tileset 0 is
    the world map: headers of levels without a second area can name it, but nothing goes there."""
    def u16(a):
        return rom[at(a)] | rom[at(a) + 1] << 8

    def u24(a):
        return u16(a) | rom[at(a) + 2] << 16
    todo, seen, out = [], set(), []
    for w in range(9):
        rows, cols, en, la = (0x210000 | u16(t + 2 * w) for t in (0x21D87D, 0x21D88F, 0x21D8A1, 0x21D8B3))
        todo += [("world %d" % (w + 1), rom[at(rows + i)] & 15, u24(la + 3 * i), u24(en + 3 * i))
                 for i in range(cols - rows)]
    while todo:
        where, tiles, layout, enemies = todo.pop(0)
        if (tiles, layout, enemies) in seen or not tiles or not 0x24 <= layout >> 16 <= 0x26 or not layout & 0x8000:
            continue
        seen.add((tiles, layout, enemies))
        out.append(("%s layout %06X" % (where, layout), (tiles, layout, enemies)))
        todo.append((where, rom[at(layout) + 8] & 15, u24(layout), u24(layout + 3)))
    return out


def smw_levels(rom):
    out, seen = [], set()
    for n in range(512):
        key = b"".join(rom[at(a) + k * n:at(a) + k * n + k] for a, k in SMW_TABLES)
        if key not in seen:
            out.append(("level %03X" % n, n))
        seen.add(key)
    return out


def levels(rom, region, game):
    if game in NES1:
        return nes1_levels(rom, game)
    return smb2_levels(rom, region) if game == "smb2" else smb3_levels(rom) if game == "smb3" else smw_levels(rom)


def patch(pair, region, game, level):
    """Change the level table in both copies' memory.  Returns what to write into work RAM each frame
    until the level loads."""
    roms = (pair.emu.rom, memoryview(pair.port.rom).cast("B"))
    if game == "smw":
        use_smw_level(pair, level)
        return {}
    for rom in roms:
        if game in NES1:
            _, _, areas, count, _, _ = NES1[game]
            rom[at(areas):at(areas) + count] = bytes([level[2]]) * count
        elif game == "smb2":
            p = at(SMB2[region][0])
            rom[p:p + 8] = bytes([level[0]]) * 8
        else:
            tiles, layout, enemies = level
            t = [0x210000 | rom[at(a)] | rom[at(a) + 1] << 8 for a in (0x21D87D, 0x21D88F, 0x21D8A1, 0x21D8B3)]
            for i in range(t[1] - t[0]):
                rom[at(t[0] + i)] = rom[at(t[0] + i)] & 0xF0 | tiles
                rom[at(t[2] + 3 * i):at(t[2] + 3 * i) + 3] = enemies.to_bytes(3, "little")
                rom[at(t[3] + 3 * i):at(t[3] + 3 * i) + 3] = layout.to_bytes(3, "little")
    if game in NES1:
        return {0x75F: level[0], 0x760: level[1]}
    # The tables of SMB2 only count after a game over: a new game takes its level from the file menu.
    return {0x635: level[0] // 3, 0x533: level[0], 0x4E8: level[0], 0x534: level[1]} if game == "smb2" else {}


def start(game):
    """Buttons up to shortly before the level loads, from there until it does, and frames to wait then."""
    if game == "smb3":
        seq = parse(SCRIPTS["smb3-level"])
        n = max(i for i, k in enumerate(seq) if k == "a")
        return seq[:n - 20], seq[n - 20:n + 150], 0
    seq = parse(SCRIPTS[game])
    presses = [i for i, k in enumerate(seq) if k == "start" and seq[i + 1] != "start"]
    if game == "smb2":                          # file, character select, title card
        return seq[:presses[3] - 44], seq[presses[3] - 44:presses[4] + 2] + [""] * 210, 150
    n = presses[-1]
    # The first two games choose the area when the file is opened, one press earlier.
    return seq[:(presses[-2] if game in NES1 else n) - 44], seq[(presses[-2] if game in NES1 else n) - 44:n + 60], 0


def reached(rom, game, level, w):
    """Whether the game has loaded the wanted level, going by its work RAM."""
    if game in NES1:
        return w[0x750] & 0x7F == level[2] & 0x7F
    if game == "smb2":
        return w[0x533] == level[0] and w[0x534] == level[1] and w[0x635] == level[0] // 3 and bool(w[0x4AE])
    pointer, where = (level[1], 0x2B) if game == "smb3" else (
        int.from_bytes(rom[at(0x35E000) + 3 * level:][:3], "little"), 0x65)
    # A short SMW level can be read to its end within one frame.
    return 0 <= (w[where] | w[where + 1] << 8 | w[where + 2] << 16) - pointer <= (6 if game == "smw" else 0)


# SMW first shows its opening scene and the map; random buttons get through both.
SEARCH = {"smw": 2400}
SHIELD = {"smb3": {0x553: 0xE0}, "smw": {0x1497: 0x40}}


def original_crashes(emu, err, buttons):
    """Whether the emulator, too, goes to the address where the port found no code.

    Only asked about addresses in low memory, which hold no program: there the
    original runs whatever bytes it finds."""
    m = re.match(r"\$([0-9A-F]{6}) is not a known entry point", err)
    if not m or int(m[1], 16) & 0x408000:
        return False
    pc, seen = int(m[1], 16), emu.log_array()[:, 0].tolist()
    for _ in range(3):
        emu.step(buttons or 0)
        seen += emu.log_array()[:, 0].tolist()
    return pc in seen


class Pictures:
    """Compares the two pictures after each frame and counts the results."""

    def __init__(self, pair, save=None, label=""):
        self.pair, self.save, self.label = pair, save, label
        self.frame = np.ctypeslib.as_array((C.c_uint16 * 256 * 240).in_dll(pair.port.lib, "ppu_frame"))
        self.same = self.wrong = self.apart = self.tail = self.line = 0
        self.first, self.before = None, True

    def look(self, f):
        pair = self.pair
        (ew, pw, _), (ev, pv, _) = pair.view["wram"], pair.view["vram"]
        h = pair.port.lib.ppu_height()
        a = emulator_picture(pair.emu)
        self.a, self.b = a, b = a[(a.shape[0] - h + 1) // 2:][:h], self.frame[:h]
        mem = np.count_nonzero(ew[0x200:] != pw[0x200:])
        now = mem < 8 and np.array_equal(ev, pv)
        self.tail = 0 if mem < 8 else self.tail + 1
        if a.shape == b.shape and np.array_equal(a, b):
            self.same += 1
        elif not (now and self.before):
            self.apart += 1
        elif a.shape == b.shape and np.count_nonzero((a != b).any(1)) == 1:
            self.line += 1                      # a register written one line earlier or later
        else:
            self.wrong += 1
            if self.first is None:
                self.first = f
                self.write(str(f), np.where(a != b, 0x7FFF, 0).astype(np.uint16) if a.shape == b.shape else None)
        self.before = now

    def write(self, what, extra=None):
        if self.save and self.a.shape == self.b.shape:
            from PIL import Image
            os.makedirs(self.save, exist_ok=True)
            Image.fromarray(rgb(np.hstack([self.a, self.b] + ([] if extra is None else [extra])))).save(
                os.path.join(self.save, "%s-%s.png" % (self.label.replace(" ", "_").replace(":", ""), what)))

    def note(self):
        if self.tail > 60:
            ew, pw, _ = self.pair.view["wram"]
            d = np.nonzero(ew[0x200:] != pw[0x200:])[0] + 0x200
            return "memory apart for %d frames, %d bytes: %s" % (self.tail, len(d), " ".join(
                "%05X" % lo + ("-%05X" % hi if hi > lo else "") for lo, hi in ranges(d.tolist())[:8]))
        return "%d differ in one scanline" % self.line if self.line else ""


def play(pair, region, game, name, level, frames, delay, save, shield=True):
    """One level on the forked pair.  Returns (picture counts, first difference, note)."""
    rnd = random.Random("%s %s" % (game, name))
    keys = ["" if game == "smb2" and "select" in k else k for k in KEYS if k != "start"]
    _, enter, wait = start(game)
    seq = [""] * delay + enter
    loaded = len(seq)
    seq += [""] * wait
    end = loaded + wait + frames
    while len(seq) < end + SEARCH.get(game, 0):
        seq += [rnd.choice(keys)] * rnd.choice((3, 8, 20, 45))
    emu, port = pair.emu, pair.port
    rom, there = bytes(emu.rom), None           # before the game's tables are changed
    hold = patch(pair, region, game, level)
    pic = Pictures(pair, save, "%s-%s-%s" % (region, game, name))
    emu.watch(0x7E0000, 0x7E1FFF, kind="x", brk=False)      # and its mirrors: see original_crashes()
    emu.log_start(1 << 16)
    for f, k in enumerate(seq):
        if f >= end + (SEARCH.get(game, 0) if there is None else 0):
            break
        poke = (SHIELD.get(game, {}) if shield else {}) if f >= loaded else hold if game != "smb2" or f == loaded - 10 else {}
        for a, v in poke.items():
            emu.wram[a] = port.wram[a] = v
        err = pair.step(k)
        if err:
            return pic.same, pic.wrong, pic.apart, f, ("the original crashes too: " if original_crashes(emu, err, k)
                                           else "STOPPED: ") + err
        emu.log_array()                         # forget this frame
        pic.look(f)
        if there is None and reached(rom, game, level, emu.wram):
            there = f
            end = max(end, f + frames)
    pic.write("end")
    return pic.same, pic.wrong, pic.apart, pic.first, pic.note() or ("" if there is not None else "NOT REACHED")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("game", choices=GAMES)
    ap.add_argument("--frames", type=int, default=1200, help="per level, after it has loaded")
    ap.add_argument("--only", help="only levels whose name contains one of these, separated by commas")
    ap.add_argument("--part", default="1/1", metavar="N/M", help="split the work")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--save", metavar="DIR", help="save the last picture of each level and the first different one")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--plain", action="store_true", help="run hand-written code as the real program does, with its own times")
    args = ap.parse_args()
    with open(os.path.join(ROOT, "baserom_%s.sfc" % args.region), "rb") as fh:
        todo = levels(fh.read(), args.region, args.game)
    if args.only:
        todo = [t for t in todo if any(o in t[0] for o in args.only.split(","))]
    n, m = map(int, args.part.split("/"))
    todo = todo[n - 1::m]
    if args.list:
        print("\n".join(t[0] for t in todo))
        return
    pair = Pair(args.region, render=True, options={"snes9x_overscan": "disabled"})
    if args.plain:
        C.c_int.in_dll(pair.port.lib, "hand_check").value = 0
    for k in start(args.game)[0]:
        if pair.step(k):
            raise SystemExit("the port stopped before the first level")
    began = time.time()
    r, w = os.pipe()
    running = 0
    for name, level in todo:
        if running == args.jobs:
            os.wait()
            running -= 1
        if os.fork() == 0:
            # Children of the child try again: the pair can't be wound back.
            for t in range(RETRIES + 1):
                pid = os.fork()
                if pid == 0:
                    same, wrong, apart, first, note = play(
                        pair, args.region, args.game, name, level, args.frames, t * 7, args.save,
                        shield=t < RETRIES)
                    bad = 2 if note.startswith("STOP") else 1 if wrong > FEW or note.startswith(("memory", "NOT")) else 0
                    if bad == 2 or not bad or t == RETRIES:
                        text = "%s%s: %d pictures identical, %d different%s, %d not in step%s%s" % (
                            "crash " if note.startswith("the orig") else
                            "few  " if wrong and not bad else ("ok   ", "LOOK ", "STOP ")[bad], name, same, wrong,
                            " (first at %s)" % first if wrong else "", apart,
                            "; " + note if note else "", "; try %d" % (t + 1) if t else "")
                        os.write(w, (text + "\n").encode())
                    os._exit(bad)
                code = os.waitstatus_to_exitcode(os.waitpid(pid, 0)[1]) if hasattr(os, "waitstatus_to_exitcode") \
                    else os.waitpid(pid, 0)[1] >> 8
                if code not in (0, 1, 2):
                    os.write(w, ("STOP %s: crashed (%d)\n" % (name, code)).encode())
                if code != 1:
                    break
            os._exit(0)
        running += 1
    while running:
        os.wait()
        running -= 1
    os.close(w)
    with os.fdopen(r) as fh:
        lines = sorted(fh)
    count = {k: sum(x.startswith(k) for x in lines) for k in ("ok", "few", "crash", "LOOK", "STOP")}
    lost = len(todo) - sum(count.values())
    if lost:
        print("%d levels gave no result: an error in this tool" % lost)
    if args.save or args.only:
        print("".join(lines), end="")
    else:
        print("".join(x for x in lines if x[:2] != "ok"), end="")
    print("%s %s part %s: %d levels: %d match, %d but for a few pictures, "
          "%d where the original crashes too, %d to look at, %d stopped (%.0f s)" % (
        args.region, args.game, args.part, len(todo), count["ok"], count["few"], count["crash"],
        count["LOOK"], count["STOP"], time.time() - began))
    sys.exit(count["STOP"] > 0 or lost > 0)


if __name__ == "__main__":
    main()
