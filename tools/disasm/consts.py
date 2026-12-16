"""Very small constant propagation along one straight-line trace path.

Each tracked byte (A, X, Y, direct page, DMA registers) is one of
  None                    unknown
  int                     known constant
  ("t", base, off)        loaded from the indexed table at SNES address
                          ``base`` (byte ``off`` of the loaded value)
  ("r", addr)             loaded from the low-RAM variable at ``addr``
                          ($0100-$1FFF); every store to such a variable is
                          logged in ``Sink.ramw`` so its possible values can
                          be looked up later (e.g. a DMA source kept in RAM)

At each call the known values are recorded, so data-loading routines can
be matched with the pointers their callers pass; every DMA started with a
write to MDMAEN ($420B) is recorded with its source / length / B-bus
register.  See tools/disasm/data.py for how the records are used.
"""

from .opcodes import IMM_M, IMM_X, DP, ABS, ABSX, ABSY, ABSL, ABSLX, DPX, DPY, BLK

_A_SAFE = {
    "STA", "STX", "STY", "STZ", "LDX", "LDY", "CMP", "CPX", "CPY", "BIT", "PHA", "PHX",
    "PHY", "PHB", "PHD", "PHK", "PHP", "PEA", "PEI", "PER", "PLX", "PLY", "PLB", "PLD",
    "PLP", "TAX", "TAY", "TXS", "TXY", "TYX", "TSX", "INX", "INY", "DEX", "DEY", "CLC",
    "SEC", "CLI", "SEI", "CLD", "SED", "CLV", "REP", "SEP", "NOP", "BRA", "BRL", "BPL",
    "BMI", "BVC", "BVS", "BCC", "BCS", "BNE", "BEQ", "JMP", "JML", "TCS", "TCD", "WAI",
    "XCE", "TRB", "TSB", "INC", "DEC", "ASL", "LSR", "ROL", "ROR",
}
_X_WRITERS = {"LDX", "TAX", "TSX", "TYX", "INX", "DEX", "PLX"}
_Y_WRITERS = {"LDY", "TAY", "TXY", "INY", "DEY", "PLY"}
_MEM_RMW = {"INC", "DEC", "ASL", "LSR", "ROL", "ROR", "TSB", "TRB"}
_UNK = [None, None]
RAM_LO, RAM_HI = 0x0100, 0x2000


class Sink:
    """Facts collected across all trace paths."""

    def __init__(self):
        self.dmas = []        # DMA records
        self.moves = []       # MVN/MVP block moves (same shape as DMA records)
        self.ramw = {}        # RAM address -> {(stored byte tuple, store pc)}


