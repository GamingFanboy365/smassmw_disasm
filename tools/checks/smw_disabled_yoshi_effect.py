"""Emulator check: SMW disabled Yoshi-mount effect ($32:8BB8 RTS, minor extended sprite $0B).

usage: python3 tools/checks/smw_disabled_yoshi_effect.py [baserom_usa.sfc] [outdir]

The Yoshi code that mounts Mario (USA $31:ED38-$31:ED6D: contact with Yoshi's
back while falling, $C2,x = 1, sounds $1DFA = 2 / $1DFC = $1F) calls
JSL $32:8BB0 -> JSR $32:8BB8, which is a lone RTS. The 86 bytes after it
($32:8BB9-$32:8C0E) would spawn two minor extended sprites $0B at Yoshi's
feet (Y + $1C, X = Mario X + $0C / - $04) with X speeds +$40 / -$40. Nothing
else spawns minor extended sprite $0B (only $0B itself, which leaves a
16-frame trail copy every 4 frames).

The script starts a new game with Yoshi carried over ($0DC1 = 1), enters
Yoshi's House riding Yoshi, jumps off, then drops Mario onto Yoshi's back
twice from the same save state: once as in the ROM, once with the RTS at
$32:8BB8 replaced by NOP (in memory). Prints for each frame after the mount
how many minor extended sprite slots ($17F0) hold type $0B, and writes
smw_disabled_yoshi_effect_{rom,patched}.png (full frame) and
smw_disabled_yoshi_effect_zoom.png (Yoshi's feet, ROM above, patched below,
3 frames apart).
"""
import os
import re
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
tag = "" if "baserom_usa" in os.path.basename(rom) else "_" + re.sub(r"\W+", "_", os.path.basename(rom).rsplit(".", 1)[0])
e = Emulator(rom)
RTS = 0x328BB8
MOUNT_CALL = 0x31ED64
assert e.read(MOUNT_CALL, 4) == b"\x22\xB0\x8B\x32" and e.u8(RTS) == 0x60, "addresses differ"


def boot_smw_overworld():
    e.run(630)
    e.press("start", 4)
    e.run_until(lambda e: e.u8(0x7E00E0) == 2 and e.u8(0x7E00E1) == 1, 1500)
    while e.u8(0x7E0218) != 4:                    # game ring -> SMW
        e.press("right", 4)
        e.run(60)
    e.run(30)
    e.press("start", 4)
    e.run(60)
    e.press("start", 4)                          # file A (new game)
    for t in range(4000):
        e.step()
        if e.u8(0x7FFF00) == 10 and e.u8(0x7E0100) == 0x0E:
            break
        if t % 90 == 45:
            e.press("start", 4)
    assert e.u8(0x7E0100) == 0x0E, "no overworld"
    e.run(120)


boot_smw_overworld()
e.write(0x7E0DC1, 1)                     # Yoshi carried into the next level
e.write(0x7E13C7, 4)                     # Yoshi colour (level, overworld)
e.write(0x7E0DBA, 4)
e.press("b", 4)                          # enter Yoshi's House
e.run_until(lambda e: e.u8(0x7E0100) == 0x14, 600)
e.run(120)
print("in level $%03X, riding Yoshi $187A = %d" % (e.u16(0x7E010B), e.u8(0x7E187A)))
e.run(50, buttons="right")               # away from the message block
e.run(30, buttons=0)
e.run(3, buttons="a")                    # spin-jump off
e.run(60, buttons=0)
e.run(40, buttons="left")
e.run(30, buttons=0)
slot = [i for i in range(12) if e.u8(0x7E009E + i) == 0x35 and e.u8(0x7E14C8 + i)][0]
yx = e.u8(0x7E00E4 + slot) | e.u8(0x7E14E0 + slot) << 8
yy = e.u8(0x7E00D8 + slot) | e.u8(0x7E14D4 + slot) << 8
print("off Yoshi: $187A = %d, Yoshi in slot %d at X $%04X Y $%04X" % (e.u8(0x7E187A), slot, yx, yy))
st = e.save_state()
crops = {}
for patched in (False, True):
    e.load_state(st)
    e.write(RTS, 0xEA if patched else 0x60)
    e.write(0x7E0094, yx.to_bytes(2, "little"))          # Mario above Yoshi, falling
    e.write(0x7E0096, (yy - 0x30).to_bytes(2, "little"))
    e.write(0x7E007D, 0x20)
    e.write(0x7E0072, 0x0C)
    e.watch(MOUNT_CALL, kind="x", brk=False)
    e.log_start()
    mount, counts, xs = None, [], None
    for k in range(40):
        e.step()
        if e.log() and mount is None:
            mount = k
        n = [i for i in range(12) if e.u8(0x7E17F0 + i) == 0x0B]
        if mount is not None:
            counts.append(len(n))
            if k == mount and n:
                xs = ["%+d" % ((e.u8(0x7E1808 + i) | e.u8(0x7E18EA + i) << 8) - yx) for i in n]
            if k - mount in (3, 6) and out:
                crops[(patched, k - mount)] = e.image().crop((yx - e.u16(0x7E001A) - 56, yy - e.u16(0x7E001C) - 8,
                                                              yx - e.u16(0x7E001A) + 72, yy - e.u16(0x7E001C) + 40))
            if k - mount == 6 and out:
                e.screenshot(os.path.join(out, "smw_disabled_yoshi_effect%s_%s.png" % (tag, "patched" if patched else "rom")))
    e.unwatch()
    e.log_stop()
    print("%-8s mount call at frame %s, riding $187A = %d; type-$0B slots per frame from the mount: %s"
          % ("patched" if patched else "ROM", mount, e.u8(0x7E187A), counts[:24]))
    if xs:
        print("         spawned at X offsets from Yoshi:", xs, "Y = Yoshi Y + $1C")
e.write(RTS, 0x60)
print("expect: ROM 0 everywhere; patched: the pair (X = Mario X + 12 / - 4, moved one frame) plus\n"
      "trail copies from the first frame, all gone after about 22 frames")
if out and crops:
    w, h = 128, 48
    img = Image.new("RGB", (w * 2, h * 2))
    for (p, d), c in crops.items():
        img.paste(c, ((d // 3 - 1) * w, int(p) * h))
    img.resize((w * 2 * 4, h * 2 * 4), Image.NEAREST).save(os.path.join(out, "smw_disabled_yoshi_effect%s_zoom.png" % tag))
