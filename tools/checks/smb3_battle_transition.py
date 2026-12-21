"""Emulator check: Super Mario Bros. 3 battle-mode screen transition index.

usage: python3 tools/checks/smb3_battle_transition.py [baserom_usa.sfc] [outdir]

Read from the code (USA addresses):

* The stand-alone battle game ($20:A295) is the third choice of the SMB3
  title menu ($072B = 2, "BATTLE GAME", then Start makes it 3). The title
  only accepts it when a controller is detected in port 2 ($701FF6 = 2,
  from $4017 bit 0 at $00:86F9).
* After each round the score screen opens with $25:F956 (counter $7F3000
  1..16) and closes with $25:F9A1 (16..0). Each step rebuilds a 64-word
  tilemap row at $7F5000 ($25:F9C2), whose start values come from
  $25:F9B6/$25:F9BA/$25:F9BE indexed by $7F3002 (16-bit, 0 or 2).
* At the end of the open step $25:F965 does LDA #$02 / STA $3002, at the end
  of the close step $25:F9AE does LDA #$00 / STA $3002: absolute addressing,
  so the bank is the data bank, not $7F.

The script plays: game select -> SMB3 -> title -> BATTLE GAME, ends a round
by writing $0014 = 1 / $078C = 1 (as the round-end code does), runs the open
transition, presses Start on CONTINUE and runs the close transition. It
logs every write to $7F3002/$7F3003 from power-on, the data bank at both
stores, and the $7F5000 row for each step. Then it repeats the round end with
the two stores redirected to $7F3002 (in memory: execute watches on $25:F965
and $25:F9AE write $7F3002 = A), to show what the second shape would look
like. Works on the original Super Mario All-Stars ROMs too.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)
tag = os.path.splitext(os.path.basename(rom))[0].replace(" ", "_").replace("(", "").replace(")", "")


def shot(name):
    if out:
        e.screenshot(os.path.join(out, "smb3_battle_%s_%s.png" % (name, tag)))


def find(b, pat):
    blk = bytes(e.read(b << 16 | 0x8000, 0x8000))
    i = blk.find(pat)
    assert i >= 0, "pattern %s not found in bank $%02X" % (pat.hex(), b)
    return b << 16 | 0x8000 | i


# --- static part ---------------------------------------------------------------
print("ROM:", os.path.basename(rom))
OPEN = find(0x25, b"\xAF\x00\x30\x7F\x1A\x8F\x00\x30\x7F")
CLOSE = find(0x25, b"\xAF\x00\x30\x7F\x3A\x8F\x00\x30\x7F")
BUILD = find(0x25, b"\xC2\x30\xAF\x02\x30\x7F")
INIT = find(0x25, b"\xC2\x20\xA9\x00\x40\x8F\x04\x30\x7F")
STA_OPEN = find(0x25, b"\xA9\x02\x8D\x02\x30") + 2
STA_CLOSE = find(0x25, b"\xA9\x00\x8D\x02\x30") + 2
print("open step $%06X, close step $%06X, table builder $%06X (LDA.l $7F3002), init $%06X"
      % (OPEN, CLOSE, BUILD, INIT))
print("stores: $%06X = %s, $%06X = %s (8D = STA absolute: data bank)"
      % (STA_OPEN, bytes(e.read(STA_OPEN, 3)).hex(" "), STA_CLOSE, bytes(e.read(STA_CLOSE, 3)).hex(" ")))
tb = [(e.u8(BUILD + 10 + 6 * k) << 16) | e.u16(BUILD + 8 + 6 * k) for k in range(3)]
for t in tb:
    print("shape table $%06X: index 0 = $%04X, index 2 = $%04X" % (t, e.u16(t), e.u16(t + 2)))
longs = []
for b in range(0x00, 0x50):
    blk = bytes(e.read(b << 16 | 0x8000, 0x8000))
    for pat in (b"\x8F\x02\x30\x7F", b"\x8F\x01\x30\x7F", b"\x9C\x02\x30", b"\x8D\x02\x30"):
        i = blk.find(pat)
        while i >= 0:
            longs.append("$%06X %s" % (b << 16 | 0x8000 | i, pat.hex(" ")))
            i = blk.find(pat, i + 1)
print("STA.l $7F3001/$7F3002 anywhere: %s; STA/STZ abs $3002: %s"
      % ([x for x in longs if x.endswith("7f")] or "none", [x for x in longs if not x.endswith("7f")]))

# --- emulator part -------------------------------------------------------------
e.log_start(100000)
W3002 = e.watch(0x7F3002, 0x7F3003, kind="w", brk=False)


def logged_writes():
    return ["$%06X by $%06X = $%02X" % (h.addr, h.pc, h.value) for h in e.log() if h.watch == W3002]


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
n = e.run_until(lambda e: e.u8(0x7E00AC) == 3, 3000)
e.run(30)
print("\nSMB3 title menu ($AC = 3): $701FF6 = %d (2 = controller in port 2), $701FF4 = %d"
      % (e.u8(0x701FF6), e.u8(0x701FF4)))
for _ in range(4):
    if e.u8(0x7E072B) == 2:
        break
    e.press("down", 2, release=20)
print("cursor $072B = %d (third line, BATTLE GAME)" % e.u8(0x7E072B))
shot("title")
iw = e.watch(INIT, kind="x")
e.press("start", 2, release=0)
hit = e.run(600)
e.unwatch(iw)
assert hit and hit is not True, "battle mode not started"
print("Start: $072B = %d, battle init $%06X runs" % (e.u8(0x7E072B), INIT))
e.run(600)
shot("arena")
print("writes to $7F3002/3 since power-on: %s" % logged_writes())
arena = e.save_state()


def round_end(redirect):
    """End a round, run the open and close transitions; return {(phase, step): row}."""
    e.load_state(arena)
    rows, stores = {}, []
    e.write(0x7E078C, 1)                        # winner: player 1
    e.write(0x7E0014, 1)                        # round over
    w1 = e.watch(STA_OPEN, kind="x")
    w2 = e.watch(STA_CLOSE, kind="x")
    wo = e.watch(OPEN, kind="x", brk=False)
    wc = e.watch(CLOSE, kind="x", brk=False)
    phase = None
    for f in range(1500):
        h = e.run(1)
        while h and h is not True:              # stopped on one of the two stores
            r = e.regs()
            stores.append((h.pc, r["db"], r["a"] & 0xFF))
            if redirect:
                e.write(0x7F3002, r["a"] & 0xFF)
            h = e.run(1)
        for x in e.log():
            if x.watch == wo:
                phase = "open"
            elif x.watch == wc:
                phase = "close"
        if phase:
            step = e.u8(0x7F3000)
            key = (phase, step)
            if key not in rows:
                rows[key] = bytes(e.read(0x7F5000, 0x80))
                if step in (4, 8, 12):
                    shot("%s%02d_%s" % (phase, step, "redirected" if redirect else "stock"))
            if phase == "open" and step == 16 and "menu" not in rows:
                rows["menu"] = True
                e.run(60)
                shot("score_%s" % ("redirected" if redirect else "stock"))
                e.press("start", 2, release=0)
        if phase == "close" and e.u8(0x7F3000) == 0 and e.u8(0x7E0014) == 0:
            break
    for w in (w1, w2, wo, wc):
        e.unwatch(w)
    return rows, stores


rows0, st0 = round_end(False)
for pc, db, a in st0:
    print("store at $%06X: A = $%02X, data bank $%02X -> written to $%02X:3002 (not $7F:3002)"
          % (pc, a, db, db))
print("writes to $7F3002/3 during the round end: %s (expect none)" % (logged_writes() or "none"))
print("$7F3002 after open and close: $%04X" % e.u16(0x7F3002))
opens = sorted(k[1] for k in rows0 if k != "menu" and k[0] == "open")
closes = sorted(k[1] for k in rows0 if k != "menu" and k[0] == "close")
print("stock: open steps %s, close steps %s" % (opens, closes))

rows1, st1 = round_end(True)
diff = sorted(k for k in rows0 if k != "menu" and k in rows1 and rows0[k] != rows1[k])
print("\nwith the stores redirected to $7F3002: steps whose $7F5000 row differs: %s" % diff)
for k in (("open", 16), ("close", 12)):
    if k in rows0 and k in rows1:
        print("  %s step %d  stock      %s" % (k[0], k[1], rows0[k][:64].hex()))
        print("  %s step %d  redirected %s" % (k[0], k[1], rows1[k][:64].hex()))
