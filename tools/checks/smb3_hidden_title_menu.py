"""Emulator check: Super Mario Bros. 3 title-screen state 7 ($20:B940).

usage: python3 tools/checks/smb3_hidden_title_menu.py [baserom_usa.sfc] [outdir]

The title-screen state machine (table at $20:B3AD, index $AC) has an eighth
state that nothing selects. Read from the code:

* Up/Down change the starting world $03FE (0-7, wrapping).
* Select toggles one/two players ($072B).
* B adds 5 lives ($0736, up to 99).
* Start sets the SMB3 debug switch $0160 = $80 and starts the game.
* On controller 2, B+Y+R and B+Y+Down jump to $20:CB93 and $20:C614.

The script opens SMB3 from the game-select screen, waits for the title,
writes $AC = 7 and tries each button.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)


def shot(name):
    if out:
        e.screenshot(os.path.join(out, name))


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
print("title:        $AC = %d (expect 1)  $0160 = $%02X (expect not $80)  lives $0736 = %d"
      % (e.u8(0x7E00AC), e.u8(0x7E0160), e.u8(0x7E0736)))

e.write(0x7E00AC, 7)
e.run(30)
worlds = []
for _ in range(3):
    e.press("down", 2, release=20)
    worlds.append(e.u8(0x7E03FE))
for _ in range(2):
    e.press("up", 2, release=20)
    worlds.append(e.u8(0x7E03FE))
print("Up/Down:      $03FE after each press = %s (expect changes, 0-7)" % worlds)
e.press("select", 2, release=20)
print("Select:       $072B = %d (expect 1, two players)" % e.u8(0x7E072B))
lives = e.u8(0x7E0736)
e.press("b", 2, release=20)
print("B:            lives $0736 %d -> %d (expect +5)" % (lives, e.u8(0x7E0736)))
shot("smb3_title_state7.png")
world = e.u8(0x7E03FE)
e.press("start", 2, release=5)
print("Start:        $0160 = $%02X (expect $80)" % e.u8(0x7E0160))
e.run(400)
print("on the map:   world $0727 = %d (expect %d, the chosen world)" % (e.u8(0x7E0727), world))
shot("smb3_title_state7_map.png")
