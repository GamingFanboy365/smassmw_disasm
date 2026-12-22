"""Check: the shell's unreferenced copy of the Lost Levels ending-graphics routine (USA).

usage: python3 tools/checks/shell_unused_ending_gfx.py [baserom_usa.sfc] [outdir]

Compares SMBLL_UnusedQueueEndingGfxChunk ($00:C5C3) with the used
SMBLL_QueueEndingGFXChunk ($00:C555, called at $0D:8795 during the ending walk):
both queue one $800-byte DMA per call through $0285 (source), $0287 (bank),
$0288 (length $0800), $028A (VRAM word address) and $0B76, chunk $0F83 (then
INC $0F83). The script prints the code difference and both 10-entry tables,
and checks in the emulator that the bank $07 sources of the unused copy are
the same bytes the Lost Levels start DMAs from $07:8000 to VRAM $6000
($00:D52E), so that each unused chunk would go back to the place it was first
loaded. The unused routine itself is not executed (nothing calls it; it is
described from the code). See docs/unused_and_hidden.md.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
out = sys.argv[2] if len(sys.argv) > 2 else None
e = Emulator(rom)
used = bytes(e.read(0x00C555, 0x32))
unused = bytes(e.read(0x00C5C3, 0x2E))
assert used[:3] == b"\xAD\x83\x0F" and unused[:4] == b"\x8B\x4B\xAB\xDA", "USA code not found"
print("used   $00:C555:", used.hex())
print("unused $00:C5C3:", unused.hex())
# used: LDA $0F83 / CMP #$0A / BCS rtl / PHB PHK PLB PHX / ASL TAX ...
# unused: PHB PHK PLB PHX / LDA $0F83 / ASL TAX ...  (no CMP #$0A bound)
print("used starts with LDA $0F83 / CMP #$0A / BCS:", used[3:6] == b"\xC9\x0A\xB0")
print("unused has a CMP #$0A:", b"\xC9\x0A" in unused)
norm_used = used[7:]                       # drop LDA $0F83 / CMP #$0A / BCS
norm_unused = unused[:4] + unused[7:]      # drop the LDA $0F83 after PHB PHK PLB PHX
for a, b in ((b"\xF1\xC5", b"\x87\xC5"), (b"\x19\xC6", b"\xAF\xC5"), (b"\x05\xC6", b"\x9B\xC5")):
    norm_unused = norm_unused.replace(a, b)
same_body = norm_used == norm_unused
print("rest identical apart from the three table addresses:", same_body)

w = lambda a, n: [e.u16(a + 2 * i) for i in range(n)]
ub, us, uv = w(0x00C587, 10), w(0x00C59B, 10), w(0x00C5AF, 10)
nb, ns, nv = w(0x00C5F1, 10), w(0x00C605, 10), w(0x00C619, 10)
print("chunk  used source -> VRAM      unused source -> VRAM")
for i in range(10):
    print("  %d    $%02X:%04X -> $%04X       $%02X:%04X -> $%04X%s" % (
        i, ub[i], us[i], uv[i], nb[i], ns[i], nv[i], "" if uv[i] == nv[i] else "   <- VRAM differs"))

# where do the bank $07 graphics live in VRAM during Lost Levels?
e.run(600)
e.press("start", 4)
e.run(300)
for _ in range(10):
    if e.u8(0x7E0218) == 1:
        break
    e.press("right", 4)
    e.run(40)
e.log_start()
e.watch(0x078000, 0x07BFFF, kind="r", brk=False)
for _ in range(30):
    if e.u8(0x7E0770) == 1 and e.u8(0x7E0772) == 3:
        break
    e.press("start", 4)
    e.run(60)
e.run(60)
print("DMA reads of $07:8000-$BFFF (pc, value = count<<8 | $21xx):",
      sorted({("$%06X" % h.pc, "$%X" % h.value) for h in e.log()}))
vram = bytes(e.vram)
ok = True
for i in range(1, 10):
    src = bytes(e.read((nb[i] << 16) | ns[i], 0x800))
    at = vram.find(src)
    match = at >= 0 and at // 2 == nv[i]
    ok &= match
    print("  unused chunk %d $%02X:%04X found in VRAM at word $%s (its target $%04X)%s"
          % (i, nb[i], ns[i], "%04X" % (at // 2) if at >= 0 else "----", nv[i], "" if match else "  MISMATCH"))
print("every bank $07 chunk targets the VRAM word it was loaded to:", ok)
