"""Turn the finished trace into C: one function per routine.

    python3 -m tools.port.gen usa        writes build/port/usa/*.c

Reads ``build/<region>/trace.pkl`` (made by ``python3 -m tools.disasm usa``).
The output is derived from the ROM: it is a build product, never committed.

How the generated code runs
---------------------------
``pc`` in the CPU structure is a full 24-bit SNES address.  A main loop looks
up the function that owns ``pc`` and calls it; the function jumps to the right
place, runs, and returns to the loop with ``pc`` set to where to go next.  A
call pushes the return address on the game's own stack and returns to the loop,
RTS/RTL pull it again.  So

* routines that pull or push return addresses need no special treatment;
* an interrupt can be taken whenever the loop has control;
* all state is in one structure, which makes save states trivial.

A function can be entered at its head, after each call it makes, after writes
that start a DMA or enable interrupts, at targets of its backward branches and
every LATENCY cycles or so of straight code, where it also returns to the loop when an event
(end of a scanline, interrupt) is due.

``c->cyc`` counts master clock cycles per instruction from the documented 65C816
bus cycles, so that events happen where they do on the console.
"""

import collections
import copy
import io
import os
import pickle
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)

from tools.port.live import after_return, names  # noqa: E402

PARTS = [("shell", [0x00]), ("smb1", [3, 4, 5]), ("smbll", [0x0D, 0x0E, 0x0F]),
         ("smb2", range(0x11, 0x16)), ("smb3", range(0x20, 0x2B)),
         ("smw", list(range(0x2B, 0x2D)) + list(range(0x30, 0x38)))]
LATENCY = 250         # most cycles of straight code before an interrupt can be taken
CHUNK = 6000          # instructions per C file, so that make can compile in parallel
RET = ("RTS", "RTL", "RTI")
STOP = RET + ("BRA", "BRL", "JMP", "JML", "STP")
CALL = ("JSR", "JSL")
COND = {"BEQ": "!Z", "BNE": "Z", "BCC": "!CF", "BCS": "CF",
        "BPL": "!N", "BMI": "N", "BVC": "!V", "BVS": "V"}
XY = ("LDX", "LDY", "STX", "STY", "CPX", "CPY", "INX", "INY", "DEX", "DEY",
      "PHX", "PHY", "PLX", "PLY", "TAX", "TAY", "TXY", "TYX", "TSX")
RMW = ("INC", "DEC", "ASL", "LSR", "ROL", "ROR", "TSB", "TRB")
WRITE = ("STA", "STX", "STY", "STZ")
DPMODES = ("dp", "dpx", "dpy", "dpind", "dpindx", "dpindy", "dpindl", "dpindly")


def width(i):
    """Data width of an instruction in bits."""
    return 8 if (i.x if i.mnem in XY else i.m) else 16


def access_speed(i):
    """Master cycles per data byte."""
    if i.mode in ("abs", "absx", "absy", "absl", "abslx"):
        a, bank = i.operand & 0xFFFF, i.operand >> 16
        if (i.mode in ("abs", "absx", "absy") or bank & 0x7F < 0x40) and 0x2000 <= a < 0x6000:
            return 12 if 0x4000 <= a < 0x4200 else 6
    return 8


