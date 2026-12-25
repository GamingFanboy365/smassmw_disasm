# Super Mario All-Stars + Super Mario World — disassembly

A work-in-progress disassembly of the SNES cartridge *Super Mario All-Stars + Super Mario World*,
covering both the **USA** and the **Europe** release. The source rebuilds both ROMs byte for byte.

## Progress

<!-- progress:start -->
| ROM | Overall | Classified bytes | Named routines |
|---|---|---:|---:|
| USA | **100.00%** `██████████████████████████████` | 100.00% | 100.00% (7903/7903; 1561 derived) |
| EUR | **100.00%** `██████████████████████████████` | 100.00% | 100.00% (7916/7916; 1325 derived) |
<!-- progress:end -->

Details per module and per bank: [PROGRESS.md](PROGRESS.md). How the numbers are computed is
explained at the top of that file.

## Playing it

All five games run natively on Linux, and on the Game Boy Advance as one cartridge image. Both are built on your
computer from your own ROM: [how to build and play](port/README.md).

## Supported ROMs

You need your own copies of the cartridges. ROM images are **not** part of this repository and
must never be committed (`.gitignore` blocks `*.sfc` / `*.smc`).

| File to create | Release | Size | SHA-1 |
|---|---|---|---|
| `baserom_usa.sfc` | USA (internal title `ALL_STARS + WORLD`) | 2,621,440 bytes, no copier header | `d245e41a2b590f7d63666b0772cbddfb26f254a2` |
| `baserom_eur.sfc` | Europe (internal title `MARIO_ALLSTARS+WORLD`) | 2,621,440 bytes, no copier header | `be560f0a8de05e432b34be768198ef3defb13cb6` |

## Building

Requirements: Python 3.9+, GNU make, and the [asar](https://github.com/RPGHacker/asar)
assembler v1.91. `make` builds asar into `tools/bin/` automatically the first time
(needs git, cmake and a C++ compiler); or point `ASAR=` at an existing asar 1.91 binary.

```bash
make
```

This assembles `src/usa/main.asm` and `src/eur/main.asm` into `build/smas_smw_usa.sfc` and
`build/smas_smw_eur.sfc` and checks their SHA-1 against the table above.

## How the source is produced

The assembly in `src/` is **generated** — do not edit it by hand. It comes from:

1. the base ROMs, and
2. the hand-written annotations in [`config/<region>/*.cfg`](config/) — entry points, names,
   comments, data declarations, pointer tables, unused-content notes.

```bash
make disasm      # regenerate src/, progress/, docs/generated/ and PROGRESS.md
make             # verify the result still rebuilds both ROMs
```

The generator (`tools/disasm/`) is a recursive-descent 65C816 tracer. It follows every branch,
jump and call from the hardware vectors and the configured entry points, tracks the M/X
register widths (including routines that return in a different width), resolves "jump engine"
routines that are followed by inline pointer tables, recognises pointer tables that feed
`JMP (abs,x)` and `JMP (ptr)` / `JML [ptr]`, and handles the NES-style `BIT abs` skip trick
used by the ported games. Guessed tables are traced speculatively and truncated if they lead
into garbage. Along each path it also tracks constants and table loads, so it can see the
source and size of every DMA and of every call to a data-loading routine; `tools/disasm/data.py`
turns those into exact graphics / sound / data regions. Everything it cannot classify yet is emitted as `incbin` ranges of the base ROM, so
the build is always exact while the disassembly grows.

See [docs/workflow.md](docs/workflow.md) for the annotation syntax and day-to-day workflow.

## Extracting graphics, sprites and samples

`make assets` writes the graphics, palettes, sound samples and assembled sprites of your own ROM
to `build/assets/` as PNG, GIMP palette and WAV files, plus a zip. Nothing extracted is part of this repository.
See [docs/assets.md](docs/assets.md).

## Layout

| Path | What |
|---|---|
| `src/usa/`, `src/eur/` | generated asar source, one file per 32 KiB bank |
| `src/spc/` | generated source of the sound programs, songs and effects, shared by both versions |
| `config/usa/`, `config/eur/` | annotations: the real source of truth |
| `config/spc/` | annotations for the sound programs |
| `config/ram/` | words for RAM addresses, used to name branch targets and tables by rule |
| `tools/disasm/` | tracer, emitter, classifier, unused-code finder |
| `tools/progress.py` | builds `PROGRESS.md` and the table above |
| `port/`, `tools/port/` | the native Linux port ([how to build and play](port/README.md)): hand-written runtime, C generator, comparison with the emulator |
| `tools/romdiff.py` | USA vs EUR comparison report |
| `docs/` | ROM map, unused/hidden content, roadmap; `docs/generated/` is tool output |
| `progress/` | raw per-region statistics (JSON) |

## Documentation

* [ROM map](docs/rom_map.md) — what lives in which bank.
* [Sound](docs/sound.md) — the two sound programs, the song and effect formats, what plays when.
* [Unused and hidden content](docs/unused_and_hidden.md) — findings from the disassembly.
* [Unused-routine candidates (USA)](docs/generated/unused_candidates_usa.md) /
  [(EUR)](docs/generated/unused_candidates_eur.md) — automatic, unverified.
* [Data map (USA)](docs/generated/data_map_usa.md) / [(EUR)](docs/generated/data_map_eur.md) —
  graphics, sound and other data located from the code, with provenance.
* [USA vs EUR differences](docs/generated/region_diff.md).
* [Comparison with the original Super Mario All-Stars](docs/comparison/README.md) —
  what this cartridge changed, bank by bank and game by game.
* [Wiki articles](wiki/README.md) — MediaWiki-style articles about the cartridge, each
  game, save data, debug features, unused content and version differences
* [Emulator harness](docs/emulator.md) — scriptable snes9x for checking findings
  (`make emu`); checks live in `tools/checks/`.
* [Roadmap](docs/roadmap.md) — including the planned MediaWiki articles and ports.
* [Port plan](docs/ports.md) — how the game is being brought to Linux and other platforms.

## License

The tools and documentation in this repository are released under CC0 (see `LICENSE`). The game
itself, and any data derived from it, remain the property of their owners; this project
distributes no ROM data beyond what is needed to describe the code.
