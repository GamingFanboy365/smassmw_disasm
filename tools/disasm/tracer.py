"""Recursive-descent 65C816 tracer for LoROM images.

The tracer starts from the hardware vectors plus the entry points listed
in the annotation files and follows every branch, jump and call while
tracking the M/X register-width flags.  It records:

* every decoded instruction (``insns``),
* which ROM bytes are code (``owner``),
* data references made by code (``datarefs``),
* pointer tables it found or was told about (``tables``),
* problems worth a human look (``issues``).
"""

from collections import deque
from dataclasses import dataclass, field

from .consts import ConstState, Sink
from .opcodes import (OPCODES, operand_size, BRANCHES, TERMINATORS,
                      IMM_M, IMM_X, ABS, ABSX, ABSY, ABSL, ABSLX, ABSIND,
                      ABSINDX, ABSINDL, REL8, REL16)


def snes_to_pc(addr, romlen):
    bank = (addr >> 16) & 0xFF
    a = addr & 0xFFFF
    if bank in (0x7E, 0x7F):
        return None
    if a < 0x8000:
        return None
    pc = ((bank & 0x7F) << 15) | (a - 0x8000)
    return pc if pc < romlen else None


def pc_to_snes(pc):
    return ((pc >> 15) << 16) | 0x8000 | (pc & 0x7FFF)


@dataclass
class Insn:
    pc: int
    k: int          # program bank as executed (may be a $80+ mirror)
    op: int
    mnem: str
    mode: str
    size: int       # total size including opcode
    m: bool
    x: bool
    operand: int
    target: int = None      # pc of a code target (jump / branch / call)
    dataref: int = None     # pc of a ROM data reference
    skip: bool = False      # BIT opcode used only to skip the next 2 bytes
    seed: tuple = None      # guessed table entry that led here (None = trusted)


@dataclass
class Table:
    pc: int
    count: int
    size: int       # 2 or 3 bytes per entry
    k: int          # bank used for 16-bit entries
    origin: str     # "config", "auto", "inline"
    targets: list = field(default_factory=list)   # pc or None per entry


@dataclass
class SplitTable:
    parts: list     # pcs of the low / high / (bank) byte arrays
    count: int
    k: int          # bank used when there is no bank array
    targets: list   # (snes, pc or None) per entry


