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
    finder.add(P(spec["base"]), spec["levels"], "bin", f"{name} per-level index")
    if spec.get("bankbyte"):
        finder.add(P(spec["bankbyte"]), 1, "bin", f"{name} bank")
    for key in ("lo", "hi"):
        finder.add(P(spec[key]), cnt, "ptrtable", f"{name} pointer table", table=True)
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
        finder.add(p, ln, "level", f"{name} entry {i}")
