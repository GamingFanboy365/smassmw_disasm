"""Super Mario Bros. 2 area data (module 3).

Areas are numbered per level ($0533) and area ($0534); two sets of tables give
each area a stream: base[level] + area indexes split low/high pointer tables.

Area objects (tables $11:D098 / $11:D0AD / $11:D17F, bank $11; loaded at
$12:F4F1, parsed at $12:F55F/$12:F60E with a pre-pass at $12:F720):
  4-byte header, then objects until $FF.  An object is 2 bytes; a byte with
  high nibble $F is a command: $F5 takes 3 bytes, $F0/$F1/$F6 2 bytes, the
  rest 1 byte.

Second object stream (tables $13:9E00 / $13:9E16 / $13:9EE8, bank byte at
$13:9E15; header read at $12:FCFB, walked at $13:9729):
  2-byte header, then 2-byte entries (commands $F0/$F1 also 2 bytes) until $FF.
"""

from .tracer import snes_to_pc

BANK = 0x8000


def area_length(rom, p):
    end = (p // BANK + 1) * BANK
    q = p + 4
    while q < end:
        b = rom[q]
        if b == 0xFF:
            return q + 1 - p
        if b & 0xF0 == 0xF0:
            c = b & 0x0F
            q += 3 if c == 5 else (2 if c in (0, 1, 6) else 1)
        else:
            q += 2
    return None


def second_length(rom, p):
    end = (p // BANK + 1) * BANK
    q = p + 2
    while q < end:
        if rom[q] == 0xFF:
            return q + 1 - p
        q += 2
    return None


FORMATS = {"area": area_length, "second": second_length}


def run(finder, spec):
    rom, n = finder.rom, len(finder.rom)
    P = lambda a: snes_to_pc(a, n)
    fn = FORMATS[spec["format"]]
    cnt, name = spec["count"], spec["name"]
    bank = rom[P(spec["bankbyte"])] if spec.get("bankbyte") else spec["bank"]
    finder.add(P(spec["base"]), spec["levels"], "bin", f"{name} per-level index", hint=f"{name}_FirstByLevel")
    if spec.get("bankbyte"):
        finder.add(P(spec["bankbyte"]), 1, "bin", f"{name} bank", hint=f"{name}_Bank")
    for key in ("lo", "hi"):
        finder.add(P(spec[key]), cnt, "ptrtable", f"{name} pointer table", table=True,
                   hint=f"{name}_Ptrs{key.capitalize()}")
    first = [rom[P(spec["base"]) + k] for k in range(spec["levels"])]
    seen = set()
    for i in range(cnt):
        a = bank << 16 | rom[P(spec["lo"]) + i] | rom[P(spec["hi"]) + i] << 8
        p = P(a)
        if p is None or p in seen:
            continue
        seen.add(p)
        ln = fn(rom, p)
        if ln is None:
            finder.issues.append((p, f"{name} stream {i} has no end marker"))
        lv = max((k for k in range(spec["levels"]) if first[k] <= i), key=lambda k: first[k])
        what = {"area": "Objects", "second": "Stream2"}[spec["format"]]
        finder.add(p, ln, "level", f"{name} entry {i}",
                   hint=f"SMB2_Level{lv:02X}_Area{i - first[lv]}_{what}")


# --- enemy lists -------------------------------------------------------------
# $14:E3DE: per level ($0533) two 10-byte lists (indexed by area $0534) give
# the high and low bytes of the area's enemy data, which is copied as a
# 256-byte block to RAM $1B00 and read by $12:9E2D.  The data is a run of
# pages; each page starts with its own length (1 + 2 bytes per enemy).  The
# game walks pages only up to the one it needs, so a list's length is not
# stored: each list runs to the next list's start (checked to be a whole
# number of pages), the last one to the $FF padding after it.

def run_enemies(finder, spec):
    rom, n = finder.rom, len(finder.rom)
    P = lambda a: snes_to_pc(a, n)
    bank, lv, ar, name = spec["bank"], spec["levels"], spec["areas"], spec["name"]
    for key in ("hi_lo", "hi_hi", "lo_lo", "lo_hi"):
        finder.add(P(spec[key]), lv, "ptrtable", f"{name} per-level list pointers", table=True,
                   hint=f"{name}_{dict(hi_lo='HiListPtrsLo', hi_hi='HiListPtrsHi', lo_lo='LoListPtrsLo', lo_hi='LoListPtrsHi')[key]}")
    starts = set()
    hints = {}
    for i in range(lv):
        la = bank << 16 | rom[P(spec["hi_lo"]) + i] | rom[P(spec["hi_hi"]) + i] << 8
        lb = bank << 16 | rom[P(spec["lo_lo"]) + i] | rom[P(spec["lo_hi"]) + i] << 8
        finder.add(P(la), ar, "bin", f"{name} level {i} high bytes", hint=f"SMB2_Level{i:02X}_EnemyPtrsHi")
        finder.add(P(lb), ar, "bin", f"{name} level {i} low bytes", hint=f"SMB2_Level{i:02X}_EnemyPtrsLo")
        for k in range(ar):
            s = P(bank << 16 | rom[P(la) + k] << 8 | rom[P(lb) + k])
            starts.add(s)
            hints.setdefault(s, f"SMB2_Level{i:02X}_Area{k}_Enemies")
    starts = sorted(s for s in starts if s is not None)
    for j, p in enumerate(starts):
        limit = starts[j + 1] if j + 1 < len(starts) else (p // BANK + 1) * BANK
        q = p
        while q < limit and rom[q] != 0xFF and rom[q] != 0:
            q += rom[q]
        if j + 1 < len(starts) and q != limit:
            finder.issues.append((p, f"{name} list does not end on a page boundary"))
            finder.add(p, None, "sprites", name, hint=hints[p])
        else:
            finder.add(p, q - p, "sprites", f"{name} (pages)", hint=hints[p])
