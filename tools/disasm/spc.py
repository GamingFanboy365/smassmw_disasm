"""Disassembler for everything the main CPU uploads to the sound CPU: two programs
(SPC700 code), their tables, sound effects, songs and samples.

    python3 -m tools.disasm.spc            write src/spc/*.asm

All of it is the same in the USA and the European ROM, so there is one source for both.
Each config/spc/*.cfg describes one upload stream ([length][address][bytes]..., ended by
length 0):

    rom    ADDR+LEN,ADDR+LEN...   where the stream is in the ROM (parts in order)
    engine smas|smw               which program plays it (note and command codes)

    code   ADDR [NAME]            code starts here (reached through a pointer)
    name   ADDR NAME              label
    bytes  ADDR LEN NAME [per=N]  table of bytes, N on a line
    words  ADDR COUNT NAME        table of words
    ptrs   ADDR COUNT NAME        table of pointers, written as labels
    calls  ADDR COUNT NAME        the same, and the targets are code
    effects ADDR NAME [first=N]   table of sound effects; their scripts are decoded
    songs  ADDR NAME              table of songs; order lists, phrases and tracks are decoded
    script ADDR NAME              an effect, a phrase (8 tracks) or a track nothing points to
    phrase ADDR NAME
    track  ADDR NAME
    samples ADDR COUNT NAME       sample directory; the samples are included from the ROM
    title  ADDR N TEXT            what number N in the table at ADDR is
    ram    ADDR NAME              variable; shown behind instructions that use it

A comment after ";" is shown at the label.  Addresses are sound RAM addresses in hex.
"""
import collections
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


# ---------------------------------------------------------------- instructions
# Operand letters: b direct page byte, w word, r branch, i immediate, m memory bit (13+3),
# u upper page.  Two direct operands are stored source first.
def table():
    t = {}
    ops = ("or", "and", "eor", "cmp", "adc", "sbc")
    modes = {4: "a,b", 5: "a,w", 6: "a,(x)", 7: "a,(b+x)", 8: "a,#i", 9: "b,b", 0x14: "a,b+x",
             0x15: "a,w+x", 0x16: "a,w+y", 0x17: "a,(b)+y", 0x18: "b,#i", 0x19: "(x),(y)"}
    for n, op in enumerate(ops):
        for c, m in modes.items():
            t[n << 5 | c] = (op, m)
    for n, op in enumerate(("asl", "rol", "lsr", "ror", "dec", "inc")):
        for c, m in {0x0b: "b", 0x0c: "w", 0x1b: "b+x", 0x1c: "a"}.items():
            t[n << 5 | c] = (op, m)
    for n in range(8):
        t[n << 5 | 2] = ("set1", "b.%d" % n)
        t[n << 5 | 0x12] = ("clr1", "b.%d" % n)
        t[n << 5 | 3] = ("bbs", "b.%d,r" % n)
        t[n << 5 | 0x13] = ("bbc", "b.%d,r" % n)
    for n in range(16):
        t[n << 4 | 1] = ("tcall", str(n))
    for n, op in enumerate(("bpl", "bmi", "bvc", "bvs", "bcc", "bcs", "bne", "beq")):
        t[n << 5 | 0x10] = (op, "r")
    for n, op in enumerate(("nop", "clrp", "setp", "clrc", "setc", "ei", "di", "clrv")):
        t[n << 5] = (op, "")
    t[0xed] = ("notc", "")
    text = """0a or1 c,m|2a or1 c,!m|4a and1 c,m|6a and1 c,!m|8a eor1 c,m|aa mov1 c,m|ca mov1 m,c|ea not1 m
0d push p|2d push a|4d push x|6d push y|8e pop p|ae pop a|ce pop x|ee pop y|0e tset w,a|4e tclr w,a
0f brk|1a decw b|3a incw b|5a cmpw ya,b|7a addw ya,b|9a subw ya,b|ba movw ya,b|da movw b,ya
1d dec x|3d inc x|dc dec y|fc inc y|1e cmp x,w|3e cmp x,b|c8 cmp x,#i|5e cmp y,w|7e cmp y,b|ad cmp y,#i
1f jmp (w+x)|5f jmp w|2e cbne b,r|de cbne b+x,r|6e dbnz b,r|fe dbnz y,r|2f bra r|3f call w|4f pcall u
5d mov x,a|7d mov a,x|dd mov a,y|fd mov y,a|9d mov x,sp|bd mov sp,x|6f ret|7f reti|9e div ya,x|cf mul ya
9f xcn a|be das a|df daa a|ef sleep|ff stop|00 nop|8d mov y,#i|cd mov x,#i|8f mov b,#i|fa mov b,b
e4 mov a,b|e5 mov a,w|e6 mov a,(x)|e7 mov a,(b+x)|e8 mov a,#i|f4 mov a,b+x|f5 mov a,w+x|f6 mov a,w+y|f7 mov a,(b)+y
c4 mov b,a|c5 mov w,a|c6 mov (x),a|c7 mov (b+x),a|d4 mov b+x,a|d5 mov w+x,a|d6 mov w+y,a|d7 mov (b)+y,a
c9 mov w,x|cb mov b,y|cc mov w,y|d8 mov b,x|d9 mov b+y,x|db mov b+x,y|e9 mov x,w|eb mov y,b|ec mov y,w
f8 mov x,b|f9 mov x,b+y|fb mov y,b+x|af mov (x+),a|bf mov a,(x+)"""
    for item in re.split(r"[|\n]", text):
        code, op, *arg = item.split(" ", 2)
        t[int(code, 16)] = (op, arg[0] if arg else "")
    return t


