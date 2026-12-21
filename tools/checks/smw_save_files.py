"""Emulator check: Super Mario World save files and the power-on SRAM check.

usage: python3 tools/checks/smw_save_files.py [baserom_usa.sfc] [outdir]

See docs/comparison/shell.md, "Possible bug: the fourth SMW file is not checked
at power-on". SMW file n lives at $70:1000 + SMWSaveFileOffsets[n] ($000, $08F,
$11E, $1AD): $8D data bytes, then a checksum word so that the byte sum plus the
word is $5A5A; a backup copy sits at +$23C.

1. Makes four real saves: for each file A-D, starts a new game, reaches the
   overworld, sets the exit count ($1FD5) to a marker value and saves through
   the game's own save prompt (prompt $1B87 = 5, as after a castle).
2. "Power-cycles" (a new emulator process loading the .srm) with file A or
   file D damaged (main only, or main + backup) and reports which files
   Shell_CheckSRAM ($00:8C6C) verifies and erases.
3. Opens the damaged file D in SMW and reports what SMW_GM_LoadSaveFile does.
4. Logs every value written to the SMW game mode $0100 during a session and
   whether SMW_GM_EraseFileMenu (mode 09, $30:9AF8) ever runs.

Each power-cycle runs in a child process (one Emulator per process).
"""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
from tools.emu import Emulator  # noqa: E402

OFFS = [0x000, 0x08F, 0x11E, 0x1AD]
COPY = 0x23C
MARK = [11, 22, 33, 44]            # exit counts written into files A-D
NAMES = "ABCD"
# Code addresses (USA from src/usa; EUR located by matching code, the EUR load
# routine is longer: it also copies the good half over the bad one).
ADDRS = {
    "usa": dict(save=0x309BC1, verify_call=0x008D24, erase_call=0x008D2A, verify_sum=0x309DC7,
                load_pass=0x309D04, load_copy=0x309D0A, load_end=0x309D18, repair=None,
                dispatch=0x309306, erase_menu=0x309AF8),
    "eur": dict(save=0x309C0B, verify_call=0x008D26, erase_call=0x008D2C, verify_sum=0x309E32,
                load_pass=0x309D58, load_copy=0x309D75, load_end=0x309D83, repair=0x309D66,
                dispatch=0x309373, erase_menu=0x309B42),
}
A = None


def region(e):
    global A
    A = ADDRS["eur" if e.u8(0x00FFD9) == 2 else "usa"]


def checksum_ok(sram, off):
    b = sram[0x1000 + off:0x1000 + off + 0x8F]
    return (sum(b[:0x8D]) + b[0x8D] + (b[0x8E] << 8)) & 0xFFFF == 0x5A5A


def describe(sram, n):
    o = OFFS[n]
    main = sram[0x1000 + o:0x1000 + o + 0x8F]
    return (f"file {NAMES[n]}: main ok={checksum_ok(sram, o)!s:5} copy ok={checksum_ok(sram, o + COPY)!s:5} "
            f"exits={main[0x8C]:3} checksum word=${main[0x8D] | main[0x8E] << 8:04X} "
            f"all zero={not any(main)}")


def boot_to_game_select(e):
    e.run(630)
    e.press("start", 4)
    e.run_until(lambda e: e.u8(0x7E00E0) == 2 and e.u8(0x7E00E1) == 1, 1500)


def open_smw_file_window(e, n):
    while e.u8(0x7E0218) != 4:                       # game ring position -> SMW
        e.press("right", 4)
        e.run(60)
    e.run(30)
    e.press("start", 4)
    e.run(60)
    for _ in range(8):                               # the cursor may start on the last file used
        if e.u8(0x7E00D1) == n:
            break
        e.press("down", 4)
        e.run(20)
    assert e.u8(0x7E00D0) == 4 and e.u8(0x7E00D1) == n, (e.u8(0x7E00D0), e.u8(0x7E00D1))


def launch_and_wait(e, until, max_frames=4000):
    """Start on the open file window, then mash Start through the SMW title."""
    e.press("start", 4)
    for t in range(max_frames):
        e.step()
        if until(e):
            return True
        if t % 90 == 45:
            e.press("start", 4)
    return False


def in_smw_mode(m):
    return lambda e: e.u8(0x7FFF00) == 10 and e.u8(0x7E0100) == m


