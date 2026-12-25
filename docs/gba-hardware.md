# GBA hardware checklist

What has to be right for the Game Boy Advance build ([ports.md](ports.md#game-boy-advance)) to run on a real
console, and not only in an emulator: where this project handles each point, and how it was tested.
It follows the hardware checklist that this repo's owner wrote for an earlier GBA project (CC0).

It has been started and played on one real console, a Game Boy Advance with an EZ-Flash Omega (see the table below). All other results are from emulators, mGBA with the USA version unless noted.
Go through this list again before a release, and after any change to the start-up code, the linker script, the save code or
the build flags.

| Point | What this build does | Where |
|---|---|---|
| **Header** | Entry point, 0x96, unit code and complement check are written into the finished file. The boot logo isn't in this repo: a real GBA needs `LOGO=game.gba`, which copies it from a GBA game you have. | `tools/port/gba.py` |
| **Start-up state** | Nothing is assumed to be zero. Interrupts, DMA, timers, sound and all picture registers are switched off first, then the stacks are set and all memory is copied or cleared. The screen is black meanwhile. | `port/gba/crt0.s` |
| **Cartridge speed** | The fast setting (0x4317) is used only if the first 512 KB read the same with it three times. Otherwise, or with Select held at power-on, the slow setting (0x0003) stays. The test runs from fast memory. | `port/gba/cart.c` |
| **Save type** | Exactly one marker, `SRAM_V113`, aligned to 4 bytes. | `port/gba/cart.c` |
| **Save access** | One byte at a time, 320 per frame at most. The game works on a copy in memory. What it writes there goes to the chip within a few frames, so a file is safe almost at once; all other bytes are compared in turn. A half-written file is noticed by its checksum. | `port/gba/cart.c` |
| **Memory limit** | The linker stops if the fast memory goes past 0x03007500; the stack starts at 0x03007F00. | `port/gba/gba.ld` |
| **Interrupts** | Two. The vertical blank puts up the next picture if one is ready, restarts the DMAs that run on every line and gives the sound its next part. Line 2 of each picture mixes sound; that takes long, so it runs with interrupts on and the vertical blank can break in. Both are acknowledged in the hardware and in the BIOS's own flags. | `port/gba/mix.s`, `mode1.c` |
| **Sound** | The sound hardware is switched on before its other registers are set. Timer 0 takes a sample every 924 cycles, exactly 304 for each picture, and DMA 2 brings them to sound channel B (VisualBoyAdvance only knows that pair, and DMA 1 with channel A; with DMA 2 and channel A it is silent); it starts again in every vertical blank. The clock uses timers 2 and 3, since the sound can only use 0 or 1. | `port/gba/speaker.c` |
| **Video memory** | Written 16 or 32 bits at a time, and only while no picture is drawn. Copies from the cartridge use DMA 3; the DMAs that run on every line read from internal memory and are stopped before their tables change. | `port/gba/mode1.c`, `menu.c` |
| **Unaligned access** | Fast copies check the address first and go byte by byte if it is odd. | `port/gba/video.c`, `port/core/snes.c` |
| **Code** | Game code runs from the cartridge as Thumb code, the hardware and picture layer from fast memory as ARM code. | `tools/port/gba.py` |

## Tests

`python3 -m tools.port.gba_start usa` runs the first five, in both regions with the same results. Four of them play the same
2,400 frames, from power-on into World 1-1 of *Super Mario Bros.*

| Test | Result |
|---|---|
| Header, save marker, size and fast memory of the finished file | correct, apart from the logo, which is left out unless you supply it; only a few bytes of fast memory are left below the limit |
| Clean start | runs; with sound, the stack reaches 1,044 bytes deep, and 1,608 bytes above the program were never touched |
| Memory full of garbage at the start, with running DMAs, timers, interrupts and sound | same work RAM at the end. The pictures are the same, some one frame earlier or later, except for one line that mGBA keeps showing during the first black frames |
| Select held at power-on | slow setting; same pictures and work RAM |
| Cartridge that fails the speed test (`--slow-cart`) | slow setting; same pictures and work RAM |
| Real buttons instead of a script (`tools.port.gba_play`, also `--menus` and `--two`) | menus, pause menus, two players taking turns and the first level of all five games play |
| Files A to D of all five games on one cartridge, 20 in all (`tools.port.gba_saves`, both regions) | each is saved through its game's own menu, is still there after switching off and on, and goes on where it was saved; saving or erasing one leaves the other 19 as they were |
| Every picture on the screen, in real time (`tools.port.gba_play`) | no flicker in the first levels of all five games in both regions, about 4,900 to 11,600 pictures each (only a player who was hit blinks, as in the original) |
| A new save chip, and two full of garbage | starts normally, with 20 new files |
| VBA-M, all five games (`tools.port.gba_vba`, both regions) | they play, with sound; the first four games run at full speed there too. *World* loses 1/2 to 1 second in 12 while it loads a level and fades the map, not in play; there it leaves out about one picture in 70 |
| VisualBoyAdvance 1.8.0 | its instruction timing is the same as VBA-M's in a test program; it skips two of three pictures unless frame skip is set to 0 |
| An emulator with the real BIOS | not tested |
| Other compiler versions than arm-none-eabi-gcc 13.2.1 | not tested |
| A real GBA with an EZ-Flash Omega | starts; World 1-1 of *Super Mario Bros.* plays well. The start of *World* and the title of *Super Mario Bros. 3* were slow there; both are faster since (in mGBA *World* now starts and loads in the console's time, [ports.md](ports.md)), which hasn't been tried on that GBA yet. Which speed setting the cartridge gets isn't known |
| Other flash cartridges | **not tested** |

If you try it on a real GBA and it fails, these help to find the cause: the GBA model, the flash cartridge and its firmware,
whether its extras (save states, cheats, menu) were on, what the screen showed, and whether holding Select at power-on
changes anything.
