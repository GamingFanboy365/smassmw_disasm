"""Emulator check: Super Mario Bros. 2 unused level-start path ($11:819D / $11:88BA).

usage: python3 tools/checks/smb2_unused_title_card.py [baserom_usa.sfc] [outdir]

The level-start code (USA) is

  $11:817F  STZ $0217 / JSR CharacterSelect / JSR ResetAreaState
            JSR SMB2_ShowLevelTitleCard / LDA #$FF / STA $0547
  $11:8190  BRA SMB2_FadeOutAndEnterArea ($81A8)
  $11:8192  STZ $0217 / JSR CharacterSelect / JSR SMB2_ShowLevelTitleCard
  $11:819B  BRA SMB2_FadeOutAndEnterArea
  $11:819D  STZ $0217 / LDA #$80 / STA $1DE2 / JSR $88BA      (never reached)
  $11:81A8  SMB2_FadeOutAndEnterArea

$11:88BA-$11:8920 (never reached) fades out, loads graphics ($13:8936),
palettes, clears VRAM, rebuilds the title card ($11:8812), fades in and
falls into SMB2_ShowLevelTitleCard ($11:8921).

To make it run, the BRA at $11:8190 is patched IN MEMORY to branch to $819D
instead of $81A8 (80 16 -> 80 0B), so a new game runs: character select,
normal title card, then the 11 unused bytes, $11:88BA, and the normal level
entry. The addresses are found by byte pattern, so the script also runs on
EUR and on the original Super Mario All-Stars ROMs.

Prints which of the routines ran and writes (to outdir):
  smb2_unused_title_card_normal.png    the normal title card (no patch)
  smb2_unused_title_card_fadein.png      patched: the fade-in of the card $11:88BA builds (the fade-out is skipped: the screen is already off)
  smb2_unused_title_card.png           patched: the card $11:88BA builds (with an
                                       "EXTRA LIFE" line; $04EE is set to 3 first to
                                       show that it is the live count, not a leftover)
  smb2_unused_title_card_level.png     patched: the level afterwards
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
bank11 = bytes(e.read(0x118000, 0x8000))

# STZ $0217 / JSR cs / JSR reset / JSR card / LDA #$FF / STA $0547 / BRA rel
m = re.search(rb"\x9C\x17\x02\x20(..)\x20(..)\x20(..)\xA9\xFF\x8D\x47\x05\x80(.)", bank11, re.S)
START = 0x118000 + m.start()
CHARSEL = 0x110000 | int.from_bytes(m.group(1), "little")
CARD = 0x110000 | int.from_bytes(m.group(3), "little")
BRA1 = START + 17
ENTER = BRA1 + 2 + m.group(4)[0]
# STZ $0217 / LDA #$80 / STA $1DE2 / JSR unused  (followed by SMB2_FadeOutAndEnterArea)
u = re.search(rb"\x9C\x17\x02\xA9\x80\x8D\xE2\x1D\x20(..)", bank11, re.S)
PATH = 0x118000 + u.start()
UNUSED = 0x110000 | int.from_bytes(u.group(1), "little")
assert PATH + 11 == ENTER, (hex(PATH), hex(ENTER))
LOADER = 0x138936
print("start path $%06X, BRA at $%06X -> $%06X; unused path $%06X -> JSR $%06X; card $%06X"
      % (START, BRA1, ENTER, PATH, UNUSED, CARD))
print("unused routine calls $13:8936:", bytes(e.read(UNUSED, 0x20)).find(b"\x22\x36\x89\x13") >= 0)

e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):                      # game select cursor $0218: 2 = SMB2
    if e.u8(0x7E0218) == 2:
        break
    e.press("right", 4)
    e.run(40)
e.watch(CHARSEL, kind="x")
for _ in range(40):                      # file select -> title -> character select
    if e.press("start", 4) or e.run(60):
        break
e.unwatch()
e.run(120)                               # character select is up
st = e.save_state()
rom0 = bytes(e.read(BRA1, 2))


def play(patched):
    e.load_state(st)
    e.write(BRA1, rom0 if not patched else bytes([0x80, (PATH - (BRA1 + 2)) & 0xFF]))
    seen = {}
    for a, n in ((CARD, "SMB2_ShowLevelTitleCard"), (PATH, "unused path"), (UNUSED, "unused routine"),
                 (LOADER, "loader $13:8936"), (ENTER, "SMB2_FadeOutAndEnterArea")):
        e.watch(a, kind="x", brk=False)
        seen[a] = n
    e.log_start()
    e.press("a", 4)                      # pick Mario
    order, shots, f0 = [], {}, e.frame
    for _ in range(900):
        e.step()
        for h in e.log():
            if not order or order[-1][1] != seen[h.pc]:
                order.append((e.frame - f0, seen[h.pc]))
                if h.pc == UNUSED:
                    shots["fade"] = e.frame - f0 + 6
                    print("  lives $04EE at the unused routine = %d; set to 3 (the card should show 3)"
                          % e.u8(0x7E04EE))
                    e.write(0x7E04EE, 3)
        t = e.frame - f0
        if out and shots.get("fade") == t:
            e.screenshot(os.path.join(out, "smb2_unused_title_card%s_fadein.png" % tag))
        if (order and order[-1][1] == "SMB2_ShowLevelTitleCard" and "card" not in shots
                and (not patched or "fade" in shots)):
            shots["card"] = t + 60
        if shots.get("card") == t:
            name = "smb2_unused_title_card%s%s.png" % (tag, "" if patched else "_normal")
            if out:
                e.screenshot(os.path.join(out, name))
            shots["card"] = -1
        if order and order[-1][1] == "SMB2_FadeOutAndEnterArea" and "level" not in shots:
            shots["level"] = t + 120
        if shots.get("level") == t:
            if patched and out:
                e.screenshot(os.path.join(out, "smb2_unused_title_card%s_level.png" % tag))
            break
    e.unwatch()
    e.log_stop()
    e.write(BRA1, rom0)
    return order


print("normal :", play(False))
print("  (expect title card, then SMB2_FadeOutAndEnterArea; no unused code)")
r = play(True)
print("patched:", r)
print("  (expect title card, unused path, unused routine, loader, title card again, enter area)")
print("player state $50 =", e.u8(0x7E0050), " area $0533 =", e.u8(0x7E0533), "(level running)")
