# Port plan

Goal: *Super Mario All-Stars + Super Mario World* as a native program on other
platforms, all five games and the game-select shell, built from this
disassembly. A player supplies their own ROM; no port ships game data.

**Status: stage 3 works.** All five games and the shell can be played natively on
Linux, in both versions, with keyboard or gamepad and save files. There is no
sound yet.
How to build it: [port/README.md](../port/README.md).

**First target: Linux**, with Linux Mint 20 (Ubuntu 20.04 base) as the reference
system. The port is kept buildable with GCC 9 and Python 3.8.

## Ground rules

* **Independent work.** Code comes from this disassembly and from hardware
  documentation. No code is taken from other ports, decompilations or
  recompilation projects.
* **The original is the judge.** Every step is compared with the original ROM
  in the emulator harness (`make emu`), frame by frame. "It looks right" is
  not a test.
* **Loading may slip.** How long loading takes depends on the sound CPU's exact
  timing. A load that ends one frame earlier or later is reported, not hidden.
* **USA first, EUR second.** Both use the same tools and names. EUR runs at 50 Hz.

## Approach: translate first, rewrite later

Rewriting about 7,900 routines by hand before anything runs would take too
long to test. Instead:

1. A generator turns every traced routine into a C function with the same name.
2. A small hardware layer provides what the SNES provided: memory, picture,
   sound, DMA, interrupts, controllers, saves.
3. The game runs. From then on, any function can be replaced by readable,
   hand-written C, one at a time, each checked against the generated version.

Generated C is made at build time and not committed. Hand-written C is.

### Does the trace support this?

A throwaway experiment translated the whole USA trace and compiled it with
clang 18. It measured coverage and size only; **the result was never run.**

| Part | Instructions | Compiled, PC (x86-64, `-O2`) | Compiled, GBA (Thumb, `-Os`) |
|---|---:|---:|---:|
| Shell | 8,006 | 135 KB | 101 KB |
| Super Mario Bros. | 22,344 | 462 KB | 332 KB |
| The Lost Levels | 20,076 | 434 KB | 312 KB |
| Super Mario Bros. 2 | 29,883 | 639 KB | 465 KB |
| Super Mario Bros. 3 | 80,203 | 1,743 KB | 1,236 KB |
| Super Mario World | 62,383 | 1,509 KB | 1,023 KB |
| **Total** | **222,895** | **4.9 MB** | **3.5 MB** |

All 222,895 traced instructions have a translation, helped by the trace
knowing each register's width everywhere. The size fits a 32 MB GBA cartridge.
Speed was not measured.

### What needs care

* **141 table or RAM-pointer jumps and calls** need a lookup from address to
  function. Most have known tables; 11 sites go through a RAM pointer whose
  targets the tracer reports as unknown.
* **Code in RAM.** SMW calls `$7F8000` and `$7F812E`, code it places in RAM.
  Both need hand-written versions.
* **Stack tricks.** Jump engines take their table address from the return
  address, and some routines drop their caller. These need explicit handling.
* **Waiting.** Main loops spin until the NMI sets a flag. The port must hand
  control back once per frame at those points.
* **Mid-frame effects.** IRQs and HDMA change scrolling, colours and windows
  part-way down the picture, so drawing is line by line.
* **Sound programs.** The code for the sound CPU (SPC700) is classified as
  data and has not been disassembled. This is the largest gap in our knowledge.

## Stage 1 results

The same input is played on the port and on the original ROM in a real SNES
emulator (snes9x, `make emu`). Work RAM, save RAM and VRAM are compared at every
vertical blank. Each game script starts a new file, then runs and jumps for about
40 seconds; "demo" leaves the console alone on the title screen.

| Script | USA: identical frames | EUR: identical frames | Loading slips (USA / EUR) |
|---|---:|---:|---:|
| Super Mario Bros. | 3,736 of 3,920 | 3,846 of 3,920 | 0 / 3 |
| The Lost Levels | 3,842 of 3,980 | 3,901 of 3,980 | 0 / 1 |
| Super Mario Bros. 2 | 4,444 of 4,592 | 4,314 of 4,592 | 0 / 0 |
| Super Mario Bros. 3, map | 1,819 of 4,652 | 4,501 of 4,652 | 1 / 1 |
| Super Mario Bros. 3, World 1-1 | 4,743 of 4,944 | 1,808 of 4,944 | 2 / 1 |
| Super Mario World | 4,574 of 5,080 | 4,552 of 5,080 | 5 / 1 |
| Demo | 5,984 of 6,000 | 5,989 of 6,000 | 0 / 0 |

What the other frames are:

* **Loading.** Both sides are part-way through the same work, a few bytes apart.
  The difference is gone when it finishes. SMW unpacks graphics for about 50 frames at
  a time, hence its higher count.
* **Waiting for the sound CPU.** Each game counts how long the sound CPU takes to
  answer. The comparison counts these frames separately.
* **SMB3** (USA map run, EUR 1-1 run). One load ends a frame early, and a free-running frame counter
  (`$0015`) stays one off for the rest of the run. Only that counter and small effects
  timed by it differ (in the USA run never more than 40 bytes).

These are short runs near the start of each game. Long runs are stage 5.
On the development machine the port runs about 11,400 frames per second without
picture and sound.

Two things turned out simpler than planned: every jump goes through one address
lookup, so stack tricks and RAM pointers need no special handling, and SMW's code
in RAM is a single routine that hides the sprites. The sound CPU had to come
earlier than planned, because the games wait for its answers; its instructions now
run, but it makes no sound.

## Stage 2 results

