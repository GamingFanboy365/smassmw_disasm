"""Speed test on the Game Boy Advance (docs/ports.md, stage 7).

    python3 -m tools.port.gba usa smb1

Builds the game code and the console runtime for the GBA, without picture and sound, runs a
script from tools.port.compare on it in the mGBA emulator, and reports how many of
the GBA's cycles each frame takes.  The work RAM at the end must be the same as the desktop build's.

Needs gcc-arm-none-eabi, libnewlib-arm-none-eabi and libmgba-dev, and `make port`.
The ROM image it makes contains the game: it is a build product, never committed.
"""

import argparse
import collections
import concurrent.futures
import ctypes as C
import glob
import os
import re
import subprocess
import sys

import numpy as np

from tools.port.compare import PAD, ROOT, Port, parse

FRAME = 280896                      # GBA cycles per frame
CC = "arm-none-eabi-gcc"
FLAGS = ("-mcpu=arm7tdmi -mthumb-interwork -O2 -std=gnu11 -w -DPORT_GBA -DPORT_NO_DSP -Iport/core "
         "-ffunction-sections -fdata-sections").split()


def newer(out, *sources):
    return not os.path.exists(out) or any(os.path.getmtime(s) > os.path.getmtime(out) for s in sources)


def run(*args):
    subprocess.run(args, check=True, cwd=ROOT)


def link(*args):
    """newlib warns about files and processes, which the game has no use for."""
    r = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(r.stderr)


def objects(region, out):
    """Compile everything that is out of date, four files at a time."""
    headers = glob.glob(os.path.join(ROOT, "port/core/*.h"))
    hand_headers = headers + glob.glob(os.path.join(ROOT, "port/game/*.h")) \
        + [os.path.join(ROOT, "build/port", region, "labels.h")]
    jobs, objs = [], []
    game = sorted(glob.glob(os.path.join(ROOT, "build/port", region, "*.c")))
    # Code that runs all the time goes to the fast memory, as 32-bit code.
    hand = sorted(glob.glob(os.path.join(ROOT, "port/game/*.c")))
    for f in game + hand + [os.path.join(ROOT, "port", p) for p in
                     ("core/snes.c", "core/spc700.c", "gba/main.c", "gba/video.c", "gba/crt0.s")]:
        fast = f.endswith(("snes.c", "spc700.c"))
        o = os.path.join(out, "fast_" * fast + os.path.basename(f).rsplit(".", 1)[0] + ".o")
        objs.append(o)
        if newer(o, f, *(hand_headers if f in hand else headers)):
            jobs.append([CC, *FLAGS, "-Ibuild/port/" + region, "-marm" if fast else "-mthumb", "-c", "-o", o, f])
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        list(pool.map(lambda j: run(*j), jobs))
    return objs


def tables(region, script, out):
    """The entry-point map, the input script and the game, as one assembler file."""
    with open(os.path.join(ROOT, "build/port", region, "table.c")) as fh:
        pcs = [int(x) for x in re.findall(r"^\{(\d+),\d", fh.read(), re.M)]
    entry = np.zeros((64, 0x8000), "<u2")
    for n, pc in enumerate(pcs):
        entry[pc >> 16, pc & 0x7FFF] = n + 1
    entry.tofile(os.path.join(out, "entries.bin"))
    runs = []
    for k in script:
        pad = sum(PAD[b] for b in k.split("+") if b)
        if runs and runs[-1][0] == pad and runs[-1][1] < 65535:
            runs[-1][1] += 1
        else:
            runs.append([pad, 1])
    np.array(runs + [[0, 0]], "<u2").tofile(os.path.join(out, "script.bin"))
    asm = os.path.join(out, "data.s")
    with open(asm, "w") as fh:
        fh.write(".section .rodata\n")
        for name, path in (("port_entry_map", "entries.bin"), ("script", "script.bin"),
                           ("rom_image", os.path.join(ROOT, "baserom_%s.sfc" % region))):
            fh.write(".balign 4\n.global %s\n%s:\n.incbin \"%s\"\n" % (name, name, os.path.join(out, path)))
        fh.write(".global rom_end\nrom_end:\n")
    obj = os.path.join(out, "data.o")
    run(CC, "-c", "-o", obj, asm)
    return obj


