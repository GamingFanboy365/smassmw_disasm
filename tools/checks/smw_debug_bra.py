"""Emulator check: Super Mario World debug code behind BRA (patched in memory).

usage: python3 tools/checks/smw_debug_bra.py [baserom_usa.sfc] [outdir]

See docs/unused_and_hidden.md, "Super Mario World: debug code behind BRA".
Each disabled block is switched on by rewriting its BRA in memory:

* Overworld Yoshi colour, $34:824B (USA and EUR): LDA $0DA6,x / AND #$20 /
  BRA -> BEQ (F0 14). Select on the map then steps $0DBA,x 0 -> 4 -> 6 ->
  8 -> $0A -> 0.
* USA free movement, $30:CC84: LDA $1E01 / BRA $CCBB -> BEQ $CCBB (F0 35;
  the operand already points at the end of the block, as the EUR BEQ at
  $30:CC64 does). The mode switch in front of it (L held + A: $1E01 =
  0, 1, 2) runs in the ROM as it is. Mode 1 sets $13E4 (run meter) and $149F
  to $70 every frame; mode 2 sets $1497 = $FF and moves the player with the
  d-pad (2 px per frame, 6 with Y), skipping the rest of the player code.
* EUR free movement, $30:CC4B: BRA $CCA8 -> NOP NOP. L (new press) flips
  $1E01 between 0 and 2 (and sets $19 = 1 when it becomes 2); in mode 2 A
  steps $19 through 0-3, and the d-pad moves the player as in USA.
* USA power-up select, $30:C576: Select new / LDA $15 / AND #$08 / BRA
  $C585 -> BEQ (F0 0D). Select with Up held then steps $19 0-3; Select
  alone still drops the reserve item ($32:8008).

On the map, Select also opens the "continue / end without save" menu (as in
the unpatched ROM); the script closes it with B before the screenshot.
Writes smw_debug_bra_{yoshi,run,freemove,power}.png to outdir.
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
USA = e.read(0x30CC81, 5) == bytes.fromhex("AD011E8035")
EUR = e.read(0x30CC4B, 4) == bytes.fromhex("805BA518")
assert USA != EUR, "unknown layout"
assert e.read(0x34824B, 2) == b"\x80\x14"
print("layout:", "USA" if USA else "EUR")


def shot(name):
    if out:
        e.screenshot(os.path.join(out, "smw_debug_bra%s_%s.png" % (tag, name)))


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
ow = e.save_state()

# --- overworld Yoshi colour ($34:824B) ---
for patched in (False, True):
    e.load_state(ow)
    e.write(0x34824B, b"\xF0\x14" if patched else b"\x80\x14")
    seq = [e.u8(0x7E0DBA)]
    for _ in range(6):
        e.press("select", 2, release=10)
        seq.append(e.u8(0x7E0DBA))
    print("map, Select x6, $0DBA:", seq, "(patched, expect 0 4 6 8 10 0 4)" if patched else "(ROM, expect all 0)")
    if patched:
        e.load_state(ow)                     # one press (cursor still on "continue"), then close
        e.press("select", 2, release=60)
        e.press("b", 2, release=40)          # the save menu Select also opens
        print("    after closing the menu: $0DBA = %d (Mario rides a Yoshi of that colour on the map)"
              % e.u8(0x7E0DBA))
        shot("yoshi")
e.write(0x34824B, b"\x80\x14")

# --- level: the one to the right of Yoshi's House ---
e.load_state(ow)
e.press("right", 4)
e.run(150)
e.press("b", 4)
e.run_until(lambda e: e.u8(0x7E0100) == 0x14, 900)
e.run(150)
print("in level $13BF = $%02X, Mario X $%04X Y $%04X, power-up $19 = %d"
      % (e.u8(0x7E13BF), e.u16(0x7E0094), e.u16(0x7E0096), e.u8(0x7E0019)))
lvl = e.save_state()
pos = lambda: (e.u16(0x7E0094), e.u16(0x7E0096))


def set_mode(n):
    """Set $1E01 with the game's own input (USA: hold L, press A; EUR: press L)."""
    for _ in range(4):
        if e.u8(0x7E1E01) == n:
            return True
        if USA:
            e.run(2, buttons="l")
            e.run(2, buttons="l+a")
            e.run(4, buttons=0)
        else:
            e.press("l", 2, release=6)
    return e.u8(0x7E1E01) == n


