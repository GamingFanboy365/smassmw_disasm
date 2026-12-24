# ROM map

LoROM, 2,621,440 bytes (80 banks of 32 KiB, SNES banks $00–$4F). The header at `$00:FFC0`
declares map mode `$20` (LoROM, SlowROM), cartridge type `$02` (ROM + SRAM + battery) and
ROM size `$0C`, although the actual image is 2.5 MiB. All facts below come from the ROM and the
traced code.

## Shell — bank $00

Boot code, the game-select shell, and the interrupt dispatchers.

* `Reset` (`$00:8000`) — hardware init, region check, SRAM/copier check, then the main loop.
* `RunShellState` (`$00:80C7`) — `JML [$0003]` through three byte tables (low / high / bank)
  at `$00:80A6`, `$00:80B1`, `$00:80BC`, indexed by `$E0`.
* `NMI` (`$00:830E`) — `JSR (NMIGameDispatch,x)` with X = `$7FFF00`, the running game. Entries
  1–5 call `JSL $xx8003` in the five game modules.
* `$7FFF00` therefore identifies the active module: 0 for the shell, and twice the game's number (2, 4, 6, 8, 10)
  for the games below.

## Game modules

Each module begins with three `JMP`s at `$xx:8000`: Init, NMI, IRQ.

| Index | Entry bank | Code banks (from tracing) | Module | Evidence |
|---|---|---|---|---|
| 1 | $03 | $03–$05 | Super Mario Bros. | text "THANK YOU MARIO! BUT OUR PRINCESS IS IN…" in bank $03 |
| 2 | $0D | $0D–$0F, also calls into $04 | Super Mario Bros.: The Lost Levels | shares SMB1 code in bank $04; "THANK YOU LUIGI", "YOU'RE A SUP…" in bank $0F |
| 3 | $11 | $11–$15 | Super Mario Bros. 2 | character-select text naming TOAD; "EXTRA LIFE" |
| 4 | $20 | $20, $22–$2A | Super Mario Bros. 3 | largest module; confirmed in the emulator |
| 5 | $30 | $30–$35, $37, plus $2B–$2C | Super Mario World | 201-entry sprite init / main tables at `$31:817D` / `$31:85CC` |

Text in these games is stored as 16-bit tilemap words; in modules 1–2 and the shell, letters
start at tile `$0A` (`A` = `$0A`), digits at `$00`.

