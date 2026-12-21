"""Emulator check: SMW possible bug at $32:86D6 (quake sprite below Mario, X high byte).

usage: python3 tools/checks/smw_quake_position.py [baserom_usa.sfc] [outdir]

SMW_SpawnQuakeBelowMario ($32:86BF, called at $30:EF8C when Mario lands
riding Yoshi with the stomp ability $18E7) gets a quake slot from
SMW_FindQuakeSlotAtBlock (which stores the last block position $9A/$9B as
the quake X), then overwrites X low with Mario's $94 and stores Mario's X
high $95 into $16DD (Y high), where $32:86E5 overwrites it. So the quake's
X is ($9B << 8) | $94: right only while $9B (the block last looked up by
Mario's collision) equals $95.

The script enters the level to the right of Yoshi's House on Yoshi
(Yoshi carried over, $0DC1 = 1), forces $18E7 = 1 (as when Yoshi holds a
yellow shell), puts the shell sprite of the level 16 pixels right of Mario
on the ground, and lets Mario land at several X positions. For each it
prints Mario's X, $9B, the quake's position and whether the shell was hit
(SMW_KnockSpriteUpward, $32:9404). Writes smw_quake_position_{F0,F8}.png
(8 frames after landing).
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
tag = "" if "baserom_usa" in os.path.basename(rom) else "_" + re.sub(r"\W+", "_", os.path.basename(rom).rsplit(".", 1)[0])
e = Emulator(rom)
SPAWN, AFTER, KNOCK = 0x3286BF, 0x3286E8, 0x329404
assert e.read(SPAWN, 3) == b"\xAD\x97\x16" and e.read(0x3286D6, 3) == b"\x99\xDD\x16", "addresses differ"
assert e.read(KNOCK, 3) == b"\xA9\x08\x9D"


def boot_smw_overworld():
    e.run(630)
    e.press("start", 4)
    e.run_until(lambda e: e.u8(0x7E00E0) == 2 and e.u8(0x7E00E1) == 1, 1500)
    while e.u8(0x7E0218) != 4:                    # game ring -> SMW
        e.press("right", 4)
        e.run(60)
    e.run(30)
    e.press("start", 4)
    e.run(60)
    e.press("start", 4)                          # file A (new game)
    for t in range(4000):
        e.step()
        if e.u8(0x7FFF00) == 10 and e.u8(0x7E0100) == 0x0E:
            break
        if t % 90 == 45:
            e.press("start", 4)
    assert e.u8(0x7E0100) == 0x0E, "no overworld"
    e.run(120)


boot_smw_overworld()
e.press("right", 4)                      # walk to the next level on the map
e.run(150)
e.write(0x7E0DC1, 1)                     # Yoshi carried into the level
e.write(0x7E13C7, 4)
e.write(0x7E0DBA, 4)
e.press("b", 4)
e.run_until(lambda e: e.u8(0x7E0100) == 0x14, 900)
e.run(150)
print("level $13BF = $%02X, riding Yoshi $187A = %d" % (e.u8(0x7E13BF), e.u8(0x7E187A)))
st = e.save_state()
shots = {}
for x0 in (0xE8, 0xEC, 0xF0, 0xF4, 0xF8, 0xFC, 0x100):
    e.load_state(st)
    e.write(0x7E0094, x0.to_bytes(2, "little"))
    e.run(40)
    s = [i for i in range(12) if e.u8(0x7E14C8 + i) == 9][0]       # the level's shell (status 9)
    ex = x0 + 16
    e.write(0x7E00E4 + s, ex & 0xFF)
    e.write(0x7E14E0 + s, ex >> 8)
    e.write(0x7E00D8 + s, 0x60)
    e.write(0x7E14D4 + s, 0x01)
    e.write(0x7E00AA + s, 0)
    e.run(2, buttons="b")
    e.watch(AFTER, kind="x")
    hit = None
    for _ in range(150):
        e.write(0x7E18E7, 1)
        hit = e.step()
        if hit:
            break
    e.unwatch()
    if not hit:
        print("X $%04X: no landing quake (Mario X now $%04X, riding %d)" % (x0, e.u16(0x7E0094), e.u8(0x7E187A)))
        continue
    q = e.regs()["y"] & 0xFF
    qx = e.u8(0x7E16D1 + q) | e.u8(0x7E16D5 + q) << 8
    qy = e.u8(0x7E16D9 + q) | e.u8(0x7E16DD + q) << 8
    mx, my = e.u16(0x7E0094), e.u16(0x7E0096)
    b9 = e.u8(0x7E009B)
    e.watch(KNOCK, kind="x", brk=False)
    e.log_start()
    knocked = False
    for k in range(20):
        e.step()
        knocked |= any(h.pc == KNOCK for h in e.log())
        if k == 7 and x0 in (0xF0, 0xF8) and out:
            e.screenshot(os.path.join(out, "smw_quake_position%s_%02X.png" % (tag, x0)))
    e.unwatch()
    e.log_stop()
    print("Mario X $%04X Y $%04X  $95 = %d  $9B = %d  quake X $%04X Y $%04X  shell at X $%04X hit: %-5s %s"
          % (mx, my, mx >> 8, b9, qx, qy, ex, knocked, "<- quake one screen to the right" if qx >> 8 != mx >> 8 else ""))
print("expect: Y always Mario Y + $20; X high = $9B, one too high when Mario's X low is $F8-$FF\n"
      "(the block looked up last is right of the screen boundary), and then the shell beside\n"
      "Yoshi is not hit")
