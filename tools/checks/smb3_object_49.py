"""Emulator check: Super Mario Bros. 3 object $49 (main routine a bare RTL).

usage: python3 tools/checks/smb3_object_49.py [baserom_usa.sfc] [outdir]

Read from the code (USA addresses):

* Object $49: init $28:B470, main $28:D75F = RTL. The 165 bytes after it
  ($28:D760-$28:D804) are a draw routine nothing points to: six columns of
  two 8x16 sprites (tiles from $21:C10A, row = $68,x, tile $70 = blank).
* Nothing in a level list places $49. It is made by level spawner 5
  ($29:9F24, enemy-list ID $B8): every $C0 * 4 frames, while fewer than two
  $49 exist, a new one at 32 px left of the screen, variant $68,x and X speed
  $8C,x from $21:C6B1/$21:C6B5.
* $B8 is in one enemy list, $27:FF9C, used by all 8 entries of the special
  level table $21:D835 (map object $0B, tileset 10: the coin ship).

The script finds the spawner and the lists, then enters the coin ship
(World 1-1 entered with map object $1E forced to $0B at $29:C056), lets the
spawner run, and finally patches the RTL at $28:D75F to NOP (in memory) so
the main routine falls into the leftover code, and moves one $49 on screen.
Works on the original Super Mario All-Stars ROMs too.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402
from tools.disasm.opcodes import OPCODES, operand_size  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)
MAIN, INIT, OID = 0x28821C, 0x288000, 0x49
tag = os.path.splitext(os.path.basename(rom))[0].replace(" ", "_").replace("(", "").replace(")", "")


def ptr(a):
    b = e.read(a, 3)
    return b[0] | b[1] << 8 | b[2] << 16


def bank(b):
    return bytes(e.read(b << 16 | 0x8000, 0x8000))


def find_all(b, pat):
    blk, res, i = bank(b), [], 0
    while True:
        i = blk.find(pat, i)
        if i < 0:
            return res
        res.append(b << 16 | 0x8000 | i)
        i += 1


def walk(a, m=1, x=1, limit=200):
    for _ in range(limit):
        mn, mode = OPCODES[e.u8(a)]
        n = operand_size(mode, m, x)
        v = int.from_bytes(bytes(e.read(a + 1, n)), "little") if n else 0
        yield a, mn, v
        if mn == "REP":
            m, x = (0 if v & 0x20 else m), (0 if v & 0x10 else x)
        if mn == "SEP":
            m, x = (1 if v & 0x20 else m), (1 if v & 0x10 else x)
        if mn in ("RTS", "RTL"):
            return
        a += 1 + n


def enemy_lists():
    """All enemy-list addresses: world tables, special levels, alternate areas."""
    lists, layouts = {}, set()
    for w in range(9):
        rows = 0x210000 | e.u16(0x21D87D + 2 * w)
        cols = 0x210000 | e.u16(0x21D88F + 2 * w)
        en = 0x210000 | e.u16(0x21D8A1 + 2 * w)
        la = 0x210000 | e.u16(0x21D8B3 + 2 * w)
        for i in range(cols - rows):
            lists.setdefault(ptr(en + 3 * i), "world %d level table" % (w + 1))
            layouts.add(ptr(la + 3 * i))
    for lay_op, en_op, count, stride in ((0x29C0D3, 0x29C0D8, 8, 0), (0x29C0F5, 0x29C0FA, 8, 3),
                                         (0x29C146, 0x29C14B, 8, 2), (0x29C16F, 0x29C174, 8, 3),
                                         (0x29C188, 0x29C18D, 1, 2), (0x29E08A, 0x29E099, 8, 3),
                                         (0x29E1EB, 0x29E1FA, 8, 3)):
        assert e.u8(lay_op + 2) == 0x85 and e.u8(en_op + 2) == 0x85, "special-level code moved"
        lt, et = 0x210000 | e.u16(lay_op), 0x210000 | e.u16(en_op)
        for i in range(count):
            layouts.add(ptr(lt + 3 * i))
            a = ptr(et + 3 * i) if stride == 3 else 0x270000 | e.u16(et + stride * i)
            lists.setdefault(a, "special table $%06X entry %d" % (et, i))
    todo = list(layouts)
    while todo:
        p = todo.pop()
        if p >> 16 not in (0x24, 0x25, 0x26) or p & 0xFFFF < 0x8000:
            continue
        alt, aen = ptr(p), ptr(p + 3)
        if aen >> 16 == 0x27 and aen & 0xFFFF >= 0x8000:
            lists.setdefault(aen, "alternate area of layout $%06X" % p)
        if alt not in layouts:
            layouts.add(alt)
            todo.append(alt)
    return {a: o for a, o in lists.items() if a >> 16 == 0x27 and a & 0xFFFF >= 0x8000}


# --- static part ---------------------------------------------------------------
print("ROM:", os.path.basename(rom))
main = ptr(MAIN + 3 * OID)
print("object $49: init $%06X, main $%06X, byte at main = $%02X (expect $6B RTL)"
      % (ptr(INIT + 3 * OID), main, e.u8(main)))
body = list(walk(main + 1))
end = body[-1][0]
print("after it: %d bytes of code $%06X-$%06X ending in %s; JSL/JSR: %s" % (
    end + 1 - (main + 1), main + 1, end, body[-1][1],
    ", ".join("%s $%X" % (m, v) for _, m, v in body if m in ("JSL", "JSR"))))
lo = (main + 1) & 0xFFFF
refs = [a for b in range(0x20, 0x2B) for a in find_all(b, bytes([lo & 0xFF, lo >> 8]))]
print("16-bit operands or pointers equal to $%04X in banks $20-$2A: %d (expect 0)" % (lo, len(refs)))
oam = [(a, v) for a, m, v in body if m == "STA" and 0x0800 <= v < 0x0C00]
print("stores into the OAM buffer: %s" % ", ".join("$%04X,y" % v for _, v in oam))

# who makes $49: LDA #$49 / STA $0671,x in the bank $29 spawners
spawn = find_all(0x29, b"\xA9\x49\x9D\x71\x06")
disp = find_all(0x29, b"\xAD\x66\x05\xF0")[0]   # LDA $0566 / BEQ / JSL JumpEngine / dw ...
tbl = disp + 9
entries = [0x290000 | e.u16(tbl + 2 * i) for i in range(9)]
idx = max(range(9), key=lambda i: entries[i] if entries[i] <= spawn[0] else -1)
sid = 0xB3 + idx
print("$49 stored at $%06X, in spawner %d ($%06X; table $%06X); enemy-list ID $%02X"
      % (spawn[0], idx, entries[idx], tbl, sid))
lists = enemy_lists()
print("coin-ship enemy table (operand at $29:C174, map object $0B) entries: %s"
      % " ".join("$%06X" % ptr((0x210000 | e.u16(0x29C174)) + 3 * i) for i in range(8)))
hits = {}
for a, origin in sorted(lists.items()):
    q = a + 1
    while e.u8(q) != 0xFF:
        if e.u8(q) in (OID, sid):
            hits.setdefault(e.u8(q), []).append("$%06X (%s)" % (a, origin))
        q += 3
print("enemy lists scanned: %d" % len(lists))
print("lists with $49: %s (expect none)" % (hits.get(OID) or "none"))
print("lists with $%02X: %s" % (sid, hits.get(sid) or "none"))

# --- emulator part -------------------------------------------------------------
DBG_LOOP = find_all(0x20, b"\xAF\x07\x00\x70")[0]
MAPOBJ = find_all(0x29, b"\x8D\xBD\x1E\xA5\x1E\xD0")[0] + 3   # LDA $1E: map object met


def enter_coin_ship(e):
    """Title -> SMB3 file A -> map -> walk to 1-1, press A with $1E forced to $0B."""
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
    e.watch(MAPOBJ, kind="x")
    hit = e.run(600)
    e.unwatch()
    assert hit and hit is not True, "level entry not reached"
    e.write(0x7E001E, 0x0B)
    e.watch(DBG_LOOP, kind="x")
    hit = e.run(900)
    e.unwatch()
    assert hit, "did not reach the level"


def slots49():
    return [j for j in range(5) if e.u8(0x7E0661 + j) and e.u8(0x7E0671 + j) == OID]


def scroll_x():
    return e.u8(0x7E0012) << 8 | e.u8(0x7E0210)


def objx(j):
    return e.u8(0x7E0044 + j) << 8 | e.u8(0x7E005F + j)


enter_coin_ship(e)
level = e.save_state()
e.run(60)
print("\nin the level: tileset $070A = %d (expect 10), spawner $0566 = %d (expect %d)"
      % (e.u8(0x7E070A), e.u8(0x7E0566), idx))
for patched in (False, True):
    e.load_state(level)
    if patched:
        e.write(main, 0xEA)                   # RTL -> NOP: fall into the leftover code
        print("\n-- patched: $%06X RTL -> NOP" % main)
    else:
        print("\n-- unpatched")
    e.log_start(100000)
    e.watch(main, kind="x", brk=False)
    e.watch(0x7E0800, 0x7E0BFF, kind="w", brk=False)
    first = None
    for t in range(1, 31):
        e.run(60)
        L = e.log()
        if first is None and slots49():
            first = e.save_state()
        if t % 6 == 0 or t in (12, 13, 25, 26):
            sl = slots49()
            n_main = sum(1 for h in L if h.pc == main)
            n_oam = sum(1 for h in L if main < h.pc <= end and h.kind == "write")
            print("t=%2ds: $49 slots %s  X %s  (screen left edge %d)  main ran %d  OAM writes "
                  "from $%06X-$%06X: %d" % (t, sl, [objx(j) for j in sl], scroll_x(), n_main,
                                          main + 1, end, n_oam))
    e.unwatch()
    e.log_stop()
    sl = slots49()
    if out and sl:
        e.screenshot(os.path.join(out, "smb3_obj49_%s_%s.png" % ("patched" if patched else "stock", tag)))
    if first:                                 # bring the first one on screen
        e.load_state(first)
        j = slots49()[0]
        for var in (0, 1, 2):
            x = scroll_x() + 0x20 + var * 0x50
            e.write(0x7E005F + j, x & 0xFF)
            e.write(0x7E0044 + j, x >> 8)
            e.write(0x7E0071 + j, 0x50)
            e.write(0x7E0068 + j, var)
            e.run(2)
            x0 = objx(j)
            e.run(30)
            print("moved slot %d on screen (X %d, variant %d): X after 30 frames %d" % (j, x, var, objx(j)))
            if out:
                e.screenshot(os.path.join(out, "smb3_obj49_onscreen_v%d_%s_%s.png"
                                          % (var, "patched" if patched else "stock", tag)))