Module identities for 4 and 5 were first worked out by elimination and code structure; both
are now confirmed in the emulator (Super Mario Bros. 3 World 1-1 and Super Mario World's
Yoshi's House were entered from the game-select screen; see `tools/checks/`).

## Data banks

Banks with no traced code: $01, $02, $06–$0C, $10, $16–$1F, $21, $2D–$2F, $36, $38–$4F.
What has been located in them so far, with the code that proves each block, is in
[generated/data_map_usa.md](generated/data_map_usa.md). Highlights (USA):

* **SPC700 sound uploads** (shell routine `UploadToSPC700`, `$00:8BFD`, and SMW's own
  `$30:8089`): `$0B:8000`, `$0C:8000`, `$1F:8000`, `$1F:C000`, `$4E:8000` (shell), and
  `$33:E400`, `$4E:98E9`, `$4E:AF0E`, `$4F:8000` (SMW). All nine streams end with
  entry address `$0500`. The boot program (`$07:FC00`, `$3B:8000`) and the SMB3 map songs
  (`$07:C000`) go through WRAM. All of it is disassembled: see [sound.md](sound.md).
  The EUR SMW upload is called through a small `SEI`/`CLI` wrapper at `$30:815D`.
* **Graphics** DMA'd straight to VRAM by each module's init code and by the SMB2/SMB3
  VRAM-DMA helpers, e.g. `$06:8000` and `$07:8000` (16 KiB each, SMB1 init).
* **SMB1 / Lost Levels tile banks.** The DMA routine at `$05:E89D` (and its Lost Levels
  twin, DMA at `$0F:F249`) takes its source, bank and length from RAM `$0285`–`$0289`.
  Those are filled from parallel tables, for example `$05:E7E5` (addresses),
  `$05:E7B3` (banks, stored as words) and `$05:E849` (lengths), or `$04:DD9B`/`$04:DD87`
  (2 KiB blocks). This is how banks `$08`, `$1E`, `$2F`, `$38` and others are reached.
* **SMW compressed graphics**, banks `$4A`–`$4D`: 54 streams (about 114 KB, unpacking to
  1–9 KiB each), read by `SMW_Decompress` (`$30:B8EE` USA, `$30:B8CE` EUR) through the
  split pointer tables at `$30:B9A2`/`$B9D4`/`$BA06` (USA). Format:
  * `$FF` ends the stream.
  * Header bits 7–5 give the command and bits 4–0 give length−1. Command 7 is the
    extended header: the command moves to bits 4–2 and length−1 becomes 10 bits.
  * Commands: 0 copies literal bytes; 1 fills with one byte; 2 fills with a byte pair;
    3 fills with an incrementing byte; 4–6 copy from an earlier position in the output.
  * The 2-byte copy offset is big-endian in USA and little-endian in EUR (the EUR
    decoder has one extra `XBA`).
* **SMB3 levels**, banks `$24`–`$27`. Layouts (banks `$24`–`$26`) are a 13-byte header,
  an optional 3-byte first entry (top bits `%110`), then objects until `$FF`. An object
  is 3 bytes plus however many more its generator reads; entries with top bits `%111`
  are 3 bytes. The generator is chosen by tileset (`$070A`) through the handler lists
  at `$20:9C0C` (object byte 2 ≥ `$10`) and `$20:9C4C` (fixed-size), EUR `$20:9C0D` /
  `$20:9C4D`. Enemy lists (bank `$27`) are one header byte, 3-byte records and `$FF`.
  See `tools/disasm/smb3.py`.
* **SMB1 / Lost Levels areas**, banks `$04` (`$04:C1D8`–`$04:D775`) and `$0E`
  (`$0E:C300`–`$0E:F4C7`), through split pointer tables read by `SMB1_LoadAreaPointers`
  (`$04:C041`) and `SMBLL_LoadAreaPointers` (`$0E:C3BD`). Formats in `tools/disasm/smb1.py`.
* **SMB2 areas**: 210 slots (21 levels × 10 areas), each with two object streams reached
  through a per-level base table plus split low/high pointer tables. Area objects
  (`$11:D098`/`$D0AD`/`$D17F` USA, `$11:D130`/`$D145`/`$D217` EUR, loaded by
  `SMB2_LoadLevelAreas`) fill `$11:D251`–`$11:F4B1` exactly, one stream after another. The
  second stream set (`$13:9E00`/`$9E16`/`$9EE8`, bank byte `$13:9E15`) is in bank `$13`;
  between its streams are four short runs (`$13:A16D`, `$A2B7`, `$A551`, `$A608`) that start
  mid-command, so they look like leftover tails of edited streams rather than whole
  streams. Formats in `tools/disasm/smb2.py`.
* **SMB2 enemy lists**: `SMB2_LoadAreaEnemies` (`$14:E3DE`) takes, per level, two 10-byte
  lists holding the high and low bytes of each area's list, then copies 256 bytes from it
  to RAM `$1B00`. There, `$12:9E2D` walks it as pages: each page starts with its own length
  (1 + 2 bytes per enemy). The game only walks pages up to the one it needs, so a list's
  length is not stored. Each list is sized up to where the next one starts (all 124 split
  on page boundaries), and the last one up to the `$FF` padding. USA keeps them in bank
  `$11` (`$11:F4BB` tables, lists `$11:F6B3`–`$11:FFDF`); EUR keeps them in bank `$15`
  (`$15:EF90` tables, lists `$15:F188`–).

### Hand-sized data (config `70`-`74`)

Most of the remaining data was sized by hand in `config/<region>/70_data_banks_01_0f.cfg`,
`71_data_banks_10_1f.cfg`, `72_data_smb3.cfg`, `73_data_smw.cfg` and `74_data_shared.cfg`.
Each `data` line's note names the code that reads the region and how its size was found
(pointer table, parse to an end marker, bounded index). About 860 Super Mario Bros. 3
regions in `72_data_smb3.cfg` are sized from the bytes the emulator saw read during scripted
play (their notes list the reading instructions), so those sizes are lower bounds. `$FF`
runs that nothing reads inside these banks are declared with `kind=pad`, `kind=free` or
`kind=fill`. What is still unclassified is listed in `build/<region>/unclassified.txt`
after `make disasm`.

Broadly: `$01`-`$0F` hold SMB1 / Lost Levels player and animated tiles, BG palettes,
second-layer metatiles and object lists, and world-number / title screen lists; `$10`-`$1F`
SMB2 world palettes, animated tiles, BG decoration patterns and tile patches; `$2D`-`$3E`
mostly SMB3 player, sprite, battle and map graphics, SMB3 palettes and compressed BG streams
(`$3C`), and SMB2 player tiles (`$2F`); SMB3's own banks its Map16 tables, stripes and world
map tiles; SMW's banks its overworld tilemaps, Map16, message and credits text, stripe images,
BG tilemaps, palettes and level tables.

The bank `$13` "second stream set" of SMB2 (`SMB2_ParseAreaStream2`, `$13:9729`) is the
background (BG2) decoration layer: its objects draw patterns from the table at
`$13:C661` (`SMB2_DrawStream2Pattern`, `$13:986E`) into the empty cells of the map, and
tile blocks (`$13:D51A`) and lists (`$13:DA0E`) that place background pieces. Confirmed in
the emulator (`tools/checks/smb2_stream2_bg2.py`): with the stream skipped, an underground
area loses its rock back wall and ferns on BG2 (map at VRAM `$1000`) and nothing else changes.

### How the data finder reaches indirect loads

Many loaders keep a pointer in a RAM variable rather than in registers. The tracer logs
every store to low RAM (`$0100–$1FFF`) along with the code address of the store. When a
DMA or a declared loader reads its source from such a variable, the finder pairs the
logged values back up:
* A 16-bit store keeps its low and high bytes together.
* The bank byte comes from the store nearest to the low byte's store.
* The length comes from the store nearest to the low byte's store.
* Only stores in the same game module count.
* A table-sourced length gives each entry its own exact size.

## Boot checks

* **Region**: `Reset` reads `$213F` (STAT78); bit 4 is set on PAL consoles. USA diverts PAL
  consoles to `RegionLockoutScreen` (`$00:9385`); EUR diverts NTSC consoles to
  `$00:9384`.
* **Copier / SRAM**: `$AA` then `$55` are written to `$70:2000` and compared with `$70:0000`.
  On the real cartridge the SRAM is mirrored, so they match; if not, the game jumps to
  `CopierWarningScreen` (`$00:95FF` USA, `$00:9632` EUR). Each game module repeats this test
  in its Init (`JML $0095FF` at `$xx:8009`/`$xx:8011`).
