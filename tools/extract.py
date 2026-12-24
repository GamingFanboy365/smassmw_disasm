"""Extract graphics, palettes, sound samples and assembled sprites from your own ROM.

    make assets                             everything from baserom_usa.sfc, as a folder and a .zip
    make assets PORT_REGION=eur             the same for baserom_eur.sfc
    python3 -m tools.extract usa --only tiles,samples       no C compiler needed

Everything goes to build/assets/<region>/, which git ignores.  The files made from the ROM are
Nintendo's work: keep them to yourself, and never commit them.

    tiles/      every block of 8x8 tiles the disassembly has identified, one PNG each
    palettes/   colour tables as PNG and as GIMP palettes (.gpl)
    samples/    the sound samples as WAV files, with their loops
    sprites/    whole sprites ("metasprites") put together from their tiles, in their real colours
    layers/     the background layers of each level, as they are in video memory when it starts:
                the part around the start, not a whole level, sometimes with leftovers beside it

Sprites have no common format in the ROM: each game builds them in code from tables of its
own.  So this tool lets the native port (port/README.md) play every level with random buttons, looks at
the video chip's sprite list, and keeps every different group of sprites that touch each other.
Two objects that were never seen apart can therefore end up in one picture, and what random play
doesn't meet is missing; --frames plays longer.  The colours of tiles/ come from the same runs.  Without them, and for tiles
that never appeared, they are grey.
"""

