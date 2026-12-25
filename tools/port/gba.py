"""Speed test on the Game Boy Advance (docs/ports.md, stage 7).

    python3 -m tools.port.gba usa smb1

Builds the game code and the console runtime for the GBA, runs a
script from tools.port.compare on it in the mGBA emulator, and reports how many of
the GBA's cycles each frame takes.  The work RAM at the end must be the same as the desktop build's.

Needs gcc-arm-none-eabi, libnewlib-arm-none-eabi and libmgba-dev, and `make port`.
The ROM image it makes contains the game: it is a build product, never committed.
"""

import argparse
import contextlib
import collections
import concurrent.futures
import ctypes as C
import fcntl
import glob
import os
import re
import shutil
import subprocess
import sys

import numpy as np

from tools.port import gba_sound
from tools.port.compare import PAD, ROOT, Port, parse

FRAME = 280896                      # GBA cycles per frame
CC = "arm-none-eabi-gcc"
SOUND = ["gba/%s.c" % n for n in ("sound", "music", "effects", "mixer")]
quiet = False                       # --no-sound: gba/quiet.c, which only answers the games, instead of those
FLAGS = ("-g -mcpu=arm7tdmi -mthumb-interwork -O2 -std=gnu11 -w -DPORT_GBA -DPORT_NO_DSP -Iport/core "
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


def objects(region, out, slow_cart=False):
    """Compile everything that is out of date, four files at a time."""
    headers = glob.glob(os.path.join(ROOT, "port/core/*.h"))
    gba_headers = headers + glob.glob(os.path.join(ROOT, "port/gba/*.h"))
    hand_headers = headers + glob.glob(os.path.join(ROOT, "port/game/*.h")) \
        + [os.path.join(ROOT, "build/port", region, "labels.h")]
    with open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb") as fh:
        gba_sound.write(fh.read(), out)
    jobs, objs = [], []
    game = sorted(glob.glob(os.path.join(ROOT, "build/port", region, "*.c")))
    # Code that runs all the time goes to the fast memory, as 32-bit code.
    hand = sorted(glob.glob(os.path.join(ROOT, "port/game/*.c")))
    for f in game + hand + [os.path.join(ROOT, "port", p) for p in
                     ("core/snes.c", *(["gba/quiet.c"] if quiet else SOUND + ["gba/speaker.c"]), "gba/mix.s",
                      "gba/main.c", "gba/cart.c", "gba/video.c",
                      "gba/mode1.c", "gba/plan.c", "gba/columns.c", "gba/masks.c", "gba/squeeze.c", "gba/bar.c", "gba/affine.c", "gba/menu.c", "gba/view.c",
                      "gba/controls.c", "gba/cast.c", "gba/crt0.s")]:
        fast = f.endswith(("snes.c", "gba/video.c", "gba/mode1.c", "gba/cart.c"))
        o = os.path.join(out, "fast_" * fast + os.path.basename(f).rsplit(".", 1)[0] + ".o")
        flags = FLAGS
        if f.endswith("snes.c"):                # smaller, so that it fits the fast memory better
            flags = [x for x in FLAGS if x != "-fdata-sections"] + ["-fno-data-sections", "-fsection-anchors"]
        if f.endswith("mode1.c"):
            flags = ["-Os" if x == "-O2" else x for x in FLAGS]
        if slow_cart and f.endswith("cart.c"):
            o, flags = o.replace("cart.o", "slowcart.o"), FLAGS + ["-DTEST_SLOW_CART"]
        objs.append(o)
        if newer(o, f, *(hand_headers if f in hand else gba_headers if "port/gba" in f else headers)):
            jobs.append([CC, *flags, "-Ibuild/port/" + region, "-I" + out, "-marm" if fast else "-mthumb", "-c", "-o", o, f])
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
                           ("sound_data", "sound.bin"), ("rom_image", os.path.join(ROOT, "baserom_%s.sfc" % region))):
            fh.write(".balign 4\n.global %s\n%s:\n.incbin \"%s\"\n" % (name, name, os.path.join(out, path)))
        fh.write(".global rom_end\nrom_end:\n.balign 4\n.global rom_is_pal\nrom_is_pal:\n.word %d\n"
                 % (region == "eur"))
    obj = os.path.join(out, "data.o")
    run(CC, "-c", "-o", obj, asm)
    return obj


