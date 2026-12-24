"""The GBA build's start in the states that a real GBA with a flash cartridge can leave it in (docs/gba-hardware.md).

    python3 -m tools.port.gba_start usa

Checks the finished file: header, save marker, memory limit.  Then plays 2,400 frames from power-on into World 1-1 of Super Mario
Bros. four times: normally; on a cartridge that is too slow; with Select held; and with random contents in all memory and
running DMAs, timers, interrupts and sound.  Pictures and work RAM have to be the same as after a normal start,
but for a line that mGBA goes on showing in the first black pictures after random memory.
"""

import argparse
import multiprocessing
import os
import random
import re
import shutil

import numpy as np

from tools.port import gba_levels
from tools.port.compare import PAD, SCRIPTS, parse
from tools.port.gba import build

FRAMES, SELECT = 2400, 4
FAST, SLOW = 0x4317, 0x0003                                 # the cartridge's speed register
LIMIT = 0x03007500                                          # as in port/gba/gba.ld
WAYS = {"normal": FAST, "slow cartridge": SLOW, "Select held": SLOW, "random memory": FAST}


def check_file(rom, sym):
    d = open(rom, "rb").read()
    markers = [m.start() for m in re.finditer(rb"(SRAM|EEPROM|FLASH|FLASH512|FLASH1M)_V\d*", d)]
    out = {"entry point": d[3] == 0xEA, "fixed value": d[0xB2] == 0x96, "unit code": d[0xB3] == 0,
           "complement check": d[0xBD] == (-sum(d[0xA0:0xBD]) - 0x19) & 255, "title": d[0xA0:0xAC].rstrip(b"\0").isascii(),
           "one save marker": len(markers) == 1 and markers[0] % 4 == 0 and d[markers[0]:][:9] == b"SRAM_V113",
           "size": len(d) <= 32 << 20, "fast memory": int(sym["__bss_end"], 16) < LIMIT}
    bad = [k for k, ok in out.items() if not ok]
    print("file: %s; boot logo %s; %d bytes of fast memory left below the limit" % (
        "WRONG: " + ", ".join(bad) if bad else "all right", "present" if any(d[4:0xA0]) else "left out (a real GBA needs it)",
        LIMIT - int(sym["__bss_end"], 16)))


def fill(lib):
    """What a cartridge's menu could leave behind, and worse."""
    rnd = random.Random(1)
    for start, size in ((0x02000000, 0x40000), (0x03000000, 0x8000), (0x05000000, 0x400), (0x06000000, 0x18000), (0x07000000, 0x400)):
        for a in range(start, start + size, 4):
            lib.gba_write(a, rnd.getrandbits(32))
    for a in range(0, 0x58, 4):
        lib.gba_write(0x04000000 + a, rnd.getrandbits(32))
    lib.gba_write(0x04000084, 0x80)
    lib.gba_write(0x04000080, rnd.getrandbits(32))
    for a in range(0x100, 0x110, 4):
        lib.gba_write(0x04000000 + a, 0x00C00000 | rnd.getrandbits(16))         # timers, with interrupts
    for a, to in ((0xB0, 0x07000000), (0xD4, 0x05000000)):                      # copies in every line
        lib.gba_write(0x04000000 + a, 0x02000000)
        lib.gba_write(0x04000004 + a, to)
        lib.gba_write(0x04000008 + a, 0xA2400004)
    lib.gba_write(0x04000200, 0x00003FFF)
    lib.gba_write(0x04000208, 1)


def play(job):
    region, way, built = job
    gba_levels.build = lambda *_: built
    g = gba_levels.Gba(region)
    if way == "random memory":
        fill(g.lib)
        g.lib.gba_write(g.sym["control"], 0x54455354)
        g.lib.gba_write(g.sym["control"] + 4, 0)
        g.view(None)
    if way == "Select held":
        g.lib.gba_keys(SELECT)
    marks = []
    for n, key in enumerate(parse(SCRIPTS["smb1"])[:FRAMES]):
        error = g.step(sum(PAD[b] for b in key.split("+") if b))
        if error:
            return way, "STOPS in frame %d: %s" % (n, error), None, None
        if n == 60:
            g.lib.gba_keys(0)
        marks.append([hash(row.tobytes()) for row in g.px])
    ram = np.zeros(0x20000, np.uint8)
    g.lib.gba_block(g.sym["wram"], ram.size, ram.ctypes.data)
    return way, g.lib.gba_read(0x04000204) & 0x5FFF, marks, ram


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region", choices=("usa", "eur"))
    region = ap.parse_args().region
    out, rom, names, sym = build(region, [], None, True)
    slow = os.path.join(out, "slow.gba")
    shutil.copy(rom, slow)
    built = build(region, [])
    check_file(built[1], built[3])
    jobs = [(region, w, (out, slow, names, sym) if w == "slow cartridge" else built) for w in WAYS]
    with multiprocessing.get_context("fork").Pool(4) as pool:
        done = pool.map(play, jobs, 1)
    normal = done[0]
    for way, speed, marks, ram in done:
        if marks is None:
            print("%-15s %s" % (way, speed))
            continue
        # The same picture may come one earlier or later: the picture's beginning and the game's needn't be in step.
        near = [normal[2][max(n - 1, 0):n + 2] for n in range(len(marks))]
        late = sum(m != near[n][min(n, 1)] and m in near[n] for n, m in enumerate(marks))
        other = [n for n, m in enumerate(marks) if m not in near[n]]
        rows = {y for n in other for y in range(160) if marks[n][y] != normal[2][n][y]}
        print("%-15s speed setting %04X%s; %d pictures the same, %d one earlier or later, %d different%s; work RAM %s" % (
            way, speed, "" if speed == WAYS[way] else " WRONG", len(marks) - late - len(other), late, len(other),
            " (%d to %d, in %d rows)" % (other[0], other[-1], len(rows)) if other else "",
            "the same" if np.array_equal(ram, normal[3]) else "DIFFERENT"))
    os.remove(slow)


if __name__ == "__main__":
    main()
