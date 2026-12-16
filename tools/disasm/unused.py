"""Find candidate unreferenced (unused) routines.

A candidate is a gap of unclassified bytes inside a code bank that

* starts right after a traced instruction that does not fall through
  (RTS / RTL / RTI / JMP / JML / BRA / BRL),
* decodes cleanly as straight-line 65C816 code (using the register widths
  in effect at the end of the preceding code, adjusted by any REP/SEP
  inside the gap) without BRK/COP/STP/WDM,
* ends exactly at the end of the gap with an instruction that does not
  fall through, and
* whose start address is never used as an operand by any traced
  instruction and never appears in a traced pointer table.

Candidates are reported, not trusted: every one needs a human look before
it is promoted to an ``unused`` entry in config/.
"""

from .opcodes import OPCODES, operand_size, TERMINATORS, BRANCHES
from .tracer import pc_to_snes

STOPPERS = TERMINATORS


def find(rom, t, code_banks, regions=(), min_len=4):
    n = len(rom)
    operands = {}
    for ins in t.insns.values():
        if ins.size >= 3:
            operands.setdefault((ins.pc >> 15, ins.operand & 0xFFFF), True)
    for tab in t.tables.values():
        for i in range(len(tab.targets)):
            e = tab.pc + i * tab.size
            operands[(tab.pc >> 15, rom[e] | (rom[e + 1] << 8))] = True
    for st, _ in t.split_parts.values():
        for snes, _p in st.targets:
            operands[((snes >> 16) & 0x7F, snes & 0xFFFF)] = True

    covered = set(t.owner) | t.table_bytes | t.data_bytes
    for r in regions:
        if r.exact:
            covered.update(range(r.pc, r.pc + r.length))
    out = []
    for bank in code_banks:
        start, end = bank * 0x8000, min(bank * 0x8000 + 0x8000, n)
        pc = start
        while pc < end:
            if pc in covered:
                pc += 1
                continue
            g0 = pc
            while pc < end and pc not in covered:
                pc += 1
            g1 = pc
            if g1 - g0 < min_len or g1 >= end:
                continue
            prev = t.insns.get(t.owner.get(g0 - 1)) if (g0 - 1) in t.owner else None
            if prev is None or prev.mnem not in STOPPERS:
                continue
            a16 = pc_to_snes(g0) & 0xFFFF
            if (bank, a16) in operands:
                continue
            res = _decode(rom, g0, g1, prev.m, prev.x)
            if res:
                lo, hi = a16 & 0xFF, a16 >> 8
                bank_bytes = rom[start:end]
                res["ptr_refs"] = bank_bytes.count(bytes((lo, hi)))
                out.append((g0, g1, res))
    return out


def _decode(rom, a, b, m, x):
    pc, count, branches_ok = a, 0, True
    last = None
    while pc < b:
        op = rom[pc]
        mnem, mode = OPCODES[op]
        if mnem in ("BRK", "COP", "STP", "WDM"):
            return None
        size = 1 + operand_size(mode, m, x)
        if pc + size > b:
            return None
        if mnem == "REP":
            v = rom[pc + 1]
            m = False if v & 0x20 else m
            x = False if v & 0x10 else x
        elif mnem == "SEP":
            v = rom[pc + 1]
            m = True if v & 0x20 else m
            x = True if v & 0x10 else x
        if mnem in BRANCHES or mnem == "BRA":
            off = rom[pc + 1]
            off = off - 0x100 if off & 0x80 else off
            tgt = pc + 2 + off
            if not (a <= tgt < b):
                branches_ok = False
        last = mnem
        count += 1
        pc += size
    if last not in STOPPERS or count < 2:
        return None
    return {"insns": count, "self_contained": branches_ok, "last": last}