@contextlib.contextmanager
def alone(out):
    """Tests that run at the same time share the folder: one builds, the others wait."""
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "lock"), "w") as fh:
        fcntl.flock(fh, fcntl.LOCK_EX)
        yield


def quiet_library(region, out):
    """The desktop build with the GBA's player instead of the sound CPU, so that both answer at the same time."""
    with alone(out):
        return quiet_library_alone(region, out)


def quiet_library_alone(region, out):
    lib = os.path.join(out, "libquiet.so" if quiet else "libsound.so")
    asm = os.path.join(out, "sound_data.s")
    with open(asm, "w") as fh:
        fh.write('.section .rodata\n.global sound_data\n.balign 4\nsound_data:\n.incbin "%s"\n.section .note.GNU-stack,"",%%progbits\n'
                 % os.path.join(out, "sound.bin"))
    objs = [o for o in glob.glob(os.path.join(ROOT, "build/port", region, "obj", "*.o"))
            if not o.endswith(("core_spc700.o", "core_dsp.o", "desktop_main.o"))]
    sources = [os.path.join(ROOT, "port", f) for f in (["gba/quiet.c"] if quiet else SOUND)]
    if newer(lib, os.path.join(ROOT, "port/gba/sound.h"), *sources, *objs):
        run("gcc", "-O2", "-std=gnu11", "-fPIC", "-shared", "-Iport/core", "-I" + out, "-o", lib, asm, *sources, *objs)
    return lib


def desktop(region, script, out):
    """Work RAM after the script on the desktop build."""
    os.environ["PORT_LIB"] = quiet_library(region, out)
    with open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb") as fh:
        port = Port(region, fh.read())
    C.c_int.in_dll(port.lib, "ppu_draw").value = 0
    for k in script:
        err = port.step(sum(PAD[b] for b in k.split("+") if b))
        if err:
            raise SystemExit(err)
    return np.ctypeslib.as_array(port.wram).copy()


def pictures(region, script, out, rom, sym, start, tops=(0, 32, 64)):
    """Compare what the GBA shows with the desktop build's picture, colour by colour.

    The GBA gets a fixed view without status bar, once for each of `tops`; together
    they cover all 224 rows.  Both have the same rows and columns then, so nothing may differ."""
    def one(top):
        f = os.path.join(out, "pictures%d.bin" % top)
        env = dict(os.environ, PICTURES=f, FROM=str(start), TEST_VIEW="0x" + sym["test_view"], TOP=str(top))
        subprocess.run([os.path.join(out, "harness"), rom, "0x" + sym["mailbox"], "0x" + sym["wram"],
                        os.path.join(out, "times%d.txt" % top), os.path.join(out, "wram%d.bin" % top)],
                       env=env, check=True)
        return np.memmap(f, np.dtype([("n", "<u4"), ("px", "<u2", (160, 240))]), "r")

    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        shown = dict(zip(tops, pool.map(one, tops)))
    os.environ["PORT_LIB"] = quiet_library(region, out)
    with open(os.path.join(ROOT, "baserom_%s.sfc" % region), "rb") as fh:
        port = Port(region, fh.read())
    frame = np.ctypeslib.as_array((C.c_uint16 * (240 * 256)).in_dll(port.lib, "ppu_frame")).reshape(240, 256)
    draw = C.c_int.in_dll(port.lib, "ppu_draw")
    draw.value = 0
    at = {top: {int(n): k for k, n in enumerate(p["n"])} for top, p in shown.items()}
    result = []                         # picture number, mode, rows of the console's picture that differ, pixels
    for k, b in enumerate(script):
        draw.value = k + 1 >= start
        port.step(sum(PAD[x] for x in b.split("+") if x))
        if k + 1 < start:
            continue
        bad = np.zeros((224, 240), bool)
        found = 0
        for top in tops:
            i = at[top].get(k + 1)
            if i is not None:
                found += 1
                bad[top:top + 160] |= shown[top]["px"][i] != frame[top:top + 160, 8:248]
        if found:
            result.append((k + 1, port.regs[5] & 7, np.nonzero(bad.any(axis=1))[0], int(bad.sum())))
    return result