OPS = table()
SIZE = {"b": 1, "w": 2, "r": 1, "i": 1, "m": 2, "u": 1}
ENDS = ("ret", "reti", "bra", "jmp", "stop", "sleep", "brk")
WRITES = ("mov", "movw", "inc", "dec", "incw", "decw", "asl", "lsr", "rol", "ror", "set1", "clr1", "tset", "tclr")


class Insn:
    """One decoded instruction: args is a list of (letter, value, (start, end) in the pattern)."""

    def __init__(self, ram, pc):
        self.pc, op = pc, ram[pc]
        self.op, self.pattern = OPS[op]
        self.args, p = [], pc + 1
        # letters that stand for operands: not part of a register name
        spots = [m for m in re.finditer(r"(?<![a-z])[bwrimu](?![a-z])", self.pattern)]
        order = list(range(len(spots)))
        if len(spots) == 2 and spots[1][0] in "bi" and spots[0][0] == "b":
            order = [1, 0]                                  # source, then destination
        values = {}
        for k in order:
            n = SIZE[spots[k][0]]
            v = ram[p & 0xFFFF] | (ram[p + 1 & 0xFFFF] << 8 if n == 2 else 0)
            p += n
            values[k] = v
        self.size = p - pc
        for k, m in enumerate(spots):
            v = values[k]
            if m[0] == "r":
                v = (pc + self.size + (v ^ 0x80) - 0x80) & 0xFFFF
            elif m[0] == "u":
                v |= 0xFF00
            self.args.append((m[0], v, m.span()))
        self.raw = bytes(ram[pc:p])

    @property
    def target(self):
        for k, v, _ in self.args:
            if k in "ru" or (k == "w" and self.op in ("jmp", "call") and "(" not in self.pattern):
                return v
        return None

    def text(self, label):
        out, at = "", 0
        for k, v, (a, b) in self.args:
            out += self.pattern[at:a]
            if k == "b" or k == "i":
                out += "$%02X" % v
            elif k == "m":
                out += "$%04X.%d" % (v & 0x1FFF, v >> 13)
            else:
                out += label(v) or "$%04X" % v
            at = b
        return (self.op + " " + out + self.pattern[at:]).strip()


# ---------------------------------------------------------------- configuration
class Table:
    def __init__(self, kind, addr, count, name, per):
        self.kind, self.addr, self.count, self.name, self.per = kind, addr, count, name, per
        self.size = count * (1 if kind == "bytes" else 2)


