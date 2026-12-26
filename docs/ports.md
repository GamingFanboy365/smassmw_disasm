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
| Super Mario Bros. | 3,839 of 3,920 | 3,830 of 3,920 | 0 / 3 |
| The Lost Levels | 3,928 of 3,980 | 3,926 of 3,980 | 0 / 0 |
| Super Mario Bros. 2 | 4,524 of 4,592 | 4,532 of 4,592 | 0 / 0 |
| Super Mario Bros. 3, map | 4,644 of 4,652 | 4,646 of 4,652 | 0 / 0 |
| Super Mario Bros. 3, World 1-1 | 4,889 of 4,944 | 4,904 of 4,944 | 0 / 0 |
| Super Mario World | 4,677 of 5,080 | 4,555 of 5,080 | 0 / 1 |
| Demo | 5,983 of 6,000 | 5,986 of 6,000 | 0 / 0 |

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
that way. A test says so if its level is not reached.

| Game | Tests per region | USA: all match | USA: up to 10 pictures differ | EUR: all match | EUR: up to 10 pictures differ |
|---|---:|---:|---:|---:|---:|
| Super Mario Bros. | 42 | 38 | 4 | 41 | 0 |
| The Lost Levels | 87 | 69 | 10 | 81 | 0 |
| Super Mario Bros. 2 | 115 | 108 | 0 | 114 | 0 |
| Super Mario Bros. 3 | 255 | 42 | 207 | 246 | 2 |
| Super Mario World | 221 | 207 | 8 | 214 | 4 |

"All match" allows pictures that differ in a single scanline and frames compared while
one side is still loading. A level that differs is tried again up to three times with the start
moved by 7 frames, and the first try that matches counts.

**Second correction:** the tests of *Super Mario Bros. 2* used to change a table that the game only reads after a game over. All 115
played level 1-1 under another number, or a black loading screen, so the "115 of 115" given here before was not valid. The table has the results of the corrected test.

**Correction:** until the readable C was finished, the tests of *Super Mario Bros.* and *The Lost Levels* chose the
level one button press too late and mostly played world 1-1, and some of the *Super Mario World* tests reached
their level late. The numbers above are from the corrected tests.

**One fault found and fixed:** a read through a pointer to an address with nothing connected
returned the wrong value. The console returns the last byte on the bus, here the pointer's bank
byte. SMW level `134` (EUR) does this at `$35:8B63`. The SMW sweeps were repeated after the
fix; the other games' sweeps ran before it.

**The numbers of *Super Mario World*** were 216 and 218 before. The tests now play each level longer and so reach the closing circle at the goal,
which the game changes while the screen is being drawn. In three levels (`0F8`, `11C`, `1FE`) a sprite changes the colour effects while the
status bar is drawn. The test runs a hand-written routine in one go, which is too early there; with `--plain`, the way the game is played, they match.

**Few pictures differ:** most of these are one picture around entering an SMB3 level, where the
game changes the closing circle while the screen is being drawn. In SMB1's water areas the table
behind the waves (`$7F:2000`) is rewritten at that time.

**The remaining tests** (an area can appear in more than one test):

| Tests | Cause |
|---|---|
| Lost Levels world 13, numbers 4, 5, 9 and 13 (both) and 8 (EUR), which are no levels (the table of areas ends before them, and the tests leave them out now); SMB3 layout `$24:97EE` with tile set 3 (both) | the original crashes too: both go to the same address outside the program |
| Lost Levels world 13, numbers 7, 8 and 10 (USA) | numbers that belong to no level; garbage is read as level data |
| SMB1 area `42` (EUR), Lost Levels area `46` (both) | the scroll position changes inside a mosaic block during a fade, 11 pictures. The port follows the hardware documentation, snes9x keeps the old position |
| SMB3 fortresses `$26:8DD4`, `$25:C58B` (both), `$26:95A6` (USA) | the lava splash is placed with the beam position (`$2137`/`$213C`, `$29:8033`) as a random number; traced in the first two in USA |
| SMB2 2-3 except area 4 (USA), 2-1 area 4 (EUR) | loading ends one frame late in the port (seen in 2-3 area 0), which leaves a frame counter one off; no picture differs while both are in step |
| SMB3 `$24:AFCA`, `$25:E05A` (USA), `$24:A222`, `$26:8C7B`, `$26:C0EE`, `$26:C8C1` (EUR) | a load ends one frame early in the port, which leaves a frame counter one off |
| SMW `10E`, `1BD` (both) | one colour step in the darkest part of a fade (brightness 1), probably snes9x's rounding |
| SMW `0C5`, `0FD`, `127` (USA) | these never load; both sides go back to the start and show the same pictures |
| SMW `1EF` (EUR) | not reached in the time of the test |
| SMW `1ED` (USA) | no picture differs, but 211 bytes of work RAM do, also with the generated code; not traced |

**Two roundings of snes9x:** it dims colours before it adds them, and its green has a sixth bit.
Hardware documentation describes brightness as applied to the finished picture, and the port
does that. Only the comparison tools switch the port to snes9x's way (`ppu_like_snes9x`).

## Stage 5 results: endings, cutscenes and two players