def report(result):
    ours = [x for x in result if x[1] in (1, 3)]
    same = sum(not x[3] for x in ours)
    print("%d pictures compared, %d identical, %d different; %d in modes the GBA build can't show yet"
          % (len(ours), same, len(ours) - same, len(result) - len(ours)))
    runs = []
    for n, _, rows, count in ours:
        if not count:
            continue
        if runs and runs[-1][1] == n - 1:
            runs[-1][1] = n
            runs[-1][2] = max(runs[-1][2], count)
            runs[-1][3] = min(runs[-1][3], rows[0])
            runs[-1][4] = max(runs[-1][4], rows[-1])
        else:
            runs.append([n, n, count, rows[0], rows[-1]])
    for a, b, count, top, bottom in runs[:40]:
        print("  %d-%d: up to %d of 53760 pixels, rows %d-%d" % (a, b, count, top, bottom))
    return runs


def header(rom, logo=None):
    """The checksum in the header, without which a real GBA does not start a cartridge.  It also wants
    Nintendo's logo there, which this repository does not have: it can be taken from another GBA game."""
    with open(rom, "r+b") as fh:
        head = bytearray(fh.read(0xC0))
        if logo:
            with open(logo, "rb") as other:
                head[4:0xA0] = other.read(0xA0)[4:]
        head[0xBD] = -(sum(head[0xA0:0xBD]) + 0x19) & 255
        fh.seek(0)
        fh.write(head)


def build(region, script, logo=None, slow_cart=False):
    """Compile and link everything.  Returns the folder, the ROM image and the symbols."""
    out = os.path.join(ROOT, "build/port/gba", region)
    with alone(out):
        return build_alone(region, script, logo, slow_cart, out)


def build_alone(region, script, logo, slow_cart, out):
    objs = objects(region, out, slow_cart) + [tables(region, script, out)]
    name = os.path.join(out, "test" if script else "game")      # a test with a script doesn't replace the others' image
    elf, rom, new = name + ".elf", name + ".gba", name + ".new"
    link(CC, "-mcpu=arm7tdmi", "-mthumb", "-mthumb-interwork", "-nostartfiles", "-specs=nosys.specs",
         "-Wl,--gc-sections,--no-warn-rwx-segments", "-T", "port/gba/gba.ld", "-o", elf, *objs)
    run("arm-none-eabi-objcopy", "-O", "binary", "-R", ".ewram", elf, new)
    header(new, logo)
    os.replace(new, rom)                    # whoever reads the old one goes on with it
    names = subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout
    return out, rom, names, {x.split()[2]: x.split()[0] for x in names.splitlines() if len(x.split()) == 3}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("region")
    ap.add_argument("script", help='"game": make the cartridge image to play; or a script of tools.port.compare to test with')
    ap.add_argument("--frames", type=int, help="only the first frames of the script")
    ap.add_argument("--pictures", type=int, metavar="FROM",
                    help="compare the picture with the desktop build's, from this frame on")
    ap.add_argument("--worst", type=int, default=0, help="list the slowest frames of play")
    ap.add_argument("--profile", type=int, default=0, help="list where the time goes, over this many frames")
    ap.add_argument("--logo", metavar="GAME.gba", help="copy the boot logo from this GBA game, for a real GBA")
    ap.add_argument("--no-sound", action="store_true", help="without the player, to see what it costs")
    ap.add_argument("--slow-cart", action="store_true", help="behave as on a cartridge that is too slow")
    args = ap.parse_args()
    global quiet
    quiet = args.no_sound
    if args.script == "game":
        rom = build(args.region, [], args.logo, args.slow_cart)[1]
        to = os.path.join(ROOT, "build/port/gba", "smas-%s.gba" % args.region)
        shutil.copyfile(rom, to)
        print("%s: %.1f MB%s" % (os.path.relpath(to, ROOT), os.path.getsize(to) / 1e6,
                                 "" if args.logo else ", for emulators (a real GBA needs --logo)"))
        return
    script = parse(args.script)[:args.frames]
    out, rom, names, sym = build(args.region, script, args.logo, args.slow_cart)
    harness = os.path.join(out, "harness")
    source = os.path.join(ROOT, "port/gba/harness.c")
    if newer(harness, source):
        run("gcc", "-O2", "-o", harness, source, "-lmgba")
    times, ram = os.path.join(out, "times.txt"), os.path.join(out, "wram.bin")
    last = max((i for i, k in enumerate(script) if k == "start"), default=0) + 300
    prof = os.path.join(out, "profile.txt")
    if args.pictures is not None:
        report(pictures(args.region, script, out, rom, sym, args.pictures))
        return
    r = subprocess.run([harness, rom, "0x" + sym["mailbox"], "0x" + sym["wram"], times, ram]
                       + ([prof, str(last), str(args.profile)] if args.profile else []))
    if r.returncode:
        sys.exit(1)
    a, b = desktop(args.region, script, out), np.fromfile(ram, np.uint8)
    wrong = np.nonzero(a != b)[0]
    print("work RAM after %d frames: %s" % (len(script), "same as the desktop build" if not len(wrong) else
                                            "%d BYTES DIFFER, first $7E%04X" % (len(wrong), wrong[0])))
    t = np.loadtxt(times, dtype=np.int64, ndmin=2)
    play = t[last:] if last < len(t) else t
    code = play[:, 0]
    print("cartridge image: %.1f MB" % (os.path.getsize(rom) / 1e6))
    print("%d frames of play; share of a GBA frame (%d cycles):" % (len(play), FRAME))
    for name, v in (("game code and hardware layer", code), ("putting up the picture", play[:, 1])):
        print("  %-30s average %6.1f%%  half of the frames %6.1f%%  95 of 100 %6.1f%%  slowest %6.1f%%"
              % (name, *(100 * x / FRAME for x in (v.mean(), *np.percentile(v, (50, 95)), v.max()))))
    print("  over budget in %d frames" % (play.sum(axis=1) > FRAME).sum())
    for i in np.argsort(-code)[:args.worst]:
        print("  frame %d: %.0f%%" % (i + last, 100 * code[i] / FRAME))
    if args.profile:
        show_profile(prof, names, args.profile)


