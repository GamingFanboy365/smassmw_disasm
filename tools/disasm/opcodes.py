"""65C816 opcode table.

Each entry is (mnemonic, addressing mode).  Operand sizes for the
immediate modes depend on the M / X processor flags and are resolved by
``operand_size``.
"""

# Addressing modes
IMP = "imp"        # implied / accumulator
IMM_M = "immm"     # #imm, size depends on M flag
IMM_X = "immx"     # #imm, size depends on X flag
IMM8 = "imm8"      # #imm, always 8-bit (REP, SEP, BRK, COP, WDM)
DP = "dp"
DPX = "dpx"
DPY = "dpy"
DPIND = "dpind"    # (dp)
DPINDX = "dpindx"  # (dp,x)
DPINDY = "dpindy"  # (dp),y
DPINDL = "dpindl"  # [dp]
DPINDLY = "dpindly"  # [dp],y
ABS = "abs"
ABSX = "absx"
ABSY = "absy"
ABSL = "absl"
ABSLX = "abslx"
ABSIND = "absind"    # (abs)       JMP
ABSINDX = "absindx"  # (abs,x)     JMP / JSR
ABSINDL = "absindl"  # [abs]       JML
SR = "sr"            # sr,s
SRIY = "sriy"        # (sr,s),y
REL8 = "rel8"
REL16 = "rel16"
BLK = "blk"          # MVN / MVP

_T = {}


def _op(code, mnem, mode):
    _T[code] = (mnem, mode)


# Build the table group by group.
for base, mnem in ((0x00, "ORA"), (0x20, "AND"), (0x40, "EOR"), (0x60, "ADC"),
                   (0x80, "STA"), (0xA0, "LDA"), (0xC0, "CMP"), (0xE0, "SBC")):
    _op(base + 0x01, mnem, DPINDX)
    _op(base + 0x03, mnem, SR)
    _op(base + 0x05, mnem, DP)
    _op(base + 0x07, mnem, DPINDL)
    if mnem != "STA":
        _op(base + 0x09, mnem, IMM_M)
    _op(base + 0x0D, mnem, ABS)
    _op(base + 0x0F, mnem, ABSL)
    _op(base + 0x11, mnem, DPINDY)
    _op(base + 0x12, mnem, DPIND)
    _op(base + 0x13, mnem, SRIY)
    _op(base + 0x15, mnem, DPX)
    _op(base + 0x17, mnem, DPINDLY)
    _op(base + 0x19, mnem, ABSY)
    _op(base + 0x1D, mnem, ABSX)
    _op(base + 0x1F, mnem, ABSLX)

