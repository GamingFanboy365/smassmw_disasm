"""Carry names and comments from one region's config to another's.

usage: python3 -m tools.disasm.portnames [SRC DST]   (default: usa eur)

Both regions must have been disassembled first (``make disasm`` writes
``build/<region>/trace.pkl``).  Routines are matched by their instruction
sequence with ROM addresses masked out:

1. routines whose masked body is unique within their bank on both sides;
2. the callees of matched routines, paired in call order when their bodies
   agree;
3. runs of unmatched routines between two matched neighbours, when the runs
   have the same length and their bodies agree pairwise.

Two matched routines with bodies of equal length are aligned instruction by
instruction, which also maps their branch targets and data references.  Every
hand-written ``name`` / ``code`` / ``data`` name and every ``comment`` of the
source region whose address maps across, and that the destination's own
config does not already name or comment, is written to
``config/<dst>/90_ported_from_<src>.cfg``.  That file is generated: edit the
source region's config (or override in the destination's) instead.
"""

import glob
import os
import pickle
import re
import sys

from . import config
from .opcodes import REL8, REL16, ABS, ABSX, ABSY, ABSIND, ABSINDX, ABSINDL, ABSL, ABSLX, IMM_M, IMM_X
from .tracer import pc_to_snes, snes_to_pc

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
STOP = {"RTS", "RTL", "RTI", "BRA", "BRL", "JMP", "JML", "STP"}
CALLS = {"JSR", "JSL"}


def _is_rom(addr):
    bank, lo = addr >> 16, addr & 0xFFFF
    b = bank & 0x7F
    if b in (0x7E, 0x7F):
        return False
    return lo >= 0x8000 or 0x40 <= b < 0x7E


class Side:
    def __init__(self, region):
        with open(os.path.join(ROOT, "build", region, "trace.pkl"), "rb") as fh:
            d = pickle.load(fh)
        self.t = d["tracer"]
        self.routines = set(d["routines"])
        self.dom = self.routines
        self.region = region
        self.bodies = {}
        for r in self.routines:
            self.bodies[r] = self._body(r)

    def _body(self, entry, limit=600):
        t = self.t
        seen, todo = set(), [entry]
        while todo and len(seen) < limit:
            pc = todo.pop()
            while pc in t.insns and pc not in seen:
                if pc != entry and pc in self.routines:
                    break           # tail call / fall into another routine
                seen.add(pc)
                ins = t.insns[pc]
                if ins.target is not None and ins.mnem not in CALLS and (ins.target >> 15) == (pc >> 15):
                    todo.append(ins.target)
                if ins.mnem in STOP:
                    break
                pc += ins.size
        return sorted(seen)

    def token(self, pc, loose=False):
        ins = self.t.insns[pc]
        mode = ins.mode
        if mode in (REL8, REL16):
            op = "B"
        elif ins.target is not None or ins.dataref is not None:
            op = "R"
        elif mode in (ABS, ABSX, ABSY, ABSIND, ABSINDX, ABSINDL) and ins.operand >= 0x8000:
            op = "R"
        elif mode in (ABSL, ABSLX) and _is_rom(ins.operand):
            op = "R"
        elif loose and mode in (IMM_M, IMM_X):
            op = "I"
        else:
            op = ins.operand
        return (ins.op, op)

    def fp(self, r, loose=False):
        return tuple(self.token(p, loose) for p in self.bodies[r])

    def calls(self, r):
        out = []
        for p in self.bodies[r]:
            ins = self.t.insns[p]
            if ins.target is not None and (ins.mnem in CALLS or ins.target in self.routines):
                out.append(ins.target)
        return out


