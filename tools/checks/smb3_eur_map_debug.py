"""Emulator check: the EUR-only SMB3 map read of the debug switch $70:0007.

usage: python3 tools/checks/smb3_eur_map_debug.py [baserom_eur.sfc] [outdir]

Read from the code (EUR $23:8A4E, map phase $0D): when Mario stands on a
map tile at or above the threshold $1E9A[tile >> 6] (a level tile, not a
path) and the d-pad points anywhere but back the way he came ($1DD5),
$23:8AA6 tries the move. Afterwards (USA $23:8AAD / EUR $23:8AB3) a queued
sound $1203 means the move was started: unless the cloud item is in use
($0429 = 7), it is cancelled ($49,x = 0, bump sound). So Mario cannot walk
past a level he has not cleared. EUR inserts LDA $700007 / BNE (at
$23:8AAD) before this check: with the debug switch on, the cancel is
skipped and Mario walks past uncleared levels.

The script enters the World 1 map, walks onto 1-1 (right, up) and then
presses right, right, down with $70:0007 = 0 and = 1, printing Mario's map
position and the tile under him ($B3) after each press. Also runs on the
USA ROM (no such read: the flag changes nothing) and on the original Super
Mario All-Stars ROMs.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_eur.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)
tag = os.path.splitext(os.path.basename(rom))[0].replace(" ", "_").replace("(", "").replace(")", "")

blk = bytes(e.read(0x238000, 0x8000))
i = blk.find(b"\x8D\xD5\x1D\xAF\x07\x00\x70\xD0")   # STA $1DD5 / LDA $700007 / BNE
READ = 0x238000 + i + 3 if i >= 0 else None
print("ROM:", os.path.basename(rom))
print("LDA $700007 after the map move attempt: %s" % ("$%06X" % READ if READ else "not present"))

e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):
    if e.u8(0x7E0218) == 3:
        break
    e.press("right", 4)
    e.run(40)
for _ in range(4):
    e.press("start", 4)
    e.run(120)
e.run(300)


def pos():
    return "Y %3d X %3d tile $%02X" % (e.u8(0x7E0043), e.u8(0x7E0045) << 8 | e.u8(0x7E0047),
                                       e.u8(0x7E00B3))


print("on the map: %s (start)" % pos())
start = e.save_state()
for flag in (0, 1):
    e.load_state(start)
    e.write(0x700007, flag)
    e.run(2)
    reads = None
    if READ:
        e.log_start(1000)
        e.watch(READ, kind="x", brk=False)
    print("\n$70:0007 = %d" % flag)
    for k, b in enumerate(("right", "up", "right", "right", "down")):
        e.press(b, 4)
        e.run(60)
        print("  %-5s -> %s%s" % (b, pos(), "   (on 1-1)" if k == 1 else ""))
        if out and k in (1, 3):
            e.screenshot(os.path.join(out, "smb3_map_flag%d_step%d_%s.png" % (flag, k, tag)))
    if READ:
        reads = len(e.log())
        e.unwatch()
        e.log_stop()
        print("  the check at $%06X ran %d times" % (READ, reads))
print("\nexpect: flag 0 stops on 1-1 (tile $03) when pressing right; flag 1 walks on past it "
      "(EUR and original EUR only)")
