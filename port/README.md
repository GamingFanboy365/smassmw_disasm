# Native port

Work in progress, stage 2 of [the port plan](../docs/ports.md): the games' code
runs natively and is checked against a real SNES emulator, draw
their picture, but there is no window or sound yet, so it can't be played. The first target is Linux, with
Linux Mint 20 (Ubuntu 20.04 base) as the reference system.

`tools/port/gen.py` turns the disassembly's trace into C. That C is derived from
the ROM, so it is made on your machine (in `build/port/`) and never committed.
`port/core/` is written by hand: the memory map, DMA, timers and interrupts
(`snes.c`), the picture (`ppu.c`), and the sound CPU (`spc700.c`). None of it comes from another project.

On Mint 20, install the tools first:

```bash
sudo apt install build-essential git python3 python3-numpy
```

Then, with `baserom_usa.sfc` in the repository's root folder:

```bash
make port          # needs the ROM, see the main README
```

```bash
make emu           # once: the emulator used for comparison
```

```bash
make port-check    # play the same input on both, compare memory every frame
```

```bash
python3 -m tools.port.picture usa smb1    # the same for the picture, pixel by pixel
```

`make port PORT_REGION=eur` builds the European version.
