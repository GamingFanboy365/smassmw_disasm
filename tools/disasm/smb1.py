"""Super Mario Bros. / Lost Levels area data (modules 1 and 2).

The area loader ($04:C041 SMB1, $0E:C3BD Lost Levels) picks an area from
two pairs of split pointer tables (low bytes, then high bytes, fixed bank):
enemy lists into $FD-$FF and area object streams into $FA-$FC.

Area objects (parser $03:A5CC, pointer step $03:A675; $0D:A3BF in Lost
Levels): a 2-byte header, then 2-byte objects until a $FD byte; an object
whose first byte has low nibble $F takes 3 bytes ($010B).
Enemy lists (parser $03:C4DA, step $03:C5F1): 2-byte records, 3 bytes when
the first byte's low nibble is $E, until $FF.
"""

from .tracer import snes_to_pc

BANK = 0x8000


def area_length(rom, p):
    end = (p // BANK + 1) * BANK
    q = p + 2
    while q < end:
        b = rom[q]
        if b == 0xFD:
            return q + 1 - p
        q += 3 if b & 0x0F == 0x0F else 2
    return None


def enemy_length(rom, p):
    end = (p // BANK + 1) * BANK
    q = p
    while q < end:
        b = rom[q]
        if b == 0xFF:
            return q + 1 - p
        q += 3 if b & 0x0F == 0x0E else 2
    return None


def run(finder, spec):
    rom, n = finder.rom, len(finder.rom)
    P = lambda a: snes_to_pc(a, n)
    cnt, bank, name = spec["count"], spec["bank"], spec["name"]
    for key in ("area_lo", "area_hi", "enemy_lo", "enemy_hi"):
        finder.add(P(spec[key]), cnt, "ptrtable", f"{name} area pointer tables", table=True)
    pre = {"LostLevels": "SMBLL"}.get(name, name)
    for key, nm in (("area_lo", "AreaDataPtrsLo"), ("area_hi", "AreaDataPtrsHi"),
                    ("enemy_lo", "EnemyDataPtrsLo"), ("enemy_hi", "EnemyDataPtrsHi")):
        finder.found[P(spec[key])].hint = f"{pre}_{nm}"
    seen = set()
    for kind, lo, hi, fn in (("level", "area_lo", "area_hi", area_length),
                             ("sprites", "enemy_lo", "enemy_hi", enemy_length)):
        for i in range(cnt):
            a = bank << 16 | rom[P(spec[lo]) + i] | rom[P(spec[hi]) + i] << 8
            p = P(a)
            if p is None or (p, kind) in seen:
                continue
            seen.add((p, kind))
            ln = fn(rom, p)
            if ln is None:
                finder.issues.append((p, f"{name} {kind} stream {i} has no end marker"))
            finder.add(p, ln, kind, f"{name} area table entry {i}",
                       hint=f"{pre}_{'Area' if kind == 'level' else 'Enemies'}{i:02X}")
