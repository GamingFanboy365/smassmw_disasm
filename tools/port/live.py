"""Which registers does anybody still look at when a routine returns?

A routine rewritten in C need not leave behind what its callers never use.  This follows
the disassembly from every place a routine can return to and finds the registers and flags that
are read there before they are written.  Some jumps go through tables nobody has decoded.  They
are taken to lead to every routine without a known caller, and those
to return to wherever a routine with such a jump returns.  Where the disassembly found
no way past an instruction (a branch that is always taken), there is nothing to read.
"""

import collections

BITS = {n: 1 << k for k, n in enumerate(("A", "B", "X", "Y", "C", "Z", "N", "V"))}
ALL = 255
FLAGS = BITS["C"] | BITS["Z"] | BITS["N"] | BITS["V"]
NZ = BITS["Z"] | BITS["N"]


def names(mask):
    return "".join(n for n, b in BITS.items() if mask & b) or "-"


def effect(i):
    """(read, written) by one instruction."""
    n, m = i.mnem, i.mode or ""
    a = BITS["A"] | (0 if i.m else BITS["B"])
    x, y, c = BITS["X"], BITS["Y"], BITS["C"]
    use = kill = 0
    if m in ("absx", "abslx", "dpx", "dpindx", "absindx"):
        use |= x
    if m in ("absy", "dpy", "dpindy", "dpindly", "sriy"):
        use |= y
    if n == "LDA":
        kill = a | NZ
    elif n in ("LDX", "LDY"):
        kill = BITS[n[2]] | NZ
    elif n == "STA" or n == "PHA":
        use |= a
    elif n in ("STX", "PHX", "STY", "PHY"):
        use |= BITS[n[2]]
    elif n in ("AND", "ORA", "EOR"):
        use |= a
        kill = a | NZ
        if n == "AND" and not i.m and m.startswith("imm") and i.operand < 0x100:
            use &= ~BITS["B"]
    elif n in ("ADC", "SBC"):
        use |= a | c
        kill = a | FLAGS
    elif n in ("CMP", "CPX", "CPY"):
        use |= a if n == "CMP" else BITS[n[2]]
        kill = NZ | c
    elif n == "BIT":
        use |= a
        kill = BITS["Z"] | (0 if m.startswith("imm") else BITS["N"] | BITS["V"])
    elif n in ("TSB", "TRB"):
        use |= a
        kill = BITS["Z"]
    elif n in ("INC", "DEC", "ASL", "LSR", "ROL", "ROR"):
        if i.operand is None:
            use |= a
            kill = a
        use |= c if n[0] == "R" else 0
        kill |= NZ | (c if n in ("ASL", "LSR", "ROL", "ROR") else 0)
    elif n in ("INX", "DEX", "INY", "DEY"):
        use |= BITS[n[2]]
        kill = BITS[n[2]] | NZ
    elif n in ("TAX", "TAY"):
        use |= BITS["A"] | (0 if i.x else BITS["B"])
        kill = BITS[n[2]] | NZ
    elif n in ("TXA", "TYA"):
        use |= BITS[n[1]]
        kill = a | NZ
    elif n in ("TXY", "TYX"):
        use |= BITS[n[1]]
        kill = BITS[n[2]] | NZ
    elif n == "PLA":
        kill = a | NZ
    elif n in ("PLX", "PLY"):
        kill = BITS[n[2]] | NZ
    elif n in ("PLB", "PLD"):
        kill = NZ
    elif n == "XBA":
        kill = NZ                       # and swaps A and B, see before()
    elif n in ("TCD", "TCS"):
        use |= BITS["A"] | BITS["B"]
        kill = NZ if n == "TCD" else 0
    elif n in ("TDC", "TSC"):
        kill = BITS["A"] | BITS["B"] | NZ
    elif n == "TSX":
        kill = x | NZ
    elif n == "TXS":
        use |= x
    elif n == "PHP":                    # V: only read by BVC and BVS, right after a BIT
        use |= FLAGS & ~BITS["V"]
    elif n == "PLP":
        kill = FLAGS & ~BITS["V"]
    elif n in ("SEP", "REP"):
        for b, f in ((1, "C"), (2, "Z"), (0x40, "V"), (0x80, "N")):
            kill |= BITS[f] if i.operand & b else 0
    elif n in ("CLC", "SEC"):
        kill = c
    elif n == "CLV":
        kill = BITS["V"]
    elif n in ("MVN", "MVP"):
        use |= BITS["A"] | BITS["B"] | x | y
        kill = BITS["A"] | BITS["B"]
    use |= {"BEQ": BITS["Z"], "BNE": BITS["Z"], "BCC": c, "BCS": c, "BPL": BITS["N"],
            "BMI": BITS["N"], "BVC": BITS["V"], "BVS": BITS["V"]}.get(n, 0)
    return use, kill