class ConstState:
    __slots__ = ("a", "x", "y", "dp", "io", "d", "dmas")

    def __init__(self, sink):
        self.dmas = sink      # shared Sink (the slot keeps its old name)
        self.reset()

    def reset(self):
        self.a = [None, None]
        self.x = [None, None]
        self.y = [None, None]
        self.dp = {}
        self.io = {}
        self.d = 0

    def copy(self):
        c = ConstState(self.dmas)
        c.a, c.x, c.y = list(self.a), list(self.x), list(self.y)
        c.dp, c.io, c.d = dict(self.dp), dict(self.io), self.d
        return c

    def snapshot(self):
        return {"a": tuple(self.a), "x": tuple(self.x), "y": tuple(self.y), "dp": dict(self.dp),
                "d": self.d, "io": dict(self.io)}

    # ------------------------------------------------------------------
    def _write(self, addr, val, n, pc):
        for i in range(n):
            a = addr + i
            v = val[i] if i < len(val) else None
            if a < 0x100:
                if v is None:
                    self.dp.pop(a, None)
                else:
                    self.dp[a] = v
            elif 0x4300 <= a < 0x4380:
                if v is None:
                    self.io.pop(a, None)
                else:
                    self.io[a] = v
            elif a == 0x420B and i == 0:
                self._start_dma(v, pc)

    def _start_dma(self, mask, pc):
        chans = [c for c in range(8) if isinstance(mask, int) and mask & (1 << c)]
        if not isinstance(mask, int):
            chans = [c for c in range(8) if 0x4302 + 16 * c in self.io]
        for c in chans:
            b = 0x4300 + 16 * c
            rec = {"pc": pc, "ctrl": self.io.get(b), "breg": self.io.get(b + 1),
                   "src": [self.io.get(b + 2), self.io.get(b + 3), self.io.get(b + 4)],
                   "len": [self.io.get(b + 5), self.io.get(b + 6)]}
            self.dmas.dmas.append(rec)    # unresolved ones too: reported as leads

    def _target(self, ins):
        """Absolute address written by a direct-page or absolute store."""
        if ins.mode == DP:
            return None if self.d is None else self.d + ins.operand
        if ins.mode == ABS:
            return ins.operand
        return None

    # ------------------------------------------------------------------
    def step(self, ins, db):
        mn, mode, v = ins.mnem, ins.mode, ins.operand
        m8, x8 = ins.m, ins.x
        n_a = 1 if m8 else 2
        n_x = 1 if x8 else 2
        # --- loads ------------------------------------------------------
        if mn == "LDA" and mode == IMM_M:
            self.a = [v & 0xFF, self.a[1] if m8 else v >> 8]
            return
        if mn in ("LDX", "LDY") and mode == IMM_X:
            val = [v & 0xFF, 0 if x8 else v >> 8]
            if mn == "LDX":
                self.x = val
            else:
                self.y = val
            return
        if mn == "LDA" and mode in (ABSX, ABSY, ABSL, ABSLX):
            if mode in (ABSL, ABSLX):
                base = v
            else:
                if db is None:          # data bank unknown: do not guess
                    self.a = [None, self.a[1] if m8 else None]
                    return
                base = (db << 16) | v
            if v & 0xFFFF >= 0x8000:
                self.a = [("t", base, 0), self.a[1] if m8 else ("t", base, 1)]
                return
        if mn in ("LDA", "LDX", "LDY") and mode == ABS and RAM_LO <= v < RAM_HI:
            src = [("r", v), ("r", v + 1)]
            if mn == "LDA":
                self.a = [src[0], self.a[1] if m8 else src[1]]
            elif mn == "LDX":
                self.x = [src[0], 0 if x8 else src[1]]
            else:
                self.y = [src[0], 0 if x8 else src[1]]
            return
        if mn in ("LDA", "LDX", "LDY") and mode == DP and self.d == 0:
            src = [self.dp.get(v), self.dp.get(v + 1)]
            if mn == "LDA":
                self.a = [src[0], self.a[1] if m8 else src[1]]
            elif mn == "LDX":
                self.x = [src[0], 0 if x8 else src[1]]
            else:
                self.y = [src[0], 0 if x8 else src[1]]
            return
        # --- stores -----------------------------------------------------
        if mn in ("STA", "STX", "STY", "STZ"):
            tgt = self._target(ins)
            if tgt is not None:
                if mn == "STZ":
                    val, n = [0, 0], n_a
                elif mn == "STA":
                    val, n = self.a, n_a
                else:
                    val, n = (self.x if mn == "STX" else self.y), n_x
                self._write(tgt, val, n, ins.pc)
                if mode == ABS and RAM_LO <= tgt < RAM_HI:
                    self.dmas.ramw.setdefault(tgt, set()).add((tuple(val[:n]), ins.pc))
            elif mode in (DPX, DPY):
                self.dp = {}
            return
        # --- read-modify-write on memory ------------------------------------
        if mn in _MEM_RMW and mode != "imp":
            tgt = self._target(ins)
            if tgt is not None:
                self._write(tgt, _UNK, 2, ins.pc)
            elif mode == DPX:
                self.dp = {}
            return
        if mn in ("MVN", "MVP") and mode == BLK:
            # Operand bytes: destination bank, then source bank.  X is the
            # source address (the last byte for MVP), A+1 the byte count.
            self.dmas.moves.append({"pc": ins.pc, "mvp": mn == "MVP",
                                    "src": [self.x[0], self.x[1], (v >> 8) & 0xFF],
                                    "len": [self.a[0], self.a[1]]})
            self.a = [0xFF, 0xFF]
            self.x = [None, None]
            self.y = [None, None]
            return
        if mn == "AND" and mode == IMM_M:
            # Masking keeps (mask $FF) or clears (mask $00) whole bytes;
            # common as AND #$00FF after a 16-bit load of a byte table.
            masks = [v & 0xFF] if m8 else [v & 0xFF, v >> 8]
            for i, mk in enumerate(masks):
                if mk == 0:
                    self.a[i] = 0
                elif mk != 0xFF:
                    self.a[i] = self.a[i] & mk if isinstance(self.a[i], int) else None
            return
        if mn == "TCD":
            a0, a1 = self.a
            self.d = (a1 << 8 | a0) if isinstance(a0, int) and isinstance(a1, int) else None
            return
        if mn == "PLD":
            self.d = None
            return
        if mn == "XBA":
            self.a = [self.a[1], self.a[0]]
            return
        if mn == "TDC":
            self.a = [self.d & 0xFF, self.d >> 8] if self.d is not None else [None, None]
            return
        if mn == "TXA":
            self.a = [self.x[0], self.a[1] if m8 else self.x[1]]
            return
        if mn == "TYA":
            self.a = [self.y[0], self.a[1] if m8 else self.y[1]]
            return
        if mn == "TAX":
            self.x = [self.a[0], 0 if x8 else self.a[1]]
            return
        if mn == "TAY":
            self.y = [self.a[0], 0 if x8 else self.a[1]]
            return
        if mn not in _A_SAFE or (mn in _MEM_RMW and mode == "imp"):
            self.a = [None, None]
        if mn in _X_WRITERS:
            self.x = [None, None]
        if mn in _Y_WRITERS:
            self.y = [None, None]