`python3 -m tools.port.scenes usa` runs 46 more scenes on both sides, about 270,000 pictures per
region. To reach an ending without playing the whole game, a few bytes of
memory are changed on both sides (for example, Mario is put above the axe, and he falls on
it); from there the game runs by itself. Screenshots were checked to make sure that each ending
and two-player mode really appears.

| Game | Scenes | Pictures that differ, USA | EUR |
|---|---|---:|---:|
| Super Mario Bros. | four flagpoles with fireworks or none, seven castles, the ending, two players until the game is over | 0 | 0 |
| The Lost Levels | four flagpoles, castles 1 to 7 and A, the endings of worlds 8 and D, two players | 0 | 0 |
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

**With one controller:** five more scenes take out the second controller on both sides, and both players share the first.

Not covered: playing a whole game from start to end, two players in anything but random
play, and anything that random input does not reach.

## Stage 6: readable C

`port/game/` holds game code written by hand from the disassembly: plain C functions with
arguments, named variables and comments.

* ***Super Mario Bros.* and *The Lost Levels* are done**, apart from the code listed under
  [what stays generated](#what-stays-generated). Both games share one version, which stands in for
  219 routines in each game, and for the smaller ones inside them.
* ***Super Mario Bros. 2*: the 73 routines that take the most time are done:** the frame of play, the player, common objects and
  enemies, contacts, sprites, scrolling, building a level and the waves around a warp. Bosses and other rare objects, menus and
  the code for vertical scrolling are still generated.
* ***Super Mario World*: the 189 routines that take the most time are done:** the player, the camera, the status bar, most
  sprites and what all sprites share, the rooms of Koopa's kids and Reznor, the vertical blank, the world map, unpacking graphics and
  building a level. Some rare sprites, most of the battle with Bowser, swimming, climbing, the balloon and the goal are still generated.
* ***Super Mario Bros. 3*: the 112 routines that take the most time are done:** the player, blocks, scrolling, effects, the status
  bar, what all objects share, the player on the map, unpacking a level and the vertical blank, Koopa Troopas, hammer brothers, pipe plants and
  thrown things. Most enemies' own code, the level objects, special states of the player and loading new graphics are still generated.

| File (`smb1_…`) | What it does |
|---|---|
| `game.c`, `modes.c`, `menus.c` | one frame of play, entering and leaving levels, the camera, the castle mazes; starting a game, losing a life, changing players, saved progress; title screen, demo and game-over menu |
| `screens.c`, `colours.c` | score, coins, lives, all text, the steps that build a screen; palettes and changing colours |
| `level.c`, `level_objects.c`, `level_tiles.c`, `background.c` | finding and reading a level, every kind of level object, turning blocks into tiles, the scenery behind |
| `player.c`, `player_moves.c`, `player_blocks.c`, `player_draw.c`, `fireballs.c` | the player: running, jumping, swimming, climbing, touching blocks, pipes, drawing; fireballs, bubbles, whirlpools, wind |
| `enemies.c`, `enemy_start.c`, `enemy_moves.c`, `enemy_touch.c`, `enemy_draw.c`, `bowser.c` | the level's enemy list, how each enemy starts, moves, touches things and looks; Bowser, his flames and bridge, fireworks |
| `blocks.c`, `platforms.c`, `effects.c` | blocks hit from below, coins, power-ups, vines, springs, the flagpole; platforms and lifts; shells, smoke, hammers |
| `scenes.c` | the rescued characters in the castles and the endings |
| `objects.c`, `smb1.h`, `game.h` | screen position, gravity, collision boxes and drawing for all objects; names of the variables; how hand-written code fits in between generated code |

| File (`smb2_…`) | What it does |
|---|---|
| `frame.c`, `scroll.c` | one frame of an area, the player's sprites and the health meter; moving the camera and drawing the new edge of the level |
| `player.c` | the player: walking, jumping, floating, climbing, lifting, digging, jars, doors |
| `objects.c`, `contacts.c`, `draw.c` | what objects do each frame; objects touching each other and the player; their sprites |
| `build.c`, `tiles.c` | the objects a level is built from; which block is at a position |
| `pause.c` | the pause window, which opens and closes line by line, and its sprites |

| File (`smb3_…`) | What it does |
|---|---|
| `player.c`, `player_blocks.c`, `player_draw.c`, `blocks.c` | the player: walking, jumping, flying, swimming, touching blocks, the picture; changing blocks |
| `objects.c`, `object_blocks.c`, `object_draw.c`, `effects.c` | the loop over all objects, moving, touching blocks and the player; their sprites; splashes, coins, points |
| `scroll.c`, `screen.c` | the camera and new columns of the level; the status bar, score and the round window; the map's box-shaped window and its pause menu |
| `long_objects.c` | objects of many sprites: jets of fire, turning platforms, the Koopalings, everything that pulls a tail; magic |
| `walkers.c`, `shots.c` | Koopa Troopas, hammer brothers, eggs, pipe plants; hammers and other small things that fly |
| `uploads.c` | the vertical blank: new tiles, colours, sprites and scroll positions for the video chip; buttons, random numbers, sound |
| `interrupts.c` | the interrupt at a line of the picture, for the status bar and for layers in bands. Its times are approximate, so beside the emulator the generated one runs |
| `map.c`, `loading.c`, `level.c` | the player and objects on the map; unpacking a level and filling the screen the first time |
| `title.c` | the title's demo with Mario, Luigi and their enemies; fading the colours |

| File (`smw_…`) | What it does |
|---|---|
| `player.c`, `player_moves.c`, `player_blocks.c`, `player_draw.c` | the player's turn; running, jumping and flying from the buttons; touching blocks; the picture |
| `sprites.c`, `sprites_2.c` to `sprites_4.c`, `sprite_touch.c`, `sprite_draw.c`, `walkers.c` | movement and floors; the sprites of banks `$31` to `$33`; contact with the player and each other; their tiles; Koopas, Goombas and others that walk |
| `ghosts.c`, `clusters.c`, `small_sprites.c` | Boos, the bonus game's blocks and the spotlight; groups of ghosts; sparks, bubbles and other small things |
| `boss_rooms.c`, `uploads.c` | Koopa's kids, Reznor and the rooms that turn; the vertical blank |
| `frame.c`, `effects.c`, `view.c` | status bar and moving tiles; smoke, bouncing blocks, points and new sprites at the edge; the camera and new strips of the level |
| `loading.c`, `objects.c`, `blocks.c` | graphics and sound data, clearing the variables; the objects a level is built from; changing a block |
| `map.c` | the world map: players, moving water, its own sprites; unpacking its two layers |

`shell.c` draws the main title's sprites, and on the GBA gives sound programs and music of all games to the player at once.

### What stays generated

* **Code that drives the SNES hardware or waits for it:** start-up, the main loop, the interrupts, uploads to video
  memory, reading the gamepads, screen fades, the gradients and the closing circle, and sending sounds. Other
  targets replace this layer anyway.
* **Routines that mix both:** the steps that pick what runs in each mode, the time-up and lives screens, the
  start of a pause, leaving to the game selection, and the frame of play under water.
* **A few that nothing in a normal game reaches,** such as the hidden debug controls of *The Lost Levels*, and code no routine calls.

### How each one is checked

`python3 -m tools.port.hand usa` runs both games in the port, and at **every call**
makes the routine run twice from the same state, by hand and with the generated code. All of
work RAM and save RAM must come out the same, and so must every register a caller still
looks at. `tools/port/live.py` finds those from the disassembly. Hand-written routines that run inside another one
are checked as well.

Random play hardly ever meets some cases, so there are modes that bring them about:

| Option | What it does |
|---|---|
| `--levels` | random play in every level |
| `--objects` | every level, but made of random level objects |
| `--enemies` | random enemies in random states close to the player |
| `--items` | random platforms, blocks, power-ups, Bowsers and so on |
| `--player` | the player in random situations: pipes, vines, springs, wind, dying |
| `--modes` | menus, demo, pause, warp zones, two players, castle scenes and endings |

*Super Mario Bros. 2* has its own checker with similar options, `python3 -m tools.port.hand_smb2 usa`; `--rooms` plays inside
the jars and in subspace. *Super Mario Bros. 3* has `python3 -m tools.port.hand_smb3 usa`; `--objects` puts random enemies in every level, `--map` and
`--scenes` play the map, the endings and the two-player games, and `--shake 1000` tries each routine in random states that play doesn't reach. *World* has `python3 -m tools.port.hand_smw usa`, with `--loads` (build every level), `--scenes` and `--wild` (random
states). In every level it checks the first calls of each routine and then one in 16; `--all` checks every call.