# First bank of the shell and of each game.  Undecoded tables stay within a game.
STARTS = (0, 0x03, 0x0D, 0x11, 0x20, 0x30, 0x40)


def game(p):
    return max(b for b in STARTS if b <= p >> 15)


# Super Mario World builds a routine in work RAM (port/core/snes.c, run_ram_code): what it reads, by its two entries.
RAM_CODE = {0x7F8000: 0, 0x7F812E: BITS["A"]}

PUSH = {"PHA": "A", "PHX": "X", "PHY": "Y"}
PULL = {"PLA": "A", "PLX": "X", "PLY": "Y"}


def pull_for(insns, p):
    """The pull that takes back what the push at p saved, if it is plain to see."""
    i, stack = insns[p], []
    q = p
    while q in insns:
        i = insns[q]
        if i.mnem.startswith("PH") or i.mnem in ("PEA", "PEI", "PER"):
            stack.append(i.mnem)
        elif i.mnem.startswith("PL"):
            top = stack.pop()
            if top[1:] and top[2] != i.mnem[2] and not (top in PUSH and i.mnem in PULL):
                return None
            if not stack:
                return q if i.mnem in PULL or i.mnem == "PLP" == insns[p].mnem.replace("PH", "PL") else None
        elif i.mnem == "JMP" and i.mode == "abs" and insns[p].mnem == "PHP":
            pass                                # around another way to the same end
        elif i.mnem in ("RTS", "RTL", "RTI", "BRL", "JMP", "JML", "TCS", "TXS", "TSC", "TSX") \
                or (i.mode or "").startswith("sr"):
            return None
        q += i.size
    return None


