# Extracting graphics, sprites and samples

`tools/extract.py` reads your own ROM and writes its graphics, palettes, sound samples and
assembled sprites as ordinary PNG, GIMP palette and WAV files. The repository has only the script. The
extracted files are Nintendo's work: they go to `build/`, which git ignores. Keep them to yourself.

You need `baserom_usa.sfc` or `baserom_eur.sfc` in the main folder (see the [README](../README.md)), a C
compiler, and NumPy and Pillow for Python. On Ubuntu or Linux Mint:

```bash
sudo apt install build-essential python3 python3-numpy python3-pil
```

```bash
make assets
```

`make assets PORT_REGION=eur` does the same for the European ROM. After building the port, it takes about three minutes
on four processor cores. The result is `build/assets/usa/` and `build/assets/usa.zip`:

| Folder | Contents | USA |
|---|---|---:|
| `tiles/` | every block of 8x8 tiles the disassembly has identified, unpacked if necessary, one PNG each. `unused/` has blocks that nothing seems to read | 561 |
| `palettes/` | colour tables as PNG and `.gpl` (GIMP palette) | 105 |
| `samples/` | sound samples as WAV with their loop points; 32,000 values a second is the chip's pitch `$1000` | 46 |
| `sprites/` | whole sprites ("metasprites"), one folder per game, and one page per game with all of them | 2,472 |
| `layers/` | background layers of each level at its start | 1,165 |

`sprites.json` and `samples.json` say where each sprite was first seen, its size, and where each sample is in the ROM.

## How the sprites are found

Each game builds its sprites in code from tables of its own, so the ROM has no common list of
them. The script lets the [native port](ports.md) play every level of the five games with random buttons and reads the
video chip's sprite list. Sprites that touch and are close together in the list count as one picture.
A group is left out if it is only two others side by side, such as Mario on an enemy.
A sprite and its mirror image are saved once, and up to four of its usual colours are kept.

So this is not a complete list:

* What random play never meets is missing, such as many bosses, endings and rare animations. `--frames 3000` plays longer.
* Two objects that were never seen apart stay together, and big swinging objects appear in many positions.
* Tiles get the colours they had in play. Tiles that never appeared get the colours used most in their block, or grey.
* Layers show what is in video memory: the part of the level around the start, sometimes with
  leftovers beside it. They are not maps of whole levels.

## Options

```bash
python3 -m tools.extract usa --only tiles,palettes,samples --no-play
```

works without a C compiler, with grey tiles. `--game smw` plays only one game, and `--help` lists the rest.
