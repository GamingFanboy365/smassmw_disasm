"""Names for the labels no config file names, derived from the code itself.

Every routine is named by hand (or from a named table) in ``config/``.  This
module names what is left - branch targets inside routines and data tables -
by rule, so a name never says more than the code shows:

Inside a routine: ``<Routine>_<Role>``, the role being the first that fits
  Return                 only restores registers and returns
  Loop                   jumped back to from code it leads to
  Call<X>, GoTo<X>       calls / jumps to the named routine X
  Check<V>               reads V and branches on it (<Pointer>Data, PtrNN: a value
                         read through a pointer; Table: from a ROM table)
  Set / Clear / Inc / Dec / Shift / Modify<V>
                         first thing written there is V
  LoadNN                 starts by loading the constant NN
  Test                   branches on a value it was handed
  Read<V>                only reads V before the next label
  Next                   nothing of the above before the next label
V is the word for that address in ``config/ram/<game>.txt``, or a hardware
register name, or the address in hex.

Data, in this order:
  * its place in a pointer table found by the data locators (level, area,
    map entry, graphics file): ``SMW_Level105_Layer1``, ``SMW_GfxFile0C``;
  * the first instruction that reads it: ``<Routine>_<V>Table`` when the value
    goes to V, ``..Limit`` when it is compared, ``..Index`` when it is loaded
    into X or Y, ``..Ptrs`` for pointer tables;
  * the code address in its config comment (reads seen in the emulator, DMA);
  * otherwise ``<PreviousTable>_PlusNN``, NN being the offset in hex: these
    are parts of a table that has a label because of where a reader reached.

A number is appended when a name is already taken (address order).  These
names are counted apart from the others in PROGRESS.md.  Routines are left
alone, so an unnamed routine still shows up as CODE_xxxxxx there.
"""

import bisect
import os
import re

from .opcodes import (ABS, ABSX, ABSY, ABSL, ABSLX, DP, DPX, DPY, DPIND, DPINDX, DPINDY,
                      DPINDL, DPINDLY, IMM_M, IMM_X)
from .tracer import pc_to_snes, snes_to_pc

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
STOP = {"RTS", "RTL", "RTI", "BRA", "BRL", "JMP", "JML", "STP"}
COND = {"BEQ", "BNE", "BCC", "BCS", "BPL", "BMI", "BVC", "BVS"}
RETURN_OPS = {"PLA", "PLX", "PLY", "PLB", "PLP", "PLD", "SEP", "REP", "CLC", "SEC",
              "RTS", "RTL", "RTI"}
POINTER = {DPIND, DPINDX, DPINDY, DPINDL, DPINDLY}
MEM = {ABS, ABSX, ABSY, ABSL, ABSLX, DP, DPX, DPY}
WRITES = {"STA": "Set", "STX": "Set", "STY": "Set", "STZ": "Clear", "INC": "Inc", "DEC": "Dec",
          "ASL": "Shift", "LSR": "Shift", "ROL": "Shift", "ROR": "Shift",
          "TSB": "Modify", "TRB": "Modify"}
READS = {"LDA", "LDX", "LDY", "BIT", "CMP", "CPX", "CPY", "AND", "ORA", "EOR", "ADC", "SBC"}
ALU = {"ADC", "SBC", "AND", "ORA", "EOR", "CLC", "SEC", "ASL", "LSR", "ROL", "ROR", "INC", "DEC",
       "XBA", "NOP", "SEP", "REP"}
GAMES = {"shell": [0x00], "smb1": [3, 4, 5], "smbll": [0x0D, 0x0E, 0x0F],
         "smb2": range(0x11, 0x16), "smb3": range(0x20, 0x2B),
         "smw": [0x2B, 0x2C] + list(range(0x30, 0x38))}
KIND = {"gfx": "Gfx", "palette": "Palette", "spc": "SoundData", "bin": "Data", "oam": "OAMData",
        "level": "LevelData", "sprites": "SpriteList", "lz": "PackedData", "ptrtable": "Ptrs"}
