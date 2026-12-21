"""Find code the game runs that the static trace does not reach.

    python3 tools/emu_coverage.py usa [frames] [--inputs FILE]

Boots baserom_<region>.sfc in the emulator (tools/emu), records which ROM bytes
execute (by default during the attract demos, with no input), and prints
`code` config lines for each executed run that build/<region>/trace.pkl does
not cover, with the m/x widths the CPU used. Append the output to
config/<region>/61_emu_coverage.cfg, regenerate, and repeat until it prints
nothing. Also reports immediate operands the trace decoded at a width the CPU
did not use (a sign of a wrong m/x guess).
"""
import os, pickle, sys
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

EXEC, M8, M16, X8, X16 = 0x1, 0x20, 0x40, 0x80, 0x100
IMM_M = {0x09, 0x29, 0x49, 0x69, 0x89, 0xA9, 0xC9, 0xE9}
IMM_X = {0xA0, 0xA2, 0xC0, 0xE0}


def snes(pc):
    return ((pc >> 15) << 16) | 0x8000 | (pc & 0x7FFF)


def width(f, b8, b16):
    if bool(f & b8) == bool(f & b16):
        return None
    return 8 if f & b8 else 16


def main():
    region = sys.argv[1]
    frames = int(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2].isdigit() else 40000
    emu = Emulator(os.path.join(ROOT, f"baserom_{region}.sfc"))
    emu.coverage_start()
    emu.run(frames)
    cov = emu.rom_coverage()
    t = pickle.load(open(os.path.join(ROOT, "build", region, "trace.pkl"), "rb"))["tracer"]
    code = np.zeros(len(cov), bool)
    for pc, ins in t.insns.items():
        code[pc:pc + ins.size] = True
        f = int(cov[pc])
        if f & EXEC and ins.op in IMM_M | IMM_X:
            w = width(f, M8, M16) if ins.op in IMM_M else width(f, X8, X16)
            got = 8 if (ins.m if ins.op in IMM_M else ins.x) else 16
            if w and w != got:
                print(f"; WIDTH MISMATCH at ${snes(pc):06X}: traced {got}-bit, CPU ran {w}-bit")
    prev = -100
    for pc in np.nonzero(((cov & EXEC) != 0) & ~code)[0]:
        if pc - prev > 4:
            f = int(cov[pc])
            m, x = width(f, M8, M16), width(f, X8, X16)
            a = snes(int(pc))
            print(f"code {a >> 16:02X}:{a & 0xFFFF:04X}" + (f" m={m}" if m else "") +
                  (f" x={x}" if x else "") + "   ; executed in the emulator, not reached by the static trace")
        prev = pc


if __name__ == "__main__":
    main()
