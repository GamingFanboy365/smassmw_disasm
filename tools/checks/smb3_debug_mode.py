"""Emulator check: Super Mario Bros. 3 debug mode (SRAM $70:0007).

usage: python3 tools/checks/smb3_debug_mode.py [baserom_usa.sfc] [outdir]

Boots the ROM, enters World 1-1 of Super Mario Bros. 3, sets $70:0007 = 1
during play and exercises each debug button. Read from the code:

* $20:8D90 (level frame loop): L (new press, $F8|$F9 bit $20) increments
  $EC; while $EC is odd the rest of the frame is skipped, except on a frame
  where R is newly pressed (bit $10): pause and frame advance.
* $23:C340 (player update): Select (new, $F6|$F7 bit $20) sets the star
  timer $0553 = $E0 and $02C6 = 3 / $02C7 = 0 (what a Starman does, without
  the music); A (new, bit $80) toggles free movement $023D; X (new, bit $40)
  increments the power-up $BB, wrapping 7 -> 0.
* $23:C4FA (SMB3_DebugFreeMove): while $023D is set the d-pad sets the X/Y
  speeds $8B/$9D to +-$30 directly (no gravity, no collision).

See docs/unused_and_hidden.md, "Debug mode".
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None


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
    e.watch(DBG_LOOP, kind="x")              # first level frame
    hit = e.run(900)
    e.unwatch()
    assert hit, "did not reach SMB3 World 1-1"
    e.run(120)


e = Emulator(rom)
# the frame-loop debug test is at $20:8D90 (USA) or $20:8D91 (EUR)
DBG_LOOP = 0x208D90 if bytes(e.read(0x208D90, 4)) == b"\xAF\x07\x00\x70" else 0x208D91
assert bytes(e.read(DBG_LOOP, 4)) == b"\xAF\x07\x00\x70", "LDA $700007 not found"
smb3_enter_1_1(e)
xpos = lambda: e.u8(0x7E0043) << 8 | e.u8(0x7E005E)
ypos = lambda: e.u8(0x7E0055) << 8 | e.u8(0x7E0070)

st = e.save_state()
e.press("x", 4); e.run(10)
print("flag 0, X:         $BB =", e.u8(0x7E00BB), "(expect 0)")
e.press("select", 4); e.run(4)
print("flag 0, Select:    $0553 =", e.u8(0x7E0553), "(expect 0)")
e.load_state(st)

e.write(0x700007, 1); e.run(2)
seen = []
for _ in range(8):
    e.press("x", 4); e.run(10)
    seen.append(e.u8(0x7E00BB))
print("flag 1, X x8:      $BB =", seen, "(expect 1 2 3 4 5 6 0 1)")
if out:
    e.press("x", 4); e.run(10)                # -> 2 (fire)
    e.screenshot(os.path.join(out, "smb3_debug_fire.png"))
e.press("select", 4); e.run(2)
print("Select:            $0553 =", hex(e.u8(0x7E0553)), " $02C6 =", e.u8(0x7E02C6),
      "(expect about $E0, 3)")

# L freeze / R step: count passes through the frame logic after the debug test
e.log_start()
e.watch(DBG_LOOP + 0x23, kind="x", brk=False)  # first instruction after the test
e.log(); e.run(20); n0 = len(e.log())
print("unfrozen:          logic frames in 20 =", n0, "(expect 20)")
e.press("l", 2, release=2); e.log(); e.run(20); n1 = len(e.log())
print("L (freeze):        $EC =", e.u8(0x7E00EC), " logic frames in 20 =", n1, "(expect odd, 0)")
e.log(); e.press("r", 2, release=4); n2 = len(e.log())
print("R (step):          logic frames =", n2, "(expect 1)")
e.press("l", 2, release=2); e.log(); e.run(20); n3 = len(e.log())
print("L again:           $EC =", e.u8(0x7E00EC), " logic frames in 20 =", n3, "(expect even, 20)")
e.unwatch(); e.log_stop()

# A toggles free movement
e.run(30)
e.press("a", 2, release=2)
print("A:                 $023D =", e.u8(0x7E023D), "(expect 1)")
x0, y0 = xpos(), ypos()
e.run(30, buttons="right"); x1 = xpos()
e.run(30, buttons="up"); y1 = ypos()
e.run(30, buttons=0); y2 = ypos()
print("free move:         X %d -> %d (right), Y %d -> %d (up), Y after 30 idle frames %d"
      % (x0, x1, y0, y1, y2), "(expect X up, Y down, Y unchanged: no gravity)")
if out:
    e.screenshot(os.path.join(out, "smb3_debug_freemove.png"))
e.press("a", 2, release=2)
print("A again:           $023D =", e.u8(0x7E023D), "(expect 0)")
e.run(60)
print("after 60 frames:   Y =", ypos(), "(expect larger than %d: falls again)" % y2)