def match(a, b, bmap=None, wide=False):
    """``bmap`` maps source banks to destination banks; with ``wide`` a
    unique body may match anywhere among the mapped banks."""
    bmap = bmap or {}
    if wide:
        ka_bank = lambda bk: 0
        kb_bank = lambda bk: 0
    else:
        ka_bank = lambda bk: bmap.get(bk, bk)
        kb_bank = lambda bk: bk
    m = {}
    used = set()

    def add(x, y):
        if x in m or y in used:
            return False
        m[x] = y
        used.add(y)
        return True

    # 1. unique strict fingerprints per bank
    for loose in (False, True):
        ka, kb = {}, {}
        for r in a.dom:
            if r not in m:
                ka.setdefault((ka_bank(r >> 15), a.fp(r, loose)), []).append(r)
        for r in b.dom:
            if r not in used:
                kb.setdefault((kb_bank(r >> 15), b.fp(r, loose)), []).append(r)
        for k, xs in ka.items():
            ys = kb.get(k)
            if len(xs) == 1 and ys and len(ys) == 1 and len(k[1]) >= (3 if not loose else 6):
                add(xs[0], ys[0])
    changed = True
    while changed:
        changed = False
        # 2. callees in call order
        for x, y in list(m.items()):
            ca, cb = a.calls(x), b.calls(y)
            if len(ca) != len(cb):
                continue
            for cx, cy in zip(ca, cb):
                if cx in a.dom and cy in b.dom and cx not in m and cy not in used \
                        and a.fp(cx, True) == b.fp(cy, True):
                    changed |= add(cx, cy)
        # 3. equal-length runs between matched neighbours
        for bank in {r >> 15 for r in a.dom}:
            xs = sorted(r for r in a.dom if r >> 15 == bank)
            anchors = [x for x in xs if x in m]
            for lo, hi in zip([None] + anchors, anchors + [None]):
                ra = [x for x in xs if (lo is None or x > lo) and (hi is None or x < hi) and x not in m]
                if not ra:
                    continue
                ylo = m[lo] if lo is not None else None
                yhi = m[hi] if hi is not None else None
                if (ylo is not None and yhi is not None and ylo > yhi):
                    continue
                rb = sorted(y for y in b.dom if y >> 15 == (ylo if ylo is not None else yhi if yhi is not None else -1) >> 15
                            and (ylo is None or y > ylo) and (yhi is None or y < yhi) and y not in used)
                if len(ra) == len(rb) and all(a.fp(x, True) == b.fp(y, True) for x, y in zip(ra, rb)):
                    for x, y in zip(ra, rb):
                        changed |= add(x, y)
    return m


def pcmap(a, b, m):
    """Instruction-level map from routine matches."""
    out = {}
    for x, y in m.items():
        ba, bb = a.bodies[x], b.bodies[y]
        if len(ba) != len(bb):
            out[x] = y
            continue
        for p, q in zip(ba, bb):
            out.setdefault(p, q)
            ia, ib = a.t.insns[p], b.t.insns[q]
            if ia.mnem in CALLS:
                out.setdefault(p + ia.size, q + ib.size)
            for u, v in ((ia.target, ib.target), (ia.dataref, ib.dataref)):
                if u is not None and v is not None:
                    out.setdefault(u, v)
    return out


def own_config(region, skip):
    paths = [p for p in sorted(glob.glob(os.path.join(ROOT, "config", region, "*.cfg")))
             if os.path.basename(p) != skip]
    return config.load(paths)