def make_saves(rom, srm):
    e = Emulator(rom)
    region(e)
    for n in range(4):
        if n:
            e.reset()
        boot_to_game_select(e)
        open_smw_file_window(e, n)
        assert launch_and_wait(e, in_smw_mode(0x0E)), "no overworld"
        e.run(120)
        e.write(0x7E1FD5, MARK[n])                   # $1F49+$8C: exit count
        e.write(0x7E1B87, 5)                         # open the save prompt
        e.run(60)
        e.log_start()
        e.watch(A["save"], kind="x", brk=False)      # SMW_SaveGameToSRAM
        e.press("a", 4)
        e.run(60)
        hits = e.log()
        e.log_stop()
        e.unwatch()
        print(f"save to file {NAMES[n]}: SMW_SaveGameToSRAM ran {len(hits)}x, $010A = {e.u8(0x7E010A)}")
    sram = bytes(e.sram)
    for n in range(4):
        print("  " + describe(sram, n))
    e.save_srm(srm)


def power_on(rom, srm, out, tag, open_file=None):
    """Child process: boot with this .srm, log the power-on SMW checks."""
    e = Emulator(rom, srm=srm)
    region(e)
    before = bytes(e.sram)
    e.log_start()
    e.watch(A["verify_call"], kind="x", brk=False)    # JSL $30:9DF0 (verify file X)
    e.watch(A["erase_call"], kind="x", brk=False)     # JSL Save_EraseSMWFile
    e.watch(0x701000, 0x701477, kind="w", brk=False)
    e.run(60)
    hits = e.log()
    e.log_stop()
    e.unwatch()
    verifies = sum(h.pc == A["verify_call"] for h in hits)
    erases = sum(h.pc == A["erase_call"] for h in hits)
    written = sorted({(h.addr & 0xFFFF) for h in hits if h.kind == "write"})
    hit_files = sorted({n for a in written for n in range(4)
                        if 0x1000 + OFFS[n] <= a < 0x1000 + OFFS[n] + 0x8F
                        or 0x1000 + OFFS[n] + COPY <= a < 0x1000 + OFFS[n] + COPY + 0x8F})
    print(f"[{tag}] power-on: verify calls={verifies} erase calls={erases} "
          f"SMW files written={[NAMES[n] for n in hit_files]}")
    after = bytes(e.sram)
    for n in range(4):
        changed = before[0x1000 + OFFS[n]:0x1000 + OFFS[n] + 0x8F] != after[0x1000 + OFFS[n]:0x1000 + OFFS[n] + 0x8F]
        print(f"[{tag}]   {describe(after, n)} changed at boot={changed}")
    boot_to_game_select(e)
    open_smw_file_window(e, open_file or 0)
    e.run(30)
    if out:
        e.screenshot(os.path.join(out, f"smw_save_{tag}_window.png"))
    if open_file is None:
        return
    e.log_start()
    e.watch(A["load_pass"], kind="x", brk=False)      # verify passed: copy file -> $1F49
    e.watch(A["load_end"], kind="x", brk=False)       # end of SMW_GM_LoadSaveFile
    e.watch(0x701000, 0x701477, kind="rw", brk=False)
    launch_and_wait(e, in_smw_mode(0x0A), 3000)      # player select
    hits = e.log()
    e.log_stop()
    checked = []
    for h in hits:                                   # first byte summed by each verify pass
        if h.pc == A["verify_sum"] and (h.addr & 0xFFFF) - 0x1000 in (OFFS[open_file], OFFS[open_file] + COPY):
            checked.append("main" if (h.addr & 0xFFFF) - 0x1000 == OFFS[open_file] else "backup")
    copied = sorted(h.addr & 0xFFFF for h in hits if h.pc == A["load_copy"])
    passed = any(h.pc == A["load_pass"] for h in hits)
    print(f"[{tag}] SMW_GM_LoadSaveFile: SMW_VerifySaveFile summed {checked}; passed={passed}; "
          + (f"copied $70:{copied[0]:04X}-$70:{copied[-1]:04X} "
             f"({'main' if copied[0] - 0x1000 == OFFS[open_file] else 'backup copy'}) to $1F49"
             if copied else "nothing copied to $1F49"))
    wr = sorted(h.addr & 0xFFFF for h in hits if h.kind == "write")
    print(f"[{tag}]   SRAM writes while loading: "
          + (f"{len(wr)} bytes $70:{wr[0]:04X}-$70:{wr[-1]:04X}" if wr else "none")
          + f"; after load: {describe(bytes(e.sram), open_file)}")
    e.unwatch()
    print(f"[{tag}]   $010A={e.u8(0x7E010A)} $0109=${e.u8(0x7E0109):02X} (0 = file loaded, $E9 = new game intro) "
          f"$1FD5 exits={e.u8(0x7E1FD5)}")
    for t in range(3000):
        e.step()
        m = e.u8(0x7E0100)
        if m in (0x0E, 0x14):                         # overworld or level
            break
        if t % 90 == 45 and m == 0x0A:
            e.press("start", 4)
    e.run(150)
    print(f"[{tag}]   after player select: SMW mode ${e.u8(0x7E0100):02X} "
          f"({'overworld' if e.u8(0x7E0100) == 0x0E else 'level (intro)' if e.u8(0x7E0100) == 0x14 else '?'}), "
          f"level $13BF={e.u8(0x7E13BF)}")
    if out:
        e.screenshot(os.path.join(out, f"smw_save_{tag}_opened.png"))


