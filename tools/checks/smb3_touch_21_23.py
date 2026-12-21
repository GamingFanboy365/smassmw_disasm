"""Emulator check: Super Mario Bros. 3 objects $21-$23 and their touch handler.

usage: python3 tools/checks/smb3_touch_21_23.py [baserom_usa.sfc] [outdir]

Read from the code (USA addresses):

* Objects $21, $22, $23: init $28:86D3 (bare RTL), main $28:9471 (walk with
  gravity, turn at walls, draw a 16x16 sprite, check player contact), touch
  $28:9489 (via the touch table $28:8438): clears the slot ($0661,x = 0) and
  does JSL $20:F58A with A = ID - $20 (1, 2 or 3).
* $20:F58A is "JSR $F60D" and then falls into $20:F58D (redraw the three
  card slots). $20:F60D (store A in the first free card slot $1D9C) ends in
  RTL, which pulls three bytes where JSR pushed two: it returns to
  <low byte of the JSL return address>:F58D, i.e. $97:F58D.

The script lists the touch entries, follows the JSL/JSR, scans every enemy
list reachable from the level tables for IDs $21-$23, then enters World 1-1,
puts each object next to Mario (slot 0: ID, state 1, position) and walks
into it. Works on the original Super Mario All-Stars ROMs too (addresses
are found by searching the code).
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
TOUCH, MAIN, INIT = 0x288438, 0x28821C, 0x288000


def ptr(a):
    b = e.read(a, 3)
    return b[0] | b[1] << 8 | b[2] << 16


def walk(a, stop=("RTS", "RTL", "RTI", "JMP", "JML", "BRA", "BRL"), limit=80):
    """Yield (addr, mnemonic, operand value) with M=X=8 bits until a stop opcode."""
    for _ in range(limit):
        mn, mode = OPCODES[e.u8(a)]
        n = operand_size(mode, 1, 1)
        v = int.from_bytes(bytes(e.read(a + 1, n)), "little") if n else 0
        yield a, mn, v
        if mn in stop:
            return
        a += 1 + n


def find_in_bank(bank, pat):
    blk = bytes(e.read(bank << 16 | 0x8000, 0x8000))
    i = blk.find(pat)
    return None if i < 0 else bank << 16 | 0x8000 | i


# --- enemy lists reachable from the level tables ------------------------------
def enemy_lists():
    """All enemy-list addresses: world tables, special levels, alternate areas."""
    lists, layouts = set(), set()
    for w in range(9):                       # world tables (pointers in bank $21)
        rows = 0x210000 | e.u16(0x21D87D + 2 * w)
        cols = 0x210000 | e.u16(0x21D88F + 2 * w)
        en = 0x210000 | e.u16(0x21D8A1 + 2 * w)
        la = 0x210000 | e.u16(0x21D8B3 + 2 * w)
        for i in range(cols - rows):
            lists.add(ptr(en + 3 * i))
            layouts.add(ptr(la + 3 * i))
    # special levels: operands of LDA tbl / STA $2B and LDA tbl / STA $31 in bank $29
    for lay_op, en_op, count, stride in ((0x29C0D3, 0x29C0D8, 8, 0), (0x29C0F5, 0x29C0FA, 8, 3),
                                         (0x29C146, 0x29C14B, 8, 2), (0x29C16F, 0x29C174, 8, 3),
                                         (0x29C188, 0x29C18D, 1, 2), (0x29E08A, 0x29E099, 8, 3),
                                         (0x29E1EB, 0x29E1FA, 8, 3)):
        assert e.u8(lay_op + 2) == 0x85 and e.u8(en_op + 2) == 0x85, "special-level code moved"
        lt, et = 0x210000 | e.u16(lay_op), 0x210000 | e.u16(en_op)
        for i in range(count):
            layouts.add(ptr(lt + 3 * i))
            if stride == 3:
                lists.add(ptr(et + 3 * i))
            else:                             # 16-bit pointers into bank $27 (stride 0 = one word)
                lists.add(0x270000 | e.u16(et + stride * i))
    todo = list(layouts)
    while todo:                               # layout header: bytes 0-2 alt layout, 3-5 alt enemies
        p = todo.pop()
        if p >> 16 not in (0x24, 0x25, 0x26) or p & 0xFFFF < 0x8000:
            continue
        alt, aen = ptr(p), ptr(p + 3)
        if aen >> 16 == 0x27 and aen & 0xFFFF >= 0x8000:
            lists.add(aen)
        if alt not in layouts:
            layouts.add(alt)
            todo.append(alt)
    return sorted(a for a in lists if a >> 16 == 0x27 and a & 0xFFFF >= 0x8000)


def ids_in_lists(lists):
    found = {}
    for a in lists:
        q = a + 1
        while e.u8(q) != 0xFF:
            found.setdefault(e.u8(q), []).append(a)
            q += 3
    return found


# --- static part ---------------------------------------------------------------
print("ROM:", os.path.basename(rom))
for oid in (0x21, 0x22, 0x23):
    print("object $%02X:  init $%06X  main $%06X  touch $%06X"
          % (oid, ptr(INIT + 3 * oid), ptr(MAIN + 3 * oid), ptr(TOUCH + 3 * oid)))
handler = ptr(TOUCH + 3 * 0x21)
jsl = [v for a, mn, v in walk(handler) if mn == "JSL"]
assert len(jsl) == 1, "touch handler has no single JSL"
target = jsl[0]
first = list(walk(target, limit=1))[0]
print("touch handler JSL $%06X; there: %s $%04X" % (target, first[1], first[2]))
assert first[1] == "JSR"
sub = (target & 0xFF0000) | first[2]
body = list(walk(sub))
rtl_at, last = body[-1][0], body[-1][1]
print("JSR target $%06X ends with %s at $%06X  (expect RTL: a near JSR into an RTL routine)"
      % (sub, last, rtl_at))
lists = enemy_lists()
found = ids_in_lists(lists)
print("enemy lists scanned: %d; lists with $21/$22/$23: %s (expect none)"
      % (len(lists), {"$%02X" % k: ["$%06X" % a for a in found[k]] for k in (0x21, 0x22, 0x23)
                      if k in found} or "none"))

# --- emulator part -------------------------------------------------------------
DBG_LOOP = None
for a in range(0x208000, 0x20A000):            # LDA $700007 at the level frame loop
    if bytes(e.read(a, 4)) == b"\xAF\x07\x00\x70":
        DBG_LOOP = a
        break
assert DBG_LOOP, "level frame loop not found"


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
    e.watch(DBG_LOOP, kind="x")
    hit = e.run(900)
    e.unwatch()
    assert hit, "did not reach SMB3 World 1-1"
    e.run(120)


def logic_frames(n):
    """Run n frames and count passes through the level frame loop."""
    e.log_start(10000)
    i = e.watch(DBG_LOOP, kind="x", brk=False)
    e.log()
    e.run(n)
    k = len(e.log())
    e.unwatch(i)
    e.log_stop()
    return k


tag = os.path.splitext(os.path.basename(rom))[0].replace(" ", "_").replace("(", "").replace(")", "")
smb3_enter_1_1(e)
level = e.save_state()
print("in 1-1: slots $0661 = %s, cards $1D9C = %s, level frames in 60 = %d"
      % ([e.u8(0x7E0661 + i) for i in range(5)], [e.u8(0x7E1D9C + i) for i in range(3)],
         logic_frames(60)))

for oid in (0x21, 0x22, 0x23):
    e.load_state(level)
    mx = e.u8(0x7E0043) << 8 | e.u8(0x7E005E)
    x = mx + 0x30
    e.write(0x7E0671, oid)
    e.write(0x7E0661, 1)                      # state 1 = run init, then 2 = normal
    e.write(0x7E005F, x & 0xFF)
    e.write(0x7E0044, x >> 8)
    e.write(0x7E0071, e.u8(0x7E0070))
    e.write(0x7E0056, e.u8(0x7E0055))
    for a in (0x7E008C, 0x7E009E, 0x7E0669, 0x7E0679, 0x7E0769, 0x7E00A7):
        e.write(a, 0)
    e.log_start(10000)
    e.watch(ptr(MAIN + 3 * oid), kind="x", brk=False)
    e.run(20)
    nmain = len(e.log())
    e.unwatch()
    e.log_stop()
    print("\nobject $%02X spawned: state $0661 = %d, main ran %d times in 20 frames, X = %d (Mario %d)"
          % (oid, e.u8(0x7E0661), nmain, e.u8(0x7E0044) << 8 | e.u8(0x7E005F), mx))
    if out:
        e.screenshot(os.path.join(out, "smb3_obj%02X_%s.png" % (oid, tag)))
    e.watch(handler, kind="x")
    hit = e.run(240, buttons="right")
    assert hit and hit is not True, "Mario did not touch the object"
    print("touch handler $%06X runs (A = ID - $20 later), frame %d" % (handler, e.frame))
    e.unwatch()
    e.watch(rtl_at, kind="x")
    hit = e.run(1)
    assert hit and hit is not True, "RTL not reached"
    r = e.regs()
    s = bytes(e.read(0x7E0000 + r["s"] + 1, 6))
    dest = (s[2] << 16) | ((s[1] << 8 | s[0]) + 1)
    print("at the RTL $%06X: stack = %s -> returns to $%06X (expect bank = low byte of the JSL "
          "return address, not $%02X)" % (rtl_at, s.hex(" "), dest, target >> 16))
    print("card slots $1D9C now = %s" % [e.u8(0x7E1D9C + i) for i in range(3)])
    e.unwatch()
    e.watch(dest, kind="x")
    hit = e.run(1)
    e.unwatch()
    if hit and hit is not True:
        ins = list(walk(dest, stop=("BRK", "RTS", "RTL", "RTI", "JMP", "JML", "BRA", "BRL", "COP", "STP"),
                        limit=6))
        print("executes at $%06X: %s" % (dest, "; ".join("%s $%X" % (m, v) for _, m, v in ins)))
        print("BRK vector $00:FFE6 = $%04X" % e.u16(0x00FFE6))
    e.run(1)
    n = logic_frames(60)
    r = e.regs()
    print("after the touch: level frames in the next 60 = %d (expect 0: hung), PC = $%06X"
          % (n, r["pbpc"]))
    if out:
        e.run(30)
        e.screenshot(os.path.join(out, "smb3_touch%02X_after_%s.png" % (oid, tag)))
