# Port plan

Goal: *Super Mario All-Stars + Super Mario World* as a native program on other
platforms, all five games and the game-select shell, built from this
disassembly. A player supplies their own ROM; no port ships game data.

**Status: the games play with sound.** All five games and the shell can be played
natively on Linux, in both versions, with sound, keyboard or gamepad, and save files.
The sound programs are disassembled too ([sound.md](sound.md)). The first
routines are rewritten as readable C ([stage 6](#stage-6-readable-c)).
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
* **Sound programs.** The sound CPU (SPC700) runs two programs of its own. The port
  runs them as they are; [sound.md](sound.md) describes them.

## Stage 1 results

The same input is played on the port and on the original ROM in a real SNES
emulator (snes9x, `make emu`). Work RAM, save RAM and VRAM are compared at every
vertical blank. Each game script starts a new file, then runs and jumps for about
40 seconds; "demo" leaves the console alone on the title screen.

| Script | USA: identical frames | EUR: identical frames | Loading slips (USA / EUR) |
|---|---:|---:|---:|
| Super Mario Bros. | 3,847 of 3,920 | 3,837 of 3,920 | 0 / 3 |
| The Lost Levels | 3,936 of 3,980 | 3,932 of 3,980 | 0 / 0 |
| Super Mario Bros. 2 | 4,524 of 4,592 | 4,532 of 4,592 | 0 / 0 |
| Super Mario Bros. 3, map | 4,644 of 4,652 | 4,646 of 4,652 | 0 / 0 |
| Super Mario Bros. 3, World 1-1 | 4,889 of 4,944 | 4,904 of 4,944 | 0 / 0 |
| Super Mario World | 4,677 of 5,080 | 4,555 of 5,080 | 0 / 1 |
| Demo | 5,988 of 6,000 | 5,989 of 6,000 | 0 / 0 |

These figures, and those for the picture below, include the sound CPU timing of stage 4,
which removed most of the loading slips.

What the other frames are:

* **Loading.** Both sides are part-way through the same work, a few bytes apart.
  The difference is gone when it finishes. SMW unpacks graphics for about 50 frames at
  a time, hence its higher count.
* **Waiting for the sound CPU.** Each game counts how long the sound CPU takes to
  answer. The comparison counts these frames separately.

These are short runs near the start of each game. Long runs are stage 5.
On the development machine the port runs about 11,400 frames per second without
picture and sound.

Two things turned out simpler than planned: every jump goes through one address
lookup, so stack tricks and RAM pointers need no special handling, and SMW's code
in RAM is a single routine that hides the sprites. The sound CPU had to come
earlier than planned, because the games wait for its answers; its instructions now
run in the port too.

## Stage 2 results

`port/core/ppu.c` draws one scanline at a time. `python3 -m tools.port.picture`
compares each finished picture with the emulator's, pixel by pixel. A frame counts as
"not in step" when both sides show different moments because of a loading slip.

| Script | USA: identical pictures | EUR: identical pictures |
|---|---:|---:|
| Super Mario Bros. | **3,920 of 3,920** | 3,917 of 3,920 (3 not in step) |
| The Lost Levels | **3,980 of 3,980** | **3,980 of 3,980** |
| Super Mario Bros. 2 | **4,592 of 4,592** | **4,592 of 4,592** |
| Super Mario Bros. 3, map | **4,652 of 4,652** | **4,652 of 4,652** |
| Super Mario Bros. 3, World 1-1 | 4,943 of 4,944 | **4,944 of 4,944** |
| Super Mario World | 5,073 of 5,080 | **5,080 of 5,080** |
| Demo | **6,000 of 6,000** | 5,999 of 6,000 |

No difference found so far comes from the drawing itself:

* **Round windows** (SMW's title, 7 frames of 4 to 10 pixels; SMB3's closing circle,
  1 frame). The game rewrites the window table while the screen is being drawn.

SMW's Mode 7 boss rooms were tested by pointing every level number at them
(`--smw-level`, in memory only). Levels `$95`, `$96`, `$9B`, `$CC`, `$1C7` and `$1F6`
match apart from the title circle and at most one frame not in step; four of the
six were seen in Mode 7.

The 512-pixel modes 5 and 6 are not drawn; no test has used them.

## Stage 3 results

`port/desktop/main.c` is the program (SDL 2). Tested on a virtual display:

* **Speed:** 60.10 frames per second, the USA console's rate (the sound device sets it now, see stage 4).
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

## Stage 4 results

`port/core/spc700.c` runs the games' own sound programs and `port/core/dsp.c` is the
sound chip (S-DSP). The chip was written from the hardware description in
[fullsnes](https://problemkaputt.de/fullsnes.htm), not from an emulator's code.

`python3 -m tools.port.sound` records every command the game sends to the sound CPU in
snes9x, gives the port's sound side the same commands at the same times, and compares
each sample. **All 14 runs (seven scripts, both regions) are identical**, about 39
million samples, or 20 minutes of sound.

With the whole port running (`--whole`), its main CPU sends the commands itself, some a
few microseconds earlier or later than in the emulator. Notes can then start a
sample or two apart, so fewer samples are equal although the same music plays:

| Script | USA: equal samples | EUR: equal samples |
|---|---:|---:|
| Super Mario Bros. | 92.8 % | 55.3 % |
| The Lost Levels | 88.3 % | 97.3 % |
| Super Mario Bros. 2 | 87.0 % | 78.9 % |
| Super Mario Bros. 3, map | 95.8 % | 89.5 % |
| Super Mario Bros. 3, World 1-1 | 93.5 % | 89.8 % |
| Super Mario World | 89.1 % | 62.0 % |
| Demo | 74.4 % | 82.6 % |

The two lowest are the EUR runs with loading slips. In the Super Mario Bros. run the
music is about 14 ms apart after a slip.

Details that had to be found by comparing, because they are not in the description:

* the sound runs at 32,040 samples a second in snes9x, not 32,000;
* an instruction that loads, stores or compares with a short address uses the
  ports to the main CPU in its last cycle. For all others snes9x takes the ports as they
  were when the instruction began. One cycle of error here moves later notes.

These follow snes9x. Whether a real console does exactly the same has not been checked.

In the program, the sound device sets the pace: frames are made up to 1 % longer or
shorter to keep 50 ms of sound waiting. A recording of its output has
every sample the port made, with no gap after start-up, also with Ubuntu 20.04's
SDL 2.0.10. It was recorded to a file; no real loudspeaker has been tried.

With picture and sound the port runs about 255 frames per second on the development
machine, roughly four times full speed.

## Stage 5 results: every level

`python3 -m tools.port.levels usa smb1` sends the port and snes9x to each level of a
game and plays about 20 seconds of the same random input on both. It compares
every picture, work RAM and video RAM. Levels are chosen by writing the level number or
patching the level tables in memory, so some tests start an area the game never starts
that way.

| Game | Tests per region | USA: all match | USA: up to 10 pictures differ | EUR: all match | EUR: up to 10 pictures differ |
|---|---:|---:|---:|---:|---:|
| Super Mario Bros. | 42 | 38 | 4 | 42 | 0 |
| The Lost Levels | 87 | 80 | 3 | 82 | 0 |
| Super Mario Bros. 2 | 115 | 115 | 0 | 115 | 0 |
| Super Mario Bros. 3 | 255 | 42 | 207 | 246 | 2 |
| Super Mario World | 221 | 217 | 2 | 218 | 1 |

"All match" allows pictures that differ in a single scanline and frames compared while
one side is still loading. A level that differs is tried again up to three times with the start
moved by 7 frames, and the first try that matches counts.

**One fault found and fixed:** a read through a pointer to an address with nothing connected
returned the wrong value. The console returns the last byte on the bus, here the pointer's bank
byte. SMW level `134` (EUR) does this at `$35:8B63`. The SMW sweeps were repeated after the
fix; the other games' sweeps ran before it.

**Few pictures differ:** most of these are one picture around entering an SMB3 level, where the
game changes the closing circle while the screen is being drawn. In SMB1's water areas the table
behind the waves (`$7F:2000`) is rewritten at that time.

**The remaining 26 tests** (12 USA, 14 EUR; an area can appear in more than one test):

| Tests | Cause |
|---|---|
| Lost Levels `15`, `18` in world 13 (USA), `15`, `18`, `1A` (EUR); SMB3 layout `$24:97EE` with tile set 3 (both) | the original crashes too: both go to the same address outside the program |
| Lost Levels `45` in world 13 (USA) | garbage picture on both sides; the video registers are filled with nonsense |
| SMB3 fortresses `$26:8DD4`, `$25:C58B` (both), `$26:95A6` (USA) | the lava splash is placed with the beam position (`$2137`/`$213C`, `$29:8033`) as a random number; traced in the first two in USA |
| SMB3 `$24:AFCA`, `$25:E05A` (USA), `$24:A222`, `$26:8C7B`, `$26:C0EE`, `$26:C8C1` (EUR) | a load ends one frame early in the port, which leaves a frame counter one off |
| SMW `10E`, `1BD` (both) | one colour step in the darkest part of a fade (brightness 1), probably snes9x's rounding |

**Two roundings of snes9x:** it dims colours before it adds them, and its green has a sixth bit.
Hardware documentation describes brightness as applied to the finished picture, and the port
does that. Only the comparison tools switch the port to snes9x's way (`ppu_like_snes9x`).

## Stage 5 results: endings, cutscenes and two players

`python3 -m tools.port.scenes usa` runs 38 more scenes on both sides, 233,000 pictures per
region. To reach an ending without playing the whole game, a few bytes of
memory are changed on both sides (for example, Mario is put above the axe, and he falls on
it); from there the game runs by itself. Screenshots were checked to make sure that each ending
and two-player mode really appears.

| Game | Scenes | Pictures that differ, USA | EUR |
|---|---|---:|---:|
| Super Mario Bros. | seven castles, the ending, two players until the game is over | 0 | 0 |
| The Lost Levels | castles 1 to 7 and A, the endings of worlds 8 and D, two players | 0 | 0 |
| Super Mario Bros. 2 | level cleared, warp, game over, the ending with the cast | 0 | 0 |
| Super Mario Bros. 3 | the ending up to "Save & Quit", two players, battle game | 6 | 0 |
| Super Mario World | seven castle cutscenes, both parts of the ending, game over, two players | 1 in each of 11 | 0 |

* The one picture in Super Mario World is the title screen's opening circle, which the game changes
  while the screen is being drawn. Pictures that differ in one scanline are not counted (at most 7
  per scene).
* No scene stopped the port. Up to 18 pictures per scene were left out because one side was still loading.
* **A load that ends one frame early** can leave a frame counter or the random numbers one step
  apart. With random buttons, the two games then play differently. In the SMB3 scenes the
  test copies the original's work RAM to the port when only a few bytes have been different for
  8 frames, and reports it (at most three times in a scene). Five of the six SMB3 pictures are from
  the frames before such a copy.

**A known difference:** the console ignores writes to video memory while it draws the picture, and
the port accepts them. It shows if the SMB3 ending is started from the hidden title menu: the
screen is still on, so the original's first scene is garbage, while the port shows the castle.
The game's own way to the ending turns the screen off first, and both are the same.

Not covered: playing a whole game from start to end, two players in anything but random
play, and anything that random input does not reach.

## Stage 6: readable C

`port/game/` holds game code written by hand from the disassembly: plain C functions with
arguments, named variables and comments. So far it has the busiest routines and the ordinary
enemies of *Super Mario Bros.* and *The Lost Levels*, 55 routines in each game, which share one version:

| File | What it does |
|---|---|
| `smb1_objects.c` | where an object is on the screen and which parts stick out, the block at a point, collision boxes, movement, gravity, the player's speed, drawing sprites, top score, buttons |
| `smb1_enemies.c` | reading a level's enemy list, choosing what runs in each enemy slot, cannons, hammers and coins that jump out of blocks. The checks of the castle mazes are still generated |
| `smb1_enemy_moves.c` | how each enemy moves: walking, Hammer Bros., Koopas with wings, Lakitu, fish, Bloobers, Podoboos, Piranha Plants, bars of fire, bullets |
| `smb1_enemy_touch.c` | enemies against the level, each other and the player: turning round, landing, shells, stomping, points for it, leaving the screen |
| `smb1_enemy_draw.c` | choosing an enemy's tiles, mirroring and turning them over |
| `smb1_player.c` | the player against the level (head, feet, sides), speed limits and friction, drawing the player, score numbers, hit effects, the clock, blocks that change |
| `smb1.h`, `game.h` | names of the variables; how hand-written code fits in between generated code |

Bowser and his flames, power-ups, platforms, the way enemies are placed at first, and fireballs are
still generated, and so are a few special pictures (Bowser, bullets, Podoboos, the shells).

110 of about 7,900 routines is a small part, but these are the ones the first two games
spend much of their time in. The rest follows game by game.

### How each one is checked

`python3 -m tools.port.hand usa` runs both games in the port, and at **every call**
makes the routine run twice from the same state, by hand and with the generated code. All of
work RAM and save RAM must come out the same, and so must every register a caller still
looks at. `tools/port/live.py` finds those from the disassembly. `--levels` does this
with random play in every level. Hand-written routines that run inside another one
are checked as well.

Random play hardly ever meets some cases, such as a shell that hits another shell. `--enemies` therefore puts
random enemies in random states close to the player, on top of blocks that have just been hit, or under the player's
feet. Counting the lines that ran showed that this reaches all of the enemy code but the
calls that draw Bowser and the characters in the castles (those run in the castle levels), one line for the
two enemy numbers no level uses, and one for a bar of fire above the screen.

Hand-written code can call routines that are still generated (`call_near`, `call_far`), so
a big routine can be rewritten before the small ones it uses. The called code may not touch the
hardware registers; the port stops with a message if it does.

This found differences between versions that are easy to overlook:

* The European games use other speed limits for the leg animation.
* *The Lost Levels* has six kinds of hidden block where *Super Mario Bros.* has two.
* The European versions let go of the ceiling under water at once, and allow the player to sink one pixel
  deeper into the floor when landing.
* The European version of *The Lost Levels* gives Luigi friction of his own. The USA version has such
  values too but never reads them.
* Pipes, coins, springs, vines and the axe have other block numbers in the two games.
* Enemies fall further per frame in the European versions, which run at 50 frames a second, and Hammer Bros. and Lakitu move at other speeds.
* When a shell or a block defeats an enemy, only the USA version of *Super Mario Bros.* draws a hit star
  at that point. The random enemies found this one; no random play in the levels did.
* The European versions compare heights when the player lands on any enemy, the USA versions
  only for some of them.
* A bar of fire is meant to turn an enemy to the player when it hits. *Super Mario Bros.* always turns the one in the
  first slot, *The Lost Levels* the bar itself.
* *The Lost Levels* returns from two of the routines in another way or reads one gamepad only.

The comparisons with the emulator above then run with the hand-written code as well. There, each
call takes the time the original would have taken. In normal play a hand-written routine
counts the original's average time instead, spent in steps so that interrupts still arrive on the
right line. The games change scroll tables while the picture is being drawn, mostly under
water, so a line of the picture can then get a change one frame earlier or later than on the console.

## Stages

Each stage has a test that must pass before the next one starts.

| Stage | Work | Done when |
|---|---|---|
| **1. Core** (done) | generator in `tools/`, memory map, CPU state, jump lookup, no picture or sound | the shell and SMB1 boot, and RAM matches the emulator over a scripted run, apart from the loading differences above |
| **2. Picture** (done) | tiles, layers, sprites, windows, colour math, Mode 7, HDMA, IRQ | screenshots match the emulator pixel for pixel in all five games, apart from the timing differences above |
| **3. Linux port** (done) | window, keyboard and gamepad, saves, ROM check | the shell and all five games are playable |
| **4. Sound** (done) | run the sound programs in a small SPC700 and DSP layer; then disassemble them | music and effects match the emulator's output |
| **5. Checking** (done, apart from the gaps listed above) | every level, ending and two-player mode, in both regions | pictures and RAM match, apart from the differences listed above |
| **6. Readable C** (started) | replace generated functions by hand, game by game | every replacement passes the same comparison |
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

* **Speed is the main problem.** See the speed test below.
* **SMB2, SMB3 and SMW are new ground.** SMW also uses Mode 7 for some bosses,
  and layer counts that the GBA's four backgrounds may not cover directly.
* **Work RAM.** The SNES has 128 KB and the GBA 288 KB in total, of which only
  32 KB is fast. The frequently used variables have to go there.

### Speed test

`python3 -m tools.port.gba usa smb1 --profile 300` builds the game code and the hardware layer for
the GBA, without picture and sound output, and plays 65 seconds of *Super Mario Bros.*
in the mGBA emulator. The work RAM at the end is the same as on the PC, and the
cartridge image has 19.7 MB of 32 MB. A GBA frame has 280,896 cycles. During play, one frame takes:

| Part | Generated code only | With the hand-written routines |
|---|---:|---:|
| Game code | 100% of a GBA frame | **37%** |
| Hardware layer (main loop, registers, DMA, interrupts, every scanline) | 258% | 263% |
| Sound CPU, interpreted | 475% | 475% |

So the unchanged design is about eight times too slow, and that is before anything is drawn. What it means:

* **The game itself can fit.** Rewriting 19 routines halved its time, and 34 brought it to 38%.
  The enemies then changed little (37%): the measured part of the level has few of them at a time.
* **The hardware layer has to be replaced.** It imitates the SNES
  scanline by scanline. The GBA version has to hand tiles, sprites and scroll values
  straight to the GBA's own video chip.
* **The sound CPU can't be interpreted.** Music and effects need a player of their own,
  written for the GBA from the disassembled sound programs.
* The bigger games are not measured yet.
