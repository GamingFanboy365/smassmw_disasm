"""Locate data in the ROM from how the traced code uses it.

Sources, strongest first:

1. DMA transfers whose source and length the tracer saw being written to
   the DMA registers (kind from the B-bus target: VRAM -> gfx,
   CGRAM -> palette, OAM -> oam, WRAM -> bin).
2. Calls to routines declared with ``datacall`` in config: the pointer
   (and length) passed in direct page.
3. Pointers that 1. or 2. loaded from tables: the tables are enumerated,
   giving one data block per entry.
4. ``spc`` data: the SPC700 upload format ([len][dest][bytes]..., ending
   with a zero length) is parsed to get the exact size.
5. Plain data references by code (``LDA table,x`` etc.): start known,
   extent runs to the next known boundary ("guessed" extent).

Every region records where its knowledge came from.
"""

import re
from dataclasses import dataclass, field

from .tracer import snes_to_pc, pc_to_snes

BANK = 0x8000
DMA_KINDS = {0x18: "gfx", 0x19: "gfx", 0x22: "palette", 0x04: "oam", 0x80: "bin"}
MAX_TABLE = 256


@dataclass
class Region:
    pc: int
    length: int          # bytes
    kind: str
    exact: bool          # False when only the start was known
    origins: list = field(default_factory=list)   # human-readable provenance
    table: bool = False  # region is itself a pointer table
    hint: str = None     # label name from its place in a pointer table (first one wins)


def _val(v):
    return v if isinstance(v, int) else None