def after_return(insns, tables, bodies, saves=()):
    """{routine: registers that are read after it returns}; bodies: {head: its addresses}.
    saves: routines that only push X and Y to take them back, at an end pull_for() cannot see,
    or whose unknown jump leads to code that loads A before it uses its high byte."""
    sites, tails = collections.defaultdict(set), collections.defaultdict(set)
    after = {}                          # instruction -> where the program can go inside the routine
    calls = {}                          # call -> (targets, comes back)
    stop = ("RTS", "RTL", "RTI", "BRA", "BRL", "JMP", "JML", "STP")
    lost = set()                        # jumps nobody knows the target of
    for p, i in insns.items():
        t = None
        if i.mode == "absindx":
            t = tables.get(i.k << 15 | i.operand & 0x7FFF)
        elif i.mnem in ("JSL", "JSR", "JML", "JMP"):
            t = tables.get(p + i.size)
        t = [x for x in t.targets if x in insns] if t else []
        if i.mnem in ("JSR", "JSL"):
            engine = bool(t) and i.mode != "absindx"        # a jump engine does not come back here
            calls[p] = (t or [i.target] if i.target in insns or t else [], not engine)
            after[p] = [] if engine else [p + i.size]
        else:
            after[p] = ([i.target] if i.target in insns else []) + t
            if i.mnem not in stop:
                after[p].append(p + i.size)
            elif not after[p] and i.mnem in ("JMP", "JML"):
                lost.add(p)
    owners = collections.defaultdict(set)
    for h, cur in bodies.items():
        for p in cur:
            owners[p].add(h)
    for h, cur in bodies.items():
        for p in cur:
            if p in calls:
                for t in calls[p][0]:
                    if calls[p][1]:
                        sites[t].add(p + insns[p].size)
                    else:
                        tails[t].add(h)
            else:
                for t in after[p]:
                    if t in bodies and t not in cur or t in bodies and t != h:
                        tails[t].add(h)
    orphans, jumpers = collections.defaultdict(list), collections.defaultdict(set)
    for p in lost:
        jumpers[game(p)] |= owners[p]
    for h in bodies:
        if not sites[h] and not tails[h]:
            orphans[game(h)].append(h)
    for g in orphans:
        for h in orphans[g]:
            tails[h] |= jumpers[g]
    pairs = {}
    effects = {p: effect(i) for p, i in insns.items()}
    for p, i in insns.items():
        if i.mnem in PUSH or i.mnem == "PHP":
            q = pull_for(insns, p)
            if q is not None and (i.mnem == "PHP" or insns[q].m == i.m and insns[q].x == i.x):
                pairs[p] = q
                effects[p] = 0, 0
    for h in saves:
        for p in bodies[h]:
            if insns[p].mnem in ("PHX", "PHY"):
                effects[p] = 0, 0
    order = sorted(insns, reverse=True)
    # Ends that take the return address off the stack first: they go back to the caller's caller.
    skips = {p for p, i in insns.items() if i.mnem == "RTS" and p - 2 not in pairs.values() and p - 1 not in pairs.values()
             and all(q in insns and insns[q].mnem == "PLA" and insns[q].m for q in (p - 1, p - 2))}
    callers = {h: {g for q in sites[h] for g in owners.get(q, ())} for p in skips for h in owners[p]}

    def before(p, live, at_return):
        """What is needed before the instruction at p, from what is needed after it."""
        i = insns[p]
        if i.mnem in ("RTS", "RTL"):
            v = at_return(p)
        elif p in lost:
            v = 0
            for h in orphans[game(p)]:
                v |= live[h]
            if owners[p] & set(saves):
                v &= ~BITS["B"]
        elif i.mnem == "RTI":
            v = 0
        elif p in calls:
            targets, back = calls[p]
            v = 0 if targets else ALL
            if i.operand in RAM_CODE and back:
                v = RAM_CODE[i.operand] | live.get(p + i.size, 0)
            for t in targets:
                # what the routine itself reads, and what it leaves alone and is read later
                v |= reads[t] | (keeps[t] & live.get(p + i.size, 0)) if back else live[t]
            if not back:
                if game(p) == 0x30:
                    v &= ~(BITS["B"] | BITS["C"])       # SMW_JumpEngine: 16-bit A, ASL of a small number
                v |= BITS["A"]                  # the number of the table entry
        else:
            v = 0
            for q in after[p]:
                v |= live.get(q, 0)
        use, kill = effects[p]
        if i.mnem == "XBA":
            v = v & ~3 | (v & 1) << 1 | v >> 1 & 1
        v = v & ~kill | use
        if p in pairs:                          # saved, then taken back: needed if needed there
            q = pairs[p]
            later = live.get(q + insns[q].size, 0)
            if i.mnem == "PHP":
                return v | later & (FLAGS & ~BITS["V"])
            if later & (BITS[PULL[insns[q].mnem]] | NZ):
                v |= BITS[PUSH[i.mnem]]
            if i.mnem == "PHA" and not i.m:
                v |= later & BITS["B"]
        return v

    # Seen from each instruction to the end of its routine: registers that are read, and those
    # that are read or reach the end unchanged.
    reads, keeps = dict.fromkeys(insns, 0), dict.fromkeys(insns, 0)
    changed = True
    while changed:
        changed = False
        for p in order:
            v, w = before(p, reads, lambda p: 0), before(p, keeps, lambda p: 0 if p in skips else ALL)
            if v != reads[p] or w != keeps[p]:
                reads[p], keeps[p] = v, w
                changed = True

    # The same with what the callers read afterwards.
    live = dict.fromkeys(insns, 0)
    out = dict.fromkeys(bodies, 0)

    def callers_need(p):
        v = 0
        for h in owners[p]:
            for g in callers[h] if p in skips else (h,):
                v |= out[g]
        return v

    changed = True
    while changed:
        changed = False
        for p in order:
            v = before(p, live, callers_need)
            if v != live[p]:
                live[p] = v
                changed = True
        for h in bodies:
            v = out[h]
            for q in sites[h]:
                v |= live.get(q, 0)
            for g in tails[h]:
                v |= out[g]
            if v != out[h]:
                out[h] = v
                changed = True
    return out
