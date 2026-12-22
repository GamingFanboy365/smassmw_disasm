"""Emulator check: Super Mario Bros. 3 unused window-wave routine $2A:841D (USA).

usage: python3 tools/checks/smb3_unused_window_wave.py [baserom_usa.sfc] [outdir]

$2A:841D (90 bytes) follows the lone RTL at $2A:841C (SMB3_LevelFrameStub).
The only call to $2A:841C is the JSL at $20:8CEA in SMB3_LevelFrameLoop, taken
only when $034D != 0; the RTL makes it a no-op. Read from the code, the routine
expects 8-bit A and X/Y, D = 0 ($00 loop counter, $02 base word, $15 frame
counter); it sets DB = $7F itself. It writes 32 words ($2A:BC0A[X..], X = $0249
& $FE, 8-bit X so it wraps inside the 256-byte table) + the word $0212 into
eight 64-byte blocks $7F:9200-$93FF, adds 2 to $0249 every 4th frame ($15 & 3
= 0), and sets bit 7 of $0293 (HDMA channel 7 enable, copied to $420C in NMI).

Patches (in memory only):
  A  $20:8CE8 BEQ -> NOP NOP (always take the JSL) and $2A:841C RTL -> NOP
     (fall into $2A:841D). Run in World 1-1.
  B  as A, plus $0200 (W12SEL) = $22 and $020A (TMW) = $03 every frame, so
     window 1 masks BG1/BG2 on the main screen.
  C  as B, plus the channel 7 indirect table $2A:F859 replaced by the channel 6
     one ($2A:F860, which points at $7F:9200/$92E0), and the routine's
     LDA.l $000212 ($2A:8432) replaced by LDA #$C040 (window left $40, right $C0)
     so the wave is visible.
See docs/unused_and_hidden.md, "Unused graphics and data".
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402
import numpy as np  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
if out:
    os.makedirs(out, exist_ok=True)
e = Emulator(rom)
assert bytes(e.read(0x208CE5, 9)) == bytes.fromhex("AD4D03F004221C842A"), "USA SMB3 loop not found"
assert e.u8(0x2A841C) == 0x6B

DBG_LOOP = 0x208D90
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
e.press("right", 4); e.run(60)
e.press("up", 4); e.run(60)
e.press("a", 4)
e.watch(DBG_LOOP, kind="x")
assert e.run(900), "did not reach SMB3 World 1-1"
e.unwatch()
e.run(120)
st = e.save_state()

e.log_start()
e.watch(0x2A841C, kind="x", brk=False)
e.run(60)
print("unpatched 1-1:     $034D =", e.u8(0x7E034D), " stub $2A:841C runs in 60 frames:", len(e.log()),
      "(expect 0, 0)")
e.unwatch(); e.log_stop()
e.load_state(st)
e.run(60)
ref = np.asarray(e.image()).copy()

# A: let the stub fall through into the routine
e.load_state(st)
e.write(0x208CE8, b"\xEA\xEA")
e.write(0x2A841C, b"\xEA")
e.watch(0x2A841D, kind="x")
hit = e.run(5)
r = e.regs()
print("A: routine entered  m8=%d x8=%d D=$%04X DB=$%02X (expect 1 1 $0000)" % (r["m8"], r["x8"], r["d"], r["db"]))
e.unwatch()
e.load_state(st)                          # same 60 frames as the unpatched reference
p0 = e.u8(0x7E0249)
e.run(60)
img = np.asarray(e.image()).copy()
tab = bytes(e.read(0x2ABC0A, 256))
buf = bytes(e.read(0x7F9200, 512))
print("A: $0293 = $%02X (expect bit 7 set), $0249 %d -> %d (about +2 per 4 frames), $0212 = $%04X"
      % (e.u8(0x7E0293), p0, e.u8(0x7E0249), e.u16(0x7E0212)))
blocks_equal = all(buf[i * 64:(i + 1) * 64] == buf[:64] for i in range(8))
print("A: $7F:9200 holds 8 equal 64-byte blocks:", blocks_equal, " words:",
      sorted({int.from_bytes(buf[i:i + 2], "little") for i in range(0, 64, 2)}), "(expect 6-9 + $0212)")
print("A: wave table words:", sorted({int.from_bytes(tab[i:i + 2], "little") for i in range(0, 256, 2)}),
      " period 64 bytes:", all(tab[i] == tab[i % 64] for i in range(256)))
print("A: pixels changed on screen vs unpatched: %d (expect 0: no window enabled)" % int((ref != img).any(-1).sum()))
if out:
    e.screenshot(os.path.join(out, "smb3_wave_A_patched_only.png"))

# B: enable window 1 on BG1/BG2 (main screen)
for _ in range(60):
    e.write(0x7E0200, 0x22); e.write(0x7E020A, 0x03); e.run(1)
if out:
    e.screenshot(os.path.join(out, "smb3_wave_B_window_on.png"))

# C: channel 7 reads the $7F:9200 buffer, routine base word forced to $C040
e.write(0x2AF859, bytes(e.read(0x2AF860, 7)))
e.write(0x2A8432, b"\xA9\x40\xC0\xEA")
edges_all = []
for k in range(3):
    for _ in range(20 if k == 0 else 6):
        e.write(0x7E0200, 0x22); e.write(0x7E020A, 0x03); e.run(1)
    im = np.asarray(e.image()).astype(int)
    bg = im[100, 120]
    edges = []
    for y in range(48, 190, 4):
        xs = [x for x in range(40, 120) if (im[y, x:150] == bg).all()]
        edges.append(xs[0] if xs else None)
    edges_all.append(edges)
    print("C: $0249 = %3d  masked area's left edge every 4th line from y=48:" % e.u8(0x7E0249), edges)
    if out:
        e.screenshot(os.path.join(out, "smb3_wave_C%d.png" % k))
print("(expect a left edge wavering between x=70 and 73 = $40 + 6..9 with a 32-line period, shifting between shots)")
if out:
    from PIL import Image
    Image.open(os.path.join(out, "smb3_wave_C0.png")).crop((50, 40, 100, 160)).resize((200, 480), Image.NEAREST) \
        .save(os.path.join(out, "smb3_wave_C0_edge_x4.png"))
