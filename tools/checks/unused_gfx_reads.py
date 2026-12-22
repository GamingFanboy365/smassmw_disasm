"""Emulator check: are the unused graphics blocks ever read or DMA'd?

usage: python3 tools/checks/unused_gfx_reads.py [baserom_usa.sfc] [outdir] [SCENARIO ...]

See docs/unused_and_hidden.md, "Unused graphics and data (data
classification round)". Puts a read watch (CPU reads and the source block of
every CPU->PPU/WRAM DMA) on each range below and records ROM coverage, then
plays scripted sessions, one process per scenario:

  shell  boot and 40,000 frames with no input (title, attract), then the
         game select and every game's file select (Select, Up/Down)
  smb1   SMB1 title demo (3,000 frames idle), then 14 world/level starts
         (file-select world/level poked: $80/$B0/$C0), 2,500 frames of
         random play each, 2-player game so Luigi plays after a death,
         power-up $0756 set to 1/2 part of the time (the endings are not
         reached)
  ll     Lost Levels the same (start world/level/area poked in $7F:FB00-02),
         Luigi chosen ($077A = 1) for half of the starts
  smb2   SMB2 title idle 3,000 frames, then all 20 levels (char select
         $0533/$0635 poked), each with a different character, 2,500 frames;
         then the ending (level $13 with the area-exit code $04ED = 3)
  smb3   SMB3 title idle 4,000 frames, then each world 1-8 (saved world
         $7F:FB00 poked at the title menu) with 5,000 frames of random play
         that walks the map and enters levels
  smw    SMW title and attract demo (4,000 frames idle), then 48 levels
         (level number $0E replaced when SMW_LoadLevelPointers $35:D8B7
         runs after entering Yoshi's House), 1,200 frames each
  smwall SMW: all 512 level numbers, 300 frames each, Mario holding right

All random input is seeded, so runs repeat. Prints, per range, the number of
watch hits, the reading PCs and the ROM bytes flagged READ / DMAREAD by the
coverage map. outdir gets a screenshot at the end of each scenario.
"""
import json
import os
import random
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)

RANGES = [("shell 02:A000", 0x02A000, 0x02B3FF), ("shell 02:B600", 0x02B600, 0x02FFFF),
          ("smb1 0A:E000", 0x0AE000, 0x0AFFFF)]
RANGES += [("smb1 tail %d" % n, 0x06C600 + n * 0x800, 0x06C7FF + n * 0x800) for n in range(8)]
RANGES += [("ll tail %d" % n, 0x10C600 + n * 0x800, 0x10C7FF + n * 0x800) for n in range(8)]
RANGES += [("smb2 16:8000", 0x168000, 0x16BFFF), ("smb2 17:C800", 0x17C800, 0x17CFFF),
           ("smb3 40:F800", 0x40F800, 0x40FFFF), ("smb3 43:D800", 0x43D800, 0x43DFFF),
           ("smb3 45:D800", 0x45D800, 0x45DFFF), ("smw 37:F9DB", 0x37F9DB, 0x37FBF2)]
# used neighbours, as a positive control (coverage flags only)
CONTROLS = [("shell palette 02:B400", 0x02B400, 0x02B5FF), ("smb1 Mario rows 0A:8000", 0x0A8000, 0x0ABFFF),
            ("smb1 Luigi rows 0A:C000", 0x0AC000, 0x0ADFFF),
            ("smb1 anim frames 06:C000", 0x06C000, 0x06C5FF), ("ll anim frames 10:C000", 0x10C000, 0x10C5FF),
            ("smb2 player sheet 2F:8000", 0x2F8000, 0x2FC1FF), ("smb2 ending sheet 17:C000", 0x17C000, 0x17C7FF),
            ("smb3 sprite gfx 41:F800", 0x41F800, 0x41FFEE), ("smb3 sprite gfx 42:B000", 0x42B000, 0x42B7FF),
            ("smb3 first half 40:F000", 0x40F000, 0x40F7FF), ("smb3 first half 43:D000", 0x43D000, 0x43D7FF),
            ("smb3 first half 45:D000", 0x45D000, 0x45D7FF), ("smb3 twin block 42:D800", 0x42D800, 0x42DFFF),
            ("smw sine table 37:F7DB", 0x37F7DB, 0x37F9DA), ("smw line ptrs 37:FBF3", 0x37FBF3, 0x37FC32)]
SCENARIOS = ["shell", "smb1", "ll", "smb2", "smb3", "smw", "smwall"]


def off(a):
    return ((a >> 16) & 0x7F) * 0x8000 + (a & 0x7FFF)


