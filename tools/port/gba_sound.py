"""Sound data for the GBA build: the uploads to the sound CPU and their samples, made from the user's ROM.

Used by tools.port.gba.  It writes, into the build folder:

* `sound.bin`: every block that the games upload (programs, songs, effects), as it is in the ROM,
  and the samples decoded to 8 bits.  Between two values of a sample it holds what the sound chip's
  interpolation makes of them at 3 more places, so the GBA only has to pick the nearest one.
* `sound_labels.h`: the addresses of the sound programs' tables, from the disassembly in src/spc/.

Both contain parts of the game: they are build products, never committed.
"""

import glob
import os
import re
import struct

import numpy as np

from tools.port.compare import ROOT

# Where the uploads start (docs/sound.md); the first is split over two banks.
UPLOADS = {"boot": 0x07FC00, "menu": 0x0B8000, "smb1": 0x1F8000, "smb2": 0x1FC000, "smb3_level": 0x0C8000,
           "smb3_map": 0x07C000, "smw": 0x4E8000, "smw_samples": 0x4F8000, "smw_level": 0x4EAF0E, "smw_ending": 0x33E400}
PARTS = 4                       # places per value of a sample
SPARE = 1280                    # values behind the end, so that the mixer needs to look for it only now and then
DIRECTORY = {0x3C00: 1, 0x8000: 2}      # sample directories of the two programs
WIND = 0x20                     # source number of the random sample that the first program makes itself
BLOCK = struct.Struct("<HHIHHI")        # struct Block in port/gba/sound.h
SAMPLE = struct.Struct("<IIII")          # struct Sample


def offset(address):
    return (address >> 16 & 0x7F) * 0x8000 + (address & 0x7FFF)


def uploads(rom):
    """Name, sound address and bytes of every block."""
    blocks = []
    for name, address in UPLOADS.items():
        o = offset(address)
        data = rom[o:o + 0x10000]
        if name == "boot":
            data = rom[o:o + 0x400] + rom[offset(0x3B8000):offset(0x3B8000) + 0x8000]
        at = 0
        while True:
            n, to = struct.unpack_from("<HH", data, at)
            if not n:
                break
            blocks.append((name, to, data[at + 4:at + 4 + n]))
            at += 4 + n
        if to != 0x500:
            raise SystemExit("no sound data at $%06X of this ROM" % address)
    return blocks


def interpolation():
    """The chip's curve, from port/core/dsp.c, at PARTS places: how much of 4 neighbours."""
    with open(os.path.join(ROOT, "port/core/dsp.c")) as fh:
        text = re.search(r"gauss\[512\] = \{(.*?)\}", fh.read(), re.S).group(1)
    g = np.array([int(x) for x in text.replace("\n", "").split(",") if x.strip()])
    i = (np.arange(PARTS) * 256 + 128) // PARTS         # the middle of the place, as the nearest one is taken
    return np.stack([g[255 - i], g[511 - i], g[256 + i], g[i]], 1) / 2048


def expand(values):
    """8-bit values at PARTS places between the samples, as loud as possible, and how loud they were before (of 256)."""
    v = np.concatenate(([0, 0, 0], values)).astype(float)
    near = np.stack([v[k:len(v) - 3 + k] for k in range(4)], 1) @ interpolation().T / 256
    level = min(256, int(np.ceil(max(np.abs(near).max(), 1) / 127 * 256)))
    return np.clip(np.round(near * 256 / level), -128, 127).astype(np.int8).reshape(-1), level