_misc = {
    0x00: ("BRK", IMM8), 0x02: ("COP", IMM8), 0x04: ("TSB", DP), 0x06: ("ASL", DP),
    0x08: ("PHP", IMP), 0x0A: ("ASL", IMP), 0x0B: ("PHD", IMP), 0x0C: ("TSB", ABS),
    0x0E: ("ASL", ABS), 0x10: ("BPL", REL8), 0x14: ("TRB", DP), 0x16: ("ASL", DPX),
    0x18: ("CLC", IMP), 0x1A: ("INC", IMP), 0x1B: ("TCS", IMP), 0x1C: ("TRB", ABS),
    0x1E: ("ASL", ABSX), 0x20: ("JSR", ABS), 0x22: ("JSL", ABSL), 0x24: ("BIT", DP),
    0x26: ("ROL", DP), 0x28: ("PLP", IMP), 0x2A: ("ROL", IMP), 0x2B: ("PLD", IMP),
    0x2C: ("BIT", ABS), 0x2E: ("ROL", ABS), 0x30: ("BMI", REL8), 0x34: ("BIT", DPX),
    0x36: ("ROL", DPX), 0x38: ("SEC", IMP), 0x3A: ("DEC", IMP), 0x3B: ("TSC", IMP),
    0x3C: ("BIT", ABSX), 0x3E: ("ROL", ABSX), 0x40: ("RTI", IMP), 0x42: ("WDM", IMM8),
    0x44: ("MVP", BLK), 0x46: ("LSR", DP), 0x48: ("PHA", IMP), 0x4A: ("LSR", IMP),
    0x4B: ("PHK", IMP), 0x4C: ("JMP", ABS), 0x4E: ("LSR", ABS), 0x50: ("BVC", REL8),
    0x54: ("MVN", BLK), 0x56: ("LSR", DPX), 0x58: ("CLI", IMP), 0x5A: ("PHY", IMP),
    0x5B: ("TCD", IMP), 0x5C: ("JML", ABSL), 0x5E: ("LSR", ABSX), 0x60: ("RTS", IMP),
    0x62: ("PER", REL16), 0x64: ("STZ", DP), 0x66: ("ROR", DP), 0x68: ("PLA", IMP),
    0x6A: ("ROR", IMP), 0x6B: ("RTL", IMP), 0x6C: ("JMP", ABSIND), 0x6E: ("ROR", ABS),
    0x70: ("BVS", REL8), 0x74: ("STZ", DPX), 0x76: ("ROR", DPX), 0x78: ("SEI", IMP),
    0x7A: ("PLY", IMP), 0x7B: ("TDC", IMP), 0x7C: ("JMP", ABSINDX), 0x7E: ("ROR", ABSX),
    0x80: ("BRA", REL8), 0x82: ("BRL", REL16), 0x84: ("STY", DP), 0x86: ("STX", DP),
    0x88: ("DEY", IMP), 0x89: ("BIT", IMM_M), 0x8A: ("TXA", IMP), 0x8B: ("PHB", IMP),
    0x8C: ("STY", ABS), 0x8E: ("STX", ABS), 0x90: ("BCC", REL8), 0x94: ("STY", DPX),
    0x96: ("STX", DPY), 0x98: ("TYA", IMP), 0x9A: ("TXS", IMP), 0x9B: ("TXY", IMP),
    0x9C: ("STZ", ABS), 0x9E: ("STZ", ABSX), 0xA0: ("LDY", IMM_X), 0xA2: ("LDX", IMM_X),
    0xA4: ("LDY", DP), 0xA6: ("LDX", DP), 0xA8: ("TAY", IMP), 0xAA: ("TAX", IMP),
    0xAB: ("PLB", IMP), 0xAC: ("LDY", ABS), 0xAE: ("LDX", ABS), 0xB0: ("BCS", REL8),
    0xB4: ("LDY", DPX), 0xB6: ("LDX", DPY), 0xB8: ("CLV", IMP), 0xBA: ("TSX", IMP),
    0xBB: ("TYX", IMP), 0xBC: ("LDY", ABSX), 0xBE: ("LDX", ABSY), 0xC0: ("CPY", IMM_X),
    0xC2: ("REP", IMM8), 0xC4: ("CPY", DP), 0xC6: ("DEC", DP), 0xC8: ("INY", IMP),
    0xCA: ("DEX", IMP), 0xCB: ("WAI", IMP), 0xCC: ("CPY", ABS), 0xCE: ("DEC", ABS),
    0xD0: ("BNE", REL8), 0xD4: ("PEI", DPIND), 0xD6: ("DEC", DPX), 0xD8: ("CLD", IMP),
    0xDA: ("PHX", IMP), 0xDB: ("STP", IMP), 0xDC: ("JML", ABSINDL), 0xDE: ("DEC", ABSX),
    0xE0: ("CPX", IMM_X), 0xE2: ("SEP", IMM8), 0xE4: ("CPX", DP), 0xE6: ("INC", DP),
    0xE8: ("INX", IMP), 0xEA: ("NOP", IMP), 0xEB: ("XBA", IMP), 0xEC: ("CPX", ABS),
    0xEE: ("INC", ABS), 0xF0: ("BEQ", REL8), 0xF4: ("PEA", ABS), 0xF6: ("INC", DPX),
    0xF8: ("SED", IMP), 0xFA: ("PLX", IMP), 0xFB: ("XCE", IMP), 0xFC: ("JSR", ABSINDX),
    0xFE: ("INC", ABSX),
}
_T.update(_misc)
assert len(_T) == 256, len(_T)

OPCODES = [_T[i] for i in range(256)]

_FIXED = {
    IMP: 0, IMM8: 1, DP: 1, DPX: 1, DPY: 1, DPIND: 1, DPINDX: 1, DPINDY: 1,
    DPINDL: 1, DPINDLY: 1, ABS: 2, ABSX: 2, ABSY: 2, ABSL: 3, ABSLX: 3,
    ABSIND: 2, ABSINDX: 2, ABSINDL: 2, SR: 1, SRIY: 1, REL8: 1, REL16: 2, BLK: 2,
}


def operand_size(mode, m, x):
    """Operand size in bytes. ``m``/``x`` are True when 8-bit."""
    if mode == IMM_M:
        return 1 if m else 2
    if mode == IMM_X:
        return 1 if x else 2
    return _FIXED[mode]


BRANCHES = {"BPL", "BMI", "BVC", "BVS", "BCC", "BCS", "BNE", "BEQ"}
# Instructions after which execution does not fall through.
TERMINATORS = {"RTS", "RTL", "RTI", "JMP", "JML", "BRA", "BRL", "STP"}
