"""Super Mario Bros. 3 level data (module 4).

The world-map level lookup at $29:BF84 uses five per-world tables of 16-bit
pointers (bank $21): a screen index, row bytes (high nibble = map row, low
nibble = tileset), column bytes, 3-byte enemy-list pointers and 3-byte layout
pointers.  A world's entry count is the distance from its row list to its
column list.

Layout streams (parser at $20:9A5E-$20:9AEB):
  13-byte header; an optional first 3-byte entry whose top three bits are
  %110; then objects until a $FF byte.  An object is 3 bytes plus any extra
  bytes its generator reads (by advancing the stream pointer $2B): usually
  none, sometimes one or two, and for some generators only for some values of
  the object bytes.
  Objects whose top three bits are %111 are 3-byte special entries.
  Generators are chosen per tileset ($070A) through the handler lists at
  $20:9C0C (variable size, object id >= $10) and $20:9C4C (fixed size):
    fixed:    index = group * 16 + id
    variable: index = base[group] + (id >> 4) - 1, base = ADC.l table,x
  (group = top three bits of byte 0, id = byte 2), each handler ending in
  JSL $20:FB3B followed by its inline table of 3-byte generator pointers.

Enemy lists (reader at $29:EB42): 1 header byte, 3-byte records, $FF end.
"""

from .tracer import snes_to_pc, pc_to_snes, BRANCHES

BANK = 0x8000