Hand-written code can call routines that are still generated (`call_near`, `call_far`). The called code may not touch the
hardware registers; the port stops with a message if it does.

The comparisons with the emulator above also run with the hand-written code. There, each
call takes the time the original would have taken. In normal play a hand-written routine
counts the original's average time instead, spent in steps so that interrupts still arrive on the
right line. The games change scroll tables while the picture is being drawn, mostly under
water, so a line of the picture can then get a change one frame earlier or later than on the console.
`python3 -m tools.port.scenes usa --plain` runs the scenes that way, to make sure that nothing stops.

### Differences found between the versions

Rewriting showed many differences that are easy to overlook.

**Europe and USA** (the European console draws 50 frames a second instead of 60):

* Speeds and times are adjusted one by one, not with one factor: falling, fireballs, hammers, springs, power-ups, bumped blocks,
  leg animation, entering pipes, the title screen and the victory walk.
* The European versions let go of the ceiling under water at once, and allow the player to sink one pixel
  deeper into the floor when landing.
* They compare heights when the player lands on any enemy, the USA versions only for some of them.
* They leave out a spring if no enemy slot is free, and play a sound when a fireball hits Bowser.
* They build the far background in smaller steps, and write the whole status bar anew each time.
* When a shell or a block defeats an enemy, only the USA version of *Super Mario Bros.* draws a hit star.
* The European version of *The Lost Levels* gives Luigi friction of his own. The USA version has such
  values too but never reads them.

*Super Mario Bros. 2*, Europe and USA:

* Player speeds are multiplied by 300/256 with the console's multiplier instead of having tables of their own.
* The star lasts `$32` steps instead of `$3F`, and the charged jump needs `$30` frames instead of `$3C`.
* Sprites are checked against the top and bottom of the screen with 16 bits.
* Reaching the end of a climb counts at or beyond the line. The USA version wants the exact position.
* The player lands on a floor up to 5 pixels deep (`(y & 15) < 5`), instead of 4.

*Super Mario World*, Europe and USA:

* The vertical speed has 16 bits with a fraction at `$7C`, and the way moved is multiplied by 1 + `$28`/256.
* The run meter is full at `$68` instead of `$70`; the legs change pace at speeds `$2C` and `$3A` instead of `$23` and `$2F`; running up a wall
  needs speed `$34` instead of `$28`.
* The limit for rising in flight, `$C8`, never applies: with 16 bits the comparison goes wrong.
* Copy addresses in packed graphics have their two bytes the other way round.

***The Lost Levels* and *Super Mario Bros.***:

* Poison mushrooms, a second Bowser, wind with leaves, pipes on the ceiling, and Piranha Plants in the first level too.
* Six kinds of hidden block instead of two, and other block numbers for pipes, coins, springs, vines and the axe.
* An extra life at the flagpole when both digits of the coins equal the last digit of the clock. Its fireworks
  depend on the coins too; in *Super Mario Bros.* only the clock counts.
* The harder enemies start at 4-4 instead of 5-3.
* A bar of fire is meant to turn an enemy to the player when it hits. *Super Mario Bros.* always turns the one in the
  first slot, *The Lost Levels* the bar itself.

**Slips in the original code,** kept as they are:

* When the score passes 999,999, the limit is written to Mario's digits even if Luigi is playing.
* When a balance platform's rope breaks, the platform in slot 1 is stopped, whichever broke.
* Some values in the castle scenes are written one byte away from where they are used.
* *Super Mario Bros. 2*: before it changes the tile left of an object, `SMB2_PatchLeftNeighborTile` compares the tile above with the last of
  four edge tiles only. A loop over all four seems to be missing; the next comparison in the same routine has one.
* *Super Mario World*: the lightning in the battle with Bowser (`SMW_SprA0_UpdateBGFlash`) uses the program code at `SMW_ProcessOWSprites` as
  random numbers.
* *Super Mario World*: `SMW_Multiply16x16` adds up four products and drops the carry out of the third byte before the last one.
* *Super Mario World*: `SMW_SprGetMarioSideY_B33` stores the height difference in `$0F`, unlike its copies in other banks, which use `$0E`.

## Stages

Each stage has a test that must pass before the next one starts.

| Stage | Work | Done when |
|---|---|---|
| **1. Core** (done) | generator in `tools/`, memory map, CPU state, jump lookup, no picture or sound | the shell and SMB1 boot, and RAM matches the emulator over a scripted run, apart from the loading differences above |
| **2. Picture** (done) | tiles, layers, sprites, windows, colour math, Mode 7, HDMA, IRQ | screenshots match the emulator pixel for pixel in all five games, apart from the timing differences above |
| **3. Linux port** (done) | window, keyboard and gamepad, saves, ROM check | the shell and all five games are playable |
| **4. Sound** (done) | run the sound programs in a small SPC700 and DSP layer; then disassemble them | music and effects match the emulator's output |
| **5. Checking** (done, apart from the gaps listed above) | every level, ending and two-player mode, in both regions | pictures and RAM match, apart from the differences listed above |
| **6. Readable C** (two games of five, and the busiest part of the others) | replace generated functions by hand, game by game | every replacement passes the same comparison |
| **7. GBA** (picture and sound in all games, full speed in three) | see below | full speed in every game, or a documented list of what is not |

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

Its owner also suggested the *Super Mario Advance* games as examples of how a cropped view can work. Only their
screens were watched while playing: how far the view moves, and where the status bar and the pause menu are. No code was read.

### What there is now

