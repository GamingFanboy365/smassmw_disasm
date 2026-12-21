"""Emulator check: Lost Levels title screen, B+A+L+R clears the top score.

usage: python3 tools/checks/lostlevels_clear_top_score.py [baserom_usa.sfc] [outdir]

SMBLL_GameMenuRoutine (USA $0D:84DD, title task 3) jumps to
SMBLL_ClearTopScore ($0D:8524: zero $07C8-$07CD and SRAM $70:1FE8-$1FED,
sound 8, reset the title) when no demo is running ($70:1FF2 = 0), the held
low joypad byte $0FF8 is exactly $B0 (A+L+R) and the held high byte $0FF4
is exactly $80 (B). Start is tested first.

The script goes to the Lost Levels title, writes a top score of 123450 to
RAM and SRAM, then holds several button combinations for 10 frames each and
prints whether the score was cleared (restoring it after each test).
Writes (to outdir) lostlevels_clear_top_score_before.png / _after.png.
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

# LDA #$00 / STA $701FE8 ... : SMBLL_ClearTopScore (found by pattern: it moves between regions)
b0d = bytes(e.read(0x0D8000, 0x8000))
CLEAR = 0x0D8000 + b0d.find(bytes.fromhex("A9008FE81F708FE91F70"))
MENU = 0x0D8000 + b0d.find(bytes.fromhex("ADF40F2910F0"))   # LDA $0FF4 / AND #$10 / BEQ
print("SMBLL_GameMenuRoutine $%06X, SMBLL_ClearTopScore $%06X" % (MENU, CLEAR))

e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):                      # game select cursor $0218: 1 = Lost Levels
    if e.u8(0x7E0218) == 1:
        break
    e.press("right", 4)
    e.run(40)
e.write(0x701FE8, bytes([1, 2, 3, 4, 5, 0]))   # saved top score, read when the game starts
e.press("start", 4)                      # -> file select
e.run(60)
e.watch(MENU, kind="x")
for _ in range(20):                      # file select -> Lost Levels title (task 3)
    if e.press("start", 4) or e.run(60):
        break
e.unwatch()
e.run(120)
print("on the title: $0770 =", e.u8(0x7E0770), " demo flag $70:1FF2 =", e.u8(0x701FF2),
      " button type $70:0006 =", e.u8(0x700006))
SCORE = bytes([1, 2, 3, 4, 5, 0])


def set_score():
    e.write(0x7E07C8, SCORE)
    e.write(0x701FE8, SCORE)


set_score()
e.run(30)
st = e.save_state()
if out:
    e.screenshot(os.path.join(out, "lostlevels_clear_top_score%s_before.png" % tag))


def test(buttons, shot=False):
    e.load_state(st)
    e.watch(CLEAR, kind="x", brk=False)
    e.log_start()
    e.run(10, buttons=buttons)
    ran = any(h.pc == CLEAR for h in e.log())
    e.unwatch()
    e.log_stop()
    e.run(150, buttons=0)
    ram, sram = list(e.read(0x7E07C8, 6)), list(e.read(0x701FE8, 6))
    print("%-14s ClearTopScore ran: %-5s  $07C8 = %s  $70:1FE8 = %s" % (buttons, ran, ram, sram))
    if shot and out:
        e.screenshot(os.path.join(out, "lostlevels_clear_top_score%s_after.png" % tag))
    return ran


print("top score set to", list(SCORE))
r = {}
for b in ("b+a+l+r", "a+l+r", "b+a+l", "b+l+r", "b+a+l+r+x", "b+a+l+r+y", "b+a+l+r+up"):
    r[b] = test(b, shot=(b == "b+a+l+r"))
print("expect: only exactly B+A+L+R runs ClearTopScore and zeroes both copies. With X or Y\n"
      "added the title is left for the game select instead (X/Y exit), so the RAM copy\n"
      "is gone but SRAM $70:1FE8 keeps the score.")
