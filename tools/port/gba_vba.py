"""Plays the GBA image like tools.port.gba_play, but in VisualBoyAdvance-M: it is less exact than mGBA, and many people use it.

    python3 -m tools.port.gba_vba usa --game smw

It needs the emulator as a libretro core, tools/bin/vbam_libretro.so (not in this repo):
https://buildbot.libretro.com/nightly/linux/x86_64/latest/vbam_libretro.so.zip

Reports the speed, the new pictures, whether there is sound, and flicker.  VisualBoyAdvance takes more time than mGBA for
code on the cartridge that multiplies or reads work RAM; the old version 1.8.0 needs exactly as much time as VBA-M.
"""

import argparse
import ctypes as C
import os

import numpy as np

from tools.port import gba_play
from tools.port.gba import ROOT
from tools.port.gba_levels import build

CORE = os.path.join(ROOT, "tools", "bin", "vbam_libretro.so")
# From libretro.h.
SET_PIXEL_FORMAT, GET_CAN_DUPE, GET_LOG, SET_MEMORY_MAPS, BUTTON_MASK = 10, 3, 27, 36, 256
PADS = 8, 0, 2, 3, 7, 6, 4, 5, 11, 10       # the core's number for each bit of the GBA's buttons
SAVE_CHIP = 0x0E000000


class Memory(C.Structure):
    _fields_ = [("flags", C.c_uint64), ("at", C.c_void_p), ("offset", C.c_size_t), ("start", C.c_size_t), ("select", C.c_size_t),
                ("disconnect", C.c_size_t), ("size", C.c_size_t), ("space", C.c_char_p)]


class Memories(C.Structure):
    _fields_ = [("list", C.POINTER(Memory)), ("count", C.c_uint)]


class Game(C.Structure):
    _fields_ = [("path", C.c_char_p), ("data", C.c_void_p), ("size", C.c_size_t), ("meta", C.c_char_p)]


class Player(gba_play.Player):
    def __init__(self, region, save=None):
        _, rom, _, sym = build(region, [])
        self.sym = {k: int(v, 16) for k, v in sym.items()}
        self.f, self.last, self.flicker, self.folder, self.new, self.keys = 0, [], [], None, 0, 0
        self.memory, self.sound, self.wide = [], [], False
        lib = self.lib = C.CDLL(CORE)
        pointer, uint, size = C.c_void_p, C.c_uint, C.c_size_t
        self.log = C.CFUNCTYPE(None, C.c_int, C.c_char_p)(lambda level, text: None)
        self.calls = {
            "environment": C.CFUNCTYPE(C.c_bool, uint, pointer)(self.environment),
            "video_refresh": C.CFUNCTYPE(None, pointer, uint, uint, size)(self.video),
            "audio_sample": C.CFUNCTYPE(None, C.c_int16, C.c_int16)(lambda left, right: None),
            "audio_sample_batch": C.CFUNCTYPE(size, pointer, size)(self.audio),
            "input_poll": C.CFUNCTYPE(None)(lambda: None),
            "input_state": C.CFUNCTYPE(C.c_int16, uint, uint, uint, uint)(self.buttons),
        }
        for name, call in self.calls.items():
            getattr(lib, "retro_set_" + name)(call)
        lib.retro_init()
        with open(rom, "rb") as f:
            self.rom = f.read()
        lib.retro_load_game.restype = C.c_bool
        if not lib.retro_load_game(C.byref(Game(rom.encode(), C.cast(C.c_char_p(self.rom), pointer), len(self.rom), None))):
            raise SystemExit("VBA-M can't open " + rom)
        lib.retro_set_controller_port_device(0, 1)          # buttons
        if save:
            C.memmove(self.place(SAVE_CHIP), save, len(save))

    def environment(self, what, data):
        what &= 0xFFFF
        if what == SET_PIXEL_FORMAT:
            self.wide = C.cast(data, C.POINTER(C.c_int))[0] == 1
        elif what == SET_MEMORY_MAPS:
            m = C.cast(data, C.POINTER(Memories))[0]
            self.memory = [(m.list[n].start, m.list[n].at + m.list[n].offset, m.list[n].size) for n in range(m.count) if m.list[n].at]
        elif what == GET_CAN_DUPE:
            C.cast(data, C.POINTER(C.c_bool))[0] = True
        elif what == GET_LOG:                               # it calls this without asking whether there is one
            C.cast(data, C.POINTER(C.c_void_p))[0] = C.cast(self.log, C.c_void_p)
        else:
            return False
        return True

    def video(self, data, width, height, pitch):
        if data:
            a = np.frombuffer(C.string_at(data, pitch * height), "<u4" if self.wide else "<u2").reshape(height, -1)[:, :width]
            self.px = a.copy()

    def audio(self, data, frames):
        self.sound.append(np.frombuffer(C.string_at(data, frames * 4), "<i2"))
        return frames

    def buttons(self, port, device, index, number):
        if port:
            return 0
        if number == BUTTON_MASK:
            return sum(1 << p for n, p in enumerate(PADS) if self.keys >> n & 1)
        return int(any(p == number and self.keys >> n & 1 for n, p in enumerate(PADS)))

    def place(self, a):
        for start, at, size in self.memory:
            if start <= a < start + size:
                return at + a - start
        raise KeyError(hex(a))

    def read(self, a):
        return C.c_uint32.from_address(self.place(a)).value

    def picture(self):
        """0RRRRRGGGGGBBBBB"""
        p = self.px.astype(np.uint32)
        if self.wide:
            return ((p >> 19 & 31) << 10 | (p >> 11 & 31) << 5 | p >> 3 & 31).astype("<u2")
        return ((p >> 11) << 10 | (p >> 6 & 31) << 5 | p & 31).astype("<u2")

    def hold(self, keys, frames):
        """Long waits are for so many frames of the game, because it needs more time here to get ready."""
        self.keys = keys
        begin, done = self.frames(), 0
        while done < frames or not keys and frames >= 60 and self.frames() - begin < frames * 5 // 6 and done < 2 * frames:
            self.lib.retro_run()
            self.last = self.last[-2:] + [self.px]
            self.new += len(self.last) > 1 and not np.array_equal(self.last[-1], self.last[-2])
            if len(self.last) == 3 and np.array_equal(self.last[0], self.last[2]) and not np.array_equal(self.last[0], self.last[1]):
                self.flicker.append(self.f)
            if self.folder and self.f % 60 == 0:
                gba_play.save_picture(self.picture(), os.path.join(self.folder, "%05d.png" % self.f))
            self.f += 1
            done += 1

    def frames(self):
        return self.read(self.sym["mailbox"] + 4)

    def left_out(self):
        return self.read(self.sym["mailbox"] + gba_play.LEFT_OUT)

    def ram(self, a):
        return self.read(self.sym["wram"] + (a & ~3)) >> 8 * (a & 3) & 255

    def save(self):
        return C.string_at(self.place(SAVE_CHIP), 0x2000)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("--game", choices=gba_play.GAMES, default="smb1")
    ap.add_argument("--save", help="folder: a picture every 60 frames")
    args = ap.parse_args()
    players = []

    def player(*a):
        players.append(Player(*a))
        return players[-1]

    gba_play.Player = player
    gba_play.play(args.region, args.game, folder=args.save)
    a = np.concatenate(players[0].sound).astype(float)
    print("  sound: loudness %d, loudest %d%s" % (a.std(), abs(a).max(), "" if a.std() > 100 else "  SILENT"))


if __name__ == "__main__":
    main()