def cycles(i):
    """Master cycles, without branch-taken and page-crossing extras."""
    n, m, by = i.mnem, i.mode, width(i) // 8
    t = i.size * 8                      # opcode and operand bytes, slow ROM
    if n in COND:
        return t
    if n in ("BRA", "BRL"):
        return t + 6
    if n in ("JMP", "JML"):
        return t + {"absind": 16, "absindx": 22, "absindl": 24}.get(m, 0)
    if n == "JSR":
        return t + 6 + 16 + (16 if m == "absindx" else 0)
    if n == "JSL":
        return t + 6 + 24
    if n in RET:
        return t + {"RTS": 18 + 16, "RTL": 12 + 24, "RTI": 12 + 32}[n]
    if n in ("PHA", "PHX", "PHY"):
        return t + 6 + 8 * by
    if n in ("PLA", "PLX", "PLY"):
        return t + 12 + 8 * by
    fixed = {"PHB": 14, "PHK": 14, "PHP": 14, "PLB": 20, "PLP": 20, "PHD": 22, "PLD": 28,
             "PEA": 16, "PER": 22, "PEI": 32, "XBA": 12, "SEP": 6, "REP": 6,
             "MVN": -24, "MVP": -24}   # block_move() counts everything
    if n in fixed:
        return t + fixed[n]
    if m.startswith("imm"):
        return t
    if m == "imp":
        return t + 6
    t += by * access_speed(i) * (2 if n in RMW else 1) + (6 if n in RMW else 0)
    t += {"dpx": 6, "dpy": 6, "dpind": 16, "dpindx": 22, "dpindy": 16, "dpindl": 24,
          "dpindly": 24, "sr": 6, "sriy": 28}.get(m, 0)
    if m in ("absx", "absy", "dpindy") and (n in WRITE or n in RMW or not i.x):
        t += 6
    return t


def yields_after(i):
    """Writes that start a DMA or enable interrupts: time has passed or an
    interrupt may be due, so the main loop gets control afterwards."""
    return (i.mnem in WRITE and i.mode in ("abs", "absx", "absy", "absl")
            and i.operand & 0xFFFF in (0x4200, 0x420B))


def idle_turn(p, insns):
    """Cycles of one turn if a loop at p only waits for an interrupt to change a byte
    of work RAM (LDA address / branch back), else 0."""
    i = insns[p]
    j = insns.get(p + i.size)
    if i.mnem == "LDA" and i.mode in ("abs", "dp") and i.operand < 0x2000 \
            and j and j.mnem in ("BEQ", "BNE", "BPL", "BMI") and j.target == p:
        return cycles(i) + cycles(j) + 6
    return 0


def waits_for_gap(p, insns):
    """Whether a loop at p only waits for the end of the line's dots: BIT $4212 / BVC back."""
    i = insns[p]
    j = insns.get(p + i.size)
    return i.mnem == "BIT" and i.mode == "abs" and i.operand == 0x4212 and j and j.mnem == "BVC" and j.target == p


def page_cross(i):
    """Reads through an 8-bit index take 6 cycles more across a page."""
    if not i.x or i.mnem in WRITE or i.mnem in RMW:
        return ""
    if i.mode in ("absx", "absy"):
        return "c->cyc+=(%d+%s>>8)*6;" % (i.operand & 255, i.mode[-1].upper())
    if i.mode == "dpindy":
        return "c->cyc+=(rd8z((D+%d&0xffff))+Y>>8)*6;" % i.operand
    return ""


def address(i):
    o = i.operand
    dp = "(D+%d&0xffff)" % o if o is not None else ""
    return {
        "dp": dp, "dpx": "(D+%s+X&0xffff)" % o, "dpy": "(D+%s+Y&0xffff)" % o,
        "abs": "DB+%s" % o, "absx": "DB+%s+X" % o, "absy": "DB+%s+Y" % o,
        "absl": "%s" % o, "abslx": "%s+X" % o,
        "dpind": "DB+rd16z(%s)" % dp, "dpindx": "DB+rd16z((D+%s+X&0xffff))" % o,
        "dpindy": "DB+rd16z(%s)+Y" % dp, "dpindl": "rd24z(%s)" % dp,
        "dpindly": "rd24z(%s)+Y" % dp, "sr": "(S+%s&0xffff)" % o,
        "sriy": "DB+rd16z((S+%s&0xffff))+Y" % o,
    }.get(i.mode)


