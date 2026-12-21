"""Emulator check: Super Mario Bros. 2 debug mode (SRAM $70:0007).

usage: python3 tools/checks/smb2_debug_mode.py [baserom_usa.sfc] [outdir]

Boots the ROM, starts Super Mario Bros. 2 (World 1-1), sets $70:0007 = 1
during play and exercises each debug button. Read from the code (joypad,
$14:FA99: $F8 low byte held, $FC low byte newly pressed, $F6 high byte
held, $FA high byte newly pressed):

* $11:82D2 / $11:83FD (horizontal / vertical area loops): L (new, $FC bit
  $20) increments $021D; while bit 0 is set the frame's logic is skipped
  unless R (new, bit $10) is pressed: pause and frame advance.
* $12:8075 (player state 0): A (new, bit $80) toggles free movement $0214;
  X (new, bit $40) sets the star timer $04E1 = $30, $04C4 = 2, $04C3 = $3F
  and sound $1DE2 = $0D. While $0214 is set ($12:80A5) the d-pad picks the
  X/Y speeds from the tables at $12:8051/$12:8061 and normal movement is
  skipped.

See docs/unused_and_hidden.md, "Debug mode".
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)


def find_lda_700007(start, end):
    """Addresses of LDA $700007 in [start, end) (they move between regions)."""
    data = bytes(e.read(start, end - start))
    return [start + i for i in range(len(data) - 3) if data[i:i + 4] == b"\xAF\x07\x00\x70"]


LOOPS = find_lda_700007(0x118000, 0x118600)      # the two area-loop tests
PLAYER = find_lda_700007(0x128000, 0x128100)[0]  # the player-state-0 test
assert len(LOOPS) == 2, LOOPS
AFTER = [a + 0x1C for a in LOOPS]                 # first instruction after each loop test

e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):                      # game select cursor $0218: 2 = SMB2
    if e.u8(0x7E0218) == 2:
        break
    e.press("right", 4)
    e.run(40)
for a in LOOPS:
    e.watch(a, kind="x")
for _ in range(40):                      # file select -> title -> character select -> play
    if e.press("start", 4) or e.run(60):
        break
e.unwatch()
e.run(240)                               # let the area fade in and Mario land
in_level = lambda: e.u8(0x7E0050) == 0
for _ in range(300):
    if in_level():
        break
    e.run(1)
print("player state $50 =", e.u8(0x7E0050), "(0 = normal)")

xpos = lambda: e.u8(0x7E0014) << 8 | e.u8(0x7E0028)
ypos = lambda: e.u8(0x7E001E) << 8 | e.u8(0x7E0032)

st = e.save_state()
print("before:           $04C4 = %d  $04C3 = $%02X (health segments / health)" % (e.u8(0x7E04C4), e.u8(0x7E04C3)))
e.press("x", 4); e.run(10)
print("flag 0, X:        $04E1 =", e.u8(0x7E04E1), "(expect 0)")
e.load_state(st)
e.write(0x700007, 1); e.run(2)
e.press("x", 2, release=0)
print("flag 1, X:        $04E1 = $%02X  $04C4 = %d  $04C3 = $%02X" % (
    e.u8(0x7E04E1), e.u8(0x7E04C4), e.u8(0x7E04C3)), "(expect about $30, 2, $3F)")
e.run(6, buttons=0)
if out:
    e.screenshot(os.path.join(out, "smb2_debug_star.png"))

e.log_start()
for a in AFTER:
    e.watch(a, kind="x", brk=False)
e.log(); e.run(20); n0 = len(e.log())
print("unfrozen:         logic frames in 20 =", n0, "(expect 20)")
e.press("l", 2, release=2); e.log(); e.run(20); n1 = len(e.log())
print("L (freeze):       $021D =", e.u8(0x7E021D), " logic frames in 20 =", n1, "(expect odd, 0)")
e.log(); e.press("r", 2, release=4); n2 = len(e.log())
print("R (step):         logic frames =", n2, "(expect 1)")
e.press("l", 2, release=2); e.log(); e.run(20); n3 = len(e.log())
print("L again:          $021D =", e.u8(0x7E021D), " logic frames in 20 =", n3, "(expect even, 20)")
e.unwatch(); e.log_stop()

e.run(60, buttons=0)
e.press("a", 2, release=2)
print("A:                $0214 =", e.u8(0x7E0214), "(expect 1)")
x0, y0 = xpos(), ypos()
e.run(15, buttons="right"); x1 = xpos()
e.run(15, buttons="up"); y1 = ypos()
e.run(30, buttons=0); y2 = ypos()
print("free move:        X %d -> %d (right), Y %d -> %d (up), Y after 30 idle frames %d"
      % (x0, x1, y0, y1, y2), "(expect X up, Y down, then unchanged)")
if out:
    e.screenshot(os.path.join(out, "smb2_debug_freemove.png"))
e.press("a", 2, release=2)
print("A again:          $0214 =", e.u8(0x7E0214), "(expect 0)  player state $50 =", e.u8(0x7E0050))
e.run(60, buttons=0)
print("after 60 frames:  Y =", ypos(), "(expect larger than %d: falls again)" % y2)