HWREG = {
    0x2100: "INIDISP", 0x2101: "OBSEL", 0x2102: "OAMADDL", 0x2103: "OAMADDH", 0x2104: "OAMDATA",
    0x2105: "BGMODE", 0x2106: "MOSAIC", 0x2107: "BG1SC", 0x2108: "BG2SC", 0x2109: "BG3SC",
    0x210A: "BG4SC", 0x210B: "BG12NBA", 0x210C: "BG34NBA", 0x210D: "BG1HOFS", 0x210E: "BG1VOFS",
    0x210F: "BG2HOFS", 0x2110: "BG2VOFS", 0x2111: "BG3HOFS", 0x2112: "BG3VOFS", 0x2115: "VMAIN",
    0x2116: "VMADDL", 0x2117: "VMADDH", 0x2118: "VMDATAL", 0x2119: "VMDATAH", 0x211A: "M7SEL",
    0x211B: "M7A", 0x211C: "M7B", 0x211D: "M7C", 0x211E: "M7D", 0x211F: "M7X", 0x2120: "M7Y",
    0x2121: "CGADD", 0x2122: "CGDATA", 0x2123: "W12SEL", 0x2124: "W34SEL", 0x2125: "WOBJSEL",
    0x212C: "TM", 0x212D: "TS", 0x212E: "TMW", 0x212F: "TSW", 0x2130: "CGWSEL", 0x2131: "CGADSUB",
    0x2132: "COLDATA", 0x2133: "SETINI", 0x2134: "MPYL", 0x2137: "SLHV", 0x213C: "OPHCT",
    0x213D: "OPVCT", 0x213F: "STAT78", 0x2140: "APUIO0", 0x2141: "APUIO1", 0x2142: "APUIO2",
    0x2143: "APUIO3", 0x4200: "NMITIMEN", 0x4202: "WRMPYA", 0x4203: "WRMPYB", 0x4204: "WRDIVL",
    0x4206: "WRDIVB", 0x4207: "HTIMEL", 0x4209: "VTIMEL", 0x420B: "MDMAEN", 0x420C: "HDMAEN",
    0x4210: "RDNMI", 0x4211: "TIMEUP", 0x4212: "HVBJOY", 0x4214: "RDDIVL", 0x4216: "RDMPYL",
    0x4218: "JOY1L", 0x4219: "JOY1H", 0x421A: "JOY2L", 0x421B: "JOY2H",
}


def load_words():
    """{bank: ({address: word}, [(regex, shared addresses)])} from config/ram."""
    def span(text):
        lo, _, hi = text.partition("-")
        return range(int(lo, 16), int(hi or lo, 16) + 1)

    out = {}
    for game, banks in GAMES.items():
        words, own = {}, []
        path = os.path.join(ROOT, "config", "ram", f"{game}.txt")
        with open(path, encoding="utf-8") as fh:
            for line in fh:
                line = line.split("#", 1)[0].split()
                if not line:
                    continue
                if line[0] == "own":
                    own.append((re.compile(line[1]), {a for t in line[3:] for a in span(t)}))
                    continue
                for a in span(line[0]):
                    words[a] = line[1]     # later (narrower) lines win
        for b in banks:
            out[b] = words, own
    return out


def _short(name):
    """Routine name without its game prefix."""
    return re.sub(r"^(SMB1|SMBLL|SMB2|SMB3|SMW|Shell)_", "", name)