class DataFinder:
    def __init__(self, rom, t, cfg):
        self.rom, self.t, self.cfg = rom, t, cfg
        self.n = len(rom)
        self.site = None       # code address whose RAM inputs are being resolved
        self.found = {}        # pc -> Region (exact or start-only, length may be None)
        self.issues = []
        # Known boundaries: anything code refers to, plus code itself.
        self.starts = set(t.datarefs) | set(t.tables) | set(t.split_parts)
        self.busy = set(t.owner) | t.table_bytes
        # Which game module(s) each bank belongs to, from the config's
        # "region ... Module N ..." headings (bank $00 etc.: module 0, the
        # shell).  RAM variables are only matched within one module.
        self.bank_mod = {}
        for start, end, name in (cfg.regions if cfg is not None else ()):
            mods = {int(x) for x in re.findall(r"[Mm]odule (\d)", name)}
            if mods:
                for b in range((start >> 16) & 0x7F, ((end >> 16) & 0x7F) + 1):
                    self.bank_mod.setdefault(b, set()).update(mods)

    def _mods(self, pc):
        return self.bank_mod.get(pc >> 15, {0})

    def _same_module(self, site, pc):
        return site is None or pc is None or bool(self._mods(site) & self._mods(pc))

    # ------------------------------------------------------------------
    def add(self, pc, length, kind, origin, table=False, hint=None):
        if pc is None or pc >= self.n:
            return
        if length is not None:
            end = min(pc + length, (pc // BANK + 1) * BANK)
            if end - pc != length:
                self.issues.append((pc, f"{kind} region from {origin} runs past the end of the bank; DMA wraps to $0000 of the same bank (low RAM mirror in banks $00-$3F), so the ROM part is clipped here"))
            length = end - pc
            if any(b in self.busy for b in range(pc, end)):
                self.issues.append((pc, f"{kind} region from {origin} overlaps code; dropped"))
                return
        r = self.found.get(pc)
        if r is None:
            self.found[pc] = Region(pc, length, kind, length is not None, [origin], table)
        else:
            if origin not in r.origins:
                r.origins.append(origin)
            if length is not None and (r.length is None or length > r.length):
                r.length, r.exact = length, True
            if r.kind in ("data", "bin") and kind not in ("data", "bin"):
                r.kind = kind
            r.table = r.table or table
        r = self.found[pc]
        r.hint = r.hint or hint
        self.starts.add(pc)

    def add_spanning(self, pc, length, kind, origin):
        """Add a region that may continue into following banks."""
        while length > 0:
            chunk = min(length, (pc // BANK + 1) * BANK - pc)
            self.add(pc, chunk, kind, origin)
            pc += chunk
            length -= chunk
            origin = origin if "continued" in origin else origin + " (continued)"

    # ------------------------------------------------------------------
    def capacity(self, pc):
        """Bytes from pc to the next known boundary in its bank."""
        end = (pc // BANK + 1) * BANK
        p = pc + 1
        while p < end and p not in self.starts and p not in self.busy:
            p += 1
        return p - pc

    NEAR = 0x80     # stores feeding one pointer sit this close together

    def _ram_values(self, addr):
        """{(byte value, store pc)} seen stored at RAM ``addr`` within the
        current site's module."""
        out = set()
        ramw = self.t.ramw
        for vals, pc in ramw.get(addr, ()):
            if self._same_module(self.site, pc):
                out.add((vals[0], pc))
        for vals, pc in ramw.get(addr - 1, ()):
            if len(vals) > 1 and self._same_module(self.site, pc):
                out.add((vals[1], pc))
        return {(v, pc) for v, pc in out
                if v is not None and not (isinstance(v, tuple) and v[0] == "r")}

    def _pair_cands(self, lo, hi):
        """[((lo value, pc), (hi value, pc))] for a 16-bit value whose
        bytes may come from RAM."""
        if isinstance(lo, tuple) and lo[0] == "r" and hi == ("r", lo[1] + 1):
            pairs = []
            for vals, pc in self.t.ramw.get(lo[1], ()):
                if not self._same_module(self.site, pc):
                    continue
                if len(vals) > 1:
                    pairs.append(((vals[0], pc), (vals[1], pc)))
                else:
                    pairs += [((vals[0], pc), h) for h in self._ram_values(lo[1] + 1)]
            return pairs
        ca = sorted(self._ram_values(lo[1]), key=repr) if isinstance(lo, tuple) and lo[0] == "r" else [(lo, None)]
        cb = sorted(self._ram_values(hi[1]), key=repr) if isinstance(hi, tuple) and hi[0] == "r" else [(hi, None)]
        return [(a, b) for a in ca for b in cb]

    def expand(self, parts, cap=64, length=None):
        """Replace ("r", addr) parts of a pointer by values stored to that
        RAM variable.  Values for different parts are only combined when
        the stores are close together in the same bank (one routine
        setting up one pointer); a 16-bit store fills a low/high pair.
        With ``length`` (two parts), each combination also carries the
        length bytes stored nearest to the pointer's low byte."""
        parts = list(parts)
        bank = parts[2]
        cands = [None, None,
                 sorted(self._ram_values(bank[1]), key=repr)
                 if isinstance(bank, tuple) and bank[0] == "r" else [(bank, None)]]
        heads = self._pair_cands(parts[0], parts[1])
        lcands = self._pair_cands(*length) if length is not None else [((None, None), (None, None))]

        def near(pcs):
            pcs = [p for p in pcs if p is not None]
            return all((a >> 15) == (pcs[0] >> 15) and abs(a - pcs[0]) <= self.NEAR for a in pcs)

        def dist(x, y):
            if x is None or y is None:
                return 0
            return abs(x - y) if (x >> 15) == (y >> 15) else 1 << 30

        out = []
        for a, b in heads:
            if not near([a[1], b[1]]):
                continue
            # The bank byte comes from the closest store to the low byte's
            # (a routine may set up several pointers back to back).
            ok = [c for c in cands[2] if near([a[1], c[1]])]
            if not ok:
                continue
            best = min(dist(a[1], c[1]) for c in ok)
            lok = [l for l in lcands if near([a[1], l[0][1], l[1][1]])]
            lbest = min((dist(a[1], l[0][1]) for l in lok), default=None)
            lens = [(l[0][0], l[1][0]) for l in lok if dist(a[1], l[0][1]) == lbest] or [(None, None)]
            for c in ok:
                if dist(a[1], c[1]) != best:
                    continue
                combo = [a[0], b[0], c[0]]
                if any(v is None or (isinstance(v, tuple) and v[0] == "r") for v in combo):
                    continue
                for ll in lens:
                    full = combo + list(ll) if length is not None else combo
                    if full not in out:
                        out.append(full)
                    if len(out) >= cap:
                        return out
        return out

    def _lengths(self, src, ln, count):
        """Per-entry lengths when a DMA length comes from a word table read
        with the same index as the source pointer's word table."""
        if len(ln) < 2 or count == 0:
            return None
        a, b = ln
        if isinstance(a, int) and isinstance(b, int):
            return [(b << 8 | a) or 0x10000] * count
        lo = src[0]
        if not (isinstance(a, tuple) and a[0] == "t" and b == ("t", a[1], a[2] + 1)
                and isinstance(lo, tuple) and lo[0] == "t"):
            return None
        stride = 3 if src[2] == ("t", lo[1], lo[2] + 2) else 2
        out = []
        for i in range(count):
            p = snes_to_pc(a[1] + a[2] + i * stride, self.n)
            if p is None:
                return None
            out.append((self.rom[p] | self.rom[p + 1] << 8) or 0x10000)
        return out

    def enumerate_pointers(self, lo, hi, bank, origin):
        """Resolve a pointer whose bytes are ints, ("t", base, off) or
        ("r", addr).  Returns a list of SNES addresses (one per table
        entry)."""
        if any(isinstance(p, tuple) and p[0] == "r" for p in (lo, hi, bank)):
            out = []
            for combo in self.expand((lo, hi, bank)):
                out.extend(self.enumerate_pointers(*combo, origin))
            return out
        parts = [lo, hi, bank]
        if all(isinstance(p, int) for p in parts):
            ptr = (bank << 16) | (hi << 8) | lo
            return [ptr] if snes_to_pc(ptr, self.n) is not None else []
        if any(p is None for p in parts):
            return []
        # Address of the byte for entry 0 of each table-sourced part.
        addr = [None if isinstance(p, int) else p[1] + p[2] for p in parts]
        word = addr[0] is not None and addr[1] == addr[0] + 1
        if word:
            stride = 3 if addr[2] == addr[0] + 2 else 2
            if addr[2] is not None and stride == 2:
                # A separate bank array is read either with the same index
                # (stride 2) or a byte index (stride 1): keep the reading
                # that gives the longer run of valid pointers (ties: 1).
                best = max((self._enum(parts, addr, word, stride, bs) for bs in (1, 2)),
                           key=lambda r: sum(p is not None for p in r[0]))
                return self._commit(best, origin)
            return self._commit(self._enum(parts, addr, word, stride, 1), origin)
        return self._commit(self._enum(parts, addr, False, 1, 1), origin)

    def _commit(self, res, origin):
        out, arrays = res
        for a, s in arrays:
            if out:
                self.add(snes_to_pc(a, self.n), len(out) * s, "ptrtable", origin, table=True)
        return out      # may contain None for null entries

    def _enum(self, parts, addr, word, stride, bstride):
        if word:
            arrays = [(addr[0], stride)]
            if addr[2] is not None and stride == 2:
                arrays.append((addr[2], bstride))
        else:
            arrays = [(a, 1) for a in addr if a is not None]

        def where(i, j):
            if word and (j < 2 or stride == 3):
                return addr[0] + i * stride + j
            return addr[j] + i * (bstride if word else 1)

        count = MAX_TABLE
        for a, s in arrays:
            p = snes_to_pc(a, self.n)
            if p is None:
                return [], arrays
            count = min(count, self.capacity(p) // s)
        # Parallel byte arrays whose spacing is a multiple of the entry
        # count are bounded by each other: trust the count and skip
        # unused/invalid entries instead of stopping at the first one.
        starts = sorted(a for a, _ in arrays)
        bounded = (not word and len(starts) >= 2 and 0 < count < MAX_TABLE and
                   all((b - a) % count == 0 for a, b in zip(starts, starts[1:])))
        out = []
        nulls = 0
        for i in range(count):
            b = []
            for j, part in enumerate(parts):
                if isinstance(part, int):
                    b.append(part)
                    continue
                p = snes_to_pc(where(i, j), self.n)
                if p is None:
                    break
                b.append(self.rom[p])
            if len(b) < 3:
                break
            ptr = (b[2] << 16) | (b[1] << 8) | b[0]
            if (ptr & 0xFFFF) == 0 and nulls < 2:
                nulls += 1          # null entry (unused slot): keep the index
                out.append(None)
                continue
            tpc = snes_to_pc(ptr, self.n)
            if (ptr & 0xFFFF) < 0x8000 or tpc is None or tpc in self.t.owner:
                if bounded:
                    out.append(None)
                    continue
                break               # not ROM data (pointers never aim at code)
            nulls = 0
            out.append(ptr)
        while out and out[-1] is None:
            out.pop()
        return out, arrays

    # ------------------------------------------------------------------
    def lz_length(self, pc, little=False):
        """Size of a compressed stream in the format decoded by SMW's
        routine at $30:B8EE (and identical decoders elsewhere).

        Header byte: $FF ends the stream.  Bits 7-5 = command, bits 4-0 =
        length-1; command 7 means "extended": command = bits 4-2, length-1 =
        (bits 1-0 << 8) | next byte.  Commands: 0 copy N literal bytes,
        1 repeat one byte, 2 repeat a byte pair, 3 incrementing byte,
        4-6 copy N bytes from an absolute output offset (2 bytes, big
        endian; little-endian when ``little`` is set, as in the European
        decoder at $30:B8CE, which has one extra XBA).  The reader continues at the next bank's $8000 after
        $FFFF.  Returns (compressed size, output size) or None if the
        stream is malformed."""
        p, out = pc, 0
        limit = self.n
        while True:
            if p >= limit:
                return None
            h = self.rom[p]
            p += 1
            if h == 0xFF:
                return p - pc, out
            cmd = h >> 5
            if cmd == 7:
                cmd = (h >> 2) & 7
                if p >= limit:
                    return None
                ln = (((h & 3) << 8) | self.rom[p]) + 1
                p += 1
                if cmd == 7:
                    return None
            else:
                ln = (h & 0x1F) + 1
            if cmd == 0:
                p += ln
            elif cmd in (1, 3):
                p += 1
            elif cmd == 2:
                p += 2
            else:
                if p + 2 > limit:
                    return None
                off = (self.rom[p] << 8) | self.rom[p + 1]
                if little:
                    off = ((off & 0xFF) << 8) | (off >> 8)
                p += 2
                if off >= out:
                    return None
            out += ln
            if out > 0x10000:
                return None

    def spc_length(self, pc):
        p, blocks = pc, 0
        end = (pc // BANK + 1) * BANK
        while p + 4 <= end:
            ln = self.rom[p] | (self.rom[p + 1] << 8)
            dst = self.rom[p + 2] | (self.rom[p + 3] << 8)
            if ln == 0:
                return p + 4 - pc if blocks else None
            if dst + ln > 0x10000 or p + 4 + ln > end:
                return None
            p += 4 + ln
            blocks += 1
        return None

    # ------------------------------------------------------------------
    def run(self):
        t, cfg = self.t, self.cfg
        # 1. DMA records
        for d in t.dmas:
            kind = DMA_KINDS.get(_val(d["breg"]), "bin")
            origin = f"DMA at ${pc_to_snes(d['pc']):06X}"
            ln = d["len"]
            length = None
            if isinstance(ln[0], int) and isinstance(ln[1], int):
                length = (ln[1] << 8 | ln[0]) or 0x10000
            ctrl = _val(d["ctrl"])
            if ctrl is not None and ctrl & 0x80:
                continue          # B-bus -> A-bus: not a ROM read
            if ctrl is not None and ctrl & 0x08:
                length = 1        # fixed source address: a single fill byte
            self.site = d["pc"]
            if any(isinstance(p, tuple) and p[0] == "r" for p in d["src"]):
                combos = self.expand(d["src"], length=ln)
            else:
                combos = [list(d["src"]) + list(ln)]
            for combo in combos:
                ptrs = self.enumerate_pointers(*combo[:3], origin)
                lens = self._lengths(combo[:3], combo[3:], len(ptrs))
                for i, ptr in enumerate(ptrs):
                    if ptr is None:
                        continue
                    n = length
                    if n is None and lens is not None:
                        n = lens[i]
                    self.add(snes_to_pc(ptr, self.n), n, kind, origin)
        # 1b. MVN/MVP block moves out of ROM
        for mv in getattr(t, "moves", ()):
            src, ln = mv["src"], mv["len"]
            if src[2] in (0x7E, 0x7F) or not all(isinstance(v, int) for v in ln):
                continue
            count = (ln[1] << 8 | ln[0]) + 1
            self.site = mv["pc"]
            origin = f"{'MVP' if mv['mvp'] else 'MVN'} at ${pc_to_snes(mv['pc']):06X}"
            for ptr in self.enumerate_pointers(*src, origin):
                if ptr is None:
                    continue
                start = ptr - count + 1 if mv["mvp"] else ptr
                self.add(snes_to_pc(start, self.n), count, "bin", origin)
        # 1c. declared tables of data pointers
        for addr, spec in sorted(cfg.dataptrs.items() if cfg is not None else ()):
            self._dataptrs(addr, spec)
        # 1d. Super Mario Bros. 3 world-map level tables
        if cfg is not None and cfg.smb3levels:
            from .smb3 import SMB3Levels
            for spec in cfg.smb3levels:
                SMB3Levels(self, spec).run()
        if cfg is not None and cfg.smb3playergfx:
            from .smb3 import player_gfx
            for spec in cfg.smb3playergfx:
                player_gfx(self, spec)
        # 1e. Super Mario Bros. / Lost Levels area tables
        if cfg is not None and cfg.smb1levels:
            from . import smb1
            for spec in cfg.smb1levels:
                smb1.run(self, spec)
        # 1f. Super Mario Bros. 2 area tables
        if cfg is not None and cfg.smb2levels:
            from . import smb2
            for spec in cfg.smb2levels:
                smb2.run(self, spec)
        if cfg is not None and cfg.smb2enemies:
            from . import smb2
            for spec in cfg.smb2enemies:
                smb2.run_enemies(self, spec)
        # 2. datacall routines
        dc = {snes_to_pc(a, self.n): v for a, v in cfg.datacalls.items()}
        for cpc, arglist in t.callargs.items():
            ins = t.insns[cpc]
            if ins.target not in dc:
                continue
            self.site = cpc
            for args in arglist:
                self._datacall(cpc, dc[ins.target], args["dp"])
        # 5. plain data references (start only)
        self._datarefs()
        # Resolve extents of start-only regions.
        for r in sorted(self.found.values(), key=lambda r: r.pc):
            if r.length is None:
                r.length = self.capacity(r.pc)
                r.exact = False
        return self.regions()

    def stream_length(self, pc, hdr, rec, term):
        """Length of hdr header bytes plus rec-byte records ended by a
        record whose first byte is term (the terminator byte counts)."""
        end = (pc // BANK + 1) * BANK
        p = pc + hdr
        while p < end:
            if self.rom[p] == term:
                return p + 1 - pc
            p += rec
        return None

    def smw_layer1_length(self, pc):
        """Size of an SMW layer 1 object stream (parser at $35:85FF):
        a 5-byte header, then 3-byte objects until a $FF byte.  The object
        number is (byte1 >> 4) | ((byte0 & $60) >> 1); number 0 is an
        extended object picked by byte 2, and extended object 0 (handled at
        $2C:A512) reads one more byte."""
        end = (pc // BANK + 1) * BANK
        p = pc + 5
        while p + 2 < end:
            b0 = self.rom[p]
            if b0 == 0xFF:
                return p + 1 - pc
            b1, b2 = self.rom[p + 1], self.rom[p + 2]
            num = (b1 >> 4) | ((b0 & 0x60) >> 1)
            p += 4 if (num == 0 and b2 == 0) else 3
        return None

    def _dataptrs(self, addr, spec):
        tpc = snes_to_pc(addr, self.n)
        if tpc is None:
            return
        size, count = spec["size"], spec["count"]
        origin = f"table ${addr:06X}"
        self.add(tpc, size * count, "ptrtable", origin, table=True)
        for i in range(count):
            e = tpc + i * size
            ptr = self.rom[e] | self.rom[e + 1] << 8
            ptr |= (self.rom[e + 2] if size == 3 else spec["bank"]) << 16
            p = snes_to_pc(ptr, self.n)
            if p is None or (ptr & 0xFFFF) < 0x8000:
                continue
            length = None
            if spec.get("format") == "smw_layer1":
                length = self.smw_layer1_length(p)
                if length is None:
                    self.issues.append((p, f"{origin} entry {i}: no terminator before the bank end"))
                    continue
            elif spec["rec"]:
                length = self.stream_length(p, spec["hdr"], spec["rec"], spec["term"])
                if length is None:
                    self.issues.append((p, f"{origin} entry {i}: no terminator before the bank end"))
                    continue
            self.add(p, length, spec["kind"], origin,
                     hint=spec["names"] % i if spec.get("names") else None)

    def _datacall(self, cpc, rule, dp):
        src, ln, kind = rule
        origin = f"call at ${pc_to_snes(cpc):06X}"
        length = None
        if isinstance(ln, tuple):
            length = ln[1]
        elif ln is not None and isinstance(dp.get(ln), int) and isinstance(dp.get(ln + 1), int):
            length = dp[ln] | dp[ln + 1] << 8
        for ptr in self.enumerate_pointers(dp.get(src), dp.get(src + 1), dp.get(src + 2), origin):
            if ptr is None:
                continue
            p = snes_to_pc(ptr, self.n)
            if kind == "spc":
                sl = self.spc_length(p)
                if sl is None:
                    self.issues.append((p, f"{origin}: not a valid SPC upload stream"))
                    continue
                self.add(p, sl, kind, origin)
            elif kind in ("lz", "lzle"):
                res = self.lz_length(p, kind == "lzle")
                if res is None:
                    self.issues.append((p, f"{origin}: not a valid compressed stream"))
                    continue
                self.add_spanning(p, res[0], "lz", origin + f" (unpacks to {res[1]} bytes)")
            else:
                self.add(p, length, kind, origin)

    def _datarefs(self):
        for p, refs in self.t.datarefs.items():
            if p in self.busy:
                continue
            r = min(refs)
            self.add(p, None, "data", f"read at ${pc_to_snes(r):06X}")

    def regions(self):
        """Non-overlapping regions sorted by address; later starts win."""
        out = []
        for r in sorted(self.found.values(), key=lambda r: r.pc):
            if out and out[-1].pc + out[-1].length > r.pc:
                prev = out[-1]
                if prev.pc + prev.length > r.pc + r.length or (prev.exact and not r.exact):
                    # r is nested inside prev: keep prev, note the label
                    prev.origins.append(f"contains ${pc_to_snes(r.pc):06X} ({r.kind})")
                    continue
                prev.length = r.pc - prev.pc
            out.append(r)
        return [r for r in out if r.length > 0]