def translate(i, jump):
    """C statements for one instruction; jump(pc, back) gives the goto."""
    n, m, o, w = i.mnem, i.mode, i.operand, width(i)
    k, s = (1 << w) - 1, w - 1
    z = "z" if m in DPMODES[:3] or m == "sr" else ""
    acc = "A" if w == 16 else "(A&255)"
    ea = address(i)
    reg = n[2:]

    def nz(e):
        return "Z=(%s)&%d;N=Z>>%d;" % (e, k, s)

    def seta(e):
        return "v=(%s)&%d;" % (e, k) + ("A=v;" if w == 16 else "A=(A&0xff00)|v;") + nz("v")

    val = str(o & k) if m.startswith("imm") else "rd%d%s(%s)" % (w, z, ea) if ea else acc
    if n == "LDA":
        return seta(val)
    if n in ("LDX", "LDY"):
        return "%s=%s;" % (reg, val) + nz(reg)
    if n in WRITE:
        return "wr%d%s(%s,%s);" % (w, z, ea, "0" if reg == "Z" else reg)
    if n in ("AND", "ORA", "EOR"):
        return seta("%s%s%s" % (acc, {"AND": "&", "ORA": "|", "EOR": "^"}[n], val))
    if n in ("ADC", "SBC"):
        return ("q=%s%s;t=%s+q+CF;V=((~(%s^q)&(%s^t))>>%d)&1;CF=t>>%d;"
                % (val, "^%d" % k if n == "SBC" else "", acc, acc, acc, s, w)) + seta("t")
    if n in ("CMP", "CPX", "CPY"):
        return "t=%s-%s;CF=!(t>>31);" % (acc if n == "CMP" else reg, val) + nz("t")
    if n == "BIT":
        flags = "" if m.startswith("imm") else "N=(v>>%d)&1;V=(v>>%d)&1;" % (s, s - 1)
        return "v=%s;Z=%s&v;" % (val, acc) + flags
    if n in ("TSB", "TRB"):
        new = "q|%s" % acc if n == "TSB" else "q&~%s" % acc
        return "e=%s;q=rd%d%s(e);Z=q&%s;wr%d%s(e,%s);" % (ea, w, z, acc, w, z, new)
    if n in RMW:
        new = {"INC": "q+1", "DEC": "q-1", "ASL": "q<<1", "LSR": "q>>1",
               "ROL": "(q<<1)|CF", "ROR": "(q>>1)|(CF<<%d)" % s}[n]
        carry = {"ASL": "CF=q>>%d;" % s, "ROL": "CF=q>>%d;" % s,
                 "LSR": "CF=q&1;", "ROR": "CF=q&1;"}.get(n, "")
        if ea:
            return ("e=%s;q=rd%d%s(e);v=(%s)&%d;%swr%d%s(e,v);"
                    % (ea, w, z, new, k, carry, w, z)) + nz("v")
        return "q=%s;v=(%s)&%d;%s" % (acc, new, k, carry) + \
            ("A=v;" if w == 16 else "A=(A&0xff00)|v;") + nz("v")
    if n in ("INX", "INY", "DEX", "DEY"):
        return "%s=(%s%s1)&%d;" % (reg, reg, "+" if n[0] == "I" else "-", k) + nz(reg)
    if n in ("TAX", "TAY"):
        return "%s=A&%d;" % (reg, k) + nz(reg)
    if n in ("TXA", "TYA"):
        return seta(n[1])
    if n in ("TXY", "TYX"):
        return "%s=%s;" % (reg, n[1]) + nz(reg)
    if n in ("PHA", "PHX", "PHY"):
        return "push%d(%s);" % (w, reg)
    if n == "PLA":
        return "v=pull%d();" % w + ("A=v;" if w == 16 else "A=(A&0xff00)|v;") + nz("v")
    if n in ("PLX", "PLY"):
        return "%s=pull%d();" % (reg, w) + nz(reg)
    if n in ("SEP", "REP"):
        on = n == "SEP"
        r = "".join("%s=%d;" % (f, v) for b, f, v in
                    ((1, "CF", on), (2, "Z", not on), (0x40, "V", on), (0x80, "N", on)) if o & b)
        if o & 4:
            r += "c->I=%d;c->next=0;" % on
        if o & 0x30:
            r += "c->mx%s;" % ("|=%d" % (o >> 4 & 3) if on else "&=%d" % (~(o >> 4) & 3))
        if on and o & 0x10:
            r += "X&=255;Y&=255;"
        return r or ";"
    simple = {
        "XBA": "A=((A<<8)|(A>>8))&0xffff;Z=A&255;N=Z>>7;",
        "CLC": "CF=0;", "SEC": "CF=1;", "CLV": "V=0;", "NOP": ";", "CLD": ";", "WDM": ";",
        "XCE": "CF=1;",     # only at reset: leaves emulation mode, whose flag goes to C
        "CLI": "c->I=0;c->next=0;", "SEI": "c->I=1;",
        "TCD": "D=A;Z=D;N=D>>15;", "TDC": "A=D;Z=A;N=A>>15;",
        "TCS": "S=A;", "TSC": "A=S;Z=A;N=A>>15;", "TXS": "S=X;", "TSX": "X=S&%d;" % k + nz("X"),
        "PHB": "push8(DB>>16);", "PHK": "push8(%d);" % i.k,
        "PLB": "v=pull8();DB=v<<16;Z=v;N=v>>7;",
        "PHD": "push16(D);", "PLD": "D=pull16();Z=D;N=D>>15;",
        "PHP": "push8(packp(N,V,Z,CF,c->I,c->mx));",
        "PLP": "v=pull8();N=v>>7;V=(v>>6)&1;Z=!(v&2);CF=v&1;c->I=(v>>2)&1;c->mx=(v>>4)&3;"
               "c->next=0;if(v&16){X&=255;Y&=255;}",
    }
    if n in simple:
        return simple[n]
    if n == "PEA":
        return "push16(%d);" % o
    if n == "PER":                      # an address relative to the next instruction
        return "push16(%d);" % (snes(i) + 3 + o & 0xFFFF)
    if n == "PEI":
        return "push16(rd16z(%s));" % address_dp(o)
    if n in ("MVN", "MVP"):
        return "SAVE if(block_move(c,%d,%d)){c->pc=%d;return;} LOAD" % (o, n == "MVN", snes(i))
    if n in COND:
        return "if(%s){c->cyc+=6;%s}" % (COND[n], jump(i.target, i))
    if n in ("BRA", "BRL"):
        return jump(i.target, i)
    if n in ("JMP", "JML"):
        if m in ("abs", "absl"):
            return jump(i.target, i) if i.target is not None else "c->pc=%d;goto out;" % full(o, i)
        ptr = {"absind": "%d|rd16z(%d)" % (i.k << 16, o),
               "absindx": "%d|rd16(%d|(%d+X&0xffff))" % (i.k << 16, i.k << 16, o),
               "absindl": "rd24z(%d)" % o}[m]
        return "c->pc=%s;goto out;" % ptr
    back = (snes(i) + i.size - 1) & 0xFFFF
    if n == "JSR":
        dest = "%d|rd16(%d|(%d+X&0xffff))" % (i.k << 16, i.k << 16, o) if m == "absindx" \
            else "%d" % full(o, i)
        return "c->pc=%s;push16(%d);goto out;" % (dest, back)
    if n == "JSL":
        return "push8(%d);push16(%d);c->pc=%d;goto out;" % (i.k, back, o)
    if n == "RTS":
        return "v=pull16();c->pc=%d|((v+1)&0xffff);goto out;" % (i.k << 16)
    if n == "RTL":
        return "v=pull16();c->pc=((v+1)&0xffff)|(pull8()<<16);goto out;"
    if n == "RTI":
        return "SAVE return_from_interrupt(c);return;"
    raise SystemExit("%06X: no translation for %s %s" % (snes(i), n, m))


