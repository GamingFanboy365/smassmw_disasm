"""Compare the sound of the GBA build's mixer with the console's sound chip, on the PC.

    python3 -m tools.port.gba_listen usa smb1               every song of an upload
    python3 -m tools.port.gba_listen usa smb1 --song 1 --wav DIR    also as .wav files, to listen to

Both sides get the same requests.  The console's side is the port's own sound CPU and chip (port/core), as mono, brought
to the GBA's 18157 samples a second.  Prints the loudness of both and how alike they are over time and in eight
bands of the spectrum.  Everything is a build product: never commit it.
"""

import argparse
import ctypes as C
import os
import wave

import numpy as np

from tools.port import gba_sound
from tools.port.compare import ROOT
from tools.port.gba import newer, run
from tools.port.gba_music import SONGS, Both, songs

RATE = 16777216 / 924               # of the GBA
PICTURE = 304


def gba_library(region, out):
    lib = os.path.join(out, "listen.so")
    parts = [os.path.join(ROOT, "port/gba", f) for f in ("sound.c", "music.c", "effects.c", "mixer.c")]
    if newer(lib, os.path.join(ROOT, "port/gba/sound.h"), os.path.join(out, "sound.bin"), *parts):
        run("gcc", "-O2", "-std=gnu11", "-Wall", "-Wextra", "-fPIC", "-shared", "-Iport/core", "-I" + out,
            "-o", lib, os.path.join(out, "sound_data.s"), *parts)
    return C.CDLL(lib)


class Listen:
    def __init__(self, region):
        self.both = Both(region)
        out = os.path.join(ROOT, "build/port/gba", region)
        self.gba = gba_library(region, out)
        self.gba.mixer_heard.restype = C.c_void_p
        chip = os.path.join(out, "chip.so")
        if newer(chip, os.path.join(ROOT, "port/core/spc700.c"), os.path.join(ROOT, "port/core/dsp.c")):
            run("gcc", "-O2", "-std=gnu11", "-fPIC", "-shared", "-Iport/core", "-o", chip,
                "port/core/spc700.c", "port/core/dsp.c")
        self.chip = C.CDLL(chip)
        self.chip.apu_run_to.argtypes = [C.c_uint64]
        self.chip.apu_reset()
        self.gba.apu_reset()
        self.now = 5000
        self.chip.apu_run_to(self.now)
        self.data = C.POINTER(C.c_int16)()

    def give(self, port, value, wait=True):
        self.chip.apu_write(port, value)
        if port == 0 and wait:
            while self.chip.apu_read(0) != value:
                self.now += 8
                self.chip.apu_run_to(int(self.now))
                self.chip.dsp_samples(C.byref(self.data))

    def upload(self, name):
        """The same protocol as port/gba/watch.c."""
        p, number, at = self.both.uploads[name], 0xCC, 0
        while True:
            n, to = p[at] | p[at + 1] << 8, p[at + 2:at + 4]
            at += 4
            for port, v in ((2, to[0]), (3, to[1]), (1, int(n != 0)), (0, number)):
                self.give(port, v)
                self.gba.apu_write(port, v)
            if self.gba.apu_read(0) != number:
                raise SystemExit("%s: the answer to an upload got lost, the game would hang" % name)
            if not n:
                break
            for k in range(n):
                self.give(1, p[at + k])
                self.give(0, k & 255)
                self.gba.apu_write(0, k & 255)
                self.gba.apu_write(1, p[at + k])
            at += n
            number = (n + 3) & 255 or 3
        for port in range(4):
            self.write(port, 0)

    def write(self, port, value):
        self.chip.apu_write(port, value)
        self.gba.apu_write(port, value)

    def again(self):
        """Port 1 = $FF: wait until the original is ready for an upload."""
        self.play(0.05)
        self.write(1, 0xFF)
        self.play(0.05)

    def play(self, seconds):
        """Returns the sound of both, the console's in the range of the GBA's."""
        a, b = [], []
        for _ in range(int(seconds * RATE / PICTURE)):
            self.gba.mix_picture()
            b.append(np.frombuffer(C.string_at(self.gba.mixer_heard(), PICTURE), np.int8).astype(float))
            self.now += 1025280 * PICTURE / RATE
            self.chip.apu_run_to(int(self.now))
            n = self.chip.dsp_samples(C.byref(self.data))
            a.append(np.ctypeslib.as_array(self.data, (n, 2)).copy())
        a = np.concatenate(a).astype(float).mean(axis=1) / 256
        b = np.concatenate(b)
        # A plain low-pass filter first, or what the GBA can't have would come back as other sounds.
        f = np.fft.rfft(a)
        f[int(len(f) * RATE / 32040):] = 0
        a = np.interp(np.arange(len(b)) * len(a) / len(b), np.arange(len(a)), np.fft.irfft(f, len(a)))
        return a, b


