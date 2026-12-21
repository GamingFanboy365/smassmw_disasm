"""Command line front end for tools.emu.

    python3 -m tools.emu baserom_usa.sfc --frames 600 --press start@300 --shot out.png

Events with an @FRAME suffix happen after that many frames have run
(before frame FRAME+1); without one, pokes happen at frame 0 and dumps and
--shot at the end. Run with -h for the full list.
"""

import argparse
import sys
from collections import Counter

from .frontend import Emulator, buttons_mask


def _num(s):
    return int(s, 16) if not s.lower().startswith("0x") else int(s, 0)


def _split_at(spec, default):
    if "@" in spec:
        body, at = spec.rsplit("@", 1)
        return body, at
    return spec, default


def _press(spec):
    """'start@300', 'a+b@300+10', 'right@100-200' -> (mask, first, last)."""
    body, at = _split_at(spec, None)
    if at is None:
        raise argparse.ArgumentTypeError(f"--press needs @FRAME: {spec}")
    if "-" in at:
        a, b = at.split("-")
        first, last = int(a), int(b)
    elif "+" in at:
        a, n = at.split("+")
        first, last = int(a), int(a) + int(n) - 1
    else:
        first, last = int(at), int(at) + 1
    return buttons_mask(body), first, last


def _addr_len(spec):
    a, n = spec.split(":")
    return _num(a), int(n, 0)


def _addr_bytes(spec):
    a, v = spec.split(":", 1)
    return _num(a), bytes.fromhex(v.replace(" ", ""))


def _hexdump(base, data, label):
    for i in range(0, len(data), 16):
        chunk = data[i:i + 16]
        print(f"{label}{base + i:06X}: {chunk.hex(' ').upper()}")


