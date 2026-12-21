"""Emulator check: Super Mario Bros. 3 door-entry tile upload (USA $27:DD8B).

usage: python3 tools/checks/smb3_door_tiles.py [rom.sfc] [outdir]

Run it once on our ROM and once on the original Super Mario All-Stars ROM
and compare the output.

During NMI the game uploads six 64-byte rows of player tiles to VRAM $6100
(tiles $10-$1B) from the pointers $022C-$0236 in bank $0239. The door
animation routine ($27:DD67 in ours) points rows 1-4 at the door graphics
and sets the bank to the door graphics bank; ours also sets rows 5 and 6
($0234/$0236) to row 4's address, the original leaves them alone.

To get a door quickly the script enters World 1-1, removes the enemies and
starts the door sequence by hand the way the Up-on-a-door code at
$23:C6C2 does ($0414 = 1, $034E = 1); the frame loop then runs the normal
door animation ($20:8E7E -> $27:DCA1 -> $27:DD67). For every animation frame
it prints the six row pointers and the bank, what VRAM rows 5/6 (words
$6180-$61BF) contain, and whether any visible sprite uses tiles $18-$1B.
"""
import hashlib
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)
LDA_DBG = b"\xAF\x07\x00\x70"
LOOP = next(a for a in range(0x208D00, 0x208E00) if bytes(e.read(a, 4)) == LDA_DBG)
tag = os.path.splitext(os.path.basename(rom))[0].replace(" ", "_")


def smb3_enter_1_1(e):
    """Title -> game select (cursor $0218 = 3) -> file A -> 1 player -> map -> 1-1."""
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
    e.press("right", 4)
    e.run(60)
    e.press("up", 4)
    e.run(60)
    e.press("a", 4)
    e.watch(LOOP, kind="x")                  # first level frame
    hit = e.run(900)
    e.unwatch()
    assert hit, "did not reach SMB3 World 1-1"
    e.run(60)


smb3_enter_1_1(e)
e.write(0x7E0661, bytes(5))                  # remove the enemies
e.write(0x7E00BB, 1)                         # big Mario
e.run(30, buttons=0)
base = e.save_state()

summary = {}
for bb in range(7):
    e.load_state(base)
    e.write(0x7E00BB, bb)
    e.run(20, buttons=0)
    e.write(0x7E0414, 1)
    e.write(0x7E034E, 1)
    used = False
    kinds = set()
    for f in range(34):
        e.run(1, buttons=0)
        cnt = e.u8(0x7E034E)
        ptr = bytes(e.read(0x7E022C, 12))
        rows = [ptr[i] | ptr[i + 1] << 8 for i in range(0, 12, 2)]
        vram = bytes(e.vram[0xC200:0xC380])           # words $6100-$61BF: rows 1-6
        r4, r5, r6 = vram[0xC0:0x100], vram[0x100:0x140], vram[0x140:0x180]
        dp = bytes(e.wram[0:0x40])
        same_dp = sum(a == b for a, b in zip(r5, dp))
        kind = ("all zero" if not any(r4 + r5 + r6) else
                "copy of row 4" if r5 == r4 and r6 == r4 else
                "WRAM $00-$3F (%d/64 bytes match)" % same_dp if same_dp >= 56 else
                "other (md5 %s)" % hashlib.md5(r5 + r6).hexdigest()[:8])
        oam = bytes(e.read(0x7E0800, 0x200))
        for i in range(128):
            x, y, t, a = oam[i * 4:i * 4 + 4]
            if y < 0xE0 and not (a & 1) and 0x18 <= t <= 0x1B:
                used = True
        if bb == 1 and f in (2, 8, 14, 20, 26):
            print("  frame %2d  $034E=%2d  bank $%02X  rows %s  VRAM rows 5/6: %s" % (
                f, cnt, e.u8(0x7E0239), " ".join("%04X" % r for r in rows), kind))
            if out and f in (8, 20):
                e.screenshot(os.path.join(out, "smb3_door_%s_f%02d.png" % (tag, f)))
        if 3 <= cnt < 0x20:               # the upload lags the pointers by one frame
            kinds.add(kind.split(" (")[0] + " at $034E=%d" % cnt if kind.startswith(("all", "other")) else kind.split(" (")[0])
    summary[bb] = (sorted(kinds), used)
for bb, (kinds, used) in summary.items():
    print("power-up $BB=%d: rows 5/6 during the animation: %s; a sprite uses tiles $18-$1B: %s"
          % (bb, ", ".join(kinds), "yes" if used else "no"))
