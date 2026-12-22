"""Emulator check: the shell's unreferenced title tile animation at $00:B8C9 (USA).

usage: python3 tools/checks/shell_unused_title_anim.py [baserom_usa.sfc] [outdir]

$00:B8C9 (EUR $00:B8D9) has the shape of the title-screen tile animations that
Shell_AnimateTitleTilemap ($00:B73F) calls every 9 frames: it takes pattern
$B8F4[($0207 & 3) * 2] ($BC38, $BC46, $BC38), writes it with
Shell_PatchTitleTilemap ($00:BA72) at offset $054E of the title tilemap copy
$7F:0000 (row 21, column 7: 2 tiles, then 3 tiles on the next row), and steps
$0207 0, 1, 2, then $80, $81, $82, $80 ... (it never reaches index 3).

Patch (in memory): the driver's JSR Shell_TitleTileAnim_05FC at $00:B74D is
turned into JSR $B8C9 (reference run: JSR $B8BE, an RTS, so the only difference
between the two runs is the unused routine). 05FC has to be the one replaced:
it reads $0206 as a 16-bit word (LDA $0206 / ASL / TAX at $00:B89D), so with
$0207 non-zero it would index far past its 3-entry table. Also shown: what
happens when the unused routine is called *in addition* (replacing 0458's
JSR at $00:B753 instead), which leaves 05FC running with $0207 set.
See docs/unused_and_hidden.md, "Unused graphics and data".
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
if out:
    os.makedirs(out, exist_ok=True)
e = Emulator(rom)
assert bytes(e.read(0x00B74D, 3)) == b"\x20\x9B\xB8" and e.u8(0x00B8BE) == 0x60 \
    and bytes(e.read(0x00B8C9, 3)) == b"\xC2\x30\xAD", "USA shell title code not found"
ptrs = [e.u16(0x00B8F4 + 2 * i) for i in range(3)]


def pattern(a):
    words = []
    while True:
        w = e.u16(0x000000 | a)
        words.append("%04X" % w)
        a += 2
        if w & 0x8000:
            return " ".join(words)


print("patterns:", ", ".join("$%04X = %s" % (p, pattern(p)) for p in ptrs))
print("no JSR/JMP to $B8C9 in bank $00:",
      not any(bytes(e.read(a, 3)) in (b"\x20\xC9\xB8", b"\x4C\xC9\xB8") for a in range(0x8000, 0xFFFD)))

# the title animation driver runs in two stretches; the second (title step $1A,
# frames ~1717-2030) is in full colour
e.run(1700)
st = e.save_state()


def run(target, at=0x00B74D, orig=b"\x20\x9B\xB8"):
    e.load_state(st)
    e.write(at, b"\x20" + target.to_bytes(2, "little"))
    fr = {}
    for i in range(1700, 2040):
        e.run(1)
        fr[i] = (np.asarray(e.image()).copy(), bytes(e.read(0x7F054E, 4)))
    e.write(at, orig)
    return fr


ref = run(0xB8BE)
e.log_start()
e.watch(0x00B8C9, kind="x", brk=False)
e.watch(0x7E0207, kind="w", brk=False)
pat = run(0xB8C9)
log = e.log()
e.unwatch(); e.log_stop()
print("calls of $00:B8C9:", sum(1 for h in log if h.pc == 0x00B8C9),
      " $0207 values written:", [h.value for h in log if h.pc != 0x00B8C9][:10])
diff_frames = [i for i in ref if (ref[i][0] != pat[i][0]).any()]
boxes = set()
for i in diff_frames:
    ys, xs = np.nonzero((ref[i][0] != pat[i][0]).any(-1))
    boxes.add((int(xs.min()), int(xs.max()), int(ys.min()), int(ys.max())))
print("frames that differ: %d; differing pixel boxes (x0,x1,y0,y1): %s" % (len(diff_frames), sorted(boxes)))
print("expect only pixels inside x 56-79, y 168-183 (tilemap offset $054E, row 21 col 7, 2+3 tiles)")
frame_b = next(i for i in sorted(pat) if i >= 1975 and pat[i][1] == b"\xFB\x01\xFC\x01") + 1  # uploaded next frame
frame_a = next(i for i in sorted(pat) if i > frame_b and pat[i][1] == b"\x87\x00\x88\x00") + 1
print("pattern $BC46 on screen from frame %d (%d pixels differ), $BC38 again from %d (%d differ)"
      % (frame_b, int((ref[frame_b][0] != pat[frame_b][0]).any(-1).sum()),
         frame_a, int((ref[frame_a][0] != pat[frame_a][0]).any(-1).sum())))
if out:
    Image.fromarray(ref[frame_b][0]).save(os.path.join(out, "shell_title_anim_ref.png"))
    Image.fromarray(pat[frame_b][0]).save(os.path.join(out, "shell_title_anim_B8C9.png"))
    cells = [ref[frame_b][0], pat[frame_a][0], pat[frame_b][0]]
    s = Image.new("RGB", (64 * 3 + 12, 48), "white")
    for k, c in enumerate(cells):
        s.paste(Image.fromarray(c).crop((40, 150, 104, 198)), (k * 70, 0))
    s.resize((s.width * 5, s.height * 5), Image.NEAREST).save(os.path.join(out, "shell_title_anim_zoom.png"))

# side effect if it were simply added: 05FC reads $0206/$0207 as one word
jsr_0458 = bytes(e.read(0x00B753, 3))
both = run(0xB8C9, at=0x00B753, orig=jsr_0458)
ref2 = run(0xB8BE, at=0x00B753, orig=jsr_0458)
n = max(int((both[i][0] != ref2[i][0]).any(-1).sum()) for i in both)
print("called alongside 05FC (replacing 0458's JSR): up to %d pixels differ in one frame" % n,
      "(05FC indexes its table with $0206 | $0207 << 8)")
if out:
    i = max(both, key=lambda k: int((both[k][0] != ref2[k][0]).any(-1).sum()))
    Image.fromarray(both[i][0]).save(os.path.join(out, "shell_title_anim_with_05FC.png"))
