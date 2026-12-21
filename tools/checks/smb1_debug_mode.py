"""Emulator check: Super Mario Bros. debug mode (SRAM $70:0007).

usage: python3 tools/checks/smb1_debug_mode.py [baserom_usa.sfc] [outdir]

Boots the ROM, starts SMB1 1-1, sets $70:0007 = 1 during play and exercises
each debug button, printing the RAM each one should change. See
docs/unused_and_hidden.md, "Debug mode".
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
for _ in range(30):                     # title -> game select -> SMB1 -> play
    if e.u8(0x7E0770) == 1 and e.u8(0x7E0772) == 3:
        break
    e.press("start", 4)
    e.run(60)
e.run(200)
assert e.u8(0x7E0770) == 1, "did not reach SMB1 gameplay"

st = e.save_state()
e.press("a", 4); e.run(10)
print("flag 0, A:        $0756 =", e.u8(0x7E0756), "(expect 0)")
e.load_state(st)
e.write(0x700007, 1); e.run(2)
e.press("a", 4); e.run(10)
print("flag 1, A:        $0756 =", e.u8(0x7E0756), "(expect 1, big)")
e.press("x", 4); e.run(10)
print("flag 1, X:        $0756 =", e.u8(0x7E0756), "(expect 2, fire)")
if out:
    e.screenshot(os.path.join(out, "smb1_debug_fire.png"))
e.press("l", 4); e.run(2); a = e.u8(0x7E0009); e.run(20); b = e.u8(0x7E0009)
print("L (freeze):       frame counter", a, "->", b, "(expect equal)")
e.press("r", 2, release=4)
print("R (step):         frame counter", e.u8(0x7E0009), "(expect +1)")
e.press("l", 4); e.run(10)
e.press("select", 4); e.run(4)
print("Select:           $0E73 =", e.u8(0x7E0E73), " $07AF =", e.u8(0x7E07AF), "(expect non-zero, 16)")
timer = lambda: [e.u8(0x7E07E9 + i) for i in range(3)]
e.run(16, buttons="r+right"); print("R+Right:          timer", timer(), "(expect 9 9 9)")
e.run(16, buttons="r+left"); print("R+Left:           timer", timer(), " $0E73 =", e.u8(0x7E0E73), "(expect 0 0 0, 0)")
for _ in range(3):                       # Select toggles; make sure it is on
    if e.u8(0x7E0E73):
        break
    e.press("select", 4); e.run(4)
print("free movement on: $0E73 =", e.u8(0x7E0E73))
e.log_start()
e.watch(0x03B0C3, kind="x", brk=False)   # SMB1_Debug_GiveExtraLife
e.watch(0x03B0CA, kind="x", brk=False)   # do-nothing branch
for d in ("up", "down"):
    e.log(); e.run(16, buttons="r+" + d)
    print(f"R+{d.capitalize():5}           ran", sorted({"$%06X" % h.pc for h in e.log()}),
          "(expect $03B0C3)" if d == "up" else "(expect $03B0CA)")