class Config:
    def __init__(self, path):
        self.code, self.names, self.notes, self.ram, self.tables = [], {}, {}, {}, {}
        self.rom, self.engine, self.effects, self.songs, self.samples = [], None, [], [], []
        self.titles, self.header = {}, []
        self.scripts, self.phrases, self.tracks = [], [], []
        with open(path) as fh:
            for n, line in enumerate(fh, 1):
                body, _, note = line.rstrip("\n").partition(";")
                w = body.split()
                if line.startswith("# ") and not self.rom:
                    self.header.append(line[2:].rstrip())
                if not w or w[0].startswith("#"):
                    continue
                try:
                    self.line(w, note.strip())
                except (ValueError, IndexError) as e:
                    raise SystemExit("%s:%d: %s" % (path, n, e))

    def name(self, addr, name, note):
        if self.names.get(addr, name) != name:
            raise ValueError("%04X already has the name %s" % (addr, self.names[addr]))
        self.names[addr] = name
        if note:
            self.notes[addr] = note

    def line(self, w, note):
        kind = w[0]
        if kind == "rom":
            self.rom = [tuple(int(v, 16) for v in x.split("+")) for x in w[1].split(",")]
            return
        if kind == "engine":
            self.engine = w[1]
            return
        addr = int(w[1], 16)
        if kind == "effects":
            opts = dict(x.split("=", 1) for x in w[3:])
            self.effects.append((addr, w[2], int(opts.get("first", "1"))))
            self.name(addr, w[2], note)
        elif kind == "songs":
            self.songs.append((addr, w[2]))
            self.name(addr, w[2], note)
        elif kind == "samples":
            self.samples.append((addr, int(w[2], 0), w[3]))
            self.name(addr, w[3], note)
        elif kind == "title":
            self.titles[addr, int(w[2], 16)] = " ".join(w[3:])
        elif kind == "ram":
            self.ram[addr] = (w[2], note)
        elif kind in ("code", "name", "script", "phrase", "track"):
            if kind != "name":
                {"code": self.code, "script": self.scripts, "phrase": self.phrases, "track": self.tracks}[kind].append(addr)
            if len(w) > 2:
                self.name(addr, w[2], note)
        elif kind in ("bytes", "words", "ptrs", "calls"):
            opts = dict(x.split("=", 1) for x in w[4:] if "=" in x)
            self.tables[addr] = Table(kind, addr, int(w[2], 0), w[3], int(opts.get("per", 0)))
            self.name(addr, w[3], note)
        else:
            raise ValueError("unknown line type " + kind)


# ---------------------------------------------------------------- the stream
class Item:
    """Decoded data at one address: source text and a comment."""

    def __init__(self, size, text, note="", part=False):
        self.size, self.text, self.note, self.part = size, text, note, part


