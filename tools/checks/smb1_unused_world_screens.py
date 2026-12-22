"""Emulator check: unreferenced world-number screen layouts (SMB1 and Lost Levels, USA).

usage: python3 tools/checks/smb1_unused_world_screens.py [baserom_usa.sfc] [outdir]

The world/lives screen copies a common list and then the per-level list
base + table[$0E21-1] into the VRAM update buffer $1A02 until the word $FFFF
(SMB1: routine $04:92E7, table $04:927E, base $04:9DEB, copy loop $04:9434,
graphics-set byte $04:92C7[$0E21-1]; Lost Levels: routine $0E:8F43, table
$0E:8DCF, base $0E:9C4D, copy loop $0E:900D, graphics-set byte $0E:8E7F).

For each game the script stops at the screen routine for World 1-1 ($0E21 = 1),
writes table entry 0 (and graphics-set byte 0) in memory so that 1-1 uses
another list, runs 60 frames and saves the screen. It does this for every
list the table uses (contact sheet) and for the lists no entry reaches:
  SMB1 $04:A7F9, $04:AA73, $04:AC4B
  Lost Levels $0E:A5AF, $0E:A8D7, $0E:AAAF, $0E:AB51
The graphics-set byte for an unreferenced list is taken from the used list it
looks like (given below); the sprites (Goomba, Koopa) are 1-1's whatever the
list. See docs/unused_and_hidden.md, "Unused graphics and data".
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402
from PIL import Image  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
if out:
    os.makedirs(out, exist_ok=True)
e = Emulator(rom)
# LDA table,x / TAX / LDA base,x in both games (USA addresses)
assert bytes(e.read(0x049430, 7)) == bytes.fromhex("BD7E92AABDEB9D"), "USA SMB1 world-screen code not found"
assert bytes(e.read(0x0E9009, 7)) == bytes.fromhex("BDCF8DAABD4D9C"), "USA Lost Levels world-screen code not found"

GAMES = {
    # name: (game-select cursor, routine, table, entries, base, style table, unused lists with style)
    "smb1": (0, 0x0492E7, 0x04927E, 32, 0x9DEB, 0x0492C7,
             [(0xA7F9, 0x0D), (0xAA73, 0x0E), (0xAC4B, 0x27)]),
    "lostlevels": (1, 0x0E8F43, 0x0E8DCF, 52, 0x9C4D, 0x0E8E7F,
                   [(0xA5AF, 0x0D), (0xA8D7, 0x0E), (0xAAAF, 0x27), (0xAB51, 0x27)]),
}


def reach(cursor, routine):
    e.reset()
    e.run(600)
    e.press("start", 4)
    e.run(300)
    for _ in range(10):
        if e.u8(0x7E0218) == cursor:
            break
        e.press("right", 4)
        e.run(40)
    e.watch(routine, kind="x")
    hit = None
    for _ in range(30):
        e.press("start", 4)
        hit = e.run(60)
        if hit:
            break
    e.unwatch()
    assert hit, "world screen routine not reached"
    return e.save_state()


for game, (cursor, routine, table, n, base, styles, unused) in GAMES.items():
    bank = table & 0xFF0000
    orig_tab = bytes(e.read(table, 2 * n))
    orig_sty = bytes(e.read(styles, n))
    st = reach(cursor, routine)
    print(game, ": stopped at $%06X with $0E21 = %d" % (routine, e.u8(0x7E0E21)))
    used = {}
    for i in range(n):
        used.setdefault(base + int.from_bytes(orig_tab[2 * i:2 * i + 2], "little"), (i, orig_sty[i]))
    print("  lists the table uses:", " ".join("$%04X" % a for a in sorted(used)))
    print("  unreferenced lists in the table:", [("$%04X" % a, a in used) for a, _ in unused], "(expect all False)")

    def show(lst, style):
        e.load_state(st)
        e.write(table, (lst - base).to_bytes(2, "little"))
        e.write(styles, style)
        e.run(60)
        img = e.image()
        e.write(table, orig_tab[:2])
        e.write(styles, orig_sty[:1])
        return img

    cells = [("$%04X" % a, show(a, s)) for a, (i, s) in sorted(used.items())]
    for a, s in unused:
        img = show(a, s)
        # the list ends with $FFFF: check the copy stopped inside it
        end = bytes(e.read(bank | a, 0x200)).find(b"\xFF\xFF")
        print("  $%02X:%04X with graphics set $%02X shown; list length to $FFFF: %d bytes"
              % (bank >> 16, a, s, end + 2))
        cells.append(("$%04X*" % a, img))
        if out:
            img.save(os.path.join(out, "%s_world_screen_%04X.png" % (game, a)))
    if out:
        w, h = 144, 100
        sheet = Image.new("RGB", (w * 4, h * ((len(cells) + 3) // 4)), "white")
        for k, (_, img) in enumerate(cells):
            sheet.paste(img.crop((56, 100, 200, 200)), ((k % 4) * w, (k // 4) * h))
        sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST) \
            .save(os.path.join(out, "%s_world_screens_sheet.png" % game))
        print("  sheet order:", " ".join(c for c, _ in cells), "(* = unreferenced)")
