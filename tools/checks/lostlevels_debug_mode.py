"""Emulator check: Super Mario Bros.: The Lost Levels debug mode (SRAM $70:0007).

usage: python3 tools/checks/lostlevels_debug_mode.py [baserom_usa.sfc] [outdir]

Boots the ROM, starts Lost Levels 1-1, sets $70:0007 = 1 during play and
exercises each debug button. Read from the code (joypad copies, $0D:96A8:
$0FF8 low byte held, $0FFA low byte newly pressed, $0FF4 high byte held,
$0FF6 high byte newly pressed; with button type A, $0F:D000 also ORs the
A/X bits of $0FF8/$0FFA into $0FF4/$0FF6 bits 7/6):

* $0D:8097 (frame loop): L (new) increments $15E5; while it is odd the
  game logic is skipped unless R is newly pressed (pause / frame advance).
* $0D:AE5F -> $0F:DEFE (player): A (new, $0FFA) sets $0756 = 1 (big),
  X (new) sets $0756 = 2 (fire); Select (new, $0FF6) toggles free movement
  $0E73 (copied to $0716). In free movement the star timer $07AF is held at
  $10 and, every 8th frame with R held, Right = time 999, Left = time 000
  and free movement off, Up = extra life ($0F:DF81), Down = nothing
  ($0F:DF88). Without R, a *new* press of B ($0FF6 bit 7) on a frame with
  ($09 & 7) == 0 toggles $0754/$0756 (SMB1 uses B *held*, $0FF4), and
  the d-pad moves the player directly.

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
e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):                      # game select cursor $0218: 1 = Lost Levels
    if e.u8(0x7E0218) == 1:
        break
    e.press("right", 4)
    e.run(40)
for _ in range(30):                      # file select -> title -> play
    if e.u8(0x7E0770) == 1 and e.u8(0x7E0772) == 3:
        break
    e.press("start", 4)
    e.run(60)
e.run(200)
assert e.u8(0x7E0770) == 1, "did not reach Lost Levels gameplay"

st = e.save_state()
e.press("a", 4); e.run(10)
print("flag 0, A:        $0756 =", e.u8(0x7E0756), "(expect 0)")
e.load_state(st)
e.write(0x700007, 1); e.run(2)
e.run(10, buttons="a")
print("flag 1, A held:   $0756 =", e.u8(0x7E0756), "(expect 1, big: new press)")
e.run(4, buttons=0)
e.press("x", 4); e.run(10)
print("flag 1, X:        $0756 =", e.u8(0x7E0756), "(expect 2, fire)")
if out:
    e.screenshot(os.path.join(out, "lostlevels_debug_fire.png"))
e.press("l", 4); e.run(2); a = e.u8(0x7E0009); e.run(20); b = e.u8(0x7E0009)
print("L (freeze):       $15E5 =", e.u8(0x7E15E5), " frame counter", a, "->", b, "(expect odd, equal)")
e.press("r", 2, release=4)
print("R (step):         frame counter", e.u8(0x7E0009), "(expect +1)")
e.press("l", 4); e.run(10)
print("L again:          $15E5 =", e.u8(0x7E15E5), " frame counter", e.u8(0x7E0009), "(expect even, running)")
e.press("select", 4); e.run(4)
print("Select:           $0E73 =", e.u8(0x7E0E73), " $0716 =", e.u8(0x7E0716), " $07AF =", e.u8(0x7E07AF),
      "(expect non-zero, 1, 16)")
timer = lambda: [e.u8(0x7E07E9 + i) for i in range(3)]
e.run(16, buttons="r+right"); print("R+Right:          timer", timer(), "(expect 9 9 9)")
e.run(16, buttons="r+left"); print("R+Left:           timer", timer(), " $0E73 =", e.u8(0x7E0E73),
                                    "(expect 0 0 0, 0)")
e.run(4, buttons=0)
for _ in range(3):                       # Select toggles; make sure it is on
    if e.u8(0x7E0E73):
        break
    e.press("select", 4); e.run(4)
print("free movement on: $0E73 =", e.u8(0x7E0E73))
e.log_start()
e.watch(0x0FDF81, kind="x", brk=False)   # R+Up: JSL SMB1_GiveExtraLife
e.watch(0x0FDF88, kind="x", brk=False)   # R+Down: do-nothing branch
for d in ("up", "down"):
    e.log(); e.run(16, buttons="r+" + d)
    print(f"R+{d.capitalize():5}           ran", sorted({"$%06X" % h.pc for h in e.log()}),
          "(expect $0FDF81)" if d == "up" else "(expect $0FDF88)")
e.unwatch(); e.log_stop()
e.run(4, buttons=0)

# B: a new press toggles big/small only on a frame where ($09 & 7) == 0
vals = []
for _ in range(32):
    e.run(1, buttons="b")
    vals.append(e.u8(0x7E0756))
e.run(1, buttons=0)
flips = sum(1 for i in range(1, len(vals)) if vals[i] != vals[i - 1])
print("B held 32 frames: $0756 changed", flips, "times (expect 0 or 1; SMB1 B held would toggle every 8 frames)")
res = []
for k in range(8):
    e.run_until(lambda em: em.u8(0x7E0009) & 7 == k, 20)
    before = (e.u8(0x7E0754), e.u8(0x7E0756))
    e.press("b", 1, release=10)
    after = (e.u8(0x7E0754), e.u8(0x7E0756))
    res.append("%d:%s" % (k, "toggle" if before != after else "-"))
print("B new press after frame with ($09&7)=k:", " ".join(res), "(expect exactly one toggle)")

x0 = e.u8(0x7E0219); y0 = e.u8(0x7E0237)
e.run(30, buttons="right"); e.run(20, buttons="up")
print("free move:        X %d -> %d, Y %d -> %d" % (x0, e.u8(0x7E0219), y0, e.u8(0x7E0237)),
      "(expect X up, Y down)")
if out:
    e.screenshot(os.path.join(out, "lostlevels_debug_freemove.png"))