def decode(ram, start, loop):
    """Samples of one sound and how many of them are repeated (0: none), going round until the repeats are alike."""
    out, old, older = [], 0, 0

    def block(a):
        nonlocal old, older
        head = ram[a]
        shift, way = head >> 4, head >> 2 & 3
        for k in range(16):
            s = ram[(a + 1 + k // 2) & 0xFFFF]
            s = s >> 4 if k % 2 == 0 else s & 15
            s = s - 16 if s > 7 else s
            s = (s << shift) >> 1 if shift <= 12 else -2048 if s < 0 else 0
            if way == 1:
                s += old + (-old >> 4)
            elif way == 2:
                s += old * 2 + (-old * 3 >> 5) - older + (older >> 4)
            elif way == 3:
                s += old * 2 + (-old * 13 >> 6) - older + (older * 3 >> 4)
            s = max(-32768, min(32767, s))
            older, old = old, ((s * 2 + 32768) & 0xFFFF) - 32768 >> 1
            out.append(old * 2)
        return head

    a = start
    while not block(a) & 1:
        a += 9
    if not ram[a] & 2:
        return out, 0
    before = None
    for _ in range(32):
        first = len(out)
        a = loop
        while not block(a) & 1:
            a += 9
        if out[first:] == before:
            break
        before = out[first:]
    return out, len(before)


def whole(values, repeated):
    """A sample as the mixer wants it: bytes, length, length of the part that is repeated, loudness."""
    v = list(values)
    while len(v) < len(values) + SPARE // PARTS + 4:
        v += values[-repeated:] if repeated else [0] * 256
    data, level = expand(v)
    return data[:len(values) * PARTS + SPARE].tobytes(), len(values) * PARTS, repeated * PARTS, level


def wind():
    """The first program fills this sample with random numbers again and again; here it is just long."""
    rnd = np.random.RandomState(1)
    ram = bytearray(9 * 512)
    for a in range(0, len(ram), 9):
        ram[a] = 0x96
        ram[a + 1:a + 9] = bytes(rnd.randint(0, 256, 8) | 0x11)
    ram[-9] |= 1
    out, _ = decode(ram, 0, 0)
    return whole(out[:512 * 16], 512 * 16)


def noise():
    """One round of the chip's noise."""
    n, out = 0x4000, []
    for _ in range(32767):
        n = n >> 1 | ((n ^ n >> 1) & 1) << 14
        out.append(((n * 2 + 0x8000) & 0xFFFF) - 0x8000 >> 8)
    return bytes(x & 255 for x in out + out[:SPARE]), len(out), len(out), 256


def pack(rom):
    """The whole file."""
    blocks = uploads(rom)
    ram, samples, entries, done = bytearray(0x10000), [noise()], [], {}
    for name, to, data in blocks:
        ram[to:to + len(data)] = data
        first = count = 0
        if to in DIRECTORY:
            # The samples come right behind their directory.
            _, at, more = next(b for b in blocks[len(entries) + 1:])
            ram[at:at + len(more)] = more
            first = len(samples)
            for k in range(len(data) // 4):
                start, loop = struct.unpack_from("<HH", data, k * 4)
                if start == 0xFFFF:
                    samples.append(samples[0])
                    continue
                values, repeated = decode(ram, start, loop)
                key = (name, start, loop)
                done.setdefault(key, whole(values, repeated))
                samples.append(done[key])
            count = len(samples) - first
        program = DIRECTORY[0x8000] if name.startswith("smw") else DIRECTORY[0x3C00]
        entries.append((to, len(data), data, first, count, program))
    samples.append(wind())
    head = 8
    table = head + BLOCK.size * len(entries)
    at = table + SAMPLE.size * len(samples)
    out, body, places = [struct.pack("<HHI", len(entries), len(samples), table)], [], {}
    for to, n, data, first, count, program in entries:
        out.append(BLOCK.pack(to, n, at, first, count, program))
        body.append(data + bytes(-n % 4))
        at += len(body[-1])
    for data, length, repeated, level in samples:
        if data not in places:
            places[data] = at
            body.append(data + bytes(-len(data) % 4))
            at += len(body[-1])
        out.append(SAMPLE.pack(places[data], length, repeated, level))
    return b"".join(out + body)


def labels():
    """Addresses of everything in the two sound programs that has a name, except the places inside a routine."""
    found = {}
    for f in ("smas_boot", "smw"):
        with open(os.path.join(ROOT, "src/spc", f + ".asm")) as fh:
            name = None
            for line in fh:
                m = re.match(r"((?:SMW)?Snd_\w+|\w+Song):$", line)
                if m:
                    name = m.group(1)
                elif name and (m := re.search(r"; \$([0-9A-F]{4})", line)):
                    found[name] = m.group(1)
                    name = None
    return "/* Made by tools/port/gba_sound.py. */\n" + "".join(
        "#define %s 0x%s\n" % x for x in found.items() if not re.search(r"_(Next|Loop|Return|Unreachable)\d*$", x[0]))


def write(rom, out):
    """Both files, if they are not there yet or older than this script."""
    files = {"sound.bin": lambda: pack(rom), "sound_labels.h": lambda: labels().encode()}
    sources = glob.glob(os.path.join(ROOT, "src/spc/sm*.asm")) + [os.path.abspath(__file__)]
    for name, make in files.items():
        path = os.path.join(out, name)
        if not os.path.exists(path) or any(os.path.getmtime(s) > os.path.getmtime(path) for s in sources):
            data = make()
            with open(path, "wb") as fh:
                fh.write(data)
