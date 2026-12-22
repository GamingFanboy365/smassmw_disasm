"""Per-byte classification of the ROM, used by the progress tracker.

Every ROM byte falls in exactly one class:

  code     decoded as an instruction by the tracer
  table    pointer table found by the tracer or declared in config
  data     declared in config (`data`, or `unused`: content shown to be unused),
           or located exactly by tools/disasm/data.py
  padding  trailing run (>= 16 bytes) of $FF at the end of a bank, or any
           run of >= 256 identical $00 / $FF bytes that nothing else covers
  probable data whose start code refers to, extent not yet known
  unknown  everything else - not yet understood

"Classified" is everything but ``unknown`` and ``probable``.  "Named" counts routines
(code labels that are called, jumped to, or declared as entry points)
whose label was given a real name in config instead of CODE_xxxxxx.
"""

from .tracer import pc_to_snes, snes_to_pc

BANK = 0x8000
PAD_MIN = 16
FILL_MIN = 256


def classify(rom, t, cfg, labels, regions=()):
    n = len(rom)
    cls = bytearray(n)   # 0 unknown 1 code 2 table 3 data 4 padding 5 probable data
    for b in t.owner:
        cls[b] = 1
    for b in t.table_bytes:
        if cls[b] == 0:
            cls[b] = 2
    for addr, (length, _k) in cfg.data.items():
        p = snes_to_pc(addr, n)
        if p is None:
            continue
        for b in range(p, min(p + length, n)):
            if cls[b] == 0:
                cls[b] = 3
    # Confirmed-unused content is understood, so it counts as data.
    for addr, length, _text in cfg.unused:
        p = snes_to_pc(addr, n)
        if p is None:
            continue
        for b in range(p, min(p + length, n)):
            if cls[b] == 0:
                cls[b] = 3
    for r in regions:
        c = 3 if r.exact else 5
        if r.exact and r.kind == "ptrtable":
            c = 2
        for b in range(r.pc, r.pc + r.length):
            if cls[b] == 0:
                cls[b] = c
    for bank in range(0, n, BANK):
        end = min(bank + BANK, n)
        p = end
        while p > bank and rom[p - 1] == 0xFF and cls[p - 1] == 0:
            p -= 1
        if end - p >= PAD_MIN:
            for b in range(p, end):
                cls[b] = 4
    # Fill: long runs of one $00/$FF byte that nothing classified covers
    # (free space before the header or a bank's data, blank tile areas).
    p = 0
    while p < n:
        if cls[p] == 0 and rom[p] in (0x00, 0xFF):
            q = p
            while q < n and cls[q] == 0 and rom[q] == rom[p] and q // BANK == p // BANK:
                q += 1
            if q - p >= FILL_MIN:
                for b in range(p, q):
                    cls[b] = 4
            p = max(q, p + 1)
        else:
            p += 1
    # How firmly the last pieces are known: data that only follows a table
    # that is read, and unused bytes that nothing was found to refer to.
    weak = {"tail": 0, "unreferenced": 0}
    for addr, (length, k) in cfg.data.items():
        if k == "tail":
            weak["tail"] += length
    for _addr, length, text in cfg.unused:
        if "no reader" in text:
            weak["unreferenced"] += length
    names = ["unknown", "code", "table", "data", "padding", "probable"]
    totals = {k: 0 for k in names}
    banks = []
    for bank in range(0, n, BANK):
        counts = {k: 0 for k in names}
        for b in range(bank, min(bank + BANK, n)):
            counts[names[cls[b]]] += 1
        for k in names:
            totals[k] += counts[k]
        banks.append({"bank": f"{bank // BANK:02X}", **counts})

    routines = set(t.callers) | {p for p in (snes_to_pc(a, n) for a in cfg.entries) if p is not None}
    for tab in t.tables.values():
        routines.update(p for p in tab.targets if p is not None)
    for st, _n in t.split_parts.values():
        routines.update(p for _s, p in st.targets if p is not None)
    routines = {p for p in routines if p in t.insns}
    named_routines = sum(1 for p in routines if p in labels.by_pc and p not in labels.auto)
    derived_routines = sum(1 for p in routines if p in labels.derived)
    for b in banks:
        bk = int(b["bank"], 16)
        rs = [p for p in routines if p >> 15 == bk]
        b["routines"] = len(rs)
        b["named"] = sum(1 for p in rs if p in labels.by_pc and p not in labels.auto)
    total_labels = len(labels.by_pc)
    named_labels = total_labels - len(labels.auto)

    classified = n - totals["unknown"] - totals["probable"]
    kinds = {}
    for r in regions:
        if r.exact:
            kinds[r.kind] = kinds.get(r.kind, 0) + r.length
    pct_class = 100.0 * classified / n
    pct_named = 100.0 * named_routines / len(routines) if routines else 0.0
    return {
        "total": n,
        "bytes": totals,
        "data_kinds": kinds,
        "weak": weak,
        "banks": banks,
        "routines": {"total": len(routines), "named": named_routines, "derived": derived_routines},
        "labels": {"total": total_labels, "named": named_labels},
        "unused_entries": len(cfg.unused),
        "_routines": sorted(routines),
        "_cls": cls,
        "percent": {
            "classified": round(pct_class, 3),
            "named": round(pct_named, 3),
            "overall": round((pct_class + pct_named) / 2, 3),
        },
    }