class Rec:
    def __init__(self, e):
        self.e = e
        self.hits = {}
        self.overflow = False
        for _, lo, hi in RANGES:
            e.watch(lo, hi, kind="r", brk=False)
        e.log_start(4000000)
        e.coverage_start()

    def flush(self):
        for h in self.e.log():
            if h is None:
                self.overflow = True
                continue
            if h.watch >= len(RANGES):            # helper execute watches
                continue
            name = RANGES[h.watch][0]
            key = "%s|%06X" % (name, h.pc)
            d = self.hits.setdefault(key, {"n": 0, "lo": h.addr, "hi": h.addr, "v": h.value})
            d["n"] += 1
            d["lo"], d["hi"] = min(d["lo"], h.addr), max(d["hi"], h.addr)

    def result(self):
        self.flush()
        cov = self.e.rom_coverage()
        flags = {}
        for name, lo, hi in RANGES + CONTROLS:
            seg = cov[off(lo):off(hi) + 1]
            flags[name] = [int(((seg & 0x4) != 0).sum()), int(((seg & 0x10) != 0).sum())]
        return {"hits": self.hits, "flags": flags, "frames": self.e.frame, "overflow": self.overflow}


def run_random(e, rec, frames, rng, choices, start_if=None, seen=None):
    f = 0
    while f < frames:
        if seen is not None:                   # seen: {address: set of values}
            for a, vals in seen.items():
                vals.add(e.u8(a))
        if start_if is not None and start_if():
            e.press("start", 4)
            e.run(40)
            f += 46
            continue
        b, n = rng.choice(choices), rng.randint(6, 50)
        e.run(n, buttons=b)
        f += n
        if f % 600 < 50:
            rec.flush()


def to_select(e):
    e.run(600)
    e.press("start", 4)
    e.run(300)


def pick(e, g):
    for _ in range(10):
        if e.u8(0x7E0218) == g:
            return
        e.press("right", 4)
        e.run(40)
    raise SystemExit("game select cursor did not reach %d" % g)


SMB1_KEYS = ["right+y", "right+y", "right+y+b", "right+b", "right", "left", "down", "b", "right+y+x", "up", "y"]


def sc_shell(e, rec, log):
    e.run(40000)
    e.reset()
    to_select(e)
    st = e.save_state()
    for g in range(5):
        e.load_state(st)
        pick(e, g)
        e.press("start", 4)
        e.run(150)
        for b in ("select", "down", "down", "select", "up", "left", "right"):
            e.press(b, 4)
            e.run(40)
        log.append("file select %d visited" % g)


def smbx_in_play(e):
    return e.u8(0x7E0770) == 1 and e.u8(0x7E0772) == 3


def sc_smb1(e, rec, log, ll=False):
    g = 1 if ll else 0
    to_select(e)
    pick(e, g)
    e.press("start", 4)
    e.run(150)
    fs = e.save_state()
    e.press("start", 4)                       # file A -> title, then idle: title demo
    e.run(3000)
    log.append("title idle: mode $0770=%d" % e.u8(0x7E0770))
    rng = random.Random(g + 1)
    seen = {0x7E0EC2: set(), 0x7E0756: set(), 0x7E075F: set()}
    starts = [(1, 1), (1, 2), (1, 4), (2, 2), (2, 3), (3, 1), (3, 4), (4, 2), (5, 1), (5, 4), (6, 3), (7, 2),
              (7, 4), (8, 2)]
    for i, (w, lv) in enumerate(starts):
        e.load_state(fs)
        if not ll:
            e.write(0x7E0080, 8)
            e.write(0x7E00B0, w)
            e.write(0x7E00C0, lv)
        for _ in range(40):
            if smbx_in_play(e):
                break
            if ll:
                e.write(0x7FFB00, w - 1)
                e.write(0x7FFB01, lv - 1)
                e.write(0x7FFB02, lv - 1)
                e.write(0x7E0F03, 0)
                if e.u8(0x7E0770) == 0:
                    e.write(0x7E077A, i & 1)
            elif e.u8(0x7E0770) == 0:
                e.write(0x7E077A, 1)              # two players
            e.press("start", 4)
            e.run(50)
        e.run(150)
        log.append("start %d-%d: world %d level %d area %d luigi %d" % (
            w, lv, e.u8(0x7E075F) + 1, e.u8(0x7E075C) + 1, e.u8(0x7E0760), e.u8(0x7E0EC2)))
        if i % 3 == 1:
            e.write(0x7E0756, 2 if i % 2 else 1)
        run_random(e, rec, 2500, rng, SMB1_KEYS, lambda: e.u8(0x7E0770) != 1, seen)
    log.append("seen during play: player $0EC2 %s, power-up $0756 %s, world $075F %s" % (
        sorted(seen[0x7E0EC2]), sorted(seen[0x7E0756]), sorted(v + 1 for v in seen[0x7E075F])))


