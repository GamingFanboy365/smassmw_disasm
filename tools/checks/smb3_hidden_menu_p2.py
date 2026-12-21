"""Emulator check: controller-2 shortcuts of the hidden SMB3 title menu ($AC = 7).

usage: python3 tools/checks/smb3_hidden_menu_p2.py [baserom_usa.sfc] [outdir]

Read from the code (USA addresses), $20:B940 (title state 7):

* $F3 is controller 2's held buttons, high byte of $421A: B $80, Y $40,
  Select $20, Start $10, Up $08, Down $04, Left $02, Right $01.
* ($F3 & $C1) == $C1, B+Y+Right (the d-pad, not the R button): JMP $20:CB93
  (SMB3_Ending_PartB_Init).
* ($F3 & $C4) == $C4, B+Y+Down: JMP $20:C614 (SMB3_Ending_Init), the ending
  that $20:8FB5 starts after the last castle ($078E set); it later jumps to
  $20:CB93 itself ($20:C7C4).

The script opens the SMB3 title, writes $AC = 7, then holds each combination
on controller 2 (and B+Y+R with the shoulder button, which should do
nothing), and takes screenshots of what follows. Works on the original
Super Mario All-Stars ROMs too.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator, buttons_mask  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)
tag = os.path.splitext(os.path.basename(rom))[0].replace(" ", "_").replace("(", "").replace(")", "")


def find(b, pat):
    blk = bytes(e.read(b << 16 | 0x8000, 0x8000))
    i = blk.find(pat)
    assert i >= 0, "pattern not found"
    return b << 16 | 0x8000 | i


# LDA $F3 / AND #$C1 / CMP #$C1 / BNE +3 / JMP xxxx, then the same with #$C4
m = find(0x20, b"\xA5\xF3\x29\xC1\xC9\xC1\xD0\x03\x4C")
PART_B = 0x200000 | e.u16(m + 9)
assert bytes(e.read(m + 11, 8)) == b"\xA5\xF3\x29\xC4\xC9\xC4\xD0\x03" and e.u8(m + 19) == 0x4C
ENDING = 0x200000 | e.u16(m + 20)
print("ROM:", os.path.basename(rom))
print("hidden menu test at $%06X: B+Y+Right -> $%06X, B+Y+Down -> $%06X" % (m, PART_B, ENDING))

# Game select -> SMB3 (cursor $0218 = 3) -> file A -> SMB3 title.
e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):
    if e.u8(0x7E0218) == 3:
        break
    e.press("right", 4)
    e.run(40)
e.press("start", 4)
e.run(120)
e.press("start", 4)
e.run(800)
e.write(0x7E00AC, 7)
e.run(30)
print("title: $AC = %d (expect 7)" % e.u8(0x7E00AC))
menu = e.save_state()

for combo, name in (("b+y+r", "BYshoulderR"), ("b+y+right", "BYRight"), ("b+y+down", "BYDown")):
    e.load_state(menu)
    wa = e.watch(PART_B, kind="x")
    wb = e.watch(ENDING, kind="x")
    e.buttons2 = buttons_mask(combo)
    hit = e.run(60)
    f3 = e.u8(0x7E00F3)                       # at the jump (or after 60 frames)
    e.buttons2 = 0
    e.unwatch(wa)
    e.unwatch(wb)
    got = hit.pc if hit and hit is not True else None
    print("\npad 2 %-10s: $F3 = $%02X -> %s" % (combo, f3, "jumps to $%06X" % got if got else
                                                "no jump; $AC = %d" % e.u8(0x7E00AC)))
    if not got:
        continue
    # follow it: log a few landmarks and take pictures
    e.log_start(100000)
    e.watch(PART_B, kind="x", brk=False)
    seen_b = None
    for t in range(1, 61):
        e.run(60)
        if seen_b is None and any(h.pc == PART_B for h in e.log()):
            seen_b = t
        if out and t in (3, 8, 15, 25, 40, 60):
            e.screenshot(os.path.join(out, "smb3_p2_%s_%02ds_%s.png" % (name, t, tag)))
    e.unwatch()
    e.log_stop()
    print("  after 60 s: $AC = %d, $0100 = $%02X; part B ($%06X) reached after %s s"
          % (e.u8(0x7E00AC), e.u8(0x7E0100), PART_B, "-- (started there)" if got == PART_B
             else seen_b if seen_b else "-- (not within 60)"))