def mode_trace(rom, srm):
    """Child process: every value written to $0100 from launch to overworld."""
    e = Emulator(rom, srm=srm)
    region(e)
    boot_to_game_select(e)
    open_smw_file_window(e, 0)
    e.log_start()
    e.watch(0x7E0100, kind="rw", brk=False)
    e.watch(A["erase_menu"], kind="x", brk=False)     # SMW_GM_EraseFileMenu
    launch_and_wait(e, in_smw_mode(0x0E))
    e.run(60)
    hits = e.log()
    run = []
    for h in hits:                                   # LDA $0100 in SMW_RunGameMode = mode dispatched
        if h.kind == "read" and h.pc == A["dispatch"] and (not run or run[-1] != h.value):
            run.append(h.value)
    nine = [f"${h.pc:06X}" for h in hits if h.kind == "write" and h.value == 9 and h.pc >= 0x300000]
    erase = [h for h in hits if h.kind == "exec"]
    print("[mode] SMW modes dispatched by SMW_RunGameMode:", " ".join(f"{v:02X}" for v in run))
    print("[mode] SMW code writing 09 to $0100:", nine)
    print(f"[mode] SMW_GM_EraseFileMenu (${A['erase_menu']:06X}) executed:", len(erase), "times (expect 0)")


def damage(src, dst, n, copy_too):
    b = bytearray(open(src, "rb").read())
    for o in (OFFS[n],) + ((OFFS[n] + COPY,) if copy_too else ()):
        b[0x1000 + o + 0x10] ^= 0x5A                 # one data byte; exit count untouched
    open(dst, "wb").write(b)


def main():
    rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
    out = sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] != "-" else None
    if len(sys.argv) > 3:                            # child process
        kind, srm, tag = sys.argv[3:6]
        if kind == "mode":
            return mode_trace(rom, srm)
        f = sys.argv[6] if len(sys.argv) > 6 else ""
        return power_on(rom, srm, out, tag, int(f) if f else None)
    work = tempfile.mkdtemp(prefix="smw_save_files_")   # honours $TMPDIR
    good = os.path.join(work, "good.srm")
    print("== making real saves in files A-D (exit counts", MARK, ")")
    make_saves(rom, good)

    def child(*args):
        r = subprocess.run([sys.executable, __file__, rom, out or "-"] + list(args),
                           capture_output=True, text=True)
        sys.stdout.write(r.stdout)
        if r.returncode:
            sys.stdout.write(r.stderr)

    print("\n== power-on with intact saves (expect nothing erased)")
    child("boot", good, "intact")
    cases = [("A_both", 0, True, None), ("D_both", 3, True, 3), ("A_main", 0, False, 0), ("D_main", 3, False, 3)]
    for tag, n, both, opn in cases:
        srm = os.path.join(work, tag + ".srm")
        damage(good, srm, n, both)
        print(f"\n== power-on with file {NAMES[n]} damaged ({'main + backup' if both else 'main only'})")
        child("boot", srm, tag, "" if opn is None else str(opn))
    print("\n== game-mode trace (is mode 09 reachable?)")
    child("mode", good, "mode")


if __name__ == "__main__":
    main()