class Tracer:
    def __init__(self, rom, cfg, learned=None):
        self.rom = rom
        # Facts learned by earlier passes (see learn()):
        #   inline: pc -> entry size of an auto-detected jump-engine routine
        #   exit:   pc -> (m, x) effect of calling a routine; None = preserved
        self.learned = learned or {"inline": {}, "exit": {}, "truncate": {}}
        self.cur_seed = None      # (table pc, entry) that led to the current path
        self.bad_seeds = set()
        self.n = len(rom)
        self.cfg = cfg
        self.insns = {}           # pc -> Insn
        self.owner = {}           # byte pc -> insn pc
        self.datarefs = {}        # target pc -> set(insn pc)
        self.tables = {}          # pc -> Table
        self.table_bytes = set()
        self.split_parts = {}     # pc -> (SplitTable, part 0/1/2)
        self.issues = []          # (pc, text)
        self.callers = {}         # target pc -> set(insn pc) for JSR/JSL/JMP
        self.callargs = {}        # call insn pc -> known register / DP constants
        self.sink = Sink()        # DMA records and RAM stores (see consts.py)
        self.dmas = self.sink.dmas
        self.moves = self.sink.moves
        self.ramw = self.sink.ramw
        self.pending_cs = {}      # pc -> ConstState carried by an unconditional jump
        self.entry_flags = {}     # pc -> (m, x) the first time it was reached
        self.data_bytes = set()
        for addr, (length, _kind) in cfg.data.items():
            pc = snes_to_pc(addr, self.n)
            if pc is not None:
                self.data_bytes.update(range(pc, pc + length))
        self.queue = deque()      # trusted paths
        self.squeue = deque()     # speculative paths (from guessed tables)

    # ------------------------------------------------------------------
    def r8(self, pc):
        return self.rom[pc]

    def r16(self, pc):
        return self.rom[pc] | (self.rom[pc + 1] << 8)

    def r24(self, pc):
        return self.rom[pc] | (self.rom[pc + 1] << 8) | (self.rom[pc + 2] << 16)

    GARBAGE = ("reached; path is probably", "crosses a bank", "overlaps code",
               "middle of the instruction", "leaves ROM", "flows into bytes",
               "inline pointer table expected",
               # A 16-bit JSR/JMP lands in the same bank; in $00-$3F that is
               # low RAM or I/O, never a real target in this ROM.  (JSL into
               # $7E/$7F is legitimate: SMW runs code from $7F:8000.)
               "JSR to non-ROM $", "JMP to non-ROM $")

    def _record_args(self, pc, snap):
        lst = self.callargs.setdefault(pc, [])
        if snap not in lst:
            lst.append(snap)

    def issue(self, pc, text):
        if self.cur_seed is not None and any(g in text for g in self.GARBAGE):
            if self.cur_seed[2] == 0:
                self.bad_seeds.add(self.cur_seed[:2])
            text += f"  [speculative path from table ${pc_to_snes(self.cur_seed[0]):06X} entry {self.cur_seed[1]}]"
        self.issues.append((pc, text))

    # ------------------------------------------------------------------
    def add_entry(self, snes, m=True, x=True, why="entry"):
        pc = snes_to_pc(snes, self.n)
        if pc is None:
            self.issue(None, f"{why}: ${snes:06X} is not ROM")
            return
        self.queue.append((pc, (snes >> 16) & 0xFF, m, x, (), None, None))

    @staticmethod
    def _always_taken(ins, prev):
        """LDA/LDX/LDY #imm directly followed by a branch on Z or N whose
        outcome the immediate fixes: used as a BRA (common in code carried
        over from the NES), so the bytes after it need not be code."""
        if prev is None or prev.pc + prev.size != ins.pc or \
                prev.mnem not in ("LDA", "LDX", "LDY") or prev.mode not in (IMM_M, IMM_X):
            return False
        wide = prev.size == 3
        v = prev.operand & (0xFFFF if wide else 0xFF)
        neg = bool(v & (0x8000 if wide else 0x80))
        return {"BEQ": v == 0, "BNE": v != 0, "BMI": neg, "BPL": not neg}.get(ins.mnem, False)

    def run(self):
        cfg = self.cfg
        for addr, (count, size, m, x) in cfg.ptrs.items():
            self._table(addr, count, size, m, x, "config")
        for lo, (hi, bank, count, m, x) in cfg.split.items():
            self._split(lo, hi, bank, count, m, x)
        for addr, (m, x) in cfg.entries.items():
            self.add_entry(addr, m, x)
        while self.queue or self.squeue:
            item = self.queue.popleft() if self.queue else self.squeue.popleft()
            self.cur_seed = item[-1]
            self._trace(*item[:-1])

    # ------------------------------------------------------------------
    def _table(self, snes, count, size, m, x, origin, k=None):
        pc = snes_to_pc(snes, self.n)
        if pc is None:
            return None
        if k is None:
            k = (snes >> 16) & 0xFF
        t = Table(pc, count, size, k, origin)
        for i in range(count):
            e = pc + i * size
            if e + size > self.n:
                break
            if size == 2:
                tgt = (k << 16) | self.r16(e)
            else:
                tgt = self.r24(e)
            tpc = snes_to_pc(tgt, self.n)
            t.targets.append(tpc)
            if tpc is not None:
                if origin == "config":
                    self.queue.append((tpc, (tgt >> 16) & 0xFF, m, x, (), None, None))
                else:
                    self.squeue.append((tpc, (tgt >> 16) & 0xFF, m, x, (), None, (pc, i, 0)))
        self.tables[pc] = t
        self.table_bytes.update(range(pc, pc + count * size))
        return t

    def _split(self, lo, hi, bank, count, m, x, speculative=False):
        parts = [snes_to_pc(a, self.n) for a in (lo, hi, bank) if a is not None]
        if any(p is None for p in parts):
            self.issue(None, f"split table at ${lo:06X} is not in ROM")
            return
        k = (lo >> 16) & 0xFF
        if speculative:
            count = min(count, self.learned.get("truncate", {}).get(parts[0], 256))
            if count == 0:
                return
        t = SplitTable(parts, count, k, [])
        for i in range(count):
            b = self.rom[parts[2] + i] if len(parts) == 3 else k
            tgt = (b << 16) | (self.rom[parts[1] + i] << 8) | self.rom[parts[0] + i]
            tpc = snes_to_pc(tgt, self.n)
            t.targets.append((tgt, tpc))
            if tpc is None:
                continue
            if not speculative:
                self.queue.append((tpc, b, m, x, (), None, None))
            elif (tgt & 0xFFFF) >= 0x8000:
                self.squeue.append((tpc, b, m, x, (), None, (parts[0], i, 0)))
        for n, p in enumerate(parts):
            self.split_parts[p] = (t, n)
            self.table_bytes.update(range(p, p + count))

    def _guess_table(self, pc, k, size, m, x, origin, min_target=None):
        """Heuristically size a table of code pointers starting at pc.

        Entries are accepted while they point into ROM, the table has not
        yet run into a known target or into decoded code, and the table
        has not reached the lowest target seen so far (tables are very
        often directly followed by the first routine they point to).
        """
        if pc in self.tables and self.tables[pc].origin == "config":
            return self.tables[pc]      # declared in config: keep its length
        count = 0
        nulls = 0
        lowest = min_target if min_target is not None else 1 << 30
        limit = self.learned.get("truncate", {}).get(pc, 256)
        while count < limit:
            e = pc + count * size
            if e + size > self.n or e + size > lowest:
                break
            if any(b in self.owner or b in self.data_bytes for b in range(e, e + size)):
                break
            raw = self.r16(e) if size == 2 else self.r24(e)
            tgt = ((k << 16) | raw) if size == 2 else raw
            if raw == 0 and origin != "auto" and nulls < 2:
                nulls += 1          # null entry: unused slot
                count += 1
                continue
            nulls = 0
            if (tgt & 0xFFFF) < 0x8000 or (tgt & 0xFFFF) == 0xFFFF:
                break
            tpc = snes_to_pc(tgt, self.n)
            if tpc is None:
                break
            if size == 2 and (tpc >> 15) != (pc >> 15):
                break
            if (tpc >> 15) == (pc >> 15) and pc <= tpc < e + size:
                break
            lowest = min(lowest, tpc) if (tpc >> 15) == (pc >> 15) and tpc > pc else lowest
            count += 1
        while count and nulls:
            # do not end a table on null entries
            e = pc + (count - 1) * size
            if (self.r16(e) if size == 2 else self.r24(e)) != 0:
                break
            count -= 1
            nulls -= 1
        if count == 0:
            return None
        snes = (k << 16) | (pc_to_snes(pc) & 0xFFFF) if size == 2 else pc_to_snes(pc)
        return self._table(snes, count, size, m, x, origin, k=k)

    # ------------------------------------------------------------------
    def _trace(self, pc, k, m, x, stack, db):
        cfg = self.cfg
        prev = None
        recent = []
        cs = self.pending_cs.pop(pc, None)
        if cs is None:
            cs = ConstState(self.sink)
            # Direct page set by every caller (e.g. D = $4300 around DMA setup).
            cs.d = self.learned.get("entry_d", {}).get(pc, 0)
            cs.io = dict(self.learned.get("entry_io", {}).get(pc, {}))
        while True:
            if pc >= self.n:
                self.issue(pc, "ran off the end of the ROM")
                return
            snes = (k << 16) | (pc_to_snes(pc) & 0xFFFF)
            forced = cfg.flags.get(pc_to_snes(pc))
            if forced:
                if forced[0] is not None:
                    m = forced[0]
                if forced[1] is not None:
                    x = forced[1]
            if pc in self.insns:
                self._simulate(pc, cs)
                old = self.insns[pc]
                if (old.m, old.x) != (m, x) and not forced:
                    bad = self._diverges(pc, m, x)
                    if bad is not None:
                        self.issue(bad, f"decoded with m={8 if self.insns[bad].m else 16} "
                                        f"x={8 if self.insns[bad].x else 16} but a path from "
                                        f"${pc_to_snes(pc):06X} arrives with "
                                        f"m={8 if m else 16} x={8 if x else 16}")
                return
            if pc in self.owner:
                host = self.insns.get(self.owner[pc])
                if host is not None and host.op in (0x2C, 0x24) and pc == host.pc + 1 and not host.skip:
                    # NES-style "BIT abs" skip trick: the operand bytes are
                    # really the start of another instruction.
                    self._make_skip(host)
                else:
                    self.issue(pc, f"jump into the middle of the instruction at ${pc_to_snes(self.owner[pc]):06X}")
                    return
            if pc in self.data_bytes or pc in self.table_bytes:
                self.issue(pc, "code flows into bytes marked as data")
                return
            op = self.rom[pc]
            mnem, mode = OPCODES[op]
            size = 1 + operand_size(mode, m, x)
            if (pc & 0x7FFF) + size > 0x8000:
                self.issue(pc, "instruction crosses a bank boundary")
                return
            span = range(pc, pc + size)
            if op in (0x2C, 0x24) and (pc + 1) in self.insns and (pc + 1) not in self.data_bytes:
                # BIT skip trick where the hidden instruction was seen first.
                ins = Insn(pc, k, op, mnem, mode, 1, m, x, 0, skip=True)
                self.insns[pc] = ins
                self.owner[pc] = pc
                self.entry_flags.setdefault(pc, (m, x))
                pc += size
                prev = ins
                continue
            if any(b in self.owner or b in self.data_bytes or b in self.table_bytes for b in span):
                self.issue(pc, "instruction overlaps code or data")
                return
            if mnem in ("BRK", "COP", "STP", "WDM"):
                self.issue(pc, f"{mnem} reached; path is probably decoding data")
                return
            if size == 1:
                operand = 0
            elif size == 2:
                operand = self.rom[pc + 1]
            elif size == 3:
                operand = self.r16(pc + 1)
            else:
                operand = self.r24(pc + 1)
            ins = Insn(pc, k, op, mnem, mode, size, m, x, operand)
            ins.seed = self.cur_seed
            self.insns[pc] = ins
            for b in span:
                self.owner[b] = pc
            self.entry_flags.setdefault(pc, (m, x))
            nxt = pc + size
            if mnem in ("JSR", "JSL", "JMP", "JML") and mode in (ABS, ABSL) or \
                    (mnem == "JSR" and mode == ABSINDX):
                self._record_args(pc, cs.snapshot())
                if mnem in ("JMP", "JML"):
                    self._carry(ins, cs)
                d, io = cs.d, cs.io     # callees are assumed to preserve D;
                cs = ConstState(self.sink)  # DMA registers are hardware state
                cs.d, cs.io = d, io
            else:
                cs.step(ins, db)
                if mnem in ("BRA", "BRL"):
                    self._carry(ins, cs)

            # --- register width / stack bookkeeping --------------------
            if mnem == "REP":
                if operand & 0x20:
                    m = False
                if operand & 0x10:
                    x = False
            elif mnem == "SEP":
                if operand & 0x20:
                    m = True
                if operand & 0x10:
                    x = True
            elif mnem == "XCE":
                if prev is not None and prev.mnem == "SEC":
                    m = x = True
            elif mnem == "PHP":
                stack = stack + (("P", (m, x)),)
            elif mnem == "PLP":
                if stack and stack[-1][0] == "P":
                    m, x = stack[-1][1]
                    stack = stack[:-1]
                else:
                    stack = ()
            elif mnem == "PHK":
                stack = stack + (("B", k),)
            elif mnem == "PHB":
                stack = stack + (("B", db),)
            elif mnem == "PHA":
                if m:
                    val = prev.operand if (prev is not None and prev.mnem == "LDA" and prev.mode == IMM_M) else None
                    stack = stack + (("B", val),)
                else:
                    stack = stack + (("B", None), ("B", None))
            elif mnem == "PEA":
                stack = stack + (("B", operand >> 8), ("B", operand & 0xFF))
            elif mnem in ("PHX", "PHY"):
                stack = stack + ((("B", None),) * (1 if x else 2))
            elif mnem == "PHD":
                stack = stack + (("B", None), ("B", None))
            elif mnem == "PLB":
                if stack and stack[-1][0] == "B":
                    db = stack[-1][1]
                    stack = stack[:-1]
                else:
                    db = None
                    stack = ()
            elif mnem in ("PLA", "PLX", "PLY", "PLD"):
                n = 2 if mnem == "PLD" else (1 if (m if mnem == "PLA" else x) else 2)
                stack = stack[:-n] if len(stack) >= n else ()

            # --- data references ---------------------------------------
            if mode in (ABS, ABSX, ABSY) and mnem not in ("JMP", "JSR", "PEA") and db is not None:
                if operand >= 0x8000:
                    t = snes_to_pc((db << 16) | operand, self.n)
                    if t is not None:
                        ins.dataref = t
            elif mode in (ABSL, ABSLX) and mnem not in ("JSL", "JML"):
                t = snes_to_pc(operand, self.n)
                if t is not None:
                    ins.dataref = t
            if ins.dataref is not None:
                self.datarefs.setdefault(ins.dataref, set()).add(pc)

            # --- control flow ------------------------------------------
            if mnem in BRANCHES or mnem in ("BRA", "BRL"):
                off = operand - 0x100 if (mode == REL8 and operand & 0x80) else operand
                if mode == REL16 and operand & 0x8000:
                    off = operand - 0x10000
                a16 = ((pc_to_snes(nxt) & 0xFFFF) + off) & 0xFFFF
                if a16 < 0x8000:
                    self.issue(pc, "branch leaves ROM area")
                else:
                    tgt = snes_to_pc(((pc >> 15) << 16) | a16, self.n)
                    ins.target = tgt
                    self._push((tgt, k, m, x, stack, db), 0)
                    if mnem in BRANCHES and tgt is not None:
                        # the taken side sees the same constants
                        if tgt in self.insns:
                            self._simulate(tgt, cs.copy())
                        else:
                            self.pending_cs.setdefault(tgt, cs.copy())
                if mnem in ("BRA", "BRL"):
                    return
                if self._always_taken(ins, prev):
                    return
            elif mnem == "PER":
                pass
            elif mnem in ("JSR", "JMP") and mode == ABS:
                tgt = snes_to_pc((k << 16) | operand, self.n)
                if tgt is None:
                    self.issue(pc, f"{mnem} to non-ROM ${operand:04X}")
                    if mnem == "JMP":
                        return
                else:
                    ins.target = tgt
                    self.callers.setdefault(tgt, set()).add(pc)
                    self._push((tgt, k, m, x, () if mnem == "JSR" else stack, db), 1 if mnem == "JSR" else 0)
                    if mnem == "JMP":
                        return
                    end, m, x = self._after_call(ins, (k << 16) | operand, m, x)
                    if end:
                        return
            elif mnem in ("JSL", "JML") and mode == ABSL:
                tgt = snes_to_pc(operand, self.n)
                if tgt is None:
                    self.issue(pc, f"{mnem} to non-ROM ${operand:06X}")
                    if mnem == "JML":
                        return
                else:
                    ins.target = tgt
                    self.callers.setdefault(tgt, set()).add(pc)
                    self._push((tgt, (operand >> 16) & 0xFF, m, x,
                                () if mnem == "JSL" else stack, db), 1 if mnem == "JSL" else 0)
                    if mnem == "JML":
                        return
                    end, m, x = self._after_call(ins, operand, m, x)
                    if end:
                        return
            elif mode == ABSINDX:
                tpc = snes_to_pc((k << 16) | operand, self.n)
                if tpc is not None and tpc not in self.tables:
                    if self._guess_table(tpc, k, 2, m, x, "auto") is None:
                        self.issue(pc, f"{mnem} (${operand:04X},x): could not size table")
                elif tpc is None:
                    self.issue(pc, f"{mnem} (${operand:04X},x) reads a non-ROM table")
                if mnem == "JMP":
                    return
            elif mode in (ABSIND, ABSINDL):
                if not self._indirect_table(ins, recent, m, x):
                    self.issue(pc, f"{mnem} through RAM pointer ${operand:04X}; targets unknown")
                return
            elif mnem in TERMINATORS:
                return
            prev = ins
            recent.append(ins)
            if len(recent) > 16:
                recent.pop(0)
            pc = nxt

    def _diverges(self, pc, m, x):
        """Walk already-decoded straight-line code from pc with flags m/x.
        Return the pc of the first instruction whose size would differ, or
        None if the decodings agree until the flags are reset or the path
        ends."""
        seen = 0
        while pc in self.insns and seen < 64:
            ins = self.insns[pc]
            if (ins.m, ins.x) == (m, x):
                return None
            if operand_size(ins.mode, m, x) != operand_size(ins.mode, ins.m, ins.x):
                return pc
            if ins.mnem == "REP":
                m = False if ins.operand & 0x20 else m
                x = False if ins.operand & 0x10 else x
            elif ins.mnem == "SEP":
                m = True if ins.operand & 0x20 else m
                x = True if ins.operand & 0x10 else x
            elif ins.mnem == "PLP" or ins.mnem in TERMINATORS or ins.mode in (ABSIND, ABSINDX, ABSINDL):
                return None
            pc += ins.size
            seen += 1
        return None

    def _indirect_table(self, jmp, recent, m, x):
        """Recognise a pointer built from table loads right before an
        indirect jump:  LDA tbl,y / STA ptr / LDA tbl+1,y / STA ptr+1 /
        JMP (ptr)  - or separate low/high(/bank) tables.  Queues the table
        entries speculatively.  Returns True if a table was found."""
        ptr = jmp.operand
        loads = {}      # byte offset in ptr -> (base snes, width)
        for i in range(len(recent) - 1, 0, -1):
            st, ld = recent[i], recent[i - 1]
            if st.mnem != "STA" or st.mode not in ("dp", ABS):
                continue
            off = st.operand - ptr
            if not 0 <= off <= 2 or off in loads:
                continue
            if ld.mnem != "LDA" or ld.mode not in (ABSX, ABSY, ABSL, ABSLX):
                continue
            if ld.mode in (ABSL, ABSLX):
                base = ld.operand
            else:
                base = (jmp.k << 16) | ld.operand
            loads[off] = (base, 1 if ld.m else 2)
        k = jmp.k
        long_jump = jmp.mode == ABSINDL
        if 0 not in loads:
            return False
        b0, w0 = loads[0]
        if w0 == 2 or (1 in loads and loads[1][0] == b0 + 1):
            # interleaved table: 2-byte entries, or 3-byte with a bank byte
            size = 3 if (2 in loads and loads[2][0] == b0 + 2) else 2
            tpc = snes_to_pc(b0, self.n)
            if tpc is None or tpc in self.tables:
                return tpc in self.tables
            return self._guess_table(tpc, k, size, m, x, "indirect") is not None
        if 1 in loads:
            b1 = loads[1][0]
            b2 = loads[2][0] if 2 in loads else None
            count = b1 - b0
            if b2 is not None:
                count = min(count, b2 - b1)
            if not 0 < count <= 256:
                return False
            if not long_jump:
                b2 = None
            lo = snes_to_pc(b0, self.n)
            if lo is None or lo in self.split_parts:
                return lo is not None
            seed = self.cur_seed
            self.cur_seed = (lo, 0, 0) if seed is None else seed
            self._split(b0, b1, b2, count, m, x, speculative=True)
            self.cur_seed = seed
            return True
        return False

    def _carry(self, ins, cs):
        """Hand the constant state to the target of an unconditional jump."""
        tgt = self._jump_target(ins)
        if tgt is None:
            return
        if tgt in self.insns:
            self._simulate(tgt, cs.copy())
        else:
            self.pending_cs.setdefault(tgt, cs.copy())

    def _jump_target(self, ins):
        if ins.mnem in ("BRA", "BRL"):
            off = ins.operand
            if ins.mode == REL8:
                off = off - 0x100 if off & 0x80 else off
            else:
                off = off - 0x10000 if off & 0x8000 else off
            a16 = ((pc_to_snes(ins.pc + ins.size) & 0xFFFF) + off) & 0xFFFF
            return snes_to_pc(((ins.pc >> 15) << 16) | a16, self.n) if a16 >= 0x8000 else None
        if ins.mnem == "JMP" and ins.mode == ABS:
            return snes_to_pc((ins.k << 16) | ins.operand, self.n)
        if ins.mnem == "JML" and ins.mode == ABSL:
            return snes_to_pc(ins.operand, self.n)
        return None

    def _simulate(self, pc, cs, steps=64):
        """Replay already-decoded straight-line code with a known constant
        state, recording call arguments and DMA setups it reaches."""
        for _ in range(steps):
            ins = self.insns.get(pc)
            if ins is None or ins.skip:
                return
            if ins.mnem in ("JSR", "JSL", "JMP", "JML") and ins.mode in (ABS, ABSL):
                self._record_args(pc, cs.snapshot())
                if ins.mnem in ("JSR", "JSL"):
                    return
                pc = self._jump_target(ins)
                d, io = cs.d, cs.io
                cs = ConstState(self.sink)
                cs.d, cs.io = d, io
                if pc is None:
                    return
                continue
            cs.step(ins, None)
            if ins.mnem in ("BRA", "BRL"):
                pc = self._jump_target(ins)
                if pc is None:
                    return
                continue
            if ins.mnem in TERMINATORS or ins.mode in (ABSIND, ABSINDX, ABSINDL):
                return
            pc += ins.size

    def _push(self, item, depth):
        """Queue a path continuing from the current one; calls add depth."""
        if self.cur_seed is None:
            self.queue.append(item + (None,))
        else:
            s = self.cur_seed
            self.squeue.append(item + ((s[0], s[1], s[2] + depth),))

    def _make_skip(self, host):
        for b in range(host.pc + 1, host.pc + host.size):
            del self.owner[b]
        host.size = 1
        host.skip = True

    def _after_call(self, ins, target_snes, m, x):
        """Handle what follows a JSR/JSL.
        Returns (path_ends, m, x)."""
        cfg = self.cfg
        tpc = snes_to_pc(target_snes, self.n)
        canon = pc_to_snes(tpc)
        inline = None
        if canon in cfg.inline:
            inline = cfg.inline[canon]
        elif tpc in self.learned["inline"] and canon not in cfg.notinline:
            # auto-detected: widths are those in effect at the engine's jump
            inline = self.learned["inline"][tpc]
        if inline is not None:
            size, tm, tx = inline
            tab = self._guess_table(ins.pc + ins.size, ins.k, size, tm, tx, "inline")
            if tab is None:
                self.issue(ins.pc, "inline pointer table expected but not found")
            return True, m, x
        if canon in cfg.noreturn:
            return True, m, x
        eff = self.learned["exit"].get(tpc)
        if eff is not None:
            if eff[0] is not None:
                m = eff[0]
            if eff[1] is not None:
                x = eff[1]
        return False, m, x