def main(argv=None):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("src", nargs="?", default="usa")
    ap.add_argument("dst", nargs="?", default="eur")
    ap.add_argument("--banks", help="within one region: SRC:DST bank pairs, e.g. 03:0D,04:0E")
    ap.add_argument("--rename", help="OLD:NEW name prefix, e.g. SMB1_:LL_")
    ap.add_argument("--out", help="output file name in config/<dst>/")
    args = ap.parse_args(argv)
    src, dst = args.src, args.dst
    outname = args.out or f"90_ported_from_{src}.cfg"
    a, b = Side(src), Side(dst)
    bmap = {}
    if args.banks:
        for pair in args.banks.split(","):
            x, y = pair.split(":")
            bmap[int(x, 16)] = int(y, 16)
        a.dom = {r for r in a.routines if r >> 15 in bmap}
        b.dom = {r for r in b.routines if r >> 15 in set(bmap.values())}
    old_pfx, new_pfx = (args.rename.split(":") if args.rename else ("", ""))

    def rename(name):
        if not args.rename:
            return name
        return new_pfx + name[len(old_pfx):] if name.startswith(old_pfx) else new_pfx + name

    m = match(a, b, bmap, wide=bool(bmap))
    pm = pcmap(a, b, m)
    scfg = own_config(src, outname if src == dst else f"90_ported_from_{dst}.cfg")
    dcfg = own_config(dst, outname)
    na = a.t.n
    inside = (lambda addr: (snes_to_pc(addr, na) or 0) >> 15 in bmap) if bmap else (lambda addr: True)
    lines, ported, missing = [], 0, []
    taken = set(dcfg.names.values())
    named_at = set()   # one ported name per destination address
    for addr in sorted(set(scfg.names) | set(scfg.comments)):
        if not inside(addr):
            continue
        p = snes_to_pc(addr, na)
        q = pm.get(p)
        if q is None:
            missing.append(addr)
            continue
        qa = pc_to_snes(q)
        new = rename(scfg.names[addr]) if addr in scfg.names else None
        if new and qa not in dcfg.names and new not in taken and qa not in named_at:
            eol = scfg.eol.get(addr)
            lines.append(f"name {qa >> 16:02X}:{qa & 0xFFFF:04X} {new}" + (f"   ; {eol}" if eol else ""))
            taken.add(new)
            named_at.add(qa)
            ported += 1
        if addr in scfg.comments and qa not in dcfg.comments:
            for c in scfg.comments[addr]:
                lines.append(f"comment {qa >> 16:02X}:{qa & 0xFFFF:04X} {c}")
    # Jump tables sized by hand carry over when the instruction that reads
    # them is aligned (the size is a property of the code, not the region).
    for addr, (count, size, m_, x_) in sorted(scfg.ptrs.items()):
        if not inside(addr):
            continue
        q = pm.get(snes_to_pc(addr, na))
        if q is None:
            continue
        qa = pc_to_snes(q)
        if qa not in dcfg.ptrs:
            lines.append(f"ptrs {qa >> 16:02X}:{qa & 0xFFFF:04X} {count} size={size}")
    dtabs = {t[0] for t in dcfg.tablenames}
    for addr, prefix, first in scfg.tablenames:
        if not inside(addr):
            continue
        q = pm.get(snes_to_pc(addr, na))
        if q is None:
            missing.append(addr)
            continue
        qa = pc_to_snes(q)
        if qa not in dtabs:
            lines.append(f"tablenames {qa >> 16:02X}:{qa & 0xFFFF:04X} {rename(prefix)}"
                         + (f" first={first:X}" if first else ""))
    cmd = " ".join(["python3 -m tools.disasm.portnames"] + (argv if argv is not None else sys.argv[1:]))
    path = os.path.join(ROOT, "config", dst, outname)
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(f"# GENERATED by `{cmd}`: do not edit.\n"
                 f"# Names and comments from config/{src}/ carried to the matching code"
                 + (f" (banks {args.banks})" if args.banks else "") + ".\n"
                 f"# {len(m)} of {len(a.dom)} source routines matched.\n"
                 f"# To change one, edit the source; to override, name it in another config/{dst}/ file.\n\n")
        fh.write("\n".join(lines) + "\n")
    print(f"{src}->{dst}{' ' + args.banks if args.banks else ''}: matched {len(m)}/{len(a.dom)} routines "
          f"({len(b.dom)} on the other side); ported {ported} names; "
          f"{len(missing)} source entries not mapped")
    if missing:
        print("  not mapped:", " ".join(f"${x:06X}" for x in missing[:40]))


if __name__ == "__main__":
    main()
