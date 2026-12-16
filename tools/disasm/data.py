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


def _val(v):
    return v if isinstance(v, int) else None


class DataFinder:
    def __init__(self, rom, t, cfg):
        self.rom, self.t, self.cfg = rom, t, cfg
        self.n = len(rom)
        self.found = {}        # pc -> Region (exact or start-only, length may be None)
        self.issues = []
        # Known boundaries: anything code refers to, plus code itself.
        self.starts = set(t.datarefs) | set(t.tables) | set(t.split_parts)
        self.busy = set(t.owner) | t.table_bytes

    # ------------------------------------------------------------------
    def add(self, pc, length, kind, origin, table=False):
        if pc is None or pc >= self.n:
            return
        if length is not None:
            end = min(pc + length, (pc // BANK + 1) * BANK)
            if end - pc != length:
                self.issues.append((pc, f"{kind} region from {origin} would cross a bank; clipped"))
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

    def enumerate_pointers(self, lo, hi, bank, origin):
        """Resolve a pointer whose bytes are ints or ("t", base, off).
        Returns a list of SNES addresses (one per table entry)."""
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
            arrays = [(addr[0], stride)]
            if addr[2] is not None and stride == 2:
                arrays.append((addr[2], 1))
        else:
            stride = 1
            arrays = [(a, 1) for a in addr if a is not None]

        def where(i, j):
            if word and (j < 2 or stride == 3):
                return addr[0] + i * stride + j
            return addr[j] + i

        count = MAX_TABLE
        for a, s in arrays:
            p = snes_to_pc(a, self.n)
            if p is None:
                return []
            count = min(count, self.capacity(p) // s)
        out = []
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
            if (ptr & 0xFFFF) < 0x8000 or snes_to_pc(ptr, self.n) is None:
                break
            out.append(ptr)
        for a, s in arrays:
            if out:
                self.add(snes_to_pc(a, self.n), len(out) * s, "ptrtable", origin, table=True)
        return out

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
            for ptr in self.enumerate_pointers(*d["src"], origin):
                self.add(snes_to_pc(ptr, self.n), length, kind, origin)
        # 2. datacall routines
        dc = {snes_to_pc(a, self.n): v for a, v in cfg.datacalls.items()}
        for cpc, arglist in t.callargs.items():
            ins = t.insns[cpc]
            if ins.target not in dc:
                continue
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

    def _datacall(self, cpc, rule, dp):
        src, ln, kind = rule
        origin = f"call at ${pc_to_snes(cpc):06X}"
        length = None
        if isinstance(ln, tuple):
            length = ln[1]
        elif ln is not None and isinstance(dp.get(ln), int) and isinstance(dp.get(ln + 1), int):
            length = dp[ln] | dp[ln + 1] << 8
        for ptr in self.enumerate_pointers(dp.get(src), dp.get(src + 1), dp.get(src + 2), origin):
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
                if prev.pc + prev.length > r.pc + r.length:
                    # r is nested inside prev: keep prev, note the label
                    prev.origins.append(f"contains ${pc_to_snes(r.pc):06X} ({r.kind})")
                    continue
                prev.length = r.pc - prev.pc
            out.append(r)
        return [r for r in out if r.length > 0]