`make gba` builds a cartridge image (19.3 MB of 32 MB) from your own ROM; see [port/README.md](../port/README.md#game-boy-advance).

| Game | Picture | Frames of the game in 744 GBA frames, USA (744 needed) | Europe (620 needed) | New pictures, USA | Europe |
|---|---|---:|---:|---:|---:|
| Title, game selection, file menus | done; the main title and the menus run at full speed | | | | |
| **Super Mario Bros.** | done | 743 | 620 | 508 | 549 |
| **The Lost Levels** | done | 743 | 620 | 550 | 332 |
| **Super Mario Bros. 2** | done, small differences | 744 | 620 | 738 | 594 |
| **Super Mario Bros. 3** | done, small differences | 186 of 186 | 155 of 155 | 178 of 186 | 151 of 155 |
| **Super Mario World** | done, small differences | 744 | 620 | 506 | 613 |

This is the first level of each game (the second in *World*), played with real buttons in the mGBA emulator, with sound (`tools.port.gba_play`). Below is the time that
[every level](#speed-test) takes. In *Super Mario Bros. 3* it is the time until a Goomba hits Mario. The game itself has priority: if there isn't enough time, up to two pictures in a row are left out.
"New pictures" are those that differ from the one before, so there are also fewer if nothing moves.

**Starting *World*** takes as long as on the console: 255 frames (4.2 seconds) from its choice in the menu to the lit title in the USA version, where the console
needs 253, and 280 frames of the GBA for 233 of the game in the European one (5 frames of the game take 6 of the GBA there). It was 312 and 369. Loading a level or
the map takes the console's time as well (level 105 from the map: 140 frames, was 167; European 154, was 220). What made the difference:

* **The GBA catches up while *World* loads.** Hand-written code does a job of several console frames at once and then waits for the frames it "owes", so a single
  frame can take five times as long as the GBA has, and the next ones nearly nothing. While the screen is dark or one of the loading modes runs, a late frame
  isn't forgotten: the following ones start at once until the game is back in time, and their pictures, which are black, are left out (`show_in_time()` in `port/gba/main.c`).
* **More of the loading is hand-written:** the two packed layers of the map, clearing the variables, the first tiles, and six more kinds of level objects
  (the frame that builds level 105 took 1848% of a GBA frame, now 380%). The unpacker of the graphics reads the cartridge a word at a time.
* **Video memory:** a run of one byte in a list of tiles, which the games use to clear a map (8,191 bytes at a time in the European *World*: a frame of 4000%),
  is a fill. And while the screen is black, the maps aren't counted again in every frame in which tiles change (`count_later` in `port/gba/mode1.c`).

On average the GBA is busy for half of the time while *World* starts and for a third while a level loads; with the slowest cartridge setting it is 77% and 76%,
and there the start still loses 44 frames, mostly in the menu's hand-over and the circle that opens the title, which are slow in play, not in loading.
In *Super Mario Bros. 3* no frame of the title and its demo is too slow anymore.

All five games have music and sound effects. It starts on a real Game Boy Advance with an EZ-Flash Omega; [gba-hardware.md](gba-hardware.md) lists
what was tried there and what is untested.

**Two players pass the GBA back and forth.** Each game asks at its start whether a second controller is plugged in
(`Shell_ReadJoyPortBit0`: an empty socket reads as 0). If there is none, both players use the first one. The GBA build
answers that there is none (`snes_one_pad`), so Mario and Luigi take turns with the same buttons, as on a SNES with one
controller. In *Super Mario Bros. 3* two things then only buzz, because both players act at once there: the battle game
in the title menu, and the duel when both stand on the same place of the map. The link cable isn't supported.

**Buttons in the menus.** In the game and file selection and in the pause menus, the D-pad and Select both move the cursor, and A and Start
both choose (`port/gba/controls.c`). An A that is still held from a jump chooses nothing, and an A that closes the menu doesn't make Mario jump.
`tools.port.gba_play --menus` tries all of these with real buttons; *World*'s own menus already work that way.

When played, the file menu leaves out the control types A and B (`port/gba/controls.c`), which only make sense with the SNES
controller's four buttons. The tests switch that off, so that they still compare the whole picture with the desktop build.

### The picture

The game still writes to the SNES's video registers and memory. At the end of a frame, `port/gba/` turns what is there into
the GBA's own layers, sprites and colours, and the GBA draws them. Nothing is drawn by the processor, so it costs between a quarter and a third of a frame.

* **Size.** The GBA shows 240 x 160 pixels of the console's 256 x 224, unscaled: columns 8 to 247, and 160 rows that move with the
  player (`port/gba/view.c`). The status bar is lifted out and stays at the top. In *Super Mario Bros. 3* it is at the bottom, and in *2* the hearts stay in the corner. Menus, castle texts and
  endings have fixed views in which every text line can be read. In *2*, when the camera of the console goes up or down by a screen, the view moves
  evenly along with it, so the player never jumps on the screen. Outside of them, up to 64 rows are always out of sight.
* **Looking around**, an idea from *Super Mario Bros. Deluxe*. If the player stands still and only up or down is held for a third of a second,
  the view glides that way, two rows per frame, until just the player's head is left at the edge or the console's picture ends (`look()` in `port/gba/view.c`). It goes back
  when the button is let go or the player moves. *Deluxe* starts at once and stays there until a jump; here the wait keeps the view still for a duck, a door or a
  pipe. *Deluxe* also moves the picture to the side with Select. The GBA already shows 240 of the 256 columns that the console draws, so there is nothing more to
  see, except in *Super Mario World*: that game has such a movement of its own, on the console's L and R. R is the spin jump here, so L does both, first to where the
  player looks and the next time the other way (`scroll_button()` in `port/gba/controls.c`).
* **The score line of the first two games** is made of sprites (`port/gba/bar.c`). On the console its text is on BG3, and so are the clouds, the hills or
  the water's surface behind it, further down in the picture. With the text in sprites, BG3 shows them up to the top edge of the small screen. One thing is
  only close: under water every layer gets one shade for the whole picture, that of its middle, so the strip of sky above the water is a little
  brighter than on the console.
* **Pause boxes and texts** are in the middle of the small screen, and the level behind them stays where it is. On the console the boxes
  are above the middle, so the GBA build moves their sprites and window on their own (`show_box()` in `port/gba/view.c`). The same goes for
  the messages and the map's questions in *Super Mario World*, whose text is a layer that moves along (`show_text()`).
* **Texts of *Super Mario Bros. 3*.** The king's room before and after each castle, the letters and Toad's houses are shown without the status bar, so that their boxes fit. After the goal
  the view goes down to where "You got a card" is whole. Short texts are at the top of their box on the console; here they are in its middle (`lower_text()`):
  "Pick a box", "Hurry! Hurry!", and what the king says to a frog, a raccoon or a hammer brother. The others fill their box. *Super Mario World*'s message boxes
  have eight lines; shorter messages are in the middle, too (`centre_message()`). In a switch palace, Mario would be in front of
  the text, because the view is lower than the console's; sprites in the box are left out there (`clear_box()`).
  "COURSE CLEAR!" and the points below it are 24 rows higher than on the console, and the view keeps following the player, who would be below the
  screen otherwise.
* The enemies and their names at the end of *Super Mario World* are 13 pages of up to 192 rows. The view leaves out the gaps between
  the pictures and some plain ground or sky (`SMW_CAST`); all names are whole. The last page has too much on it for the small screen,
  so it is shown as two: the Koopalings in two rows, then Bowser alone above the castle roof of his last fight
  (`port/gba/cast.c`; the bricks are unpacked from the cartridge). The other twelve pages are each 20 frames shorter for that (14 in Europe), so that the
  music still ends with "THE END". The staff roll is centred like on the console.
  *Super Mario Bros. 3*'s ending runs in the title's game mode, but has its own view (`$078E` is set then).
* **Titles and game selection** are shown whole. 8 columns at each side and some rows at the top and bottom are cut off (on the first two games' titles
  the row with the score, too), and of the others 20 to 51 are left out: empty ones, and those most like the row above. Small text keeps all of its
  rows. `tools/port/pick_rows.py` chooses them from pictures of a title and its demo; the lists of the last two games were then changed by hand. The layers skip rows by scrolling, and each
  sprite gets a copy of its tiles without them (`port/gba/squeeze.c`). The window with the files is shown unscaled, in the middle of the
  screen: it ends after file D, without the controller and Yoshi that the console has below. The question whether to erase a file is a bar
  of its own at the bottom, opened with R (`change_window()` in `port/gba/controls.c`); the menu's letters have no B, C and D, so these three are drawn new.
* **The text on the titles of the first two games** has more room than on the console. The choices and the best score are a row of tiles further down
  (`view.move`), and empty rows between them are left out instead. The copyright line is made of sprites, two rows below the logo (`view.year`).
  The picture before a level, with the world, the lives and the course, stands in the middle of the screen.
* **"TIME UP" and "GAME OVER" of these two games** have the logo in the same place, at the bottom right. "TIME UP" is in the middle of the space
  above the logo (`view.text_down`); in a game for two, the player's name above it gets some distance, and both together are in the middle. "GAME OVER" leaves out some empty rows, so that all of
  it fits.
* **The title of *World*** has a demo behind it. It is shown as in a level, without leaving out rows, so Mario, the enemies and the blocks keep
  their size (`view.top`). Only BG3, which has the logo, the text and the wooden frame, leaves out rows (`view.text_rows`); they were chosen by hand,
  with some space between the two choices, and the European version has its own list because its copyright is 8 rows lower.
* **The title of *Super Mario Bros. 3*** also keeps its demo's sprites whole (`view.sprites_up`). The logo is 8 rows higher than on the console, the three
  choices keep all their rows, and the copyright line is in the middle of the checkered floor. Its rows were chosen by hand.
* **The screens between the levels of *Super Mario Bros. 2*** are shown whole, too: the choice of the player, the picture before a world, the bonus
  game, the warp and "Game over". Some are different from the console on purpose. The choice of the player has no patterned border, and the
  picture before a world stands in the middle without the game's logo. When the game is over, Birdo is beside the words instead of above them,
  and turned to face them. So nothing has to be squeezed there (`view.move` in `port/gba/mode1.c`). The picture's waves before and after a warp
  have a scroll position of their own for each line; they reach full speed because these go into the tables in one step (`wave_line()` in `port/core/snes.c`).
  After a lost life the choice of the player comes back with the number of lives below it, shown the same way as the first time.
* **The main title** says "Super Mario All-Stars Advance" on the GBA: "+ Super Mario World" is left out (`port/gba/controls.c`), and "Advance" is new, with
  letters drawn for this port in the colours of "Super Mario" (`port/gba/squeeze.c`). The desktop build and the disassembly keep the original title.
* **Test of these screens.** `tools.port.gba_title` compares every picture with the same rows of the desktop build. On the title of *World* it does so for each layer, as far as the desktop build shows it (88% of the pixels), and on that of *Super Mario Bros. 3* everything but the demo's sprites (89%). Of about 9,400 pictures in each region all are identical but one of
  *World* (a frame of leftovers that the console flashes and the GBA shows black) and 26 (USA) or 33 (EUR) of *The Lost Levels* (two sprites in the other order). On the titles
  of the first two games one more pixel is a shade off in the first 30 pictures or so, while they fade in. Moved text isn't compared where a sprite is in front of it.
* **Layers.** The console can put single tiles of a layer in front of another layer, or behind it. The GBA can't, so its fourth layer
  shows the tiles of one layer that belong elsewhere.
* **Line by line.** Scrolling, the sky's colours and the round windows change on every line, as on the console.
* **Mixing.** The GBA has one mix of layers at a time, the console two and a fixed colour. `port/gba/plan.c` looks for the arrangement that
  comes closest, and keeps it until something changes.
* **Subspace of *Super Mario Bros. 2*** is dark because the console takes a fixed colour away from BG1, as the backdrop of a sub screen
  that has no layers. The GBA can't subtract, so the colours of that layer are worked out in advance (`tinted()` in `port/gba/mode1.c`).
  The scene `smb2 subspace` of `tools.port.gba_scenes` goes there and back and compares every picture.
* **Mode 7.** Some bosses of *Super Mario World* are drawn on a layer that turns and scales. The GBA has such a layer too (`port/gba/affine.c`).
  It goes from line to line by itself, which can put a dot at an edge up to an eighth of a dot beside its place.
* **Handing over.** While a picture is on the screen, the next one is prepared in memory. The interrupt at the end of the picture puts it up, so the
  game never has to wait for that moment.

**Test.** `tools.port.gba_levels` and `tools.port.gba_scenes` play every level, castle end, flagpole, ending, pause and game over on
the GBA build and on the desktop build with the same buttons, and compare the work RAM and the pictures (all rows, by moving the view).

| | USA: levels played | identical pictures | up to 64 pixels differ | more differ | Levels without any difference |
|---|---:|---:|---:|---:|---:|
| Super Mario Bros. | all 42 | 34,845 | 241 | 2,210 | 30 |
| The Lost Levels | all 76, and 11 numbers after the end of the table | 65,813 | 708 | 7,541 | 58 |
| Super Mario Bros. 2 | all 115 | 132,282 | 3,614 | 1,407 | 70 |
| Super Mario Bros. 3 | all 255 | 178,289 | 13,926 | 3,438 | 0 |
| Super Mario World | all 221 | 224,239 | 6,068 | 17,845 (13,874 are blocky fades) | 0 |
| Super Mario World, mode 7 bosses | 9 | 9,028 | 114 | 516 | not counted |

| | EUR: levels played | identical pictures | up to 64 pixels differ | more differ | Levels without any difference |
|---|---:|---:|---:|---:|---:|
| Super Mario Bros. (before the other games were added) | all 42 | 27,100 | 229 | 1,567 | 31 |
| The Lost Levels (the same) | all 87 | 51,358 | 587 | 4,900 | 56 |
| Super Mario Bros. 2 | 8 of 115 | 9,494 | 28 | 7 | 6 |
| Super Mario Bros. 3 | 8 of 255 | 5,792 | 354 | 14 | 0 |
| Super Mario World | 7 of 221 | 6,274 | 82 | 952 (about half blocky fades) | 0 |

**In the European version, most levels of the three bigger games haven't been compared yet.** In *Super Mario Bros. 3* most levels differ by a single pixel in one or two pictures.

In the 30 scenes per region of the first two games, the work RAM is the same at the end of all of them, and all pauses, game-over screens and
endings look the same. (The scenes that start by swapping a level also show a garbled title screen, which the two draw differently.)
The levels count differences of up to 3 of 31 shades as equal. `tools.port.gba_play` uses the real buttons in real time and looks for flicker.

What still looks different, by design:

* **Under water** the console mixes a blue into everything. The GBA build uses one mix for the whole picture instead of one per line, so
  plants, coins and the sky above the water have slightly different shades.
* **Blocky fades** when entering a pipe or a bonus room: the blocks have the same size but start at another column.
* **Overlapping sprites** of different depth: the GBA goes by depth first, the console by their order in the list. A few pixels
  of Mario, a point number or a Piranha Plant differ for a moment.
* **Area numbers of *The Lost Levels* that no real level uses** show garbage on both, but not the same garbage.
* ***Super Mario Bros. 2*:** the border of the pause box is too dark for about four pictures while it opens.
* ***Super Mario Bros. 3*:** the light beams in the ending have nearly, but not exactly, the right shade.
* ***Super Mario World*:** ghosts in level `004` look too dark, and the translucent fish in level `1C1` has wrong shades in front of solid ground.

### Sound

Running the console's sound CPU would take 475% of a frame, so the GBA build has a player of its own in C (`port/gba/sound.c`, `music.c`, `effects.c`),
written from the [disassembled sound programs](sound.md), and a mixer for the eight voices (`mixer.c`, `mix.s`).
The songs are read from your ROM, and the samples are decoded from it when you run `make gba`. It is mono, 8-bit, with 18,157 samples a second.

The player looks at the games' requests whenever the mixer needs more sound, once per picture, and not every few milliseconds like the console's sound CPU.
Two frames of the game can pass in between, so a request that it hasn't seen yet stays, and the next one waits for its turn (`exchange()`): the request that
ends the ticking of the clock's countdown in *Super Mario Bros.* used to get lost that way.

`tools.port.gba_music` gives the player and the original program the same requests and compares everything they write to the sound chip:

| | Seconds per song and effect | Steps compared | Different |
|---|---:|---:|---:|
| USA, all songs and effects | 60 | 4,376,715 | 0 |
| EUR, all songs and effects | 20 | 1,896,715 | 0 |

The mixed sound of most level songs in *Super Mario Bros.*, *2* and *World* matches the desktop build's with a correlation of 0.88 to 0.99; the lowest is
one *World* song with 0.61. What the emulator plays is what the mixer made (0.997 in *Super Mario Bros.*), also while the game is slow.

What is different from the console, by design:

* **No stereo**, half the sample rate in the echo, and no filter in it (one song uses that).
* **Two songs** (`$0D` of the All-Stars program, `$08` of *World*) play slower on the console because its sound CPU is too busy. The player slows them by a fixed, measured amount.
* **A few accidents** are left out: *World* sometimes loads an instrument from echo memory after an effect or bends the pitch of the wrong voice, and an upload right after
  an effect started plays garbage.

### Speed test

`python3 -m tools.port.gba usa smb1 --profile 300` plays 65 seconds of *Super Mario Bros.* on the GBA build
in the mGBA emulator and times every frame. A GBA frame has 280,896 cycles. During play, one frame takes on average:

| Part | First measurement | Readable C | Now |
|---|---:|---:|---:|
| Game code | 100% of a GBA frame | 21% | **13%** |
| Hardware layer (registers, DMA, interrupts) and picture | 258% (no picture) | 253% (no picture) | **36%** |
| Sound | 475% (sound CPU interpreted) | 475% | **21%** |

* **All five games fit.** Every level was timed with random buttons and one picture for every frame (`python3 -m tools.port.gba_levels usa smb3 --view --slowest 15`;
  without `--view` the test moves the camera all the time and the numbers come out higher):

  | One frame of play takes, of 1/60 s | average, USA | slowest level | single frames above 100% | average, EUR | slowest level |
  |---|---:|---:|---:|---:|---:|
  | *Super Mario Bros.* | 64% | 90% | 1.8% | 67% | 93% |
  | *The Lost Levels* | 64% | 88% | 1.9% | 65% | 93% |
  | *Super Mario Bros. 2* | 70% | 87% | 1.5% | 72% | 90% |
  | *Super Mario Bros. 3* | 75% | 96% | 2.2% | 76% | 96% |
  | *Super Mario World* | 68% | 93% | 2.8% | 70% | 90% |

  The European games run at 50 frames a second, so there up to 119% fits. Rooms that crash on the console or belong to no level aren't counted.
  When a single frame takes longer, its picture comes one later or is left out, and the game keeps its speed. While *World* loads, it catches up instead (above).
* **Water was the slowest place** of the first version: 240 to 250% in *Super Mario Bros.*, because the waves gave every line its own scroll position.
  Now a whole table of such positions goes to the picture at once (`ppu_scroll_lines()` in `port/gba/video.c`), and only the lines that differ from the one above are sent.
* **What is the same is not done again:** colours, windows, sprites and the water of *Super Mario Bros. 3* are only worked out when something they depend on has changed.
* **A still picture costs little.** The table with the scroll positions and map rows of every line is the one of two pictures ago
  when nothing it is made from has changed (`mark_layers()` and `rows_age` in `port/gba/mode1.c`). The titles, where the view leaves out
  rows and every line has its own entry, gain most: the picture of the first two games' titles takes 22% of a frame instead of 42%,
  that of *Super Mario Bros. 3* 16% instead of 37%. Picture code that stays in the cartridge is Thumb code, which the cartridge's 16-bit bus reads faster.
* **Screens between the levels of *Super Mario Bros. 3*.** Two routines took more than a frame as generated code and are in C now:
  the pause menu on the map, drawn from about 120 sprites in every frame (the game alone took 108% of a GBA frame; 108 of 206 pictures
  were left out, now 5), and the box-shaped window that opens and closes around the map (250%; from the title to the map 117 pictures
  were left out, now 24, all of them while the map loads). The dark frames in which a level or the map is loaded still take two to three GBA frames each.
* **Real play is measured, too:** `tools/port/gba_play.py` runs the file with buttons in real time, and the build notes the time of
  every frame of the game and of every picture (`mailbox.time`). What has to fit into 1/60 s is the picture of one frame and the game of the next;
  sound comes on top where it lands. A picture that took long no longer makes the following ones be left out (`show_in_time()` in `port/gba/main.c`).
* **The hardware layer is eight times faster** than at first because it no longer goes line by line: it jumps to the next line on which something happens,
  and copies whole blocks. Work RAM, video memory, registers and pictures are the same as before on every frame of the test scripts.
* **Readable C made the larger games playable:** it cut the game code of *Super Mario Bros. 2* from 123% of a frame to 24%, and *World*'s, with the hardware layer, from 175% to 72%.
  Since then the main loops, *World*'s boss rooms, fireballs, smoke and points have been written in C, too.
* **Code that is called by the C versions must not use the hardware,** because no time passes there. Should it do so anyway (in a few levels an enemy writes to a random address),
  the access is carried out and the tests report it.
* **Work RAM** is in the GBA's large, slow memory (253 of 256 KB used). The fast 32 KB hold the hardware and picture layer and are nearly full.