# ----------------------------------------------------------------------
# Learning between passes

_PULLS = {"PLA", "PLX", "PLY"}
_PUSHES = {"PHA", "PHX", "PHY", "PHP", "PHB", "PHD", "PHK", "PEA", "PEI", "PER"}


def _routine_body(t, entry, limit=3000):
    """Instructions reachable from entry without entering callees."""
    body, todo = set(), [entry]
    while todo and len(body) < limit:
        pc = todo.pop()
        if pc in body or pc not in t.insns:
            continue
        body.add(pc)
        ins = t.insns[pc]
        nxt = pc + ins.size
        if ins.mnem in BRANCHES or ins.mnem in ("BRA", "BRL"):
            if ins.target is not None:
                todo.append(ins.target)
            if ins.mnem not in ("BRA", "BRL"):
                todo.append(nxt)
        elif ins.mnem in ("JMP", "JML") and ins.mode in (ABS, ABSL):
            if ins.target is not None:
                todo.append(ins.target)
        elif ins.mnem in TERMINATORS or ins.mode in (ABSIND, ABSINDX, ABSINDL):
            pass
        elif ins.skip:
            todo.append(pc + 3 if ins.op == 0x2C else pc + 2)
        else:
            todo.append(nxt)
    return body


def _is_jump_engine(t, entry):
    """Return the table entry size (2 or 3) if the routine at entry pulls
    its own return address and jumps indirectly (a "jump engine"), else 0.
    Entry size 3 is assumed when the index is multiplied by three
    (ASL A followed by ADC before the indirect jump)."""
    pc, pushes, pulled, asl, times3 = entry, 0, False, False, False
    for _ in range(40):
        ins = t.insns.get(pc)
        if ins is None:
            return 0
        if ins.mnem in _PUSHES:
            pushes += 1
        elif ins.mnem in _PULLS:
            if pushes == 0:
                pulled = True
            else:
                pushes -= 1
        if ins.mnem == "ASL" and ins.mode == "imp":
            asl = True
        elif ins.mnem == "ADC" and asl:
            times3 = True
        if ins.mode in (ABSIND, ABSINDL) or (ins.mode == ABSINDX and ins.mnem == "JMP"):
            return ((3 if times3 else 2), ins.m, ins.x) if pulled else 0
        if ins.mnem in TERMINATORS or ins.mnem in BRANCHES:
            return 0
        pc += ins.size
    return 0