`port/core/ppu.c` draws one scanline at a time. `python3 -m tools.port.picture`
compares each finished picture with the emulator's, pixel by pixel. A frame counts as
"not in step" when both sides show different moments because of a loading slip.

| Script | USA: identical pictures | EUR: identical pictures |
|---|---:|---:|
| Super Mario Bros. | **3,920 of 3,920** | 3,917 of 3,920 (3 not in step) |
| The Lost Levels | **3,980 of 3,980** | **3,980 of 3,980** |
| Super Mario Bros. 2 | **4,592 of 4,592** | **4,592 of 4,592** |
| Super Mario Bros. 3, map | 2,311 of 4,652 | **4,652 of 4,652** |
| Super Mario Bros. 3, World 1-1 | 4,943 of 4,944 | 3,018 of 4,944 |
| Super Mario World | 5,073 of 5,080 | **5,080 of 5,080** |
| Demo | **6,000 of 6,000** | 5,999 of 6,000 (1 not in step) |

No difference found so far comes from the drawing itself:

* **SMB3.** After a loading slip the frame counter `$0015` is one off, so the map's
  animations change a frame apart. The same USA script with slightly
  different button timing has no such offset, and all of its 4,624 pictures match.
* **Round windows** (SMW's title, 7 frames of 4 to 10 pixels; SMB3's closing circle,
  1 frame). The game rewrites the window table while the screen is being drawn.

SMW's Mode 7 boss rooms were tested by pointing every level number at them
(`--smw-level`, in memory only). Levels `$95`, `$96`, `$9B`, `$CC`, `$1C7` and `$1F6`
match apart from the title circle and at most one frame not in step; four of the
six were seen in Mode 7.

The 512-pixel modes 5 and 6 are not drawn; no test has used them. With the picture
the port runs about 550 frames per second on the development machine, roughly nine
times full speed.

## Stage 3 results

`port/desktop/main.c` is the program (SDL 2). Tested on a virtual display:

* **Speed:** 60.10 frames per second, the USA console's rate.
* **Input:** keyboard, and a simulated gamepad. No real gamepad has been tried.
* **Saves:** *Save & Quit* in Super Mario Bros. (both regions) and The Lost Levels
  (USA) leaves the same save RAM as the emulator, byte for byte. A file saved in
  World 4 is there after a restart.
* **Bad files:** a wrong ROM or a damaged save file is refused, and the save is
  left as it is.
* **Ubuntu 20.04** (the base of Mint 20): compiled with GCC 9 against its packages
  and run with its C library and SDL 2.0.10. Not tried on a real Mint machine.

`tools/port/fuzz.py` plays random input in random worlds and levels. It and the
save test found three faults that the fixed scripts had missed, all fixed:

* Seven shared routines are called with different register widths, and some return
  with another width than they were called with. One of them writes the save files,
  so saving stopped the port. The generator now follows every
  routine through its calls and looks the width up at run time where it can differ.
* The width was lost across PHP/PLP, which stopped SMW at its save prompt.
* PER pushed its raw operand instead of an address. SMW uses it whenever a block
  changes.

After the fixes: no stops in about two million frames over both regions and
all five games. That shows nothing about whether those frames are *right*; only the
comparisons above do.

## Stages

Each stage has a test that must pass before the next one starts.

| Stage | Work | Done when |
|---|---|---|
| **1. Core** (done) | generator in `tools/`, memory map, CPU state, jump lookup, no picture or sound | the shell and SMB1 boot, and RAM matches the emulator over a scripted run, apart from the loading differences above |
| **2. Picture** (done) | tiles, layers, sprites, windows, colour math, Mode 7, HDMA, IRQ | screenshots match the emulator pixel for pixel in all five games, apart from the timing differences above |
| **3. Linux port** (done) | window, keyboard and gamepad, saves, ROM check | the shell and all five games are playable, without sound |
| **4. Sound** | run the sound programs in a small SPC700 and DSP layer; then disassemble them | music and effects match the emulator's output |
| **5. Checking** | long scripted runs of every game, EUR build | no RAM differences; every level loads |
| **6. Readable C** | replace generated functions by hand, game by game | every replacement passes the same comparison |
| **7. GBA** | see below | full speed in every game, or a documented list of what is not |

Other targets (web, handhelds, consoles) can follow stage 5: they need only a
new window, input and audio layer if the machine is fast enough.

## Game Boy Advance

An existing GBA build of SMB1 and The Lost Levels, made earlier by this repo's owner
([smas-gba](https://github.com/GamingFanboy365/smas-gba), based on the original
*Super Mario All-Stars*), shows that those two games fit the machine at full
speed. We use it for ideas only and take no code from it. Useful ones:

* show levels 1:1 with a cropped view and a camera that follows upward, with the
  status bar drawn over the level, instead of shrinking the picture;
* keep the hardware layer separate from the game code;
* check the port with two scripted runners, one per platform;
* extract assets from the player's ROM with a separate tool.

What is different here:

* **Speed is the open question.** Generated code does more work per step than
  hand-written C, and the GBA must also redraw and mix sound. Expect that at
  least the busiest routines need hand-written versions first (stage 6).
* **SMB2, SMB3 and SMW are new ground.** SMW also uses Mode 7 for some bosses,
  and layer counts that the GBA's four backgrounds may not cover directly.
* **Work RAM.** The SNES has 128 KB and the GBA 288 KB in total, of which only
  32 KB is fast. The frequently used variables have to go there.

**Early check:** now that stage 1 works, time one SMB1 frame on the GBA. That
decides how much hand-written code stage 7 needs, before any effort goes into it.
