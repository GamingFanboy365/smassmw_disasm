"""Emulator check: Lost Levels BG2 object lists no offset reaches (USA).

usage: python3 tools/checks/lostlevels_unused_bg2_lists.py [baserom_usa.sfc] [outdir]

SMBLL_BGObjListOffsets ($0F:AE02, 72 words by $DB, read at $0F:807F) gives
offsets from $0F:B6A1 to the BG2 object lists. Static part: no entry points at
$0F:B9FB, $0F:C187, $0F:CAE5 or into the 16 empty lists at $0F:CB75; $0F:B9FB
equals $0F:C49B (426 bytes) and $0F:C187 / $0F:CAE5 equal $0F:BD09 (144 bytes).
Emulator part: starts Lost Levels 1-1, stops at $0F:807F when the area's BG2
list is chosen (second time: the first is the title screen), and points that
entry ($DB $0E) in memory at a used list and at its unreferenced copy in turn;
the screens 200 frames later must be pixel-identical. (The lists belong to
other areas, so in 1-1's graphics set they draw scrambled tiles.)
See docs/unused_and_hidden.md, "Unused graphics and data".
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402
import numpy as np  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)
TABLE, BASE = 0x0FAE02, 0xB6A1
assert bytes(e.read(0x0F807F, 3)) == b"\xBD\x02\xAE" and bytes(e.read(0x0F8088, 3)) == b"\xBD\xA1\xB6", \
    "USA Lost Levels BG2 list code not found"

offs = [e.u16(TABLE + 2 * i) for i in range(72)]
targets = sorted({BASE + o for o in offs})
rd = lambda a, n: bytes(e.read(0x0F0000 | a, n))
print("table targets:", len(targets), "distinct lists")
for a in (0xB9FB, 0xC187, 0xCAE5):
    print("  $0F:%04X referenced: %s" % (a, a in targets))
print("  entries inside $0F:CB75-$CB94:", [hex(t) for t in targets if 0xCB75 <= t < 0xCB95], "(expect none)")
print("$0F:B9FB == $0F:C49B (426 bytes):", rd(0xB9FB, 426) == rd(0xC49B, 426),
      " used by $DB", [hex(i) for i, o in enumerate(offs) if BASE + o == 0xC49B])
print("$0F:C187 == $0F:BD09 (144 bytes):", rd(0xC187, 144) == rd(0xBD09, 144))
print("$0F:CAE5 == $0F:BD09 (144 bytes):", rd(0xCAE5, 144) == rd(0xBD09, 144),
      " $BD09 used by $DB", [hex(i) for i, o in enumerate(offs) if BASE + o == 0xBD09])
print("$0F:CB75: 16 x end object $E3F0:", rd(0xCB75, 32) == b"\xF0\xE3" * 16)

e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):
    if e.u8(0x7E0218) == 1:
        break
    e.press("right", 4)
    e.run(40)
e.watch(0x0F807F, kind="x")
n = 0
for _ in range(40):
    e.press("start", 4)
    hit = e.run(60)
    while hit:
        n += 1
        if n == 2:
            break
        hit = e.run(60)
    if n == 2:
        break
e.unwatch()
assert n == 2, "area BG2 list load not reached"
idx = e.regs()["x"]
print("1-1: BG2 list chosen with $DB = $%02X (entry offset X = $%02X, list $0F:%04X)"
      % (e.u8(0x7E00DB), idx, BASE + offs[idx // 2]))
st = e.save_state()
ims = {}
for name, tgt in (("orig", None), ("BD09", 0xBD09), ("C187", 0xC187), ("CAE5", 0xCAE5),
                  ("C49B", 0xC49B), ("B9FB", 0xB9FB)):
    e.load_state(st)
    if tgt:
        e.write(TABLE + idx, (tgt - BASE).to_bytes(2, "little"))
    e.run(200)
    ims[name] = np.asarray(e.image()).copy()
    e.write(TABLE + idx, offs[idx // 2].to_bytes(2, "little"))
    if out:
        e.screenshot(os.path.join(out, "lostlevels_bg2_list_%s.png" % name))
for a, b in (("C187", "BD09"), ("CAE5", "BD09"), ("B9FB", "C49B"), ("BD09", "orig")):
    print("screen with $%s vs $%s: %d pixels differ" % (a, b, int((ims[a] != ims[b]).any(-1).sum())),
          "(expect 0)" if b != "orig" else "(the list does change the screen)")
