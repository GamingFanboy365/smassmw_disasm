"""Emulator check: SMB2's second area stream (bank $13) is the BG2 decoration layer (USA).

usage: python3 tools/checks/smb2_stream2_bg2.py [baserom_usa.sfc] [outdir]

SMB2_LoadLevelStream2 ($12:FD9A) clears the map $7F:2000-$BFFF to $FF and then
calls SMB2_ParseAreaStream2 ($13:9729, JSL at $12:FDD1) once per area of the
level. The script starts SMB2 World 1-1 twice from the same state, once as is
and once with that JSL replaced by four NOPs (in memory), and stops right after
$12:FD9A returns (RTL at $12:FDDE) to set the area to enter ($0534) to 3 (an
underground area of 1-1; the starting area 0 gets nothing from stream 2), then
compares the screens, the $7F:2000 map, and VRAM. Layer registers in SMB2's
area: BG1SC $2107 = $03 (map at VRAM $0000), BG2SC $2108 = $13 (map at VRAM
$1000), both 64x64. Changes in VRAM $1000-$1FFF are BG2's tilemap.
See docs/rom_map.md, "Hand-sized data".
"""
import os
import sys
from collections import Counter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
if out:
    os.makedirs(out, exist_ok=True)
AREA = int(sys.argv[3]) if len(sys.argv) > 3 else 3
e = Emulator(rom)
JSL = b"\x22\x29\x97\x13"
assert bytes(e.read(0x12FDD1, 4)) == JSL and e.u8(0x12FDDE) == 0x6B, "USA SMB2 stream-2 call not found"

e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):
    if e.u8(0x7E0218) == 2:
        break
    e.press("right", 4)
    e.run(40)
st0 = e.save_state()

res = {}
for name, patch in (("with", False), ("without", True)):
    e.load_state(st0)
    e.write(0x12FDD1, b"\xEA" * 4 if patch else JSL)
    e.log_start()
    e.watch(0x139729, kind="x", brk=False)
    e.watch(0x12FDDE, kind="x")
    for _ in range(40):
        e.press("start", 4)
        if e.run(60):
            break
    calls = sum(1 for h in e.log() if h.pc == 0x139729)
    e.unwatch(); e.log_stop()
    level, area = e.u8(0x7E0533), e.u8(0x7E0534)
    e.step()
    e.write(0x7E0534, AREA)
    e.run(298)
    e.log_start()
    e.watch(0x002107, 0x002108, kind="w", brk=False)
    e.watch(0x00212C, 0x00212D, kind="w", brk=False)
    e.run(2)
    regs = Counter("$%04X=$%02X" % (h.addr & 0xFFFF, h.value) for h in e.log())
    e.unwatch(); e.log_stop()
    print("%-7s stream-2 parses: %d (level $0533 = %d, start area %d -> %d); per-frame writes: %s"
          % (name, calls, level, area, AREA, " ".join(sorted(regs))))
    res[name] = (np.asarray(e.image()).copy(), np.frombuffer(bytes(e.vram), np.uint8).copy(),
                 np.frombuffer(bytes(e.read(0x7F2000, 0xA000)), np.uint8).copy())
    if out:
        e.screenshot(os.path.join(out, "smb2_stream2_area%d_%s.png" % (AREA, name)))
e.write(0x12FDD1, JSL)

a, b = res["with"], res["without"]
print("screen: %d pixels differ" % int((a[0] != b[0]).any(-1).sum()))
m = np.nonzero(a[2] != b[2])[0]
print("map $7F:2000-$BFFF: %d bytes differ, $%06X-$%06X; without stream 2 they are all $FF: %s"
      % (len(m), 0x7F2000 + m.min(), 0x7F2000 + m.max(), bool((b[2][m] == 0xFF).all())))
v = np.nonzero(a[1] != b[1])[0] // 2
print("VRAM words that differ by 1K block:", {"$%04X" % k: n for k, n in sorted(Counter(v & 0xFC00).items())},
      "(BG1 map $0000-$0FFF, BG2 map $1000-$1FFF, BG tiles from $2000)")
if out:
    s = Image.new("RGB", (520, 224), "white")
    s.paste(Image.fromarray(a[0]), (0, 0))
    s.paste(Image.fromarray(b[0]), (264, 0))
    s.save(os.path.join(out, "smb2_stream2_area%d_pair.png" % AREA))