def address_dp(o):
    return "(D+%d&0xffff)" % o


def snes(i):
    return i.k << 16 | 0x8000 | i.pc & 0x7FFF


def full(o, i):
    return o if o > 0xFFFF else i.k << 16 | o


M_USERS = set("LDA STA STZ AND ORA EOR ADC SBC CMP BIT PHA PLA TXA TYA".split()) | set(RMW)


def widths_needed(insns):
    """Which width flags (2: A, 1: X/Y) the code from each address on relies on
    before it sets them.  Calls and returns end the search: the main loop
    checks again on the other side."""
    use, kill, back = {}, {}, collections.defaultdict(list)
    for p, i in insns.items():
        use[p] = 1 if i.mnem in XY else 2 if i.mnem in M_USERS else 0
        kill[p] = i.operand >> 4 & 3 if i.mnem in ("SEP", "REP") else 3 if i.mnem == "PLP" else 0
        if i.mnem not in STOP and i.mnem not in CALL:
            back[p + i.size].append(p)
        if i.target is not None and i.mnem not in CALL:
            back[i.target].append(p)
    need = dict(use)
    todo = list(insns)
    while todo:
        p = todo.pop()
        for q in back[p]:
            new = need[q] | need[p] & ~kill[q]
            if new != need[q]:
                need[q] = new
                todo.append(q)
    return need