class SMB3Levels:
    def __init__(self, finder, spec):
        self.f, self.t, self.rom = finder, finder.t, finder.rom
        self.n = len(self.rom)
        self.spec = spec
        self.engine = self.P(spec["engine"])
        self.memo = {}

    def P(self, a):
        return snes_to_pc(a, self.n)

    def r16(self, p):
        return self.rom[p] | self.rom[p + 1] << 8

    def r24(self, p):
        return self.rom[p] | self.rom[p + 1] << 8 | self.rom[p + 2] << 16

    # --- how far a generator advances the stream pointer --------------------
    # The parser has already stepped past the 3 object bytes; a generator that
    # takes more advances $2B itself (INC $2B, or LDA $2B / ADC #n / STA $2B),
    # sometimes only for some values of the object byte in $0706.  extra()
    # walks the generator with A/X/Y tracked as constants derived from that
    # byte and returns the set of advances seen on all paths.
    PTR = (0x2B, 0x2C)

    def _ptr(self, ins):
        return ins.mode in ("dp", "abs") and (ins.operand & 0xFFFF) in self.PTR

    def extra(self, start, b2):
        key = (start, b2)
        if key in self.memo:
            return self.memo[key]
        t = self.t
        res, seen, visits = set(), set(), {}
        # state: pc, a, x, y, z(flag value or None), c, adv, callstack
        stack = [(start, None, None, None, None, None, 0, ())]
        steps = 0
        while stack:
            pc, a, x, y, z, c, adv, cs = stack.pop()
            while True:
                steps += 1
                if steps > 20000 or adv > 4:
                    self.memo[key] = None
                    self.why = (pc, "stop")
                    return None
                visits[pc] = visits.get(pc, 0) + 1
                if visits[pc] > 12:             # widen: forget loop counters
                    a = a if isinstance(a, tuple) else None
                    x = y = z = c = None
                st = (pc, a, x, y, z, c, adv, cs)
                if st in seen:
                    break
                seen.add(st)
                ins = t.insns.get(pc)
                if ins is None:
                    self.memo[key] = None
                    self.why = (pc, "stop")
                    return None
                mn, md, op = ins.mnem, ins.mode, ins.operand
                nxt = pc + ins.size
                imm = md in ("immm", "immx")
                if mn == "INC" and self._ptr(ins):
                    adv += 1
                elif mn == "DEC" and self._ptr(ins):
                    adv -= 1
                elif mn in ("STA", "STX", "STY", "STZ") and self._ptr(ins):
                    if mn == "STA" and isinstance(a, tuple) and (op & 0xFFFF) == 0x2C:
                        pass                    # high byte of an 8-bit add
                    elif mn == "STA" and isinstance(a, tuple) and a[0] == "p":
                        adv += a[1]
                    else:
                        self.memo[key] = None
                        self.why = (pc, "stop")
                        return None
                elif mn == "LDA":
                    if self._ptr(ins):
                        a = ("p", 0) if (op & 0xFFFF) == 0x2B else ("h", 0)
                    elif md == "abs" and op & 0xFFFF == 0x0706:
                        a = b2
                    elif imm:
                        a = op
                    else:
                        a = None
                    z = None if not isinstance(a, int) else (a == 0)
                elif mn == "ADC" and imm and isinstance(a, tuple):
                    a = (a[0], a[1] + op + (1 if c else 0))
                elif mn == "SBC" and imm and isinstance(a, tuple):
                    a = (a[0], a[1] - op - (0 if c else 1))
                elif mn == "AND" and imm and isinstance(a, int):
                    a &= op; z = a == 0
                elif mn in ("LSR", "ASL") and md == "imp" and isinstance(a, int):
                    c = bool(a & 1) if mn == "LSR" else bool(a & 0x80)
                    a = (a >> 1) if mn == "LSR" else (a << 1) & 0xFF
                    z = a == 0
                elif mn == "CMP" and imm and isinstance(a, int):
                    z, c = a == op, a >= op
                elif mn in ("CPX", "CPY") and imm:
                    r = x if mn == "CPX" else y
                    z, c = (r == op, r >= op) if isinstance(r, int) else (None, None)
                elif mn == "CLC":
                    c = False
                elif mn == "SEC":
                    c = True
                elif mn == "TAX":
                    x = a if isinstance(a, int) else None; z = None if x is None else x == 0
                elif mn == "TAY":
                    y = a if isinstance(a, int) else None; z = None if y is None else y == 0
                elif mn == "TXA":
                    a = x; z = None if x is None else x == 0
                elif mn == "TYA":
                    a = y; z = None if y is None else y == 0
                elif mn in ("LDX", "LDY"):
                    v = op if imm else (b2 if md == "abs" and op & 0xFFFF == 0x0706 else None)
                    if mn == "LDX":
                        x = v
                    else:
                        y = v
                    z = None if v is None else v == 0
                elif mn in ("INX", "DEX", "INY", "DEY"):
                    if mn in ("INX", "DEX"):
                        x = None if x is None else (x + (1 if mn == "INX" else -1)) & 0xFF
                        z = None if x is None else x == 0
                    else:
                        y = None if y is None else (y + (1 if mn == "INY" else -1)) & 0xFF
                        z = None if y is None else y == 0
                elif mn in ("PLA", "PLX", "PLY"):
                    if mn == "PLA":
                        a = None
                    elif mn == "PLX":
                        x = None
                    else:
                        y = None
                    z = None
                elif mn in ("STA", "STX", "STY", "STZ", "PHA", "PHX", "PHY", "PHB", "PHK",
                            "PLB", "PHP", "PLP", "REP", "SEP", "NOP", "XBA", "SEI", "CLI",
                            "BIT", "TSB", "TRB", "PHD", "PLD", "TCD", "TDC", "TXY", "TYX"):
                    if mn in ("XBA", "TDC", "PLP"):
                        a, z, c = None, None, None
                    elif mn in ("TXY", "TYX"):
                        if mn == "TXY":
                            y = x
                        else:
                            x = y
                    elif mn in ("BIT", "TSB", "TRB"):
                        z = None
                elif mn in ("JSR", "JSL"):
                    if ins.target == self.engine or ins.target is None or len(cs) > 6:
                        self.memo[key] = None
                        self.why = (pc, "stop")
                        return None
                    stack.append((ins.target, a, x, y, z, c, adv, cs + (nxt,)))
                    break
                elif mn in ("RTS", "RTL"):
                    if cs:
                        pc, cs = cs[-1], cs[:-1]
                        continue
                    res.add(adv)
                    break
                elif mn in ("BRA", "BRL", "JMP", "JML") and md != "absindx":
                    if ins.target is None:
                        self.memo[key] = None
                        self.why = (pc, "stop")
                        return None
                    pc = ins.target
                    continue
                elif mn in ("BEQ", "BNE", "BCC", "BCS", "BMI", "BPL", "BVC", "BVS"):
                    flag = z if mn in ("BEQ", "BNE") else (c if mn in ("BCC", "BCS") else None)
                    want = {"BEQ": True, "BNE": False, "BCS": True, "BCC": False}.get(mn)
                    if flag is None or want is None:
                        stack.append((ins.target, a, x, y, z, c, adv, cs))
                    elif flag == want:
                        pc = ins.target
                        continue
                elif mn in ("RTI", "BRK", "STP", "WAI", "COP") or md == "absindx":
                    self.memo[key] = None
                    self.why = (pc, "stop")
                    return None
                else:
                    # arithmetic or loads we do not model: value unknown
                    a = None if mn in ("ADC", "SBC", "ORA", "EOR", "AND", "ROL", "ROR",
                                       "LSR", "ASL", "INC", "DEC") and md == "imp" or mn in ("ADC", "SBC", "ORA", "EOR", "AND") else a
                    z, c = None, (None if mn in ("ADC", "SBC", "CMP", "ROL", "ROR", "LSR", "ASL", "CPX", "CPY") else c)
                pc = nxt
        res = frozenset(res) if res else None
        self.memo[key] = res
        return res

    def _dispatch(self, h):
        pc, base = h, None
        for _ in range(40):
            ins = self.t.insns.get(pc)
            if ins is None:
                return None, None
            if ins.mnem == "ADC" and ins.mode == "abslx":
                base = self.P(ins.operand)
            if ins.mnem == "JSL" and ins.target == self.engine:
                return self.t.tables.get(pc + ins.size), base
            pc += ins.size
        return None, None

    def tileset(self, ts):
        v = self.P(self.r24(self.P(self.spec["vhandlers"]) + 3 * ts))
        f = self.P(self.r24(self.P(self.spec["fhandlers"]) + 3 * ts))
        vt, vb = self._dispatch(v) if v is not None else (None, None)
        ft, _ = self._dispatch(f) if f is not None else (None, None)
        return vt, vb, ft

    def objsize(self, ts, b0, b2):
        vt, vb, ft = self.tileset(ts)
        g = b0 >> 5
        if b2 & 0xF0:
            if vt is None or vb is None:
                return None
            idx, tab = self.rom[vb + g] + (b2 >> 4) - 1, vt
        else:
            idx, tab = g * 16 + b2, ft
        if tab is None or not 0 <= idx < len(tab.targets) or tab.targets[idx] is None:
            return None
        e = self.extra(tab.targets[idx], b2)
        if not e or len(e) != 1:
            return None
        return 3 + next(iter(e))

    def layout_length(self, ts, p):
        end = (p // BANK + 1) * BANK
        q = p + 13
        if q < end and self.rom[q] & 0xE0 == 0xC0:
            q += 3
        while q + 2 < end:
            b0 = self.rom[q]
            if b0 == 0xFF:
                return q + 1 - p
            if b0 & 0xE0 == 0xE0:
                q += 3
                continue
            s = self.objsize(ts, b0, self.rom[q + 2])
            if s is None:
                return None
            q += s
        return None

    # --- world tables ------------------------------------------------------
    def run(self):
        f, sp = self.f, self.spec
        origin = "SMB3 map level tables"
        for key in ("screens", "rows", "cols", "enemies", "layouts"):
            f.add(self.P(sp[key]), 2 * sp["worlds"], "ptrtable", origin, table=True,
                  hint=f"SMB3_Map{key.capitalize()}ByWorld")
        bank = sp["rows"] & 0xFF0000
        layouts, enemies = {}, {}            # pc -> {tileset: refs}, pc -> origin
        lname, ename = {}, {}                # pc -> label name, from the first table entry
        for w in range(sp["worlds"]):
            rows = bank | self.r16(self.P(sp["rows"]) + 2 * w)
            cols = bank | self.r16(self.P(sp["cols"]) + 2 * w)
            enem = bank | self.r16(self.P(sp["enemies"]) + 2 * w)
            lays = bank | self.r16(self.P(sp["layouts"]) + 2 * w)
            scr = bank | self.r16(self.P(sp["screens"]) + 2 * w)
            count = cols - rows
            if not 0 < count < 256:
                continue
            wo = f"SMB3 world {w + 1} level table"
            f.add(self.P(scr), rows - scr if 0 < rows - scr <= 16 else None, "bin", wo,
                  hint=f"SMB3_World{w + 1}_MapScreens")
            f.add(self.P(rows), count, "bin", wo, hint=f"SMB3_World{w + 1}_MapRows")
            f.add(self.P(cols), count, "bin", wo, hint=f"SMB3_World{w + 1}_MapCols")
            f.add(self.P(enem), 3 * count, "ptrtable", wo, table=True, hint=f"SMB3_World{w + 1}_EnemyPtrs")
            f.add(self.P(lays), 3 * count, "ptrtable", wo, table=True, hint=f"SMB3_World{w + 1}_LayoutPtrs")
            for i in range(count):
                ts = self.rom[self.P(rows) + i] & 0x0F
                lay = self.r24(self.P(lays) + 3 * i)
                ene = self.r24(self.P(enem) + 3 * i)
                lname.setdefault(self.P(lay), f"SMB3_World{w + 1}_Entry{i:02X}_Layout")
                ename.setdefault(self.P(ene), f"SMB3_World{w + 1}_Entry{i:02X}_Enemies")
                if (lay >> 16) in sp["layout_banks"]:
                    d = layouts.setdefault(self.P(lay), {})
                    d[ts] = d.get(ts, 0) + 1
                if (ene >> 16) in sp["enemy_banks"]:
                    enemies.setdefault(self.P(ene), wo)
        # Special levels loaded from per-world tables (configured), each with
        # a fixed tileset or a per-world tileset byte table.
        for k, sp2 in enumerate(sp.get("special", ()), 1):
            lp = self.P(sp2["layouts"])
            n = sp2["count"]
            f.add(lp, 3 * n, "ptrtable", "SMB3 special level table", table=True,
                  hint=f"SMB3_SpecialLevels{k}_LayoutPtrs")
            if sp2.get("tstab"):
                f.add(self.P(sp2["tstab"]), n, "bin", "SMB3 special level tilesets",
                      hint=f"SMB3_SpecialLevels{k}_Tilesets")
            if sp2.get("enemies"):
                f.add(self.P(sp2["enemies"]), sp2["estride"] * n, "ptrtable",
                      "SMB3 special level enemy table", table=True,
                      hint=f"SMB3_SpecialLevels{k}_EnemyPtrs")
            for i in range(n):
                ts = (self.rom[self.P(sp2["tstab"]) + i] if sp2.get("tstab") else sp2["ts"]) & 0x0F
                lay = self.r24(lp + 3 * i)
                lname.setdefault(self.P(lay), f"SMB3_SpecialLevels{k}_Entry{i}_Layout")
                if (lay >> 16) in sp["layout_banks"]:
                    d = layouts.setdefault(self.P(lay), {})
                    d[ts] = d.get(ts, 0) + 1
                if sp2.get("enemies"):
                    ep = self.P(sp2["enemies"]) + sp2["estride"] * i
                    ene = self.r24(ep) if sp2["estride"] == 3 else (0x270000 | self.r16(ep))
                    ename.setdefault(self.P(ene), f"SMB3_SpecialLevels{k}_Entry{i}_Enemies")
                    if (ene >> 16) in sp["enemy_banks"] and ene & 0xFFFF >= 0x8000:
                        enemies.setdefault(self.P(ene), "SMB3 special level")
        # A layout can be listed under several tilesets (map tiles that never
        # load it); size it with the most-referenced tileset that parses.
        # Each layout header names an alternate area (pipe or door
        # destination): bytes 0-2 layout, 3-5 enemies, byte 8 low nibble its
        # tileset ($2098E5-$209905, $2099CE -> $1EBA; switched in at $29:E056).
        self.tilesets = {}
        todo = sorted(layouts)
        sized = set()
        while todo:
            p = todo.pop(0)
            if p in sized:
                continue
            sized.add(p)
            tss = layouts[p]
            ln = None
            for ts in sorted(tss, key=lambda k: -tss[k]):
                ln = self.layout_length(ts, p)
                if ln is not None:
                    self.tilesets[p] = ts
                    break
            if ln is None:
                f.issues.append((p, f"SMB3 layout does not parse with tilesets {sorted(tss)}"))
            f.add(p, ln, "level", "SMB3 level layout (tileset %s)" % self.tilesets.get(p, "?"),
                  hint=lname.get(p))
            alt, aen = self.r24(p), self.r24(p + 3)
            ats = self.rom[p + 8] & 0x0F
            if (alt >> 16) in sp["layout_banks"] and alt & 0xFFFF >= 0x8000:
                q = self.P(alt)
                if p in lname:
                    lname.setdefault(q, lname[p][:-6] + "AltLayout" if lname[p].endswith("_Layout") else lname[p] + "2")
                d = layouts.setdefault(q, {})
                d[ats] = d.get(ats, 0) + 1
                if q not in sized:
                    todo.append(q)
            if (aen >> 16) in sp["enemy_banks"] and aen & 0xFFFF >= 0x8000:
                enemies.setdefault(self.P(aen), "SMB3 alternate area")
                if p in lname:
                    ename.setdefault(self.P(aen), lname[p].replace("Layout", "") + ("AltEnemies" if lname[p].endswith("_Layout") else "Enemies2"))
        for p, wo in sorted(enemies.items()):
            f.add(p, f.stream_length(p, 1, 3, 0xFF), "sprites", wo, hint=ename.get(p))


# --- player sprite graphics ----------------------------------------------------
# $20:E079 builds twelve 64-byte DMA slots ($0220-$0237, banks $0238/$0239,
# sent by $20:F685..$20:F6FE) for the player's current frame ($8D/$8E) and
# form ($8F/$90).  Per form: a base page and a bank (Mario $20:E061/$20:E06D,
# Luigi $20:E067/$20:E073).  Per frame: a page offset ($20:BB02; $F0+n means
# "use form n's page and bank") and six slot bytes at $20:BA5A + $20:BA3E[f],
# each an index into the word table $21:89E7 of offsets within the page.

def player_gfx(finder, spec):
    rom, n = finder.rom, len(finder.rom)
    P = lambda a: snes_to_pc(a, n)
    nf, forms = spec["frames"], spec["forms"]
    fidx, slots, pages, offs = (P(spec[k]) for k in ("fidx", "slots", "pages", "offsets"))
    finder.add(fidx, nf, "bin", "SMB3 player frame slot index", hint="SMB3_PlayerFrameSlotIndex")
    finder.add(pages, nf, "bin", "SMB3 player frame page offset", hint="SMB3_PlayerFramePageOffset")
    nslot = max(rom[fidx + f] for f in range(nf)) + 6
    finder.add(slots, nslot, "bin", "SMB3 player frame slot bytes", hint="SMB3_PlayerFrameSlotBytes")
    maxo = max(rom[slots + i] for i in range(nslot)) >> 1
    finder.add(offs, 2 * (maxo + 1), "bin", "SMB3 player tile offsets", hint="SMB3_PlayerTileOffsets")
    blocks = set()
    done = []
    for pb, bk in spec["sets"]:
        finder.add(P(pb), forms, "bin", "SMB3 player graphics base pages",
                   hint=f"SMB3_PlayerGfxPages{len(done) + 1}")
        finder.add(P(bk), forms, "bin", "SMB3 player graphics banks",
                   hint=f"SMB3_PlayerGfxBanks{len(done) + 1}")
        done.append(pb)
        base = rom[P(pb):P(pb) + forms]
        banks = rom[P(bk):P(bk) + forms]
        for x in range(forms):
            for f in range(nf):
                v = rom[pages + f]
                if v >= 0xF0:
                    page, bank = base[v - 0xF0], banks[v - 0xF0]
                else:
                    page, bank = (v + base[x]) & 0xFF, banks[x]
                for k in range(6):
                    i = rom[slots + rom[fidx + f] + k] >> 1
                    o = rom[offs + 2 * i] | rom[offs + 2 * i + 1] << 8
                    a = (page << 8) + o
                    if 0x8000 <= a and a + 0x40 <= 0x10000:
                        blocks.add((bank << 16) | a)
    # merge adjacent 64-byte blocks into runs
    run = None
    for a in sorted(blocks):
        if run and a == run[0] + run[1]:
            run[1] += 0x40
            continue
        if run:
            finder.add(P(run[0]), run[1], "gfx", "SMB3 player sprite tiles (DMA $20:F685)",
                       hint=f"SMB3_PlayerTiles_{run[0] >> 16:02X}page{run[0] >> 8 & 0xFF:02X}")
        run = [a, 0x40]
    if run:
        finder.add(P(run[0]), run[1], "gfx", "SMB3 player sprite tiles (DMA $20:F685)",
                       hint=f"SMB3_PlayerTiles_{run[0] >> 16:02X}page{run[0] >> 8 & 0xFF:02X}")
