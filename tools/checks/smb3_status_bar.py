"""Emulator check: Super Mario Bros. 3 status-bar split IRQ ($20:F4A4, SMB3_IRQ_ModeA0).

usage: python3 tools/checks/smb3_status_bar.py [rom.sfc] [outdir]

Run it once on our ROM and once on the original Super Mario All-Stars ROM
and compare the output.

IRQ mode $A0 is picked by the NMI when $0427 = 3 ($21:CECB table; set at
$29:9C4A). To get it quickly the script enters World 1-1, scrolls right and
writes $0427 = 3. It then prints, for one frame, every write to BG1HOFS
$210D, BG1VOFS $210E, BGMODE $2105, TM $212C, CGADSUB $2131, W12SEL $2123
and TSW $212F with the scanline (V) and the master-cycle position in the
line (1364 per line; H-blank starts at about 1096, pixels at about 88),
and saves a screenshot. snes9x draws each line in one go at cycle 512
(SNES_RENDER_START_HC), so writes before that count for the whole line.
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
LOOP = next(a for a in range(0x208D00, 0x208E00) if bytes(e.read(a, 4)) == LDA_DBG)
tag = os.path.splitext(os.path.basename(rom))[0].replace(" ", "_")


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
    e.watch(LOOP, kind="x")                  # first level frame
    hit = e.run(900)
    e.unwatch()
    assert hit, "did not reach SMB3 World 1-1"
    e.run(60)


smb3_enter_1_1(e)
e.write(0x7E0661, bytes(5))                  # remove the enemies
e.run(150, buttons="right")                  # scroll so that BG1 HOFS is not 0
e.run(1, buttons=0)
e.write(0x7E0427, 3)
e.run(3)
print("IRQ mode $0100/$0101 = $%02X/$%02X (expect $A0/$A0), BG1 scroll $0210 = %d"
      % (e.u8(0x7E0100), e.u8(0x7E0101), e.u8(0x7E0210)))
NAMES = {0x210D: "BG1HOFS", 0x210E: "BG1VOFS", 0x2105: "BGMODE", 0x212C: "TM",
         0x2131: "CGADSUB", 0x2123: "W12SEL", 0x212F: "TSW"}
for reg in NAMES:
    e.watch(reg, kind="w")
last_scroll = None
for _ in range(60):
    hit = e.run(1)
    if hit is None:
        break
    r = e.regs()
    reg = hit.addr & 0xFFFF
    if 150 <= r["vcount"] < 240:
        print("  V=%3d cycle %4d  %-7s ($%04X) = $%02X  pc $%06X" % (
            r["vcount"], r["cycles"], NAMES[reg], reg, hit.value, hit.pc))
        if reg in (0x210D, 0x210E) and r["vcount"] > 180:
            last_scroll = (r["vcount"], r["cycles"])
e.unwatch()
print("last status-bar scroll write: V=%d cycle %d (%s)" % (
    last_scroll[0], last_scroll[1],
    "before the line's pixels start" if last_scroll[1] >= 1096 or last_scroll[1] < 88 else
    "after the line's pixels have started (on hardware); before snes9x's render point 512"
    if last_scroll[1] < 512 else "after snes9x's render point"))
e.run(1)
if out:
    e.screenshot(os.path.join(out, "smb3_status_bar_%s.png" % tag))