class AutoNamer:
    def __init__(self, labels, rom, t, cfg, regions, routines):
        self.L, self.rom, self.t, self.cfg = labels, rom, t, cfg
        self.regions = {r.pc: r for r in regions}
        self.words = load_words()
        self.used = set(labels.by_pc.values())
        self.count = {}
        self.named = {}
        # Labels to name: automatic ones that are not routines.
        self.todo = sorted(p for p in labels.auto if p in labels.by_pc and p not in routines)
        self.code = [p for p in self.todo if p in t.insns]
        self.data = [p for p in self.todo if p not in t.insns]
        self.order = sorted(t.insns)
        self._owners()

    # -- helpers ------------------------------------------------------------
    def give(self, p, name):
        base, k = name, self.count.get(name, 1)
        while name in self.used:
            k += 1
            name = f"{base}_{k}"
        self.count[base] = k
        self.used.add(name)
        self.L.by_pc[p] = name
        self.L.auto.discard(p)
        self.named[p] = name

    def solid(self, p):
        """Name of the hand-named (or table-named) label at p, else None."""
        n = self.L.by_pc.get(p)
        return n if n and p not in self.L.auto and p not in self.named else None

    def _lookup(self, ins, a):
        words, own = self.words.get(ins.pc >> 15, ({}, ()))
        w = words.get(a)
        if w and w != "Temp" and own:
            name = self.owner_name(ins.pc) or ""
            if any(rx.match(name) and a not in shared for rx, shared in own):
                return None
        return w

    def word(self, ins):
        """(word, is it scratch) for the memory operand of ins, or None."""
        if ins.mode not in MEM or ins.operand is None:
            return None
        v = ins.operand
        if ins.mode in (ABSL, ABSLX):
            bk, v16 = v >> 16, v & 0xFFFF
            if bk in (0x7E, 0x7F) and not (bk == 0x7E and v16 < 0x2000):
                return f"{bk:02X}{v16:04X}", False
            if bk == 0x70:
                return f"SRAM{v16:04X}", False
            if bk & 0x7F >= 0x40 and bk != 0x7E:
                return None
            v = v16
        if v >= 0x8000:
            return None
        if v in HWREG:
            return HWREG[v], False
        if 0x4300 <= v < 0x4380:
            return f"DMA{(v >> 4) & 7}", False
        w = self._lookup(ins, v)
        if w == "Temp":
            return f"Temp{v:02X}", True
        if w:
            return w, False
        return (f"{v:02X}" if v < 0x100 else f"{v:04X}"), False

    # -- which routine does an instruction belong to -------------------------
    def _owners(self):
        t = self.t
        self.owner = {}
        heads = [p for p in self.order if self.solid(p)]
        for h in heads:
            self._flood(h, h)
        # Code reached only through tables or not from a named label: the
        # nearest named label before it.
        last = None
        for p in self.order:
            if self.solid(p):
                last = p
            if p not in self.owner and last is not None and last >> 15 == p >> 15:
                self._flood(p, last)

    def _flood(self, start, head):
        t, todo, seen = self.t, [start], set()
        while todo:
            p = todo.pop()
            while True:
                ins = t.insns.get(p)
                if ins is None or p in seen or (p != start and self.solid(p)):
                    break
                seen.add(p)
                old = self.owner.get(p)
                # Shared code belongs to the closest routine before it.
                if old is None or (head <= p and (old > p or old < head)):
                    self.owner[p] = head
                if ins.target is not None and ins.mnem not in ("JSR", "JSL"):
                    todo.append(ins.target)
                if ins.mnem in STOP:
                    break
                p += ins.size

    def owner_name(self, p):
        h = self.owner.get(p)
        return self.L.by_pc.get(h) if h is not None else None

    # -- code ----------------------------------------------------------------
    def _is_loop(self, p):
        """Some later instruction branches back to p and p leads to it."""
        src = self.back.get(p)
        if not src:
            return False
        t, todo, seen = self.t, [p], set()
        while todo and len(seen) < 600:
            q = todo.pop()
            while q in t.insns and q not in seen:
                if q in src:
                    return True
                seen.add(q)
                ins = t.insns[q]
                if ins.target is not None and ins.mnem not in ("JSR", "JSL"):
                    todo.append(ins.target)
                if ins.mnem in STOP:
                    break
                q += ins.size
        return False

    def _is_return(self, p):
        t = self.t
        for _ in range(12):
            ins = t.insns.get(p)
            if ins is None or ins.mnem not in RETURN_OPS:
                return False
            if ins.mnem in ("RTS", "RTL", "RTI"):
                return True
            p += ins.size
        return False

    def _value(self, ins):
        """Word for what a load or compare reads: RAM, a register, the target
        of a pointer in RAM, or a ROM table.  (word, is it scratch)."""
        w = self.word(ins)
        if w:
            return w
        if ins.mode in POINTER:
            v = ins.operand
            w = self._lookup(ins, v)
            if w and w != "Temp":
                return re.sub(r"(Ptr|PtrLo|PtrHi)$", "", w) + "Data", False
            return f"Ptr{v:02X}", True
        return ("Table", True) if ins.mode in MEM else None

    def _role(self, p):
        if self._is_return(p):
            return "Return"
        if self._is_loop(p):
            return "Loop"
        t, weak, first = self.t, None, p
        reg = {"A": None, "X": None, "Y": None}   # where each register's value came from
        flags, load, read = None, None, None
        for _ in range(14):
            ins = t.insns.get(p)
            if ins is None or (p != first and p in self.L.by_pc):
                break
            mn = ins.mnem
            if mn in ("JSR", "JSL", "JMP", "JML", "BRA", "BRL"):
                n = self.solid(ins.target) if ins.target is not None else None
                if n:
                    return ("Call" if mn in ("JSR", "JSL") else "GoTo") + _short(n)
                break
            if mn in COND:
                if flags:
                    return "Check" + flags[0]
                return weak or ("Load" + load if load else "Test")
            if mn in STOP:
                break
            w = self.word(ins)
            if mn in WRITES and ins.mode in MEM:
                if w:
                    role = WRITES[mn] + w[0]
                    if not w[1]:
                        return role
                    weak = weak or role
                flags = w if mn in ("INC", "DEC", "ASL", "LSR", "ROL", "ROR") else flags
            elif mn == "STA" and ins.mode in POINTER:
                w = self._value(ins)
                if not w[1]:
                    return "Set" + w[0]
                weak = weak or "Set" + w[0]
            elif mn in ("LDA", "LDX", "LDY"):
                reg[mn[2]] = flags = self._value(ins)
                if flags and not flags[1]:
                    read = read or flags[0]
                if ins.mode in (IMM_M, IMM_X) and load is None and p == first:
                    load = f"{ins.operand:02X}"
            elif mn == "BIT":
                flags = self._value(ins) or reg["A"]
            elif mn in ("CMP", "CPX", "CPY"):
                r = "A" if mn == "CMP" else mn[2]
                flags = reg[r] or self._value(ins)
            elif mn in ("TAX", "TAY", "TXA", "TYA", "TXY", "TYX"):
                reg[mn[2]] = flags = reg[mn[1]]
            elif mn in ("INX", "DEX"):
                flags = reg["X"]
            elif mn in ("INY", "DEY"):
                flags = reg["Y"]
            elif mn in ("AND", "ORA", "EOR", "ADC", "SBC", "INC", "DEC", "ASL", "LSR", "ROL",
                        "ROR", "XBA"):
                reg["A"] = flags = reg["A"] or (self._value(ins) if mn in ALU else None)
            elif mn in ("PLA", "PLX", "PLY", "TDC", "TSC"):
                reg[mn[2] if mn in ("PLA", "PLX", "PLY") else "A"] = flags = None
            p += ins.size
        if weak or load:
            return weak or "Load" + load
        return "Read" + read if read else "Next"

    def name_code(self):
        self.back = {}
        for q, ins in self.t.insns.items():
            if ins.target is not None and ins.target <= q and ins.mnem not in ("JSR", "JSL"):
                self.back.setdefault(ins.target, set()).add(q)
        for p in self.code:
            own = self.owner_name(p)
            if own:
                self.give(p, f"{own}_{self._role(p)}")

    # -- data ----------------------------------------------------------------
    def _use(self, q):
        """What the instruction at q does with the table value it reads."""
        t, ins = self.t, self.t.insns[q]
        mn = ins.mnem
        if mn in ("JMP", "JSR", "JML"):
            return "Ptrs"
        if mn in ("LDX", "LDY"):
            reg = "ST" + mn[2]
        elif mn in ("CMP", "CPX", "CPY"):
            i = self.index.get(q)
            prev = t.insns[self.order[i - 1]] if i else None
            w = self.word(prev) if prev is not None and prev.mnem in READS else None
            return (w[0] if w and not w[1] else "") + "Limit"
        elif mn in WRITES:
            return "Table"
        else:
            reg = "STA"
        weak = None
        p = q + ins.size
        for _ in range(10):
            nx = t.insns.get(p)
            if nx is None:
                break
            if nx.mnem == reg:
                w = self.word(nx)
                if w and not w[1]:
                    return w[0] + "Table"
                if w is None:
                    break
                weak = weak or w[0] + "Table"
            elif nx.mnem in ("TAX", "TAY") and reg == "STA":
                return weak or "Index"
            elif nx.mnem not in ALU and not (reg == "STA" and nx.mnem in
                                             ("INX", "INY", "DEX", "DEY", "STZ", "PHX", "PHY")):
                break
            elif reg == "STA" and nx.mode in MEM and nx.mnem in ("INC", "DEC", "ASL", "LSR", "ROL", "ROR"):
                break
            p += nx.size
        if weak:
            return weak
        return "Index" if reg != "STA" else "Table"

    def _comment_names(self, p):
        """Name from the code address a config comment gives for this data."""
        text = self.cfg.eol.get(pc_to_snes(p), "")
        if re.search(r"rest of the table|follows the table", text):
            return None
        for m in re.finditer(r"\$([0-9A-F]{2}):([0-9A-F]{4})", text):
            q = snes_to_pc(int(m[1] + m[2], 16), self.t.n)
            if q in self.t.insns and self.owner_name(q):
                ins = self.t.insns[q]
                own = self.owner_name(q)
                if re.search(r"read (at|by) \$?$", text[:m.start()]) and ins.mnem in READS:
                    return f"{own}_{self._use(q)}"
                return f"{own}_{self._kind(p)}"
        return None

    def _kind(self, p):
        r = self.regions.get(p)
        k = r.kind if r is not None else None
        addr = pc_to_snes(p)
        if k in (None, "data") and addr in self.cfg.data:
            k = self.cfg.data[addr][1]
        return KIND.get(k, "Data")

    def name_data(self):
        t, L = self.t, self.L
        self.index = {p: i for i, p in enumerate(self.order)}
        # Places in split pointer tables given in the config.
        place = {}
        for lo, hi, bk, count, pat in self.cfg.splitnames:
            a, b, c = (snes_to_pc(x, t.n) for x in (lo, hi, bk))
            for i in range(count):
                p = snes_to_pc(self.rom[a + i] | self.rom[b + i] << 8 | self.rom[c + i] << 16, t.n)
                if p is not None:
                    place.setdefault(p, pat % i)
        rest = []
        for p in self.data:
            r = self.regions.get(p)
            if p in place or (r is not None and r.hint):
                self.give(p, place.get(p) or r.hint)
            else:
                rest.append(p)
        later = []
        for p in rest:
            r = self.regions.get(p)
            name = None
            sites = sorted(q for q in t.datarefs.get(p, ()) if q in t.insns and self.owner_name(q))
            if r is not None and r.exact and r.origins:
                # DMA, block move or loader call: named after the routine doing it.
                for o in r.origins:
                    m = re.match(r"(?:DMA|call|MVN|MVP) at \$([0-9A-F]{6})", o)
                    q = snes_to_pc(int(m[1], 16), t.n) if m else None
                    if q in t.insns and self.owner_name(q):
                        name = f"{self.owner_name(q)}_{self._kind(p)}"
                        break
            if name is None and sites:
                use = self._use(sites[0])
                if p in t.tables or p in t.split_parts or (r is not None and r.kind == "ptrtable"):
                    use = "Ptrs"
                name = f"{self.owner_name(sites[0])}_{use}"
            if name is None and (p in t.tables or p in t.split_parts):
                q = p - 1               # inline table: after the call that uses it
                while q > p - 4 and q not in t.insns:
                    q -= 1
                own = self.owner_name(q) if q in t.insns else None
                name = f"{own}_Ptrs" if own else None
            name = name or self._comment_names(p)
            if name:
                self.give(p, name)
            else:
                later.append(p)
        # Parts of a run: offset from the last label in the same data run.
        part = set(later)
        stops = sorted(q for q in L.by_pc if q not in t.insns and q not in part)
        for p in later:
            i = bisect.bisect_right(stops, p) - 1
            j = bisect.bisect_right(self.order, p) - 1
            base = stops[i] if i >= 0 and stops[i] >> 15 == p >> 15 else None
            code = self.order[j] if j >= 0 and self.order[j] >> 15 == p >> 15 else None
            if base is not None and (code is None or base > code):
                self.give(p, f"{L.by_pc[base]}_Plus{p - base:02X}")
            elif code is not None and self.owner_name(code):
                self.give(p, f"{self.owner_name(code)}_{self._kind(p)}")
            else:
                self.give(p, f"Bank{p >> 15:02X}_{self._kind(p)}{p & 0x7FFF | 0x8000:04X}")


def apply(labels, rom, t, cfg, regions, routines):
    a = AutoNamer(labels, rom, t, cfg, regions, routines)
    a.name_code()
    a.name_data()
    labels.ruled = set(a.named)
    return a