def main(argv=None):
    ap = argparse.ArgumentParser(prog="python3 -m tools.emu", description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("rom")
    ap.add_argument("--frames", type=int, default=600, help="frames to run (default 600)")
    ap.add_argument("--press", action="append", default=[], metavar="BTN@F",
                    help="buttons (b y select start up down left right a x l r, joined "
                         "with +) held at frame F for 2 frames, F+N for N frames, or F-G")
    ap.add_argument("--reset", action="append", default=[], type=int, metavar="F",
                    help="soft reset after frame F")
    ap.add_argument("--shot", action="append", default=[], metavar="[F:]PNG",
                    help="screenshot after frame F (default: at the end)")
    ap.add_argument("--poke", action="append", default=[], metavar="ADDR:HEX[@F]",
                    help="write bytes at a SNES address (7E0100:01, 700007:01)")
    ap.add_argument("--poke-ram", action="append", default=[], metavar="OFF:HEX[@F]",
                    help="write bytes at a WRAM offset")
    ap.add_argument("--poke-sram", action="append", default=[], metavar="OFF:HEX[@F]",
                    help="write bytes at an SRAM offset")
    ap.add_argument("--dump", action="append", default=[], metavar="ADDR:LEN[@F]",
                    help="hex dump of a SNES address range")
    ap.add_argument("--dump-ram", action="append", default=[], metavar="OFF:LEN[@F]",
                    help="hex dump of WRAM")
    ap.add_argument("--dump-sram", action="append", default=[], metavar="OFF:LEN[@F]",
                    help="hex dump of SRAM")
    ap.add_argument("--srm", help="load this SRAM file after loading the ROM")
    ap.add_argument("--save-srm", help="write SRAM to this file at the end")
    ap.add_argument("--load-state", help="start from this save state")
    ap.add_argument("--save-state", help="write a save state at the end")
    ap.add_argument("--watch", action="append", default=[], metavar="KIND:LO[-HI]",
                    help="log hits (KIND = any of x r w) and print a summary per PC")
    ap.add_argument("--break", dest="brk", action="append", default=[], metavar="KIND:LO[-HI]",
                    help="stop at the first hit, print registers, and end the run")
    ap.add_argument("--coverage", metavar="NPY",
                    help="save per-ROM-offset coverage flags (uint16) as a .npy file")
    ap.add_argument("--no-render", action="store_true",
                    help="skip PPU rendering (faster; screenshots unavailable)")
    args = ap.parse_args(argv)

    emu = Emulator(args.rom, srm=args.srm, render=not args.no_render)
    if args.load_state:
        emu.load_state(args.load_state)

    events = {}   # frame -> list of callables

    def at(frame, fn):
        events.setdefault(frame, []).append(fn)

    end = args.frames
    holds = [_press(p) for p in args.press]
    for f in args.reset:
        at(f, lambda: emu.reset())
    for spec in args.shot:
        f, path = (spec.split(":", 1) if ":" in spec and spec.split(":", 1)[0].isdigit()
                   else (end, spec))
        at(int(f), lambda p=path: (emu.screenshot(p), print(f"frame {emu.frame}: wrote {p}")))
    for opt, write in ((args.poke, emu.write),
                       (args.poke_ram, lambda a, d: emu.wram.__setitem__(slice(a, a + len(d)), d)),
                       (args.poke_sram, lambda a, d: emu.sram.__setitem__(slice(a, a + len(d)), d))):
        for spec in opt:
            body, f = _split_at(spec, "0")
            a, d = _addr_bytes(body)
            at(int(f), lambda a=a, d=d, w=write: w(a, d))
    for opt, read, label in ((args.dump, emu.read, "$"),
                             (args.dump_ram, lambda a, n: bytes(emu.wram[a:a + n]), "wram "),
                             (args.dump_sram, lambda a, n: bytes(emu.sram[a:a + n]), "sram ")):
        for spec in opt:
            body, f = _split_at(spec, str(end))
            a, n = _addr_len(body)
            at(int(f), lambda a=a, n=n, r=read, l=label: _hexdump(a, r(a, n), f"[{emu.frame}] {l}"))

    def add_watches(specs, brk):
        for spec in specs:
            kind, rng = spec.split(":", 1)
            lo, _, hi = rng.partition("-")
            emu.watch(_num(lo), _num(hi) if hi else None, kind, brk=brk)
    if args.watch:
        emu.log_start(1_000_000)
    add_watches(args.watch, False)
    add_watches(args.brk, True)
    if args.coverage:
        emu.coverage_start()

    hit = None
    for fn in events.get(0, []):
        fn()
    while emu.frame < end:
        f = emu.frame
        emu.buttons = 0
        for mask, first, last in holds:
            if first <= f + 1 <= last:
                emu.buttons |= mask
        hit = emu.step()
        if hit:
            print(f"break: {hit}")
            r = emu.regs()
            print("  " + " ".join(f"{k}={v:X}" if isinstance(v, int) else f"{k}={v}"
                                  for k, v in r.items()))
            break
        for fn in events.get(emu.frame, []):
            fn()

    if emu.frame < end:
        for fn in events.get(end, []):
            fn()

    if args.coverage:
        import numpy as np
        np.save(args.coverage, emu.rom_coverage())
        print(f"wrote {args.coverage}")
    if args.save_srm:
        emu.save_srm(args.save_srm)
    if args.save_state:
        emu.save_state(args.save_state)
    if args.watch:
        log = emu.log()
        overflow = log and log[-1] is None
        log = [h for h in log if h]
        print(f"{len(log)} watch hits{' (log overflowed)' if overflow else ''}")
        count, lo, hi = Counter(), {}, {}
        for h in log:
            key = (h.pc, h.kind, h.watch)
            count[key] += 1
            lo[key] = min(lo.get(key, h.addr), h.addr)
            hi[key] = max(hi.get(key, h.addr), h.addr)
        for key in sorted(count):
            pc, kind, w = key
            span = f"${lo[key]:06X}" + (f"-${hi[key]:06X}" if hi[key] != lo[key] else "")
            print(f"  watch {w} {kind:5} by ${pc >> 16:02X}:{pc & 0xFFFF:04X} x{count[key]}  {span}")
    emu.close()
    return 0 if hit is None or args.brk else 1


if __name__ == "__main__":
    sys.exit(main())