class Stream:
    def __init__(self, rom, cfg):
        self.cfg, data, where = cfg, b"", []
        for a, n in cfg.rom:
            p = (a >> 16 & 0x7F) * 0x8000 + (a & 0x7FFF)
            data += rom[p:p + n]
            where += range(p, p + n)
        self.data, self.blocks, p = data, [], 0
        self.ram, self.rom_at = bytearray(0x10000), {}
        while True:
            n, to = data[p] | data[p + 1] << 8, data[p + 2] | data[p + 3] << 8
            if not n:
                self.entry, self.size = to, p + 4
                break
            self.blocks.append((p, to, n))
            for k in range(n):
                self.ram[to + k] = data[p + 4 + k]
                self.rom_at[to + k] = where[p + 4 + k]
            p += 4 + n
        self.where = where
        self.insns, self.refs, self.problems = {}, collections.defaultdict(set), []
        self.at, self.items, self.targets, self.auto = {}, {}, set(), {}
        self.trace()
        self.tables()
        self.music = Music(self) if cfg.engine else None
        self.local_names()

    def has(self, a):
        return a in self.rom_at

    def word(self, a):
        return self.ram[a & 0xFFFF] | self.ram[a + 1 & 0xFFFF] << 8

    def trace(self):
        todo = list(self.cfg.code)
        for t in self.cfg.tables.values():
            if t.kind == "calls":
                todo += [w for w in (self.word(t.addr + 2 * k) for k in range(t.count)) if w]
        while todo:
            pc = todo.pop()
            while self.has(pc) and pc not in self.insns:
                if pc in self.at:
                    self.problems.append("%04X: jump into the middle of %04X" % (pc, self.at[pc]))
                    break
                i = Insn(self.ram, pc)
                self.insns[pc] = i
                for k in range(pc, pc + i.size):
                    self.at[k] = pc
                if i.target is not None:
                    self.refs[i.target].add(pc)
                    todo.append(i.target)
                if i.op in ENDS:
                    break
                pc += i.size

    def put(self, a, item):
        """Claim the bytes of an item; reports overlaps instead of overwriting."""
        if any(k in self.at for k in range(a, a + item.size)):
            self.problems.append("%04X: %s overlaps something" % (a, item.text))
            return False
        for k in range(a, a + item.size):
            self.at[k] = a
        self.items[a] = item
        return True

    def tables(self):
        for t in self.cfg.tables.values():
            step = 1 if t.kind == "bytes" else 2
            per = t.per or {"bytes": 16, "words": 8}.get(t.kind, 1)
            for k in range(0, t.count, per):
                n, b = min(per, t.count - k), t.addr + k * step
                if step == 1:
                    text = "db " + ",".join("$%02X" % v for v in self.ram[b:b + n])
                else:
                    ws = [self.word(b + 2 * j) for j in range(n)]
                    if t.kind != "words":
                        self.targets.update(w for w in ws if w)
                    text = ("dw " + ",".join("$%04X" % w for w in ws)) if t.kind == "words" else ws
                self.put(b, Item(n * step, text, part=k > 0))
        for a, count, name in self.cfg.samples:
            self.sample_table(a, count, name)

    def sample_table(self, a, count, name):
        starts = {}
        for k in range(count):
            s, loop = self.word(a + 4 * k), self.word(a + 4 * k + 2)
            if not self.has(s):
                self.put(a + 4 * k, Item(4, "dw $%04X,$%04X" % (s, loop), "%d: not used" % k, k > 0))
                continue
            starts.setdefault(s, []).append(k)
            self.put(a + 4 * k, Item(4, [s, (s, loop)], "%d: start and loop point" % k, k > 0))
        for s, ks in sorted(starts.items()):
            b = s
            while self.has(b) and not self.ram[b] & 1:
                b += 9
            self.auto[s] = "%s_%02d" % (name.replace("Directory", ""), ks[0])
            loop = self.word(a + 4 * ks[0] + 2)
            what = "loops from block %d" % ((loop - s) // 9) if self.ram[b] & 2 else "plays once"
            n = b + 9 - s
            e = s + n
            while self.has(e) and self.ram[e] == 0xFF and e not in self.at and e not in starts and e < s + n + 16:
                e += 1
            if e > s + n and not self.has(e):
                self.put(s + n, Item(e - s - n, "db " + ",".join(["$FF"] * (e - s - n)), "filler"))
            self.put(s, Item(n, 'incbin "!baserom":$%06X..$%06X' % (self.rom_at[s], self.rom_at[s] + n),
                             "%d blocks of 16 values, %s" % (n // 9, what)))

    def label(self, a, near=True):
        if a in self.cfg.names:
            return self.cfg.names[a]
        if a in self.auto:
            return self.auto[a]
        if near:                                            # "table+1": the other byte of its words
            for d in (1, 2):                                # tables that start with number 1
                if a + d in self.cfg.names and a + d not in self.insns and a not in self.insns:
                    return "%s-%d" % (self.cfg.names[a + d], d)
            for d in range(1, 10):
                if a - d in self.cfg.names and a - d not in self.insns and self.has(a - d) and self.has(a):
                    return "%s+%d" % (self.cfg.names[a - d], d)
        return None

    def local_names(self):
        """Names for branch targets without one: the routine's name and what the place is."""
        used, base = set(self.cfg.names.values()), None
        for a in sorted(self.insns):
            if a in self.cfg.names:
                base = self.cfg.names[a]
            elif self.refs.get(a) and base:
                if self.insns[a].op == "ret":
                    kind = "Return"
                elif any(r >= a for r in self.refs[a]):
                    kind = "Loop"
                else:
                    kind = "Next"
                name, n = "%s_%s" % (base, kind), 1
                while name in used:
                    n += 1
                    name = "%s_%s%d" % (base, kind, n)
                used.add(name)
                self.auto[a] = name


# ---------------------------------------------------------------- songs and effects
NOTES = "C C# D D# E F F# G G# A A# B".split()
DIALECT = {
    "smas": dict(tie=0xC8, rest=0xC9, drum=0xCA, cmd=0xE0, call=0xEF, sfx=(0xE0, 0xF9, 0xF1), sizes=[
        1, 1, 2, 3, 0, 1, 2, 1, 2, 1, 1, 3, 0, 1, 2, 3, 1, 3, 3, 0, 1, 3, 0, 3, 3, 3, 1], names=[
        "instrument", "pan", "pan fade: length, target", "vibrato: delay, speed, depth", "vibrato off",
        "song volume", "song volume fade: length, target", "tempo", "tempo fade: length, target",
        "transpose song", "transpose voice", "tremolo: delay, speed, depth", "tremolo off", "volume",
        "volume fade: length, target", "play part, times", "vibrato fade-in: length",
        "pitch envelope to note: delay, length, amount", "pitch envelope from note: delay, length, amount",
        "pitch envelope off", "tune", "echo: voices, left, right", "echo off", "echo: delay, feedback, filter",
        "echo volume fade: length, left, right", "slide: delay, length, note", "first drum instrument"]),
    "smw": dict(tie=0xC6, rest=0xC7, drum=0xD0, cmd=0xDA, call=0xE9, sfx=(0xDA, 0xDD, 0xEB), sizes=[
        1, 1, 2, 3, 3, 0, 1, 2, 1, 2, 1, 3, 0, 1, 2, 3, 1, 3, 3, 0, 1, 3, 0, 3, 3], names=[
        "instrument", "pan", "pan fade: length, target", "slide: delay, length, note",
        "vibrato: delay, speed, depth", "vibrato off", "song volume", "song volume fade: length, target",
        "tempo", "tempo fade: length, target", "transpose song", "tremolo: delay, speed, depth", "tremolo off",
        "volume", "volume fade: length, target", "play part, times", "vibrato fade-in: length",
        "pitch envelope to note: delay, length, amount", "pitch envelope from note: delay, length, amount",
        "(no such command)", "tune", "echo: voices, left, right", "echo off", "echo: delay, feedback, filter",
        "echo volume fade: length, left, right"]),
}


class Music:
    """Decodes effect scripts and songs.  A track ends at 0 or where something else starts:
    only one track of a phrase needs an end mark."""

    def __init__(self, st):
        self.st, self.d = st, DIALECT[st.cfg.engine]
        for a, name, first in st.cfg.effects:
            self.effects(a, name, first)
        for a, name in st.cfg.songs:
            self.songs(a, name)

    def note(self, v):
        d, n = self.d, v & 0x7F
        if v == d["tie"]:
            return "tie"
        if v == d["rest"]:
            return "rest"
        if v >= d["drum"]:
            return "drum%d" % (v - d["drum"])
        if v > d["rest"]:
            return "?"
        return "%s%d" % (NOTES[n % 12], n // 12 + 1)

    def pointer_table(self, a, stop=()):
        """Entries of a pointer table that ends where the first thing it points to starts."""
        st, out, end = self.st, [], 0x10000
        while a + 2 * len(out) < end and st.has(a + 2 * len(out)) and a + 2 * len(out) not in stop:
            w = st.word(a + 2 * len(out))
            if w and not st.has(w):
                break
            out.append(w)
            if w > a:
                end = min(end, w)
        return out

    # ---------------------------------------------------------- effects
    def effects(self, table, name, first):
        st = self.st
        entries = self.pointer_table(table, {a for a, _, _ in st.cfg.effects if a != table})
        for k, w in enumerate(entries):
            n = k + first
            title = st.cfg.titles.get((table, n), "")
            st.put(table + 2 * k, Item(2, [w], ("$%02X " % n + title).strip(), k > 0))
            if w:
                st.auto.setdefault(w, "%s_%02X" % (name, n))
                if title:
                    st.cfg.notes.setdefault(w, title)
        self.scripts = getattr(self, "scripts", set()) | {w for w in entries if w}
        for w in sorted({w for w in entries if w} | {a for a in st.cfg.scripts if a not in st.at}):
            self.script(w)

    def script(self, a):
        st, (ins, both, slide) = self.st, self.d["sfx"]
        while st.has(a) and a not in st.at:
            b, p, note = st.ram[a], a, []
            if b == 0:
                st.put(a, Item(1, "db $00", "end"))
                return
            if b < 0x80:
                note.append("length %d" % b)
                p += 1
                vol = []
                while st.ram[p] < 0x80 and len(vol) < 2:
                    vol.append("%d" % st.ram[p])
                    p += 1
                if vol:
                    note.append("volume " + "/".join(vol))
            c = st.ram[p]
            p += 1
            if c == ins:
                while st.ram[p] & 0x80:
                    note.append("noise $%02X" % (st.ram[p] & 0x1F))
                    p += 1
                note.append("instrument %d" % st.ram[p])
                p += 1
            elif c == both:
                note.append("%s, slide: delay %d, length %d, to %s" % (
                    self.note(st.ram[p]), st.ram[p + 1], st.ram[p + 2], self.note(st.ram[p + 3])))
                p += 4
            elif c == slide:
                note.append("slide: delay %d, length %d, to %s" % (
                    st.ram[p], st.ram[p + 1], self.note(st.ram[p + 2])))
                p += 3
            elif c == 0xFF:
                note.append("repeat")
            else:
                note.append(self.note(c))
            st.put(a, Item(p - a, "db " + ",".join("$%02X" % v for v in st.ram[a:p]), ", ".join(note)))
            if c == 0xFF:
                return
            a = p

    # ---------------------------------------------------------- songs
    def songs(self, table, name):
        st = self.st
        entries, orders, phrases, tracks, parts, jumps = self.pointer_table(table), {}, {}, {}, {}, {}
        for k, w in enumerate(entries):
            title = st.cfg.titles.get((table, k + 1), "")
            st.put(table + 2 * k, Item(2, [w], ("$%02X " % (k + 1) + title).strip(), k > 0))
            if w:
                orders.setdefault(w, "%s_%02X" % (name, k + 1))
                if title:
                    st.cfg.notes.setdefault(w, title)
        st.auto.update({a: n for a, n in orders.items() if a not in st.auto})
        # order lists: phrases, repeats and jumps back
        for a, song in sorted(orders.items()):
            p, count = a, 0
            while st.has(p) and p not in st.at and (p == a or p not in orders):
                w = st.word(p)
                if w == 0:
                    st.put(p, Item(2, "dw $0000", "end"))
                    break
                if w < 0x100:
                    to = st.word(p + 2)
                    st.put(p, Item(4, ["$%04X" % w, to], "go on there " + (
                        "for ever" if w > 0x7F else "%d times" % w)))
                    jumps[to] = song + "_Repeat"
                    p += 4
                    if w > 0x7F:
                        if st.has(p) and st.word(p) == 0 and p not in st.at:
                            st.put(p, Item(2, "dw $0000", "end, never reached"))
                        break
                    continue
                if w not in phrases:
                    count += 1
                    phrases[w] = "%s_Phrase%d" % (song, count)
                st.put(p, Item(2, [w]))
                p += 2
        for a, nm in jumps.items():
            if a not in orders and a not in st.cfg.names:
                st.auto.setdefault(a, nm)
        phrases.update((a, st.cfg.names[a]) for a in st.cfg.phrases)
        for a, phrase in sorted(phrases.items()):
            ws = [st.word(a + 2 * k) for k in range(8)]
            if not st.has(a) or a in st.at:
                st.problems.append("%04X: %s is no phrase" % (a, phrase))
                continue
            st.auto.setdefault(a, phrase)
            st.put(a, Item(16, ws, "tracks of voices 0-7"))
            for k, w in enumerate(ws):
                if w:
                    tracks.setdefault(w, "%s_Voice%d" % (phrase, k))
        tracks.update((a, st.cfg.names[a]) for a in st.cfg.tracks)
        todo = list(tracks)
        starts = set(tracks)
        # collect the parts first: a track must stop where one starts
        while todo:
            a = todo.pop()
            for _, size, c in self.events(a, starts):
                if c == self.d["call"]:
                    w = st.word(a_of(self, _) + 1)
                    if w not in starts:
                        starts.add(w)
                        todo.append(w)
                        parts[w] = 1
        for n, w in enumerate(sorted(parts), 1):
            tracks[w] = "%s_Part%02d" % (name, n)
        for a, t in sorted(tracks.items()):
            if a in st.at and st.at[a] != a:
                st.problems.append("%04X: %s starts inside something" % (a, t))
            st.auto.setdefault(a, t)
        for a in sorted(tracks):
            self.track(a, set(tracks))
            e = max((b for b, _, _ in self.events(a, set(tracks))), default=a) + 1
            if st.has(e) and st.ram[e] == 0 == st.ram[e - 1] and e not in st.at and not st.label(e, near=False):
                st.put(e, Item(1, "db $00", "a second end mark"))

    def events(self, a, starts):
        """(address, size, first byte) of each track event."""
        st, d, first = self.st, self.d, a
        while st.has(a) and (a == first or a not in starts):
            c = st.ram[a]
            size = 1
            if c >= d["cmd"]:
                k = c - d["cmd"]
                size += d["sizes"][k] if k < len(d["sizes"]) else 0
            yield a, size, c
            if c == 0:
                return
            a += size

    def track(self, a, starts):
        st, d = self.st, self.d
        line, note, at = [], [], a

        def flush():
            nonlocal line, note
            if line:
                st.put(at, Item(len(line), "db " + ",".join("$%02X" % v for v in line), " ".join(note)))
            line, note = [], []

        for p, size, c in self.events(a, starts):
            if p in st.at:
                break
            if c == 0:
                flush()
                st.put(p, Item(1, "db $00", "end"))
            elif c >= d["cmd"]:
                flush()
                k = c - d["cmd"]
                what = d["names"][k] if k < len(d["names"]) else "(no such command)"
                if c == d["call"]:
                    st.put(p, Item(4, [(c, st.word(p + 1), st.ram[p + 3])], what))
                else:
                    st.put(p, Item(size, "db " + ",".join("$%02X" % v for v in st.ram[p:p + size]), what))
            else:
                if not line:
                    at = p
                if c < 0x80:
                    if line and line[-1] >= 0x80 or len(line) > 1:
                        flush()
                        at = p
                    if line:
                        note.append("gate %d volume %d:" % (c >> 4 & 7, c & 15))
                    else:
                        note.append("length %d" % c)
                else:
                    note.append(self.note(c))
                line.append(c)
                if len(line) == 14:
                    flush()
        flush()


def a_of(_, a):
    return a


# ---------------------------------------------------------------- the source files
def emit(st, name):
    cfg = st.cfg
    parts = ", ".join("$%02X:%04X-$%02X:%04X" % (a >> 16, a & 0xFFFF, a >> 16, (a & 0xFFFF) + n - 1)
                      for a, n in cfg.rom)
    out = ["; " + h for h in cfg.header]
    out += [";", "; In the ROM at %s, the same in both versions." % parts,
            "; AUTO-GENERATED by tools/disasm/spc.py from config/spc/%s.cfg." % name,
            "; The Makefile assembles this file to build/spc/%s.bin, which the ROM banks include." % name,
            "", "norom", "arch spc700", "check bankcross off", ""]
    used = set()

    def row(text, note=""):
        out.append(("  %-42s; %s" % (text, note)).rstrip() if note else "  " + text)

    def head(a):
        name = st.label(a, near=False)
        if name:
            if out[-1] and not out[-1].endswith(":"):
                out.append("")
            note = cfg.notes.get(a)
            if note:
                out.append("; " + note)
            out.append(name + ":")
            used.add(a)

    def ref(a):
        return st.label(a) or "$%04X" % a

    for off, to, n in st.blocks:
        out += ["; " + "-" * 76, "org $%06X" % off, "  dw $%04X,$%04X%s; bytes, sound RAM address" % (n, to, " " * 27),
                "base $%04X" % to]
        a = to
        while a < to + n:
            head(a)
            if a in st.insns:
                i = st.insns[a]
                notes = []
                for k, v, _ in i.args:
                    page = v if k in "bw" else None
                    if page is not None and page in cfg.ram:
                        notes.append(cfg.ram[page][0])
                row(i.text(ref), ("$%04X  " % a + ", ".join(dict.fromkeys(notes))).rstrip())
                if i.op in ENDS and i.op != "brk":
                    out.append("")
                a += i.size
            elif a in st.items:
                it = st.items[a]
                t = it.text
                if isinstance(t, list):
                    if isinstance(t[0], tuple):             # play a part of a track
                        c, w, times = t[0]
                        t = "db $%02X : dw %s : db $%02X" % (c, ref(w), times)
                    else:
                        t = "dw " + ",".join(
                            v if isinstance(v, str) else "$0000" if v == 0 else
                            "%s+%d" % (ref(v[0]), v[1] - v[0]) if isinstance(v, tuple) else ref(v) for v in t)
                row(t, ("$%04X  " % a + it.note).rstrip())
                a += it.size
            else:
                b = a
                while b < min(to + n, a + 16) and b not in st.at and (b == a or not st.label(b, near=False)):
                    b += 1
                if b == a:
                    st.problems.append("%04X: address inside something" % a)
                    b = a + 1
                row("db " + ",".join("$%02X" % v for v in st.ram[a:b]), "$%04X  UNKNOWN" % a)
                a = b
        out += ["", "base off", ""]
    row("dw $0000,$%04X" % st.entry, "end; the program's start address")
    # names in the middle of an instruction or item
    for a, nm in sorted({**st.auto, **cfg.names}.items()):
        if st.has(a) and a not in used:
            st.problems.append("%04X: %s is inside something else" % (a, nm))
    text = "\n".join(out)
    return re.sub(r"\n{3,}", "\n\n", text) + "\n"


def unknown(st):
    return [a for a in sorted(st.rom_at) if a not in st.at]


def configs():
    d = os.path.join(ROOT, "config", "spc")
    return [(f[:-4], os.path.join(d, f)) for f in sorted(os.listdir(d)) if f.endswith(".cfg")]


def rom_parts():
    """[(ROM file offset, length, offset in the stream, name)] of every upload."""
    out = []
    for name, path in configs():
        at = 0
        for a, n in Config(path).rom:
            out.append(((a >> 16 & 0x7F) * 0x8000 + (a & 0x7FFF), n, at, name))
            at += n
    return sorted(out)


def load():
    """Every upload, decoded: {name: Stream}."""
    roms = {}
    for r in ("usa", "eur"):
        p = os.path.join(ROOT, "baserom_%s.sfc" % r)
        if os.path.exists(p):
            with open(p, "rb") as fh:
                roms[r] = fh.read()
    if not roms:
        raise SystemExit("no base ROM found")
    out = {}
    for name, path in configs():
        streams = [Stream(rom, Config(path)) for rom in roms.values()]
        if len({s.data for s in streams}) > 1:
            raise SystemExit("%s differs between the regions" % name)
        out[name] = streams[0]
    return out


def main():
    d = os.path.join(ROOT, "src", "spc")
    os.makedirs(d, exist_ok=True)
    stats = {}
    for name, st in load().items():
        text = emit(st, name)
        with open(os.path.join(d, name + ".asm"), "w") as fh:
            fh.write(text)
        left = unknown(st)
        print("%-12s %6d bytes, %5d code, %d unknown%s" % (
            name, st.size, sum(i.size for i in st.insns.values()), len(left), "" if not left else
            " (first $%04X)" % left[0]))
        for p in st.problems:
            print("   " + p, file=sys.stderr)
        sizes = [it.size for it in st.items.values() if "incbin" in str(it.text)]
        effects = [a for a, _, _ in st.cfg.effects]
        stats[name] = {
            "about": st.cfg.header[0], "bytes": st.size, "unknown": len(left),
            "code": sum(i.size for i in st.insns.values()), "samples": len(sizes), "sample_bytes": sum(sizes),
            "songs": sum(len(set(st.music.pointer_table(a)) - {0}) for a, _ in st.cfg.songs),
            "effects": sum(len(set(st.music.pointer_table(a, set(effects) - {a})) - {0}) for a in effects),
            "names": len(st.cfg.names), "names_by_rule": len(st.auto)}
    with open(os.path.join(ROOT, "progress", "sound.json"), "w") as fh:
        json.dump(stats, fh, indent=1)
        fh.write("\n")


if __name__ == "__main__":
    main()