def desktop(region, script):
    """Work RAM after the script on the desktop build."""
    with open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb") as fh:
        port = Port(region, fh.read())
    C.c_int.in_dll(port.lib, "ppu_draw").value = 0
    for k in script:
        err = port.step(sum(PAD[b] for b in k.split("+") if b))
        if err:
            raise SystemExit(err)
    return np.ctypeslib.as_array(port.wram).copy()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region")
    ap.add_argument("script")
    ap.add_argument("--frames", type=int, help="only the first frames of the script")
    ap.add_argument("--worst", type=int, default=0, help="list the slowest frames of play")
    ap.add_argument("--profile", type=int, default=0, help="list where the time goes, over this many frames")
    args = ap.parse_args()
    out = os.path.join(ROOT, "build/port/gba", args.region)
    os.makedirs(out, exist_ok=True)
    script = parse(args.script)[:args.frames]
    objs = objects(args.region, out) + [tables(args.region, script, out)]
    elf, rom = os.path.join(out, "test.elf"), os.path.join(out, "test.gba")
    link(CC, "-mcpu=arm7tdmi", "-mthumb", "-mthumb-interwork", "-nostartfiles", "-specs=nosys.specs",
        "-Wl,--gc-sections,--wrap=apu_run,--no-warn-rwx-segments", "-T", "port/gba/gba.ld", "-o", elf, *objs)
    run("arm-none-eabi-objcopy", "-O", "binary", "-R", ".ewram", "-R", ".save", elf, rom)
    harness = os.path.join(out, "harness")
    source = os.path.join(ROOT, "port/gba/harness.c")
    if newer(harness, source):
        run("gcc", "-O2", "-o", harness, source, "-lmgba")
    names = subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout
    sym = {x.split()[2]: x.split()[0] for x in names.splitlines() if len(x.split()) == 3}
    times, ram = os.path.join(out, "times.txt"), os.path.join(out, "wram.bin")
    last = max((i for i, k in enumerate(script) if k == "start"), default=0) + 300
    prof = os.path.join(out, "profile.txt")
    r = subprocess.run([harness, rom, "0x" + sym["mailbox"], "0x" + sym["wram"], times, ram]
                       + ([prof, str(last), str(args.profile)] if args.profile else []))
    if r.returncode:
        sys.exit(1)
    a, b = desktop(args.region, script), np.fromfile(ram, np.uint8)
    wrong = np.nonzero(a != b)[0]
    print("work RAM after %d frames: %s" % (len(script), "same as the desktop build" if not len(wrong) else
                                            "%d BYTES DIFFER, first $7E%04X" % (len(wrong), wrong[0])))
    t = np.loadtxt(times, dtype=np.int64, ndmin=2)
    play = t[last:] if last < len(t) else t
    code = play[:, 0] - play[:, 1]
    print("cartridge image: %.1f MB" % (os.path.getsize(rom) / 1e6))
    print("%d frames of play; share of a GBA frame (%d cycles):" % (len(play), FRAME))
    for name, v in (("game code and hardware layer", code), ("sound CPU, interpreted", play[:, 1])):
        print("  %-30s average %6.1f%%  half of the frames %6.1f%%  95 of 100 %6.1f%%  slowest %6.1f%%"
              % (name, *(100 * x / FRAME for x in (v.mean(), *np.percentile(v, (50, 95)), v.max()))))
    print("  game code over budget in %d frames" % (code > FRAME).sum())
    for i in np.argsort(-code)[:args.worst]:
        print("  frame %d: %.0f%%" % (i + last, 100 * code[i] / FRAME))
    if args.profile:
        show_profile(prof, names, args.profile)


def show_profile(path, names, frames, most=40):
    """Cycles per function."""
    sym = sorted((int(a, 16) & ~1, n) for a, k, n in
                 (x.split() for x in names.splitlines() if len(x.split()) == 3) if k in "tT" and n[0] != "$")
    at = np.array([a for a, _ in sym])
    sums = collections.Counter()
    for a, c in np.loadtxt(path, dtype=np.int64, ndmin=2):
        sums[sym[max(np.searchsorted(at, a, "right") - 1, 0)][1]] += c
    total = sum(sums.values())
    print("where the time goes (%d frames, %.0f%% of a GBA frame each):" % (frames, 100 * total / frames / FRAME))
    with open(os.path.join(os.path.dirname(path), "../../", os.path.basename(os.path.dirname(path)), "table.c")) as fh:
        game = set(re.findall(r"^\{(\w+),\"", fh.read(), re.M))
    for f in glob.glob(os.path.join(ROOT, "port/game/*.c")):    # the parts of the hand-written code
        obj = os.path.join(os.path.dirname(path), os.path.basename(f)[:-2] + ".o")
        nm = subprocess.run(["arm-none-eabi-nm", "--defined-only", obj], capture_output=True, text=True, check=True)
        game |= {x.split()[2] for x in nm.stdout.splitlines() if x.split()[1] in "tT"}
    sound = {"apu_run_to", "apu_run", "clock_until", "clock_to_access", "operand", "rd", "wr", "alu", "rmw", "step",
             "timer_tick", "adc", "cmp", "branch", "call", "psw", "set_psw", "boot_step", "port_lead", "first_access"}
    group = collections.Counter()
    for n, c in sums.items():
        group["waiting" if n in game and n.endswith("_MainLoop") else "game code" if n in game else
              "sound CPU" if n in sound else "hardware layer"] += c
    for n, c in group.most_common():
        print("  %-16s %6.1f%% of a GBA frame" % (n, 100 * c / frames / FRAME))
    for n, c in sums.most_common(most):
        print("  %5.1f%%  %s" % (100 * c / total, n))


if __name__ == "__main__":
    main()
