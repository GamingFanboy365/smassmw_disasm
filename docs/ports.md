# Port plan

Goal: *Super Mario All-Stars + Super Mario World* as a native program on other
platforms, all five games and the game-select shell, built from this
disassembly. A player supplies their own ROM; no port ships game data.

**Status: planning.** Nothing here is playable yet.

## Ground rules

* **Independent work.** Code comes from this disassembly and from hardware
  documentation. No code is taken from other ports, decompilations or
  recompilation projects.
* **The original is the judge.** Every step is compared with the original ROM
  in the emulator harness (`make emu`), frame by frame. "It looks right" is
  not a test.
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

## Stages

Each stage has a test that must pass before the next one starts.

| Stage | Work | Done when |
|---|---|---|
| **1. Core** | generator in `tools/`, memory map, CPU state, jump lookup, no picture or sound | the shell and SMB1 boot, and RAM matches the emulator every frame over a scripted run |
| **2. Picture** | tiles, layers, sprites, windows, colour math, Mode 7, HDMA, IRQ | screenshots match the emulator pixel for pixel in all five games |
| **3. PC port** | window, keyboard and gamepad, saves, asset import from the ROM | the shell and all five games are playable, without sound |
| **4. Sound** | run the sound programs in a small SPC700 and DSP layer; then disassemble them | music and effects match the emulator's output |
| **5. Checking** | long scripted runs of every game, EUR build | no RAM differences; every level loads |
| **6. Readable C** | replace generated functions by hand, game by game | every replacement passes the same comparison |
| **7. GBA** | see below | full speed in every game, or a documented list of what is not |

Other targets (web, handhelds, consoles) can follow stage 5: they need only a
new window, input and audio layer if the machine is fast enough.

## Game Boy Advance

An existing GBA build of SMB1 and The Lost Levels, by this repo's owner
([smas-gba](https://github.com/GamingFanboy365/smas-gba), based on the original
*Super Mario All-Stars*), shows that those two games fit the machine at full
speed. We use it for ideas only. Useful ones:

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

**Early check:** as soon as stage 1 works, time one SMB1 frame on the GBA. That
decides how much hand-written code stage 7 needs, before any effort goes into it.