def flags(i):
    return (2 if i.m else 0) | (1 if i.x else 0)


def varying_widths(insns, tables, heads):
    """Shared routines can run with different register widths, and some return
    with other widths than they were called with.  Follows every routine from
    each set of widths it is entered with, through calls, returns and PHP/PLP.
    Returns, by address, the flags (2: A, 1: X/Y) that can differ from the ones
    in the disassembly there.  It may name some that never do: the code for
    those is slower, not wrong."""
    vary = collections.defaultdict(int)
    exits = collections.defaultdict(set)        # (routine, widths) -> widths on return
    users = collections.defaultdict(set)        # (routine, widths) -> who called it so
    static = {p: flags(i) for p, i in insns.items()}
    seen = set()

    def dispatched(p, i):
        """Targets of a jump table used by this instruction."""
        if i.mode == "absindx":
            t = tables.get(i.k << 15 | i.operand & 0x7FFF)
        else:
            t = tables.get(p + i.size) if i.mnem in ("JSL", "JSR", "JML", "JMP") else None
        return [x for x in t.targets if x in insns] if t else []

    def explore(key):
        """One routine, entered with the given widths."""
        found = set()
        todo, done = [(key[0], key[1], ())], set()

        def call(t, mx):
            k = (t, mx)
            users[k].add(key)
            if k not in seen:
                seen.add(k)
                work.append(k)
            return exits[k]

        while todo:
            state = todo.pop()
            p, mx, saved = state
            if state in done or p not in insns:
                continue
            done.add(state)
            i = insns[p]
            vary[p] |= mx ^ static[p]
            if (mx ^ static[p]) & {"immm": 2, "immx": 1}.get(i.mode, 0):
                continue            # the operand would have another length: can't happen
            n, q = i.mnem, p + i.size
            if n in ("RTS", "RTL"):
                found.add(mx)
            elif n in CALL:
                table = dispatched(p, i)
                if table and i.mode != "absindx":       # jump engine: does not come back here
                    todo += [(t, static[t], saved) for t in table]
                    continue
                for t in table if i.mode == "absindx" else [i.target]:
                    if t in insns:
                        todo += [(q, out, saved) for out in call(t, mx)]
            else:
                if n == "SEP":
                    mx |= i.operand >> 4 & 3
                elif n == "REP":
                    mx &= ~(i.operand >> 4) & 3
                elif n == "PHP" and len(saved) < 4:
                    saved += (mx,)
                elif n == "PLP":
                    mx, saved = (saved[-1], saved[:-1]) if saved else (static.get(q, mx), ())
                if i.target is not None:
                    todo.append((i.target, mx, saved))
                if n not in STOP:
                    todo.append((q, mx, saved))
                elif i.target is None:
                    engine = i.mode != "absindx"
                    todo += [(t, static[t] if engine else mx, saved) for t in dispatched(p, i)]
        if not found <= exits[key]:
            exits[key] |= found
            work.extend(users[key])

    work = [(h, static[h]) for h in heads]
    seen.update(work)
    while work:
        explore(work.pop())
    return vary


