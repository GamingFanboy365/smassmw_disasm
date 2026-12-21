"""Emulator check: Lost Levels "WE PRESENT FANTASY WORLD" text (screen task 7).

usage: python3 tools/checks/lostlevels_fantasy_world_text.py [baserom_usa.sfc] [outdir]

SMBLL_QueueFantasyWorldText (USA $0D:9A4C, screen task 7) queues VRAM list
$1D (USA $0F:F58D: "WE PRESENT FANTASY WORLD / LET'S TRY 9 WORLD / WITH ONE
GAME") in game mode 1 when $0F07 is 0, then increments $0F07. Nothing else
writes $0F07, so the text is queued once per Lost Levels session.

The script:
 1. starts a new game (1-1) and shows that the list is queued, where its
    text lands in VRAM (BG1 is a 64x32 map at VRAM $0000, set at $0E:8044),
    the BG1 scroll while the intermediate screen is up, and when the text is
    wiped (SMB1_ClearTilemaps, $04:8000, at the end of the fade-out);
 2. scrolls BG1 by 256 pixels on a copy of the intermediate screen to make
    the text visible;
 3. loses a life (engine sub $0F = 6, SMBLL_PlayerLoseLife) and checks the next intermediate screen;
 4. forces the end of the World 8 ending (victory task 12,
    SMBLL_PlayerEndWorld, with world = 9 and $1680 = $90 as
    SMBLL_EndingSetNextWorld leaves them) and checks the World 9 screen;
 5. soft-resets, starts Lost Levels again directly at World 9 and checks.
Writes (to outdir) lostlevels_fantasy_world_text_{normal,scrolled,w9}.png.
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
b0d = bytes(e.read(0x0D8000, 0x8000))


def find(pat, what):
    m = re.search(pat, b0d, re.S)
    assert m, what
    return 0x0D8000 + m.start(), m


TASK7, _ = find(rb"\xAD\x70\x07\xC9\x03\xF0.\xAD\x07\x0F\xD0.\xA9\x1D", "task 7")
QUEUE = TASK7 + 12                                     # LDA #$1D
_, m = find(rb"\xBF(..)\x0F\x85\x00\xBF(..)\x0F\x85\x01", "list pointer table")
LO, HI = 0x0F0000 | int.from_bytes(m.group(1), "little"), 0x0F0000 | int.from_bytes(m.group(2), "little")
LIST = 0x0F0000 | e.u8(HI + 0x1D) << 8 | e.u8(LO + 0x1D)
WORLDCHK, _ = find(rb"\xAD\x5F\x07\xC9\x09\x90", "title world check")   # after LoadSavedProgress
PLAYERENDWORLD, _ = find(rb"\xAD\xB1\x07\xD0.\x9C\x60\x07", "SMBLL_PlayerEndWorld")
CLEAR = 0x048000 + bytes(e.read(0x048000, 0x8000)).find(bytes.fromhex("0BA92485009C1521"))

# parse list $1D: [VRAM hi, lo, len hi, len lo, data...] ... $FF
rows, p = [], LIST
while e.u8(p) != 0xFF:
    addr = e.u8(p) << 8 | e.u8(p + 1)
    n = (e.u8(p + 2) << 8 | e.u8(p + 3)) + 1
    rows.append((addr, bytes(e.read(p + 4, n))))
    p += 4 + n
print("task 7 $%06X, list $1D at $%06X, SMB1_ClearTilemaps $%06X" % (TASK7, LIST, CLEAR))
for addr, data in rows:
    s = "".join(chr(0x30 + t) if t < 10 else chr(0x37 + t) if t < 0x24 else " " if t == 0x24 else "'"
                if t in (0x75, 0x76, 0xF2) else "." if t == 0xAF else "?" for t in data[::2])
    print("  VRAM $%04X  BG1 %s screen, row %2d, col %2d-%2d: %r" % (
        addr, "right" if addr & 0x400 else "left", (addr >> 5) & 31, addr & 31,
        (addr & 31) + len(data) // 2 - 1, s))


def vw(i):
    return e.vram[2 * i] | e.vram[2 * i + 1] << 8


def text_in_vram():
    return all(vw(a + i) == (d[2 * i] | d[2 * i + 1] << 8) for a, d in rows for i in range(len(d) // 2))


def bg1_scroll():
    return e.u8(0x7E071A) << 8 | e.u8(0x7E073F)


def to_ll_title():
    e.run(600)
    e.press("start", 4)
    e.run(300)
    for _ in range(10):                  # game select cursor $0218: 1 = Lost Levels
        if e.u8(0x7E0218) == 1:
            break
        e.press("right", 4)
        e.run(40)


def watch_all():
    e.unwatch()
    for a in (TASK7, QUEUE, CLEAR):
        e.watch(a, kind="x", brk=False)
    e.log_start()


def names(log):
    n = {TASK7: "task7", QUEUE: "queue $1D", CLEAR: "ClearTilemaps", PLAYERENDWORLD: "PlayerEndWorld"}
    return [n[h.pc] for h in log]


# 1. first intermediate screen of the session (World 1-1)
to_ll_title()
print("before the game: $0F07 =", e.u8(0x7E0F07))
watch_all()
e.watch(QUEUE, kind="x")                 # stop at the queue
for _ in range(30):
    if e.press("start", 4) or e.run(60):
        break
print("1-1: queued at frame %d ($0F07 = %d, incremented next), world %d-%d" % (e.frame, e.u8(0x7E0F07), e.u8(0x7E075F) + 1, e.u8(0x7E075C) + 1))
e.unwatch(3)
e.run(2)
print("    text in VRAM: %s   BG1 scroll X = %d (text spans x = %d-%d of the 512-pixel map; screen shows %d-%d)"
      % (text_in_vram(), bg1_scroll(), 8 * (32 + (rows[0][0] & 31)), 8 * (32 + (rows[0][0] & 31) + len(rows[0][1]) // 2) - 1,
         bg1_scroll(), bg1_scroll() + 255))
print("    main screen $120B = $%02X (BG1 on: %s)" % (e.u8(0x7E120B), bool(e.u8(0x7E120B) & 1)))
st = e.save_state()
e.run(20)
if out:
    e.screenshot(os.path.join(out, "lostlevels_fantasy_world_text%s_normal.png" % tag))
e.load_state(st)
for _ in range(4):                       # show BG1's right screen
    e.write(0x7E071A, 1)
    e.write(0x7E073F, 0)
    e.step()
e.run(16)
for _ in range(4):
    e.write(0x7E071A, 1)
    e.write(0x7E073F, 0)
    e.step()
if out:
    e.screenshot(os.path.join(out, "lostlevels_fantasy_world_text%s_scrolled.png" % tag))
e.load_state(st)
e.log()
maxscroll, f = 0, 0
for f in range(1, 400):
    e.step()
    lg = names(e.log())
    if not text_in_vram():
        print("    text wiped %d frames later, screen task $073C = %d, this frame ran: %s" % (f, e.u8(0x7E073C), lg))
        break
    maxscroll = max(maxscroll, bg1_scroll())
print("    largest BG1 scroll while the text was in VRAM: %d (expect < 33: text never on screen)" % maxscroll)
for _ in range(60):
    if e.u8(0x7E0772) == 3:
        break
    e.run(10)
e.run(60)

# 2. lose a life: next intermediate screen
e.log()
e.write(0x7E000F, 6)                     # engine sub 6, SMBLL_PlayerLoseLife
lg = []
for _ in range(60):
    e.run(10)
    lg += names(e.log())
    if e.u8(0x7E0772) == 3 and "task7" in lg:
        break
print("after losing a life (lives $075A = %d): ran %s, $0F07 = %d (expect task7 without queue)"
      % (e.u8(0x7E075A), sorted(set(lg)), e.u8(0x7E0F07)))

# 3. end of the World 8 ending -> World 9 intermediate (same session)
e.log()
e.write(0x7E075F, 8)                     # what SMBLL_EndingSetNextWorld leaves: world 9,
e.write(0x7E1680, 0x90)                  # $1680 = $10 | $80
e.write(0x7E07B1, 0)
e.write(0x7E0EC4, 1)                     # final-castle world: world-8 victory task table
e.write(0x7E0770, 2)                     # victory mode, task 12 = SMBLL_PlayerEndWorld
e.write(0x7E0772, 12)
lg = []
e.watch(PLAYERENDWORLD, kind="x", brk=False)
for _ in range(120):
    e.run(5)
    lg += names(e.log())
    if e.u8(0x7E0770) == 1 and e.u8(0x7E0772) == 3:
        break
print("after the ending tail: world %d, ran %s, $0F07 = %d (expect PlayerEndWorld, task7 without queue)"
      % (e.u8(0x7E075F) + 1, sorted(set(lg)), e.u8(0x7E0F07)))

# 4. new session (soft reset), started at World 9
e.unwatch()
e.log_stop()
e.reset()
to_ll_title()
print("after reset: $0F07 =", e.u8(0x7E0F07))
e.watch(WORLDCHK, kind="x")
for _ in range(30):
    if e.press("start", 4) or e.run(60):
        break
e.unwatch()
e.write(0x7E075F, 8)                     # World 9 (as a World 9 save would give)
watch_all()
e.watch(QUEUE, kind="x")
hit = e.run(600)
print("World %d start: queued: %s ($0F07 = %d, incremented next)" % (e.u8(0x7E075F) + 1, bool(hit), e.u8(0x7E0F07)))
e.unwatch()
e.run(2)
for _ in range(4):
    e.write(0x7E071A, 1)
    e.write(0x7E073F, 0)
    e.step()
e.run(16)
for _ in range(4):
    e.write(0x7E071A, 1)
    e.write(0x7E073F, 0)
    e.step()
print("    text in VRAM:", text_in_vram())
if out:
    e.screenshot(os.path.join(out, "lostlevels_fantasy_world_text%s_w9.png" % tag))
