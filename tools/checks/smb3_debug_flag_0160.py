"""Emulator check: Super Mario Bros. 3 leftover debug flag $7E:0160 = $80.

usage: python3 tools/checks/smb3_debug_flag_0160.py [baserom_usa.sfc] [outdir]

$0160 is only ever set (to $80) by the unreachable title state 7
($20:B9DC). Two places test it (read from the code):

* $23:CCB0: Select (new press, $18 bit $20) with neither B nor Y held
  ($17 & $C0; with button type A, A/X are merged into those bits) sets
  $0578 = ($BB + 1) mod 7, plus 1: starts the transformation to the next
  power-up (0 small .. 6, then back to 0); Select while B/Y (or A/X) is held toggles $0577 (Goomba shoe).
* $23:C2F0: with $0160 = $80 the time-up check is skipped, so the timer
  reaching 000 does not kill the player.

The script enters World 1-1, writes $0160 = $80 and tries both.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)
LDA_DBG = b"\xAF\x07\x00\x70"
DBG_LOOP = 0x208D90 if bytes(e.read(0x208D90, 4)) == LDA_DBG else 0x208D91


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


smb3_enter_1_1(e)
print("in 1-1:              $0160 = $%02X  $BB = %d  $0577 = %d" % (e.u8(0x7E0160), e.u8(0x7E00BB), e.u8(0x7E0577)))
st = e.save_state()
e.press("select", 2, release=60)
print("$0160 = 0, Select:   $BB = %d  $0577 = %d (expect 0, 0)" % (e.u8(0x7E00BB), e.u8(0x7E0577)))
e.load_state(st)

e.write(0x7E0160, 0x80)
e.log_start()
e.watch(0x7E0578, kind="w", brk=False)
seq = []
for _ in range(8):
    e.write(0x7E0661, bytes(5))          # remove the enemies (object states) so nothing hits Mario
    e.log()
    e.press("select", 2, release=2)
    w = [h.value for h in e.log() if h.value]
    e.run(90, buttons=0)
    seq.append("%d($0578=%s)" % (e.u8(0x7E00BB), w[-1] if w else "-"))
e.unwatch(); e.log_stop()
print("$0160 = $80, Select x8: $BB after each =", " ".join(seq),
      "(expect $BB to step 1 2 3 4 5 6 0 1, $0578 = $BB + 1)")
if out:
    e.screenshot(os.path.join(out, "smb3_0160_powerup.png"))

e.run(2, buttons="b")
e.run(2, buttons="b+select")
e.run(60, buttons=0)
print("B + Select:          $0577 = %d (expect 1)" % e.u8(0x7E0577))
if out:
    e.screenshot(os.path.join(out, "smb3_0160_shoe.png"))
e.run(2, buttons="y")
e.run(2, buttons="y+select")
e.run(30, buttons=0)
print("Y + Select:          $0577 = %d (expect 0 again)" % e.u8(0x7E0577))
e.run(2, buttons="a")
e.run(2, buttons="a+select")
e.run(30, buttons=0)
print("A + Select:          $0577 = %d (expect 1: A is merged into the B bit with type A)" % e.u8(0x7E0577))

# time up: set the timer digits to 0 0 1 and let it run out
for flag in (0x80, 0x00):
    e.load_state(st)
    e.write(0x7E0160, flag)
    e.write(0x7E05EE, bytes([0, 0, 1]))
    e.run(240, buttons=0)
    print("$0160 = $%02X, timer 001 -> 240 frames: timer %s  $BF = %d  (expect %s)" % (
        flag, list(e.read(0x7E05EE, 3)), e.u8(0x7E00BF),
        "alive, $BF unchanged" if flag else "$BF = 3, player killed"))