# What makes the sound: it runs once for each picture of the GBA, also while the game waits for the test.
SOUND_CODE = ("mix", "mix_", "voice", "keys", "echoes", "chip", "music_", "effects_", "sound_", "second_half", "exchange", "play_note", "playing",
              "set_pitch", "set_slide", "set_tempo", "set_instrument", "start_voice", "copy_to_chip", "interrupt", "next_random", "be_late")


def show_profile(path, names, frames, most=40, pictures=None):
    """Cycles per function.  pictures: how many the GBA showed in these frames of the game, if it had to wait."""
    sym = sorted((int(a, 16) & ~1, n) for a, k, n in
                 (x.split() for x in names.splitlines() if len(x.split()) == 3) if k in "tT" and n[0] != "$")
    at = np.array([a for a, _ in sym])
    sums = collections.Counter()
    counts = np.loadtxt(path, dtype=np.int64, ndmin=2)
    # Loops of a few instructions in these two only wait: for the test's next frame, or for the end of the picture.
    often = np.percentile(counts[:, 1], 99.9)
    for a, c in counts:
        name = sym[max(np.searchsorted(at, a, "right") - 1, 0)][1]
        sums["(waiting)" if name in ("main", "video_show") and c > often else name] += c
    waited = sums.pop("(waiting)", 0)
    code = set(sums) & {n for n in sums if n in SOUND_CODE or n.startswith(tuple(x for x in SOUND_CODE if x[-1] == "_"))}
    for n in code:
        sums[n] = sums[n] * frames // (pictures or frames)
    total = sum(sums.values())
    print("where the time goes (%d frames, %.0f%% of a GBA frame each without waiting):" % (frames, 100 * total / frames / FRAME))
    with open(os.path.join(os.path.dirname(path), "../../", os.path.basename(os.path.dirname(path)), "table.c")) as fh:
        game = set(re.findall(r"^\{(\w+),\"", fh.read(), re.M))
    for f in glob.glob(os.path.join(ROOT, "port/game/*.c")):    # the parts of the hand-written code
        obj = os.path.join(os.path.dirname(path), os.path.basename(f)[:-2] + ".o")
        nm = subprocess.run(["arm-none-eabi-nm", "--defined-only", obj], capture_output=True, text=True, check=True)
        game |= {x.split()[2] for x in nm.stdout.splitlines() if x.split()[1] in "tT"}
    group = collections.Counter(waiting=waited)
    for n, c in sums.items():
        group["sound" if n in code else "waiting" if n == "(waiting)" or n in game and n.endswith("_MainLoop") else "game code" if n in game else
              "hardware layer"] += c
    for n, c in group.most_common():
        print("  %-16s %6.1f%% of a GBA frame" % (n, 100 * c / frames / FRAME))
    for n, c in sums.most_common(most):
        print("  %5.1f%%  %s" % (100 * c / frames / FRAME, n))


if __name__ == "__main__":
    main()