import argparse
import collections
import ctypes as C
import hashlib
import json
import multiprocessing
import os
import random
import re
import shutil
import struct
import sys
import types
import wave
import zipfile

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHA1 = {"usa": "d245e41a2b590f7d63666b0772cbddfb26f254a2", "eur": "be560f0a8de05e432b34be768198ef3defb13cb6"}
GAMES = ("smb1", "smbll", "smb2", "smb3", "smw")
KINDS = ("tiles", "palettes", "samples", "sprites", "layers")
SHEET = 16                                      # tiles in a row
GREY = {bpp: b"".join(struct.pack("<H", v * 31 // ((1 << bpp) - 1) * 0x421) for v in range(1 << bpp)) for bpp in (2, 3, 4, 8)}


def at(addr):
    return (addr >> 16 & 0x7F) << 15 | addr & 0x7FFF


# ---------------------------------------------------------------- pictures

def tile(data, bpp):
    """8x8 colour numbers of one tile."""
    out = np.zeros((8, 8), np.uint8)
    raw = np.frombuffer(data, np.uint8)
    for p in range(bpp):
        if bpp == 3 and p == 2:                 # 3bpp: the third plane has single bytes
            plane = raw[16:24]
        else:
            plane = raw[p // 2 * 16 + p % 2:][:16:2]
        out |= np.unpackbits(plane).reshape(8, 8) << p
    return out


def colours(words):
    """BGR555 as RGBA; colour 0 is transparent."""
    w = np.frombuffer(words, "<u2").astype(np.uint32)
    c = np.stack([w & 31, w >> 5 & 31, w >> 10 & 31], 1)
    c = np.hstack([c << 3 | c >> 2, np.full((len(w), 1), 255)]).astype(np.uint8)
    c[0] = 0
    return c


def save(path, picture):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.fromarray(picture).save(path)


def contact_sheet(path, pictures, width=1024):
    """All pictures on one page, small ones first."""
    x = y = high = 0
    places = []
    for p in sorted(pictures, key=lambda p: p.shape):
        h, w = p.shape[:2]
        if x and x + w > width:
            x, y, high = 0, y + high + 4, 0
        places.append((x, y, p))
        x, high = x + w + 4, max(high, h)
    if places:
        page = np.zeros((y + high, max(x + p.shape[1] for x, _, p in places), 4), np.uint8)
        for x, y, p in places:
            page[y:y + p.shape[0], x:x + p.shape[1]] = p
        save(path, page)


# ---------------------------------------------------------------- what the disassembly knows

def blocks(region, kinds):
    """[(address, size, kind, name)] of the data with one of these kinds."""
    names, found = {}, {}
    for f in sorted(os.listdir(os.path.join(ROOT, "src", region))):
        label = None
        with open(os.path.join(ROOT, "src", region, f)) as fh:
            for line in fh:
                if re.match(r"\w+:", line):
                    label = line.split(":")[0]
                elif "incbin" in line:
                    m = re.search(r"; \$([0-9A-F]{6})", line)
                    if m and label:
                        names[int(m[1], 16)] = label
                    label = None
    with open(os.path.join(ROOT, "docs", "generated", "data_map_%s.md" % region)) as fh:
        for line in fh:
            m = re.match(r"\| `\$(\w+)` \| `\$\w+` \| (\d+) \| (\w+)", line)
            if m and m[3] in kinds:
                found[int(m[1], 16)] = (int(m[2]), m[3])
    folder = os.path.join(ROOT, "config", region)
    for f in sorted(os.listdir(folder)):
        with open(os.path.join(folder, f)) as fh:
            for line in fh:
                m = re.match(r"(data|unused) (\w\w):(\w{4}) (\d+)([^;]*)(.*)", line)
                if not m:
                    continue
                addr = int(m[2] + m[3], 16)
                kind = re.search(r"kind=(\w+)", m[5])
                if m[1] == "data" and kind and kind[1] in kinds:
                    found.setdefault(addr, (int(m[4]), kind[1]))
                elif m[1] == "unused" and "gfx" in kinds and "4bpp" in line and int(m[4]) >= 512:
                    found.setdefault(addr, (int(m[4]), "unused"))
    return [(a, n, k, names.get(a, "")) for a, (n, k) in sorted(found.items())]


def unpack(rom, pos, little):
    """The compression of Super Mario World's graphics (docs/rom_map.md)."""
    out = bytearray()
    while rom[pos] != 0xFF:
        what, count = rom[pos] >> 5, (rom[pos] & 31) + 1
        if what == 7:
            what, count = rom[pos] >> 2 & 7, ((rom[pos] & 3) << 8 | rom[pos + 1]) + 1
            pos += 1
        pos += 1
        if what == 0:
            out += rom[pos:pos + count]
            pos += count
        elif what == 1:
            out += rom[pos:pos + 1] * count
            pos += 1
        elif what == 2:
            out += (rom[pos:pos + 2] * count)[:count]
            pos += 2
        elif what == 3:
            out += bytes((rom[pos] + k) & 255 for k in range(count))
            pos += 1
        else:
            back = int.from_bytes(rom[pos:pos + 2], "little" if little else "big")
            for k in range(count):
                out.append(out[back + k])
            pos += 2
    return bytes(out)


# ---------------------------------------------------------------- tiles and palettes

class Seen:
    """What the runs of the games have shown."""

    def __init__(self):
        self.tiles = {}         # bytes of a tile: {(game, 16 colours): times}
        self.small = set()      # 2bpp tiles
        self.sprites = {}       # (game, parts): [times by palettes, where first]
        self.layers = []        # (game, level, layer, colour numbers, colours)

    def add(self, other):
        for k, v in other.tiles.items():
            self.tiles.setdefault(k, collections.Counter()).update(v)
        self.small |= other.small
        for k, (times, where) in other.sprites.items():
            self.sprites.setdefault(k, [collections.Counter(), where])[0].update(times)
        self.layers += other.layers


def sheet(data, bpp, seen):
    """One picture of all tiles, and the game that uses most of them."""
    size, votes, games, known = 8 * bpp, collections.Counter(), collections.Counter(), []
    parts = [data[i:i + size] for i in range(0, len(data) - size + 1, size)]
    for p in parts:
        hit, high = None, 0
        if bpp == 3:                            # the fourth plane is made when the file is loaded
            low = p[:16] + b"".join(bytes([p[16 + k], 0]) for k in range(8))
            full = low[:16] + b"".join(bytes([p[16 + k], p[16 + k] | p[2 * k] | p[2 * k + 1]]) for k in range(8))
            hit = seen.tiles.get(low)
            if not hit and seen.tiles.get(full):
                hit, high = seen.tiles[full], 8
        elif any(p):
            hit = seen.tiles.get(p) if bpp in (4, 8) else None
        best = hit.most_common(1)[0][0] if hit and any(p) else None
        known.append((best, high))
        if best:
            votes[best[1], high] += 1
            games[best[0]] += 1
    usual = votes.most_common(1)[0][0] if votes else (GREY[bpp], 0)
    out = np.zeros((-(-len(parts) // SHEET) * 8, SHEET * 8, 4), np.uint8)
    for n, (p, (best, high)) in enumerate(zip(parts, known)):
        pal, high = (best[1], high) if best else usual
        px = tile(p, bpp)
        px = np.where(px > 0, px | high, 0)
        out[n // SHEET * 8:, n % SHEET * 8:][:8, :8] = colours(pal)[px]
    return out, games.most_common(1)[0][0] if games else None


def folder_of(name, game):
    for prefix, folder in (("SMBLL", "smbll"), ("SMB1", "smb1"), ("SMB2", "smb2"), ("SMB3", "smb3"), ("SMW", "smw"),
                           ("Shell", "shell")):
        if name.startswith(prefix):
            return folder
    return game or "other"


def extract_tiles(rom, region, out, seen):
    joined, files = [], 0
    for a, n, kind, name in blocks(region, ("gfx", "unused")):
        n = min(n, 0x10000 - (a & 0xFFFF))
        if joined and joined[-1][2] == kind and joined[-1][0] + joined[-1][1] >= a and not name:
            joined[-1][1] = max(joined[-1][1], a + n - joined[-1][0])
        else:
            joined.append([a, n, kind, name])
    for a, n, kind, name in joined:
        data = rom[at(a):at(a) + n]
        small = [data[i:i + 16] for i in range(0, n - 15, 16)]
        small = [p for p in small if any(p)]
        bpp = 2 if small and sum(p in seen.small for p in small) * 2 > len(small) else 4
        large = [p for p in (data[i:i + 64] for i in range(0, n - 63, 64)) if any(p)]
        if large and sum(p in seen.tiles for p in large) * 2 > len(large):
            bpp = 8
        if len(data) < 8 * bpp:
            continue
        picture, game = sheet(data, bpp, seen)
        where = "unused" if kind == "unused" else folder_of(name, game)
        save(os.path.join(out, "tiles", where, "%06X%s.png" % (a, "_" + name if name else "")), picture)
        files += 1
    for a, _, _, name in blocks(region, ("lz",)):
        if a < 0x4A0000 or not a & 0x7FFF and a >> 16 != 0x4A:
            continue                            # SMB3's are layers; the others are the end of the file before
        data = unpack(rom, at(a), region == "eur")
        bpp = 4 if len(data) == 0x5D00 else 2 if len(data) in (0x400, 0x800) else 3
        save(os.path.join(out, "tiles", "smw", "%06X_%s_%dbpp.png" % (a, name or "packed", bpp)), sheet(data, bpp, seen)[0])
        files += 1
    return files


def extract_palettes(rom, region, out):
    files = 0
    for a, n, _, name in blocks(region, ("palette",)):
        if n < 4 or n % 2:
            continue
        c = colours(rom[at(a):at(a) + n]).copy()
        c[:, 3] = 255
        w = struct.unpack("<%dH" % (n // 2), rom[at(a):at(a) + n])
        c[0, :3] = [(w[0] >> k & 31) << 3 | (w[0] >> k & 31) >> 2 for k in (0, 5, 10)]
        page = np.zeros((-(-len(c) // 16) * 16, 4), np.uint8)
        page[:len(c)] = c
        page = page.reshape(-1, 16, 4)
        path = os.path.join(out, "palettes", folder_of(name, None), "%06X%s" % (a, "_" + name if name else ""))
        save(path + ".png", page.repeat(16, 0).repeat(16, 1))
        with open(path + ".gpl", "w") as fh:
            fh.write("GIMP Palette\nName: %06X %s\nColumns: 16\n#\n" % (a, name))
            for k, v in enumerate(w):
                fh.write("%3d %3d %3d\t$%02X = $%04X\n" % (*((v >> s & 31) << 3 | (v >> s & 31) >> 2 for s in (0, 5, 10)), k, v))
        files += 1
    return files


# ---------------------------------------------------------------- sound samples

def samples(data):
    """Decodes the 4-bit blocks of the sound chip.  Returns 16-bit values."""
    out, a, b = [], 0, 0                        # a, b: the last value and the one before
    for i in range(0, len(data) - 8, 9):
        shift, how = data[i] >> 4, data[i] >> 2 & 3
        for k in range(16):
            v = data[i + 1 + k // 2] >> (0 if k & 1 else 4) & 15
            v -= (v & 8) << 1
            v = (v << shift) >> 1 if shift <= 12 else -2048 if v < 0 else 0
            if how == 1:
                v += a + (-a >> 4)
            elif how == 2:
                v += 2 * a + (-3 * a >> 5) - b + (b >> 4)
            elif how == 3:
                v += 2 * a + (-13 * a >> 6) - b + (3 * b >> 4)
            v = max(-32768, min(32767, v))
            v = (v & 0x7FFF) - ((v & 0x4000) << 1)      # 15 bits are kept
            a, b = v, a
            out.append(v * 2)
    return out


def extract_samples(rom, out):
    """32,000 values a second is the pitch $1000; the songs play them higher and lower."""
    folder, files, info = os.path.join(ROOT, "src", "spc"), 0, {}
    os.makedirs(os.path.join(out, "samples"), exist_ok=True)
    for f in sorted(os.listdir(folder)):
        label = None
        with open(os.path.join(folder, f)) as fh:
            for line in fh:
                if re.match(r"\w+:", line):
                    label = line.split(":")[0]
                m = re.search(r'incbin "!baserom":\$(\w+)\.\.\$(\w+).*blocks of 16 values, (plays once|loops from block (\d+))', line)
                if not m or not label:
                    continue
                values = samples(rom[int(m[1], 16):int(m[2], 16)])
                path = os.path.join(out, "samples", label + ".wav")
                with wave.open(path, "wb") as w:
                    w.setparams((1, 2, 32000, 0, "NONE", ""))
                    w.writeframes(struct.pack("<%dh" % len(values), *values))
                if m[4]:                        # the loop, as a "smpl" chunk
                    chunk = struct.pack("<9I6I", 0, 0, 31250, 60, 0, 0, 0, 1, 0, 0, 0, int(m[4]) * 16, len(values) - 1, 0, 0)
                    with open(path, "r+b") as w:
                        w.seek(0, 2)
                        w.write(b"smpl" + struct.pack("<I", len(chunk)) + chunk)
                        size = w.tell() - 8
                        w.seek(4)
                        w.write(struct.pack("<I", size))
                info[label] = {"rom": "$" + m[1], "values": len(values), "loop_from": int(m[4]) * 16 if m[4] else None}
                files += 1
    with open(os.path.join(out, "samples", "samples.json"), "w") as fh:
        json.dump(info, fh, indent=1)
    return files


# ---------------------------------------------------------------- playing the games

SIZES = (((8, 8), (16, 16)), ((8, 8), (32, 32)), ((8, 8), (64, 64)), ((16, 16), (32, 32)), ((16, 16), (64, 64)),
         ((32, 32), (64, 64)), ((16, 32), (32, 64)), ((16, 32), (32, 32)))
NEAR = 6                                        # sprites of one object are close together in the list


class Watcher:
    """Reads the video chip's memory after a frame."""

    def __init__(self, port, game):
        self.port, self.game, self.seen, self.before = port, game, Seen(), None
        ppu = (C.c_uint8 * 0x10460).in_dll(port.lib, "ppu")
        self.all = memoryview(ppu).cast("B")

    def look(self, where):
        reg, oam = self.all[:0x40], bytes(self.all[0x10240:0x10460])
        # Not while the picture is off or fading, nor twice.
        if reg[0] != 15 or oam == self.before:
            return
        self.before = oam
        vram, cgram = self.all[0x40:0x10040], self.all[0x10040:0x10240]
        sizes, base, gap = SIZES[reg[1] >> 5], (reg[1] & 7) << 14, ((reg[1] >> 3 & 3) + 1) << 13
        out = []
        for n in range(128):
            x, y, name, look = oam[4 * n:4 * n + 4]
            high = oam[0x200 + n // 4] >> n % 4 * 2
            x -= (high & 1) << 8
            w, h = sizes[high >> 1 & 1]
            if y >= 0xE0 and y + h <= 256 or x <= -w:
                continue
            table, tiles = base + (gap if look & 1 else 0), b""
            for ty in range(h // 8):
                for tx in range(w // 8):
                    t = table + ((name & 0xF0) + ty * 16 & 0xF0 | (name & 15) + tx & 15) * 32 & 0xFFFF
                    tiles += bytes(vram[t:t + 32])
            if not any(tiles):
                continue
            pal = look >> 1 & 7
            out.append((x, y - 256 if y > 0xE0 else y, w, h, look >> 6, pal, tiles))
        colour = {p: bytes(cgram[0x100 + 32 * p:0x120 + 32 * p]) for p in {s[5] for s in out}}
        for s in out:
            for k in range(0, len(s[6]), 32):
                self.note(s[6][k:k + 32], colour[s[5]])
        for group in self.groups(out):
            left, top = min(s[0] for s in group), min(s[1] for s in group)
            if left < 8 or top < 8 or max(s[0] + s[2] for s in group) > 248 or max(s[1] + s[3] for s in group) > 216:
                continue                        # parts of it may be outside
            pals = sorted({s[5] for s in group})
            key = tuple((s[0] - left, s[1] - top, s[2], s[3], s[4], pals.index(s[5]), s[6]) for s in group)
            entry = self.seen.sprites.setdefault((self.game, key), [collections.Counter(), where])
            entry[0][b"".join(colour[p] for p in pals)] += 1

    def note(self, tile_, pal):
        self.seen.tiles.setdefault(tile_, collections.Counter())[self.game, pal] += 1

    @staticmethod
    def groups(sprites):
        """Sprites that share an edge or overlap, and are neighbours in the list."""
        owner = list(range(len(sprites)))

        def find(k):
            while owner[k] != k:
                k = owner[k]
            return k
        for i, a in enumerate(sprites):
            for j in range(i + 1, min(i + 1 + NEAR, len(sprites))):
                b = sprites[j]
                over = min(a[0] + a[2], b[0] + b[2]) - max(a[0], b[0])
                down = min(a[1] + a[3], b[1] + b[3]) - max(a[1], b[1])
                if over >= 0 and down >= 0 and over + down > 0:
                    owner[find(j)] = find(i)
        out = collections.defaultdict(list)
        for k, s in enumerate(sprites):
            out[find(k)].append(s)
        return out.values()

    def look_at_layers(self, where, keep):
        """The colours of the background tiles; with `keep`, the layers as pictures too."""
        reg, vram, cgram = self.all[:0x40], self.all[0x40:0x10040], self.all[0x10040:0x10240]
        mode = reg[5] & 7
        if mode == 3 and reg[0] == 15:          # the title screen has 256 colours
            tiles = (reg[0x0B] & 15) << 13
            maps = [(reg[7] & 0xFC) << 9, 0x800 << (reg[7] & 1) + (reg[7] >> 1 & 1)]
            for a in range(maps[0], sum(maps), 2):
                t = tiles + (vram[a & 0xFFFF] | vram[a + 1 & 0xFFFF] << 8 & 0x300) * 64 & 0xFFFF
                raw = bytes(vram[t:t + 64])
                if any(raw):
                    self.note(raw, bytes(cgram))
        if mode > 1 or reg[0] != 15:
            return
        for layer in range(4 if mode == 0 else 3):
            # SMB3 has them off at this time, for its status bar.
            if self.game != "smb3" and not (reg[0x2C] | reg[0x2D]) >> layer & 1:
                continue
            bpp = 4 if mode == 1 and layer < 2 else 2
            wide, high = 32 << (reg[7 + layer] & 1), 32 << (reg[7 + layer] >> 1 & 1)
            maps, tiles = (reg[7 + layer] & 0xFC) << 9, (reg[0x0B + layer // 2] >> 4 * (layer & 1) & 15) << 13
            big, page = reg[5] >> 4 + layer & 1, np.zeros((high * 8, wide * 8), np.uint8)
            if big:
                continue
            for ty in range(high):
                for tx in range(wide):
                    a = maps + ((tx >> 5) + (ty >> 5) * (wide >> 5)) * 0x800 + (ty & 31) * 64 + (tx & 31) * 2 & 0xFFFF
                    v = vram[a] | vram[a + 1] << 8
                    t = tiles + (v & 0x3FF) * 8 * bpp & 0xFFFF
                    raw = bytes(vram[t:t + 8 * bpp])
                    if not any(raw):
                        continue
                    first = (v >> 10 & 7) << bpp + 1
                    if bpp == 4:
                        self.note(raw, bytes(cgram[first:first + 32]))
                    else:
                        self.seen.small.add(raw)
                        first += layer * 64 if mode == 0 else 0
                    if keep:
                        px = tile(raw, bpp)
                        px = np.where(px > 0, px + first // 2, 0)
                        page[ty * 8:ty * 8 + 8, tx * 8:tx * 8 + 8] = px[::-1 if v & 0x8000 else 1, ::-1 if v & 0x4000 else 1]
            if keep and page.any():
                self.seen.layers.append((self.game, where, layer + 1, page, bytes(cgram)))


def play(name, where):
    """One level with random buttons, on a copy of the process that is at the start of the game."""
    from tools.port import levels
    from tools.port.compare import PAD
    from tools.port.fuzz import KEYS
    region, game, port, frames = READY
    both = types.SimpleNamespace(port=port, emu=types.SimpleNamespace(rom=bytearray(len(port.rom))))
    rom = bytes(port.rom)
    hold = levels.patch(both, region, game, where)
    enter, keys = levels.start(game)[1:], [k for k in KEYS if k not in ("start", "select")]
    rnd, watch = random.Random("%s %s" % (game, name)), Watcher(port, game)
    buttons = [(k, hold) for k in enter[0]] + [("", {})] * enter[1]
    begun, loaded = 0, len(buttons)
    end, there, k = len(buttons) + frames + levels.SEARCH.get(game, 0), None, 0
    while k < end:
        if k >= len(buttons):
            buttons += [(rnd.choice(keys), levels.SHIELD.get(game, {}))] * rnd.choice((3, 8, 20, 45))
        for a, v in buttons[k][1].items():
            port.wram[a] = v
        if port.step(sum(PAD[b] for b in buttons[k][0].split("+") if b)):
            break                               # numbers of levels that don't exist can end like this
        if there is None and k > (loaded if game == "smb2" else 60) and levels.reached(rom, game, where, port.wram):
            there, end = k, k + 150 + frames
        watch.look("%s %s" % (game, name))
        # In the first two games the level begins after a screen with its number.
        begun = begun + 1 if there is not None and (game not in ("smb1", "smbll") or (
            port.wram[0x770], port.wram[0x772]) == (1, 3)) else 0
        now = begun == (60 if game in ("smb1", "smbll") else 150)
        if k % 60 == 0 or now:
            watch.look_at_layers(name, now)
        k += 1
    return watch.seen


def start_port(region, game):
    from tools.port import levels
    from tools.port.compare import PAD, Port
    with open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb") as fh:
        port = Port(region, fh.read())
    C.c_int.in_dll(port.lib, "ppu_draw").value = 0
    watch = Watcher(port, game)
    for n, k in enumerate(levels.start(game)[0]):
        if port.step(sum(PAD[b] for b in k.split("+") if b)):
            raise SystemExit("the port stopped before the first level of " + game)
        watch.look(game + " title")
        if n % 60 == 0:
            watch.look_at_layers("title", False)
    return port, watch.seen


def play_game(region, game, frames, jobs):
    """Plays every level.  In a process of its own, because each game changes the port's copy of the ROM."""
    global READY
    from tools.port import levels
    port, seen = start_port(region, game)
    READY = region, game, port, frames
    todo = levels.levels(bytes(port.rom), region, game)
    with multiprocessing.get_context("fork").Pool(jobs, maxtasksperchild=1) as pool:
        for n, part in enumerate(pool.starmap(play, todo, chunksize=1)):
            seen.add(part)
    return seen, len(todo)


def play_all(region, games, frames, jobs):
    seen = Seen()
    for game in games:
        read, write = multiprocessing.Pipe(False)
        p = multiprocessing.get_context("fork").Process(target=lambda: write.send(play_game(region, game, frames, jobs)))
        p.start()
        write.close()
        try:
            part, count = read.recv()
        except EOFError:
            raise SystemExit("playing %s failed" % game)
        p.join()
        seen.add(part)
        print("  %s: %d levels played, %d groups of sprites" % (game, count, len(part.sprites)), flush=True)
    return seen


# ---------------------------------------------------------------- sprites and layers

def assemble(parts):
    """Colour numbers of a whole sprite: 16 for each palette it uses."""
    out = np.zeros((max(p[1] + p[3] for p in parts), max(p[0] + p[2] for p in parts)), np.uint8)
    for x, y, w, h, flip, pal, tiles in reversed(parts):       # the first is in front
        px = np.zeros((h, w), np.uint8)
        for k in range(w * h // 64):
            px[k // (w // 8) * 8:, k % (w // 8) * 8:][:8, :8] = tile(tiles[32 * k:32 * k + 32], 4)
        px = px[::-1 if flip & 2 else 1, ::-1 if flip & 1 else 1]
        spot = out[y:y + h, x:x + w]
        spot[px > 0] = px[px > 0] + 16 * pal
    rows, cols = np.nonzero(out.any(1))[0], np.nonzero(out.any(0))[0]
    return out[rows[0]:rows[-1] + 1, cols[0]:cols[-1] + 1] if len(rows) else None


def normal(parts):
    """The same group, counted from its own corner."""
    left, top = min(p[0] for p in parts), min(p[1] for p in parts)
    pals = sorted({p[5] for p in parts})
    return tuple((p[0] - left, p[1] - top, *p[2:5], pals.index(p[5]), p[6]) for p in parts)


def without_chance_meetings(sprites):
    """Leaves out groups that are only two others next to each other: the player on an enemy, for
    example.  It is one if both parts have been seen alone at least as often."""
    times = {k: sum(v[0].values()) for k, v in sprites.items()}

    def split(game, parts, often):
        """Whether the list can be cut into known groups."""
        for cut in range(1, len(parts)):
            if times.get((game, normal(parts[:cut])), 0) >= often and (
                    times.get((game, normal(parts[cut:])), 0) >= often or split(game, parts[cut:], often)):
                return True
        return False
    return {(game, parts): v for (game, parts), v in sprites.items()
            if not split(game, parts, times[game, parts])}


def extract_sprites(out, seen, at_least=3):
    found = {}
    for (game, parts), (times, where) in without_chance_meetings(seen.sprites).items():
        px = assemble(parts)
        if px is None:
            continue
        # Looking left and right is the same picture: keep the way it is seen more often.
        other, total = px[:, ::-1], sum(times.values())
        turned = other.tobytes() < px.tobytes()
        entry = found.setdefault((game, px.shape, min(px.tobytes(), other.tobytes())),
                                 [other if turned else px, collections.Counter(), where, 0])
        entry[1].update(times)
        entry[3] += -total if turned else total
    files, info, pages = collections.Counter(), collections.defaultdict(list), collections.defaultdict(list)
    for (game, _, _), (px, times, where, way) in found.items():
        px = px if way >= 0 else px[:, ::-1]
        total = sum(times.values())
        if total < at_least:                    # half drawn, or a chance meeting
            continue
        files[game] += 1
        # Flashing and fading give many colours; keep the usual ones (Mario and Luigi, for example).
        for k, (pal, n) in enumerate(times.most_common(4)):
            if k and n * 10 < total:
                break
            c = np.vstack([colours(pal[i:i + 32]) for i in range(0, len(pal), 32)])
            name = "%04d%s.png" % (files[game], "abcd"[k] if k else "")
            save(os.path.join(out, "sprites", game, name), c[px])
            pages[game].append(c[px])
            info[game].append({"file": name, "size": [px.shape[1], px.shape[0]], "seen": n, "first_in": where})
    for game in files:
        contact_sheet(os.path.join(out, "sprites", game + ".png"), pages[game])
        with open(os.path.join(out, "sprites", game, "sprites.json"), "w") as fh:
            json.dump(info[game], fh, indent=1)
    return sum(files.values())


def extract_layers(out, seen):
    done, names = set(), collections.Counter()
    for game, where, layer, page, cgram in seen.layers:
        c = colours(cgram)
        px = c[page]
        key = hashlib.sha1(px.tobytes()).digest()
        if key in done:
            continue
        done.add(key)
        # Levels can share a layout and differ in their colours or background.
        name = "%s_layer%d" % (re.sub(r"\W+", "_", where), layer)
        names[game, name] += 1
        if names[game, name] > 1:
            name += "_%d" % names[game, name]
        save(os.path.join(out, "layers", game, name + ".png"), px)
    return len(done)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--only", default=",".join(KINDS), help="some of: " + ", ".join(KINDS))
    ap.add_argument("--game", action="append", choices=GAMES, help="play only this game (can be repeated)")
    ap.add_argument("--frames", type=int, default=900, help="how long to play each level")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--no-play", action="store_true", help="don't play the games: tiles in grey")
    ap.add_argument("--out", help="folder for the files (default: build/assets/<region>)")
    ap.add_argument("--zip", action="store_true", help="pack everything into a .zip next to the folder")
    args = ap.parse_args()
    only = args.only.split(",")
    if set(only) - set(KINDS):
        ap.error("--only takes " + ", ".join(KINDS))
    path = os.path.join(ROOT, "baserom_%s.sfc" % args.region)
    if not os.path.exists(path):
        raise SystemExit("Put your own ROM at %s first (see README.md)." % path)
    with open(path, "rb") as fh:
        rom = fh.read()
    if hashlib.sha1(rom).hexdigest() != SHA1[args.region]:
        raise SystemExit("%s is not the expected ROM (see README.md)." % path)
    out = os.path.abspath(args.out or os.path.join(ROOT, "build", "assets", args.region))
    os.makedirs(out, exist_ok=True)
    if not args.out:                            # no leftovers of an earlier run
        for kind in only:
            shutil.rmtree(os.path.join(out, kind), ignore_errors=True)

    library = os.path.join(ROOT, "build", "port", args.region, "libsmas.so")
    need = {"sprites", "layers"} & set(only)
    seen = Seen()
    if not args.no_play and os.path.exists(library) and (need or "tiles" in only):
        print("playing every level ...", flush=True)
        seen = play_all(args.region, args.game or GAMES, args.frames, args.jobs)
    elif need:
        print("no sprites and layers: they need the port, see port/README.md or run `make assets`")
        only = [k for k in only if k not in need]
    for kind in only:
        folder = os.path.join(out, kind)
        if os.path.isdir(folder):
            shutil.rmtree(folder)               # from an earlier run
        n = {"tiles": lambda: extract_tiles(rom, args.region, out, seen),
             "palettes": lambda: extract_palettes(rom, args.region, out),
             "samples": lambda: extract_samples(rom, out),
             "sprites": lambda: extract_sprites(out, seen),
             "layers": lambda: extract_layers(out, seen)}[kind]()
        print("%-9s %5d" % (kind, n), flush=True)
    if args.zip:
        with zipfile.ZipFile(out + ".zip", "w", zipfile.ZIP_DEFLATED) as z:
            for folder, _, names in sorted(os.walk(out)):
                for f in sorted(names):
                    z.write(os.path.join(folder, f), os.path.relpath(os.path.join(folder, f), os.path.dirname(out)))
        print(out + ".zip")
    print(out)


if __name__ == "__main__":
    sys.exit(main())