def learn(t, sticky=True):
    """Derive jump-engine routines and call exit effects from a pass.
    With sticky=False, table truncations come from this pass only."""
    # Direct-page value at entry, when every recorded call agrees on one
    # non-zero value (routines called with D pointing at $43x0 etc.).
    entry_d, seen_d, entry_io, seen_io = {}, {}, {}, {}
    for cpc, snaps in t.callargs.items():
        ins = t.insns.get(cpc)
        if ins is None or ins.mnem not in ("JSR", "JSL"):
            continue
        if ins.mode == ABSINDX:
            tab = t.tables.get(snes_to_pc((ins.k << 16) | (ins.operand & 0xFFFF), t.n))
            targets = [x for x in tab.targets if x is not None] if tab else []
        else:
            targets = [ins.target] if ins.target is not None else []
        for tgt in targets:
            seen_d.setdefault(tgt, set()).update(sn.get("d") for sn in snaps)
            for sn in snaps:
                io = sn.get("io", {})
                seen_io[tgt] = io if tgt not in seen_io else \
                    {k: v for k, v in seen_io[tgt].items() if io.get(k) == v}
    for tgt, ds in seen_d.items():
        if len(ds) == 1:
            d = next(iter(ds))
            if isinstance(d, int) and d != 0 and \
                    all(c in t.callargs for c in t.callers.get(tgt, ())):
                entry_d[tgt] = d
    for tgt, io in seen_io.items():
        if io and all(c in t.callargs for c in t.callers.get(tgt, ())):
            entry_io[tgt] = dict(sorted(io.items()))
    # Jump engines, once seen, are kept: the pattern (pull the return
    # address, jump through it) is specific, and dropping one lets
    # speculative code decoded from its own tables hide it again, which
    # made the learning loop oscillate (EUR SMB1 engine at $03:9B26).
    inline, exits = dict(t.learned.get("inline", {})), {}
    for tgt in [k for k in inline if pc_to_snes(k) in t.cfg.notinline]:
        del inline[tgt]
    for tgt, callers in t.callers.items():
        if tgt not in t.insns:
            continue
        if not any(t.insns[c].mnem in ("JSR", "JSL") for c in callers):
            continue
        size = 0 if pc_to_snes(tgt) in t.cfg.notinline else _is_jump_engine(t, tgt)
        if size:
            inline[tgt] = size
            continue
        entry = t.insns[tgt]
        rets = [t.insns[p] for p in _routine_body(t, tgt) if t.insns[p].mnem in ("RTS", "RTL")]
        if not rets:
            continue
        em = {r.m for r in rets}
        ex = {r.x for r in rets}
        fm = next(iter(em)) if len(em) == 1 and next(iter(em)) != entry.m else None
        fx = next(iter(ex)) if len(ex) == 1 and next(iter(ex)) != entry.x else None
        if fm is not None or fx is not None:
            exits[tgt] = (fm, fx)
    truncate = dict(t.learned.get("truncate", {})) if sticky else {}
    for tpc, idx in t.bad_seeds:
        truncate[tpc] = min(truncate.get(tpc, 256), idx)
    return {"inline": inline, "exit": exits, "truncate": truncate, "entry_d": entry_d,
            "entry_io": entry_io}


def _key(learned):
    return repr(sorted((k, sorted(v.items())) for k, v in learned.items()))


def converge(rom, cfg, max_passes=40):
    """Trace repeatedly until the learned facts stop changing.

    Phase 1 learns jump engines and register-width effects, truncating
    suspicious tables per pass only.  It ends when those facts repeat
    (or revisit an earlier state: speculative code can make them cycle).
    Phase 2 lets table truncations accumulate until nothing changes.
    Returns (tracer, learned, passes, converged)."""
    learned, sticky = None, False
    seen = set()
    t = None
    for npass in range(1, max_passes + 1):
        t = Tracer(rom, cfg, learned)
        t.run()
        new = learn(t, sticky)
        if new == learned:
            if sticky:
                return t, learned, npass, True
            sticky = True
        elif not sticky:
            facts = _key({"inline": new["inline"], "exit": new["exit"]})
            if learned is not None and (facts in seen or
                    (new["inline"], new["exit"]) == (learned["inline"], learned["exit"])):
                sticky = True
            seen.add(facts)
        learned = new
    return t, learned, max_passes, False
