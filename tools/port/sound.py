"""Compare the port's sound with the emulator's, sample by sample.

    python3 -m tools.port.sound usa smb1            same commands to both sound chips
    python3 -m tools.port.sound usa smb1 --whole    the whole port beside the emulator

The first form records what the game tells the sound CPU in the emulator, and
when, and gives the port's sound side the same: every sample should be equal.
In the second the port's own main CPU gives the commands.  Those can come a
little earlier or later than in the emulator, so the tool looks for the best
alignment again whenever the two stop matching.
"""

import argparse
import ctypes as C
import os
import wave

import numpy as np

from tools.port.compare import SCRIPTS, Pair, parse

BLOCK, REACH = 1600, 2400        # samples: 50 ms, and how far to look for a match


def pack(parts):
    return np.frombuffer(b"".join(parts), np.int16).reshape(-1, 2)


def replay(region, script):
    pair = Pair(region, audio=True)
    for k in parse(SCRIPTS.get(script, script)):
        pair.emu.step(k or 0)
    theirs = pack(pair.emu.audio)
    lib = pair.port.lib
    lib.apu_run_to.argtypes = [C.c_uint64]
    lib.apu_reset()
    data = C.POINTER(C.c_int16)()
    ours, now = [], 0

    def run(to):
        nonlocal now
        while now < to:
            now = min(now + 50000, to)
            lib.apu_run_to(now)
            n = lib.dsp_samples(C.byref(data))
            ours.append(C.string_at(data, n * 4))
    for time, port, value in pair.emu.apu_writes():
        run(time)
        lib.apu_write(port, value)
    run(len(theirs) * 32 + 64)
    return theirs, pack(ours)[:len(theirs)]


def record(region, script):
    pair = Pair(region, audio=True)
    lib = pair.port.lib
    data = C.POINTER(C.c_int16)()
    ours = []
    for k in parse(SCRIPTS.get(script, script)):
        err = pair.step(k)
        n = lib.dsp_samples(C.byref(data))
        ours.append(C.string_at(data, n * 4))
        if err:
            raise SystemExit(err)
    return pack(pair.emu.audio), pack(ours)


def align(a, b, at, shift):
    """Shift of b against a that fits best around sample `at`."""
    x = a[at:at + BLOCK].astype(np.float64).sum(1)
    lo = max(0, at + shift - REACH)
    y = b[lo:at + shift + BLOCK + REACH].astype(np.float64).sum(1)
    if len(y) < BLOCK or not x.any() or not y.any():
        return shift
    size = 1 << (len(y) + BLOCK).bit_length()
    dot = np.fft.irfft(np.fft.rfft(y, size) * np.conj(np.fft.rfft(x, size)), size)[:len(y) - BLOCK + 1]
    power = np.cumsum(np.concatenate(([0], y * y)))
    norm = np.sqrt(np.maximum(power[BLOCK:] - power[:-BLOCK], 1)[:len(dot)])
    return lo + int(np.argmax(dot / norm)) - at


def compare(a, b):
    """Rows of (start, shift, samples equal, largest difference, loudest sample) per block."""
    rows, shift = [], 0
    for at in range(0, len(a) - BLOCK, BLOCK):
        x = a[at:at + BLOCK].astype(int)

        def test(s):
            y = b[max(0, at + s):at + s + BLOCK].astype(int)
            if len(y) < BLOCK:
                return None
            d = np.abs(x - y).max(1)
            return s, int((d == 0).sum()), int(d.max()), int(np.abs(x).max()), \
                float((d ** 2.0).sum()), float((x.astype(float) ** 2).sum())
        best = test(shift)
        if best is None or best[1] < BLOCK:
            other = test(align(a, b, at, shift))
            if other and (best is None or other[4] < best[4]):
                best = other
        if best:
            shift = best[0]
            rows.append((at,) + best)
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("region", choices=("usa", "eur"))
    ap.add_argument("script")
    ap.add_argument("--whole", action="store_true", help="run the whole port, not only its sound side")
    ap.add_argument("--wav", metavar="DIR", help="save both recordings")
    ap.add_argument("--limit", type=int, default=12)
    args = ap.parse_args()
    a, b = (record if args.whole else replay)(args.region, args.script)
    if args.wav:
        os.makedirs(args.wav, exist_ok=True)
        for name, s in (("emulator", a), ("port", b)):
            with wave.open(os.path.join(args.wav, "%s-%s-%s.wav" % (args.region, args.script, name)), "wb") as w:
                w.setnchannels(2)
                w.setsampwidth(2)
                w.setframerate(32040)
                w.writeframes(s.tobytes())
    if not args.whole:
        bad = np.nonzero((a != b).any(1))[0]
        print("%s %s: %d of %d samples identical (%.1f s)%s"
              % (args.region, args.script, len(a) - len(bad), len(a), len(a) / 32040,
                 "" if not len(bad) else "; first difference at %.3f s" % (bad[0] / 32040)))
        return
    rows = [r for r in compare(a, b) if r[4]]           # leave out silence
    total = len(rows) * BLOCK
    same = sum(r[2] for r in rows)
    noise, signal = sum(r[5] for r in rows), sum(r[6] for r in rows)
    print("%s %s: %.1f s of sound (port made %d samples, emulator %d): %.2f%% of samples identical, "
          "%d of %d blocks; error %.1f dB below the sound"
          % (args.region, args.script, total / 32040, len(b), len(a), 100 * same / max(total, 1),
             sum(r[2] == BLOCK for r in rows), len(rows),
             10 * np.log10(signal / noise) if noise else np.inf))
    last = None
    shown = 0
    for at, s, eq, worst, loud, *_ in rows:
        if (eq < BLOCK or s != last) and shown < args.limit:
            print("  %.2f s: shift %d, %d%% identical, largest difference %d (loudest %d)"
                  % (at / 32040, s, 100 * eq // BLOCK, worst, loud))
            shown += 1
        last = s


if __name__ == "__main__":
    main()