BRA_FREE = 0x30CC84 if USA else 0x30CC4B
ROM_FREE = e.read(BRA_FREE, 2)
ON_FREE = b"\xF0\x35" if USA else b"\xEA\xEA"
for patched in (False, True):
    e.load_state(lvl)
    e.write(BRA_FREE, ON_FREE if patched else ROM_FREE)
    label = "patched" if patched else "ROM    "
    if USA:
        seq = []
        for _ in range(4):
            e.run(2, buttons="l")
            e.run(2, buttons="l+a")
            e.run(4, buttons=0)
            seq.append(e.u8(0x7E1E01))
        print("%s L+A x4: $1E01 = %s (expect 1 2 0 1 in both: the switch is live)" % (label, seq))
        e.load_state(lvl)
        e.write(BRA_FREE, ON_FREE if patched else ROM_FREE)
        set_mode(1)
        e.run(1, buttons=0)
        meter = [e.u8(0x7E13E4)]
        e.run(1, buttons="y+right")
        meter.append(e.u8(0x7E13E4))
        e.run(5, buttons="y+right")
        meter.append(e.u8(0x7E13E4))
        speeds = []
        for _ in range(40):
            e.run(1, buttons="y+right")
            speeds.append(e.u8(0x7E007B))
        print("%s mode 1: run meter $13E4 after 0/1/6 frames = %s, $149F = $%02X, top X speed $7B in 46 frames = $%02X"
              % (label, meter, e.u8(0x7E149F), max(v for v in speeds if v < 0x80)),
              "(expect about $70 at once, $149F $70)" if patched else "(expect the meter rising from 0, $149F 0)")
        if patched:
            shot("run")
        e.load_state(lvl)
        e.write(BRA_FREE, ON_FREE if patched else ROM_FREE)
    else:
        seq = []
        for _ in range(3):
            e.press("l", 2, release=6)
            seq.append((e.u8(0x7E1E01), e.u8(0x7E0019)))
        print("%s L x3: ($1E01, $19) = %s" % (label, seq), "(expect (2,1) (0,1) (2,1))" if patched else "(expect all 0)")
        e.load_state(lvl)
        e.write(BRA_FREE, ON_FREE if patched else ROM_FREE)
    ok = set_mode(2)
    e.run(2, buttons=0)
    p0 = pos()
    e.run(20, buttons="up")
    p1 = pos()
    e.run(10, buttons="right")
    p2 = pos()
    e.run(10, buttons="right+y")
    p3 = pos()
    e.run(30, buttons=0)
    p4 = pos()
    print("%s mode 2 (%s): up 20f %s -> %s, right 10f -> %s, right+Y 10f -> %s, idle 30f -> %s, $1497 = $%02X"
          % (label, "set" if ok else "not set", "%04X,%04X" % p0, "%04X,%04X" % p1, "%04X,%04X" % p2,
             "%04X,%04X" % p3, "%04X,%04X" % p4, e.u8(0x7E1497)))
    if patched:
        print("         expect Y -40, X +20, X +60, no fall, $1497 = $FF")
        shot("freemove")
        if EUR:
            seq = []
            for _ in range(5):
                e.press("a", 2, release=6)
                seq.append(e.u8(0x7E0019))
            print("patched mode 2, A x5: $19 =", seq, "(expect +1 each, mod 4)")
    else:
        print("         expect: no free movement (Mario falls back / walks normally)")
e.write(BRA_FREE, ROM_FREE)

# --- USA only: Select + Up power-up select ($30:C576) ---
if USA:
    assert e.read(0x30C576, 2) == b"\x80\x0D"
    for patched in (False, True):
        e.load_state(lvl)
        e.write(0x30C576, b"\xF0\x0D" if patched else b"\x80\x0D")
        e.write(0x7E0DC2, 0x01)              # a mushroom in the reserve box
        e.watch(0x328008, kind="x", brk=False)
        e.log_start()
        seq = []
        for _ in range(5):
            e.run(2, buttons="up")
            e.run(2, buttons="up+select")
            e.run(8, buttons=0)
            seq.append(e.u8(0x7E0019))
        drops = len(e.log())
        e.press("select", 2, release=8)
        drops2 = len(e.log())
        e.unwatch()
        e.log_stop()
        print("%s Select+Up x5: $19 = %s, reserve drops = %d; then Select alone: drops = %d"
              % ("patched" if patched else "ROM    ", seq, drops, drops2),
              "(expect 1 2 3 0 1, 0; 1)" if patched else "(expect $19 unchanged; first press drops the reserve)")
        if patched:
            for _ in range(2):                   # 1 -> 3 (cape)
                e.run(2, buttons="up")
                e.run(2, buttons="up+select")
                e.run(8, buttons=0)
            e.run(20, buttons=0)
            print("    screenshot with $19 =", e.u8(0x7E0019))
            shot("power")
    e.write(0x30C576, b"\x80\x0D")
