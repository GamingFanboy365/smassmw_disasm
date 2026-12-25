"""Saves files A to D of all five games on one GBA cartridge, as a player would, and checks that each one is kept.

    python3 -m tools.port.gba_saves usa

1. Each of the 20 files is started and saved through the game's own menu, with different progress in each, one process for
   each game.  Saving a file may not change another.  Then all 20 go on one cartridge.
2. The GBA is switched off and on with it.  The menu has to show each file as used, and each has to go on where it was saved.
3. In each game file C is saved again, and file B is erased with R; the other 19 may not change.
4. New cartridges, and ones with random contents, have to start with 20 new files.
"""

import argparse
import multiprocessing
import random
import re

from tools.port.gba_play import A, LEFT, RIGHT, SAVE_CHIP, START, UP, Player

DOWN, R = 128, 256
GAMES = ("smb1", "smbll", "smb2", "smb3", "smw")
WORLD = 4
# Where each game has its progress, and the value for file n; the buttons from its title to where that is set.
PROGRESS = ((0x075F, lambda n: n + 1), (0x075F, lambda n: n + 1), (0x04E8, lambda n: 3 * n + 3), (0x0727, lambda n: n + 1),
            (0x1F2E, lambda n: n + 11))
WAYS = (((START, 500),), ((START, 500),), ((START, 200), (START, 1200)), ((START, 400), (START, 900)), ())
TO_A_LEVEL = {3: ((RIGHT, 100), (UP, 100), (A, 340))}       # not longer: a Goomba comes
SHELL = 16                                                  # the menu's own bytes, with the last choice
WORLD_SIZE, WORLD_COPY = 0x8F, 0x23C


def slots(region):
    """The bytes of each file: {(game, file): range(s)}."""
    rom = open("baserom_%s.sfc" % region, "rb").read()
    labels = open("build/port/%s/labels.h" % region).read()
    table = int(re.search(r"AT_SaveSlotSizes (0x\w+)", labels)[1], 16) & 0x7FFF
    sizes = [int.from_bytes(rom[table + g * 2:table + g * 2 + 2], "little") for g in range(4)]
    out, at = {}, SHELL
    for f in range(4):
        for g in range(4):
            out[g, f] = [*range(at, at + sizes[g])]
            at += sizes[g]
        a = 0x1000 + f * WORLD_SIZE
        out[WORLD, f] = [*range(a, a + WORLD_SIZE), *range(a + WORLD_COPY, a + WORLD_COPY + WORLD_SIZE)]
    return out