def find(e, start, n, pat):
    data = bytes(e.read(start, n))
    i = data.find(pat)
    return start + i if i >= 0 else None


def sc_smb2(e, rec, log):
    import re
    bank11 = bytes(e.read(0x118000, 0x8000))
    m = re.search(rb"\x9C\x17\x02\x20(..)\x20(..)\x20(..)\xA9\xFF\x8D\x47\x05\x80(.)", bank11, re.S)
    charsel = 0x110000 | int.from_bytes(m.group(1), "little")
    ending = find(e, 0x138000, 0x8000, bytes.fromhex("C220A900C0850DA219860FA90008"))   # SMB2_LoadEndingGfxA
    to_select(e)
    pick(e, 2)
    e.press("start", 4)
    e.run(150)
    e.press("start", 4)
    e.run(3000)                                # title idle (story text)
    e.watch(charsel, kind="x")
    for _ in range(40):
        if e.press("start", 4) or e.run(60):
            break
    e.unwatch(len(RANGES))
    e.run(120)
    cs = e.save_state()
    rng = random.Random(3)
    keys = ["right", "right+b", "right+y", "right+b+y", "left", "a", "right+a", "down", "y", "b", "up", "left+b"]
    for lv in range(20):
        e.load_state(cs)
        for _ in range(lv % 4):
            e.press("right", 4)
            e.run(20)
        e.write(0x7E0533, lv)
        e.write(0x7E0635, min(lv // 3, 6))
        e.write(0x7E0534, 0)
        e.press("a", 4)
        e.run(200)
        log.append("level %d: $0533=%d char $8F=%d" % (lv, e.u8(0x7E0533), e.u8(0x7E008F)))
        run_random(e, rec, 2500, rng, keys, None)
    # ending: last level, then the level-clear flag
    e.load_state(cs)
    e.write(0x7E0533, 0x13)
    e.write(0x7E0635, 6)
    e.write(0x7E0534, 0)
    e.press("a", 4)
    e.run(900)
    i = e.watch(ending, kind="x", brk=False) if ending else None
    e.write(0x7E04ED, 3)                       # area exit 3 = level cleared
    e.run(8000, buttons=None)
    seen = False
    if ending:
        seen = any(h.pc == ending for h in e.log(clear=False))
        e.unwatch(i)
    log.append("ending: SMB2_LoadEndingGfxA ($%06X) ran: %s" % (ending or 0, seen))
    run_random(e, rec, 4000, rng, ["a", "start", "right"], None)


def sc_smb3(e, rec, log):
    to_select(e)
    pick(e, 3)
    e.press("start", 4)
    e.run(150)
    fs = e.save_state()
    e.press("start", 4)
    e.run(4000)                                # title (intro curtain / skit) idle
    log.append("title idle done")
    rng = random.Random(4)
    keys = ["right", "right+b", "right+y", "right+y+b", "left", "a", "up", "down", "a", "a", "left+b", "y"]
    for w in range(8):
        e.load_state(fs)
        for _ in range(4):
            e.write(0x7FFB00, w)
            e.press("start", 4)
            e.run(120)
        e.run(300)
        log.append("world %d map: $0727=%d" % (w + 1, e.u8(0x7E0727)))
        seen = {0x7E070A: set()}
        run_random(e, rec, 5000, rng, keys, None, seen)
        log.append("   tilesets $070A seen: %s" % sorted(seen[0x7E070A]))


def smw_overworld(e):
    to_select(e)
    pick(e, 4)
    e.run(30)
    e.press("start", 4)
    e.run(60)
    e.press("start", 4)
    for t in range(4000):
        e.step()
        if e.u8(0x7FFF00) == 10 and e.u8(0x7E0100) == 0x0E:
            break
        if t % 90 == 45:
            e.press("start", 4)
    assert e.u8(0x7E0100) == 0x0E, "no SMW overworld"
    e.run(120)


def smw_enter(e, ow, level, idx):
    e.load_state(ow)
    e.watch(0x35D8B7, kind="x")
    e.press("b", 4)
    for _ in range(400):
        if e.step():
            break
    e.unwatch(idx)
    e.write(0x7E000E, level.to_bytes(2, "little"))
    for _ in range(600):
        e.step()
        if e.u8(0x7E0100) == 0x14:
            break


SMW_LEVELS = [0x105, 0x106, 0x103, 0x102, 0x101, 0x104, 0x107, 0x111, 0x115, 0x009, 0x004, 0x005, 0x006,
              0x003, 0x00A, 0x015, 0x009, 0x00C, 0x00D, 0x00E, 0x00F, 0x010, 0x01F, 0x020, 0x021, 0x022,
              0x023, 0x024, 0x025, 0x01D, 0x01C, 0x01B, 0x01A, 0x018, 0x0C7, 0x0D7, 0x0CC, 0x0CB, 0x0D1,
              0x0D2, 0x0D3, 0x11A, 0x11B, 0x11C, 0x13D, 0x13A, 0x131, 0x125]


def sc_smw(e, rec, log):
    to_select(e)
    pick(e, 4)
    e.run(30)
    e.press("start", 4)
    e.run(60)
    e.press("start", 4)                        # file A -> SMW title, idle for the attract demo
    e.run(4000)
    log.append("title idle: $0100=%02X" % e.u8(0x7E0100))
    e.reset()
    smw_overworld(e)
    ow = e.save_state()
    rng = random.Random(5)
    keys = ["right", "right+y", "right+b", "right+y+b", "left", "a", "right+a", "down", "y", "b", "up", "x"]
    for lv in SMW_LEVELS:
        smw_enter(e, ow, lv, len(RANGES))
        log.append("level %03X: $0100=%02X" % (lv, e.u8(0x7E0100)))
        run_random(e, rec, 1200, rng, keys, None)


def sc_smwall(e, rec, log):
    smw_overworld(e)
    ow = e.save_state()
    seen = set()
    for lv in range(0x200):
        smw_enter(e, ow, lv, len(RANGES))
        e.write(0x7E1490, 0xFF)                # star timer: invulnerable
        e.run(300, buttons="right")
        before = len(rec.hits)
        rec.flush()
        if len(rec.hits) != before:
            seen.add(lv)
    log.append("levels with new hits: %s" % " ".join("%03X" % x for x in sorted(seen)))


def child(rom, out, scen):
    from tools.emu import Emulator
    e = Emulator(rom, render=bool(out))
    rec = Rec(e)
    log = []
    {"shell": sc_shell, "smb1": sc_smb1, "ll": lambda e, r, lg: sc_smb1(e, r, lg, True), "smb2": sc_smb2,
     "smb3": sc_smb3, "smw": sc_smw, "smwall": sc_smwall}[scen](e, rec, log)
    if out:
        e.screenshot(os.path.join(out, "unused_gfx_reads_%s.png" % scen))
    res = rec.result()
    res["log"] = log
    print("RESULT " + json.dumps(res))


def main():
    rom = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "baserom_usa.sfc")
    out = sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] != "-" else None
    if len(sys.argv) > 4 and sys.argv[3] == "--child":
        return child(rom, out, sys.argv[4])
    scens = sys.argv[3:] or SCENARIOS
    procs = [(s, subprocess.Popen([sys.executable, os.path.abspath(__file__), rom, out or "-", "--child", s],
                                  stdout=subprocess.PIPE, text=True)) for s in scens]
    total = {name: [] for name, _, _ in RANGES}
    flags = {name: [0, 0] for name, _, _ in RANGES + CONTROLS}
    frames = 0
    for s, p in procs:
        txt, _ = p.communicate()
        line = [x for x in txt.splitlines() if x.startswith("RESULT ")]
        if not line:
            print("scenario %s failed:\n%s" % (s, txt))
            continue
        r = json.loads(line[0][7:])
        frames += r["frames"]
        print("== %s: %d frames%s" % (s, r["frames"], " (LOG OVERFLOW)" if r["overflow"] else ""))
        for x in r["log"]:
            print("   " + x)
        for k, d in r["hits"].items():
            name, pc = k.split("|")
            total[name].append((s, pc, d))
        for name, (rd, dm) in r["flags"].items():
            flags[name][0] = max(flags[name][0], rd)
            flags[name][1] = max(flags[name][1], dm)
            if (rd or dm) and name in total:
                print("   coverage %s: %d bytes READ, %d bytes DMAREAD" % (name, rd, dm))
    print("\n%d frames in all. Per range (expect no hits for unused data):" % frames)
    for name, lo, hi in RANGES:
        hits = total[name]
        print("  %-14s $%06X-$%06X: %s" % (name, lo, hi, "no reads" if not hits else "%d reading PCs" % len(hits)))
        for s, pc, d in sorted(hits, key=lambda t: (t[1], t[0])):
            print("      [%s] pc $%s: %d hits, $%06X-$%06X (first value $%X)" % (s, pc, d["n"], d["lo"], d["hi"], d["v"]))
    print("\nControls (used neighbours; bytes flagged, most in one scenario):")
    for name, lo, hi in CONTROLS:
        rd, dm = flags[name]
        print("  %-26s %5d bytes: %5d READ, %5d DMAREAD" % (name, hi - lo + 1, rd, dm))


if __name__ == "__main__":
    main()