def either_width(i, bits, jump):
    """C for an instruction whose width is looked up when it runs."""
    if i.mode in ("immm", "immx"):      # expected never to differ: stop if it does
        return "if((c->mx^%d)&%d){SAVE bad_width(c,%d);return;}" % (flags(i), bits, snes(i)) \
            + translate(i, jump)
    arms = []
    for narrow in (True, False):
        j = copy.copy(i)
        if bits & 2:
            j.m = narrow
        if bits & 1:
            j.x = narrow
        arms.append("c->cyc+=%d;" % (cycles(j) - cycles(i)) + page_cross(j) + translate(j, jump))
    return "if(c->mx&%d){%s}else{%s}" % (bits, *arms)


def by_hand():
    """All of port/game."""
    text = ""
    for f in sorted(os.listdir(os.path.join(ROOT, "port", "game"))):
        if f.endswith(".c"):
            with open(os.path.join(ROOT, "port", "game", f)) as fh:
                text += fh.read()
    return text


def names_by_hand():
    """Names of the routines that port/game replaces."""
    text = by_hand()
    found = re.findall(r"^ROUTINE\((\w+)", text, re.M)
    for n in re.findall(r"^BOTH_GAMES\((\w+)", text, re.M):
        found += ["SMB1_" + n, "SMBLL_" + n]
    for n, lost in re.findall(r"^SAME_IN_BOTH\((\w+), (\w+)", text, re.M):
        found += ["SMB1_" + n, "SMBLL_" + lost]
    return found


def returned_to():
    """Labels, with a distance from them, that these routines return: generated code goes on there."""
    found = set()
    for line in re.findall(r"\breturn\b[^;]*;", by_hand()):
        for kind, n, more in re.findall(r"\b(AT_|ROM\()(\w+)\)?(?: \+ (0x[0-9a-fA-F]+|\d+))?", line):
            for game in ("SMB1_", "SMBLL_") if kind == "ROM(" else ("",):
                found.add((game + n, int(more or "0", 0)))
    return found


def hand_written(name):
    """Addresses of these routines."""
    found = names_by_hand()
    where = {n: h for h, n in name.items()}
    missing = [n for n in found if n not in where]
    if missing:
        raise SystemExit("port/game: no such routines: %s" % " ".join(missing))
    return list(dict.fromkeys(where[n] for n in found))   # #if can give one twice


def write(folder, name, text):
    """Leaves an unchanged file alone, so that make has nothing to redo."""
    path = os.path.join(folder, name)
    if os.path.exists(path):
        with open(path) as fh:
            if fh.read() == text:
                return
    with open(path, "w") as fh:
        fh.write(text)