def bands(x, n=512):
    """Loudness in blocks of 28 ms and eight bands, in dB."""
    x = x[:len(x) // n * n].reshape(-1, n) * np.hanning(n)
    p = np.abs(np.fft.rfft(x, axis=1)) ** 2
    edges = [1, 6, 12, 20, 32, 52, 85, 140, 230]        # up to 200, 425, 700, 1100, 1800, 3000, 5000, 8200 Hz
    return 10 * np.log10(np.stack([p[:, i:j].sum(axis=1) for i, j in zip(edges, edges[1:])], 1) + 1)


def line_up(a, b, reach=2048, n=64):
    """The two may be some 1/100 seconds apart: a song begins with the next tick of its clock, which runs all the time."""
    ea, eb = (np.sqrt((x[:len(x) // n * n].reshape(-1, n) ** 2).mean(axis=1)) for x in (a, b))
    ea, eb = ea - ea.mean(), eb - eb.mean()
    best = max(range(-reach // n, reach // n + 1),
               key=lambda k: (ea[max(k, 0):len(ea) + min(k, 0)] * eb[max(-k, 0):len(eb) + min(-k, 0)]).sum())
    return a[max(best, 0) * n:], b[max(-best, 0) * n:]


def compare(a, b):
    a, b = line_up(a, b)
    a, b = a[:len(b)], b[:len(a)]
    A, B = bands(a), bands(b)
    loud = A > A.max() - 35
    gain = np.median((B - A)[loud]) if loud.any() else 0
    d = (B - A - gain)
    each = [np.median(np.abs(d[:, k][loud[:, k]])) if loud[:, k].any() else 0 for k in range(8)]
    tilt = [np.median(d[:, k][loud[:, k]]) if loud[:, k].any() else 0 for k in range(8)]
    alike = np.corrcoef(A[loud], B[loud])[0, 1] if loud.sum() > 9 and B[loud].std() else 0
    return gain, alike, each, tilt


def save(path, x):
    with wave.open(path, "wb") as w:
        w.setparams((1, 2, round(RATE), 0, "NONE", ""))
        w.writeframes(np.clip(x * 128, -32768, 32767).astype("<i2").tobytes())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("name", choices=sorted(SONGS))
    ap.add_argument("--song", type=lambda x: int(x, 16), help="only this one (hexadecimal)")
    ap.add_argument("--effects", type=int, choices=(0, 3), help="the effects of this port instead")
    ap.add_argument("--seconds", type=float, default=10)
    ap.add_argument("--wav", metavar="DIR")
    args = ap.parse_args()
    world = args.name.startswith("smw")
    x = Listen(args.region)
    x.upload("smw" if world else "boot")
    x.again()
    x.upload("smw_samples" if world else "menu")
    if args.name not in ("smw", "boot"):
        x.again()
        x.upload(args.name)
    x.play(0.05)
    numbers = songs(x.both.rom, args.name) if args.effects is None else range(1, 0x2A if world else 0x43)
    if args.song:
        numbers = [args.song]
    port = 2 if args.effects is None else args.effects
    print("            peak      rms  cut off     gain  alike  difference in dB per band (up to 200 425 700 1100 1800 3000 5000 8200 Hz)")
    for n in numbers:
        x.write(port, n)
        x.play(0.05)
        x.write(port, 0)
        a, b = x.play(args.seconds)
        gain, alike, each, tilt = compare(a, b)
        print("%s $%02X %4d %4d %5.1f %5.1f %6.3f%% %5.1f dB %5.3f  %s   %s" % (
            "song  " if port == 2 else "effect", n, np.abs(a).max(), np.abs(b).max(), a.std(), b.std(), 100 * ((b == 127) | (b == -128)).mean(), gain, alike,
            " ".join("%4.1f" % v for v in each), " ".join("%+5.1f" % v for v in tilt)), flush=True)
        if args.wav:
            os.makedirs(args.wav, exist_ok=True)
            for side, s in (("console", a * 10 ** (gain / 20)), ("gba", b)):
                save(os.path.join(args.wav, "%s_%d_%02x_%s.wav" % (args.name, port, n, side)), s)


if __name__ == "__main__":
    main()