class Cartridge(Player):
    def __init__(self, region, save=None):
        super().__init__(region, save)
        self.slower = 5 if region == "eur" else 4           # quarters: 50 frames of the game per second, not 60

    def run(self, keys, frames):                            # hold() without looking at the pictures
        self.lib.gba_keys(keys)
        for _ in range(frames):
            self.lib.gba_frame()

    def tap(self, key, wait=40):
        self.run(key, 7)
        self.run(0, wait * self.slower // 4)

    def until(self, ready, most=2500):
        for _ in range(most // 10):
            if ready():
                return
            self.run(0, 10)

    def menu(self):
        """Through the main title to the game selection."""
        self.run(0, 60)
        self.until(lambda: self.ram(0x1FF00) == 0 and self.ram(0xE0) == 0 and self.ram(0xE1) > 4)
        self.tap(START)
        self.until(lambda: self.ram(0xE0) == 2 and self.ram(0xE1))
        self.run(0, 60)

    def window(self, game, file):
        for _ in range(5):
            if self.ram(0x218) == game:
                break
            self.tap(RIGHT, 90)
        self.tap(A, 90)
        for _ in range(4):
            if self.ram(0xD1) == file:
                break
            self.tap(DOWN)

    def start(self, game, file):
        """From the menu to where the game has its progress in memory."""
        self.window(game, file)
        for _ in range(9):
            self.tap(A, 60)
            if self.ram(0x1FF00):
                break
        self.run(0, 300 if game < 2 else 500)               # later the demo starts, where Start only goes back to the title
        for key, wait in WAYS[game]:
            self.tap(key, wait)
        if game == WORLD:
            self.tap(START, 200)
            for _ in range(12):
                if self.ram(0x100) == 0x0E:                 # on the map
                    break
                self.tap(A, 200)
            self.run(0, 200)

    def progress(self, game):
        return self.ram(PROGRESS[game][0])

    def set(self, a, v):
        self.lib.gba_write8(self.sym["wram"] + a, v)

    def save_file(self, game, file):
        for key, wait in TO_A_LEVEL.get(game, ()):
            self.tap(key, wait)
        self.set(PROGRESS[game][0], PROGRESS[game][1](file))
        if game == WORLD:                                   # it asks at the next stop on the map, as after a castle
            self.set(0x1FD5, PROGRESS[game][1](file))       # what it saves, at $1F49, is only updated after a level
            self.set(0x13CA, 1)
            self.tap(LEFT, 200)
            self.tap(A, 200)
            return
        self.tap(START, 60)
        self.tap(DOWN, 30)
        self.tap(DOWN, 30)
        self.tap(START, 60)                                 # save and quit
        self.until(lambda: not self.ram(0x1FF00), 1000)


def changes(where, before, after):
    return [k for k, w in where.items() if any(before[a] != after[a] for a in w)]


def save_game(region, game):
    """Saves the four files of one game.  Returns their bytes, and what went wrong."""
    bad, where, p = [], slots(region), Cartridge(region)
    p.menu()
    for file in range(4):
        what, before = "%s file %s" % (GAMES[game], "ABCD"[file]), p.save()
        p.start(game, file)
        p.save_file(game, file)
        if game != WORLD and p.ram(0x1FF00):
            bad.append("%s: didn't quit" % what)
        if game == WORLD:                                   # off and on
            p = Cartridge(region, p.save())
        p.menu()
        changed = changes(where, before, p.save())
        if changed != [(game, file)]:
            bad.append("%s: saving changes %s" % (what, changed))
    save = p.save()
    return {a: save[a] for f in range(4) for a in where[game, f]}, save, bad


def play_again(region, save, game):
    """Goes on in each file after switching on, saves C again and erases B."""
    bad, where, after = [], slots(region), save
    for file in (0, 1, 3, 2):
        p, want = Cartridge(region, save), PROGRESS[game][1](file)
        p.menu()
        if changes(where, save, p.save()):
            bad.append("switching off and on changes %s" % changes(where, save, p.save()))
        if game != WORLD and not all(p.ram(0xB0 + n) < 0x80 for n in range(16)):
            bad.append("the menu doesn't show all files")
        p.start(game, file)
        if p.progress(game) != want:
            bad.append("%s file %s: goes on at %d, not %d" % (GAMES[game], "ABCD"[file], p.progress(game), want))
    p.save_file(game, 3)
    p = Cartridge(region, p.save())
    p.menu()
    again = p.save()
    if changes(where, save, again) != [(game, 2)]:
        bad.append("saving %s file C again changes %s" % (GAMES[game], changes(where, save, again)))
    p.window(game, 1)
    p.tap(R)
    p.tap(RIGHT)
    p.tap(A, 200)
    after = p.save()
    if changes(where, again, after) != [(game, 1)]:
        bad.append("erasing %s file B changes %s" % (GAMES[game], changes(where, again, after)))
    return bad


def fresh(region, seed):
    save = bytes([0xFF] * 0x2000) if seed is None else random.Random(seed).randbytes(0x2000)
    p = Cartridge(region, save)
    p.menu()
    used = [(GAMES[g], "ABCD"[f]) for f in range(4) for g in range(4) if p.ram(0xB0 + f * 4 + g) != 0xFF]
    used += [("smw", "ABCD"[f]) for f in range(4) if p.save()[0x1000 + f * WORLD_SIZE + 0x8D:][:2] == b"\x5a\x5a"]
    p.start(0, 0)
    if p.ram(0x1FF00) != 2:
        used.append("doesn't start")
    return ["%s cartridge: %s" % ("new" if seed is None else "random", used)] if used else []


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--jobs", type=int, default=3)
    args = ap.parse_args()
    Player(args.region)                                     # builds it once
    with multiprocessing.Pool(args.jobs) as pool:
        news = [pool.apply_async(fresh, (args.region, n)) for n in (None, 1, 2)]
        saved = pool.starmap(save_game, [(args.region, g) for g in range(5)], chunksize=1)
        print("%s: 20 files saved: %s" % (args.region, sum((b for _, _, b in saved), []) or "each one, without changing another"),
              flush=True)
        save = bytearray(saved[0][1])
        for own, _, _ in saved:
            for a, v in own.items():
                save[a] = v
        again = pool.starmap(play_again, [(args.region, bytes(save), g) for g in range(5)], chunksize=1)
        print("  all on one cartridge, switched off and on: %s" % (sum(again, []) or
              "each goes on where it was saved; saving or erasing one leaves the other 19"), flush=True)
        print("  new and random cartridges: %s" % (sum((n.get() for n in news), []) or "20 new files, and it starts"))


if __name__ == "__main__":
    main()