def main():
    region = sys.argv[1] if len(sys.argv) > 1 else "usa"
    with open(os.path.join(ROOT, "build", region, "trace.pkl"), "rb") as fh:
        d = pickle.load(fh)
    insns, labels = d["tracer"].insns, d["labels"]
    heads = {p for p in d["routines"] if p in insns}
    heads |= {i.target for i in insns.values() if i.mnem in CALL and i.target in insns}
    heads |= {p for p in (0,) if p in insns}
    by_name = set(names_by_hand())       # also places inside a routine
    heads |= {p for p, n in labels.items() if n in by_name and p in insns}
    places = {n: p for p, n in labels.items()}
    heads |= {places[n] + more for n, more in returned_to() if n in places and places[n] + more in insns}
    out = os.path.join(ROOT, "build", "port", region)
    os.makedirs(out, exist_ok=True)

    # Code no routine leads to directly starts a function of its own.
    order = sorted(insns)
    body, covered = {}, set()

    def flood(h):
        cur, todo = set(), [h]
        while todo:
            p = todo.pop()
            while p in insns and p not in cur and (p == h or p not in heads):
                cur.add(p)
                i = insns[p]
                if i.target is not None and i.mnem not in CALL:
                    todo.append(i.target)
                if i.mnem in STOP:
                    break
                p += i.size
        return cur

    for h in sorted(heads):
        body[h] = flood(h)
        covered |= body[h]
    for p in order:
        if p not in covered:
            heads.add(p)
            body[p] = flood(p)
            covered |= body[p]

    name = {}
    for h in body:
        name[h] = labels.get(h) or "At_%06X" % snes(insns[h])
    owner, entries = {}, collections.defaultdict(set)
    for h, cur in sorted(body.items()):
        ent = entries[h]
        ent.add(h)
        for p in cur:
            i = insns[p]
            if (i.mnem in CALL or yields_after(i)) and p + i.size in cur:
                ent.add(p + i.size)
            if i.target is not None and i.target <= p and i.mnem not in CALL and i.target in cur:
                ent.add(i.target)
    # Places inside a routine where hand-written code goes on with the generated code.
    where = {n: p for p, n in labels.items()}
    for n in re.findall(r"\bAT_(\w+)", by_hand()):
        p = where.get(n)
        for h in body if p in insns and p not in heads else ():
            if p in body[h]:
                entries[h].add(p)
    # Long straight stretches get extra places where the main loop can step in.
    checks = {}
    for h, cur in body.items():
        run, prev, checks[h] = 0, None, set()
        for p in sorted(cur):
            i = insns[p]
            if i.mnem in ("MVN", "MVP"):
                entries[h].add(p)
            if p in entries[h] or prev != p:
                run = 0
            elif run > LATENCY:
                checks[h].add(p)
                entries[h].add(p)
                run = 0
            run += cycles(i)
            prev = p + i.size
    for h in body:                       # a head belongs to its own function
        owner[h] = h
    for h in sorted(body):
        for p in entries[h]:
            owner.setdefault(p, h)

    need = widths_needed(insns)
    vary = varying_widths(insns, d["tracer"].tables, body)
    funcs = sorted(body)
    index = {h: n for n, h in enumerate(funcs)}
    texts = {}
    for h in funcs:
        cur = body[h]

        def jump(tgt, i):
            if tgt in cur and (tgt == h or tgt not in heads):
                if tgt <= i.pc:
                    return "BACK(%d,L%X)" % (snes(insns[tgt]), snes(insns[tgt]))
                return "goto L%X;" % snes(insns[tgt])
            a = insns[tgt].k << 16 | 0x8000 | tgt & 0x7FFF if tgt in insns else full(i.operand, i)
            return "c->pc=%d;goto out;" % a

        o = ["void %s(Cpu *c){REGS LOAD" % name[h], "switch(c->pc){"]
        o += ["case %d:goto L%X;" % (snes(insns[p]), snes(insns[p])) for p in sorted(entries[h])]
        o.append("default:bad_entry(c);return;}")
        seq = sorted(cur)
        targets = {insns[p].target for p in cur} | entries[h]
        for n, p in enumerate(seq):
            i = insns[p]
            q = p + i.size
            flow = i.mnem not in STOP
            split = n + 1 < len(seq) and seq[n + 1] != q
            if flow and q in cur and split:
                targets.add(q)
        pend = 0
        for n, p in enumerate(seq):
            i = insns[p]
            if p in targets:
                if pend:
                    o.append("c->cyc+=%d;" % pend)
                    pend = 0
                o.append("L%X:;" % snes(i))
            if p in checks[h]:
                o.append("YIELD(%d)" % snes(i))
            if waits_for_gap(p, insns):
                o.append("skip_turns(c,%d,%d);" % (cycles(i), cycles(i) + cycles(insns[p + i.size]) + 6))
            pend += cycles(i)
            uses = 1 if i.mnem in XY else 2 if i.mnem in M_USERS else 0
            if i.mode in ("absx", "absy", "dpindy"):
                uses |= 1                       # for the timing
            uses &= vary[p]
            if uses:
                if uses == 3:
                    raise SystemExit("%06X: both widths depend on the caller" % snes(i))
                code = either_width(i, uses, jump)
            else:
                code = page_cross(i) + translate(i, jump)
            # Time must be up to date before control or hardware can see it.
            sees = i.mnem in STOP or i.mnem in CALL or i.mnem in COND or i.mnem in ("MVN", "MVP") \
                or address(i) is not None and i.mode not in ("dp", "dpx", "dpy", "sr")
            if sees or i.mode in DPMODES:
                o.append("c->cyc+=%d;" % pend)
                pend = 0
            o.append(code)
            q = p + i.size
            if yields_after(i) and q in cur:
                o.append("BACK(%d,L%X)" % (snes(insns[q]), snes(insns[q])))
                continue
            if i.mnem not in STOP and i.mnem not in CALL:
                nxt = seq[n + 1] if n + 1 < len(seq) else None
                if q not in cur:
                    o.append("c->cyc+=%d;c->pc=%d;goto out;" % (pend, i.k << 16 | 0x8000 | q & 0x7FFF))
                    pend = 0
                elif nxt != q:
                    o.append("c->cyc+=%d;goto L%X;" % (pend, snes(insns[q])))
                    pend = 0
        o.append("out:SAVE}\n")
        texts[h] = ("\n".join(o), len(cur))

    files = []
    for part, banks in PARTS:
        banks = set(banks)
        batch, size, num = [], 0, 0
        mine = [h for h in funcs if h >> 15 in banks]
        for h in mine + [None]:
            if h is None or size + texts[h][1] > CHUNK and batch:
                files.append("%s_%02d.c" % (part, num))
                write(out, files[-1], '#include "gen.h"\n' + "".join(batch))
                batch, size, num = [], 0, num + 1
            if h is not None:
                batch.append(texts[h][0])
                size += texts[h][1]
    missing = [h for h in funcs if not any(h >> 15 in set(b) for _, b in PARTS)]
    if missing:
        raise SystemExit("banks without a part: %s" % sorted({h >> 15 for h in missing}))
    # Routines rewritten by hand take the place of the generated ones at their first address.
    hand = {h: len(funcs) + n for n, h in enumerate(hand_written(name))}
    with io.StringIO() as fh:
        fh.write('#include "gen.h"\n')
        fh.writelines("void %s(Cpu*);\n" % name[h] for h in funcs)
        fh.writelines("void hand_%s(Cpu*);\n" % name[h] for h in hand)
        fh.write("const Routine routines[]={\n")
        fh.writelines('{%s,"%s",0},\n' % (name[h], name[h]) for h in funcs)
        fh.writelines('{hand_%s,"%s (by hand)",%s},\n' % (name[h], name[h], name[h]) for h in hand)
        fh.write("};\nconst unsigned num_routines=%d;\nconst Entry entries[]={\n" % (len(funcs) + len(hand)))
        n = 0
        for p in sorted(owner):
            i = insns[p]
            idle = idle_turn(p, insns)
            fh.write("{%d,%d,%d,%d,%d},\n" % (snes(i), hand.get(p, index[owner[p]]), flags(i),
                                             need[p] & ~vary[p] | 4 * (idle > 0), idle))
            n += 1
        fh.write("};\nconst unsigned num_entries=%d;\n" % n)
        write(out, "table.c", fh.getvalue())
    with io.StringIO() as fh:                   # addresses of everything that has a name
        fh.write("/* Made by tools/port/gen.py. */\n#define EUROPE %d\n" % (region == "eur"))
        fh.writelines("#define AT_%s 0x%06x\n" % (n, p >> 15 << 16 | 0x8000 | p & 0x7FFF)
                      for p, n in sorted(labels.items()))
        fh.writelines("void %s(Cpu *);\n" % name[h] for h in hand)
        write(out, "labels.h", fh.getvalue())
    for f in os.listdir(out):                   # left by an older version
        if f.endswith(".c") and f not in files + ["table.c"]:
            os.remove(os.path.join(out, f))
    if hand:                                    # what tools/port/hand.py must insist on
        saves = [h for h in body if re.fullmatch(r"SMB(1|LL)_(RunRetainerScene|RunCastleScene|RetainerScene4_DrawGroup)", name[h])]
        live = after_return(insns, d["tracer"].tables, body, saves)
        write(out, "hand.txt", "".join("%s %s\n" % (name[h], names(live[h])) for h in hand))
    print("%s: %d routines written by hand" % (region, len(hand)))
    print("%s: %d functions, %d instructions, %d entry points, %d files"
          % (region, len(funcs), len(insns), n, len(files) + 1))


if __name__ == "__main__":
    main()
