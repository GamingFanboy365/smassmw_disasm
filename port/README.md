# Native port

All five games run natively on Linux in a window, with sound, keyboard or gamepad,
and save files. What is done and what is next is in [the port plan](../docs/ports.md).
The reference system is Linux Mint 20 (Ubuntu 20.04 base).

## Playing

Install the tools:

```bash
sudo apt install build-essential git python3 python3-numpy libsdl2-dev
```

Put your own `baserom_usa.sfc` in the repository's root folder
([main README](../README.md)) and build the program:

```bash
make app
```

Start it from the same folder:

```bash
./build/port/smas-usa
```

It takes the path of the ROM as an optional argument. For the European version
use `baserom_eur.sfc`, `make app PORT_REGION=eur` and `./build/port/smas-eur`.
The program contains code made from your ROM, so don't pass it on.

| SNES | Keyboard | Gamepad |
|---|---|---|
| directions | arrow keys | D-pad or left stick |
| B, A | Z, X | bottom, right button |
| Y, X | A, S | left, top button |
| L, R | Q, W | shoulder buttons |
| Start, Select | Return, right Shift | Start, Back |

| Key | |
|---|---|
| P | pause |
| M | sound off / on |
| Tab (hold) | fast forward |
| F10 | pixels as wide as on a television |
| F11 | full screen |
| Esc | quit |

The second gamepad is player 2. Without one, both players take turns with the first player's
buttons; the games ask for it when they start, so plug it in before choosing a game. The keyboard can be changed in
`~/.config/smas-smw/keys.cfg`, which is written on the first start. Saves are in
`~/.local/share/smas-smw/`, one file per region: 8 KB of plain save RAM.
They are written within half a second of the game saving, and on quitting. The
game stops while its window is in the background.

## How it works

`tools/port/gen.py` turns the disassembly's trace into C. That C is derived from
the ROM, so it is made on your machine (in `build/port/`) and never committed.
`port/core/` is written by hand: the memory map, DMA, timers and interrupts
(`snes.c`), the picture (`ppu.c`), the sound CPU (`spc700.c`) and the sound chip
(`dsp.c`).
`port/game/` holds game routines rewritten as readable C, which replace the generated ones.
`port/desktop/main.c` is the program around it. None of it comes from another project.

## Checking it against an emulator

```bash
make emu           # once: the emulator used for comparison
```

```bash
make port-check    # play the same input on both, compare memory every frame
```

```bash
python3 -m tools.port.picture usa smb1    # the same for the picture, pixel by pixel
```

```bash
python3 -m tools.port.sound usa smb1      # the same for the sound, sample by sample
```

```bash
python3 -m tools.port.levels usa smb1     # every level of a game, 1 to 9 minutes each
```

```bash
python3 -m tools.port.scenes usa          # endings, cutscenes and two-player modes, about 5 minutes
```

```bash
python3 -m tools.port.hand usa            # hand-written routines against the generated ones, call by call
```

```bash
python3 -m tools.port.hand usa smb1 --levels    # the same in every level
```

```bash
python3 -m tools.port.fuzz usa smw        # random play, to find anything that stops the port
```

## Game Boy Advance

All five games have a picture and sound and can be played in an emulator. In the first levels, played with
real buttons, all five run at full speed, and no level needs more time on average than there is. When there is a lot to do in a single moment they
leave out a picture instead of slowing down. Details and test results are in
[docs/ports.md](../docs/ports.md#game-boy-advance).

```bash
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi libmgba-dev
```

```bash
make gba
```

This makes `build/port/gba/smas-usa.gba` (`make gba PORT_REGION=eur` for the European ROM). It contains the game, so don't share it.

| GBA | Super Mario Bros. games | Super Mario World |
|---|---|---|
| A | jump (A) | jump (B) |
| B | run (Y) | run (Y) |
| R | R | spin jump (A) |
| L | L | look ahead; again: back |
| up or down, held while standing still | look up or down | look up or down |

In the file menu A or Start plays a file, R asks whether to erase it, and B goes back. The question is a bar at the bottom of the
screen: choose with the D-pad and press A; B is always no.

In all menus, also when the game is paused, the D-pad or Select moves the cursor, and A or Start chooses.

The file menu doesn't show the SNES controller, and its control types A and B can't be changed: those are about
four buttons, and with the GBA's two both types play the same. The Linux version still has them.

**A real GBA** starts it from an EZ-Flash Omega; other cartridges haven't been tried. The files built here lack the boot logo that a GBA looks for in a cartridge, because it isn't in this repo; this copies it from a GBA game you own:

```bash
make gba LOGO=game.gba
```

If a flash cartridge shows a white screen, hold Select while switching on: that uses the slowest, safest cartridge speed.
What was done for real hardware is listed in [docs/gba-hardware.md](../docs/gba-hardware.md).

Tests, in the mGBA emulator:

```bash
python3 -m tools.port.gba usa smb1 --profile 300   # speed; --pictures 40 compares pictures instead
```

```bash
python3 -m tools.port.gba_levels usa smb1          # every level, against the desktop build
```

```bash
python3 -m tools.port.gba_scenes usa               # castles, flagpoles, endings, pause, game over, Save & Quit
```

```bash
python3 -m tools.port.gba_play usa --game smb2     # real buttons in real time: speed, flicker, saves
python3 -m tools.port.gba_saves usa                # files A to D of all five games: save, switch off and on, go on, erase
python3 -m tools.port.gba_title usa                # the titles and the game selection, shown without some of their rows
python3 -m tools.port.pick_rows usa                # chooses those rows
```

```bash
python3 -m tools.port.gba_vba usa --game smb1       # play a game in VBA-M: speed, flicker, sound
python3 -m tools.port.gba_music usa                # the music player against the original sound program
```

```bash
python3 -m tools.port.gba_listen usa smb1          # the mixed sound against the desktop build
```
