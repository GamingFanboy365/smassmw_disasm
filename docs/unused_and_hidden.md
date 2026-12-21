# Unused and hidden content

Findings from the disassembly itself. Every entry cites the address it was found at; "USA" /
"EUR" says which release was checked. Automatic, unchecked leads live in
[generated/unused_candidates_usa.md](generated/unused_candidates_usa.md) and
[generated/unused_candidates_eur.md](generated/unused_candidates_eur.md).

Status legend: **Confirmed** — verified by reading the code. **Candidate** — looks unused, not
yet proven (something not yet traced might still reach it).

## Hidden screens (reachable only on the "wrong" hardware)

### Region lockout screen — Confirmed (USA, EUR)

`Reset` tests bit 4 of `$213F`. USA: `BEQ` past `JMP $9385` (`$00:8032`), so a PAL console
lands in `RegionLockoutScreen` at `$00:9385`. EUR has `BNE` instead, sending NTSC consoles to
`$00:9384`. Normal play never shows this screen. The screen's text is not decoded yet.

### Copier warning screen — Confirmed (USA, EUR)

The SRAM mirroring test at `$00:8065` jumps to `$00:8037` → `JML $0095FF` (USA) /
`JML $009632` (EUR) when `$70:2000` does not mirror `$70:0000`. Every game module's Init
repeats the same test. The screen's text is not decoded yet.

## Unreferenced code

### Alternate entry into the shell's save-checksum code — Candidate (USA)

`$00:91B7–$00:91EA`, between `RTL` at `$00:91B6` and the routine at `$00:91EB`. No traced
instruction or pointer table references `$91B7`, and the word `$91B7` never appears in bank $00.

It clears `$00/$01`, calls `JSR $92B4` with `LDA $700010,x` three times (X is never changed in
between) and with `$062D`, `$062E`, `$062F`, `$0630`, then `JMP $919E`. The code at `$919E`
stores `0 - sum` to `$70:0010,x` and returns with `PLB / PLY / PLX / RTL`, but this entry
pushes none of those, so it only works when entered from a matching prologue. The repeated
identical SRAM read suggests a leftover or debug variant of the checksum routine.

Still to do: name `$92B4` and the RAM at `$062D–$0630`, and check whether EUR keeps the same
fragment.

## Unreferenced level data (Super Mario World)

SMW level data is reached through these tables (`config/*/30_smw_levels.cfg`):
* layer 1 pointers at `$35:E000`;
* layer 2 pointers at `$35:E600`;
* sprite lists at `$35:EC00`;
* six special levels at `$35:D766`/`$35:D778`.

All 211 referenced object streams in banks `$36`/`$37` parse cleanly. The object format
comes from the parser at `$35:85FF`: a 5-byte header, 3-byte objects, a 4-byte object for
extended object 0, and `$FF` to end.

18 further streams sit in the gaps between the referenced ones. Each parses as a complete
stream, and together they fill their gaps exactly. Nothing in the ROM points at them:
* no 3-byte pointer anywhere in the ROM;
* no 16-bit immediate in traced code.

The bytes and addresses are identical in USA and EUR.

| Start | Bytes | Header bytes |
|---|---:|---|
| `$36:8063` | 90 | `07 00 02 80 30` |
| `$36:80BD` | 123 | `27 20 22 51 02` |
| `$36:8138` | 282 | `6A 60 31 8B 21` |
| `$36:8264` | 135 | `CA 62 13 A2 03` |
| `$36:82EB` | 177 | `CA 62 13 A2 03` |
| `$36:839C` | 15 | `61 60 31 CB 11` |
| `$36:83AB` | 342 | `6B 62 31 8B 01` |
| `$36:8501` | 60 | `6B 62 31 8B 01` |
| `$36:853D` | 36 | `67 40 54 1C 15` |
| `$36:8675` | 18 | `C1 A1 49 84 05` |
| `$36:E9FB` | 181 | `66 C0 08 84 60` |
| `$36:EAB0` | 91 | `66 C0 00 84 60` |
| `$36:EB72` | 76 | `43 40 0A 84 80` |
| `$36:EBBE` | 102 | `43 40 05 84 80` |
| `$36:EC7E` | 75 | `C3 C0 08 80 00` |
| `$37:8060` | 33 | `C1 61 47 04 85` |
| `$37:8081` | 15 | `C1 61 47 04 85` |
| `$37:C375` | 102 | `80 00 80 F5 F0` |

**Status: candidates.**
* Pairs with identical headers (`$36:8264`/`$82EB`, `$36:83AB`/`$8501`, `$37:8060`/`$8081`)
  look like layer 1 + layer 2 halves of the same room.
* Still to do: load each one in an emulator, by temporarily pointing a level-table entry
  at it, to see what it is and whether it is a leftover from the original game or from
  this compilation.

## Unreferenced level data (Super Mario Bros. 3)

SMB3 level layouts are reached from (`config/*/40_smb3_objects.cfg`, `tools/disasm/smb3.py`):
* the world-map level tables in bank `$21` (lookup at `$29:BF84`; per world: screen
  index, row/tileset bytes, column bytes, enemy pointers, layout pointers);
* seven per-world special-level tables (`$21:D7C2`, `$21:D7DD`, `$21:D80D`, `$21:D835`,
  `$21:D865`, `$21:EF56`, `$21:EF9E`; EUR moves the last two to `$21:EF58`/`$21:EFA0`);
* the alternate-area pointer in every layout header (bytes 0–2 layout, 3–5 enemy list,
  byte 8 low nibble the alternate area's tileset; parsed at `$20:98E5`, switched in at
  `$29:E02E`).

Every referenced layout parses with its tileset's object generators. Object sizes come
from the generators themselves: some read one or two more bytes from the stream, and
some only for certain values of the object byte (for example `$2A:8674` reads a fifth
byte only when the low nibble of the object's third byte is 0).

32 further streams sit in gaps between the referenced layouts: 27 layouts and the
5 enemy lists that only their headers name. Each layout has a well-formed header and
parses to its `$FF` with at least one tileset. Nothing points to them:
* no 3-byte pointer anywhere in the ROM, except from another layout in this list;
* no 16-bit immediate with the address in traced code.

The addresses and bytes are the same in USA and EUR (`config/*/41_smb3_unused_levels.cfg`).

| Start | Bytes | Tileset that parses | Alt. layout | Alt. enemies |
|---|---:|---:|---|---|
| `$24:8C99` | 30 | 1 | — | — |
| `$24:8CB7` | 301 | 1 | `$24:A129` | `$27:EB10` |
| `$24:8ED4` | 161 | 1 | `$24:A147` | `$27:EB2F` |
| `$24:9B8B` | 24 | 1 | — | — |
| `$24:A147` | 52 | 1 | `$25:B79D` | `$27:F439` |
| `$24:A1D9` | 39 | 1 | — | — |
| `$24:B17C` | 153 | 3 | — | — |
| `$24:B215` | 67 | 3 | — | — |
| `$24:B449` | 67 | 3 | — | — |
| `$24:BC3B` | 412 | 3 | `$25:BE39` | `$27:F57D` |
| `$24:BF99` | 95 | 3 | `$24:BFF8` | `$27:ED57` |
| `$24:BFF8` | 372 | 3 | `$24:BF99` | `$27:E5B6` |
| `$24:CCDC` | 36 | 3 | — | — |
| `$24:DD01` | 39 | 3 | — | — |
| `$24:F026` | 313 | 3 | — | — |
| `$24:F234` | 140 | 4 | — | — |
| `$24:F2C0` | 140 | 4 | — | — |
| `$24:F890` | 347 | 3 | `$24:F9EB` | `$27:F285` |
| `$24:F9EB` | 30 | 12 | — | — |
| `$25:B8E6` | 97 | 1 | `$25:B782` | `$27:F431` |
| `$25:B947` | 108 | 5 | — | — |
| `$25:B9B3` | 91 | 3 | — | — |
| `$25:BE39` | 162 | 13 | `$24:BC3B` | `$27:EC8C` |
| `$25:C2F5` | 111 | 5 | — | — |
| `$25:E302` | 26 | 1 | — | — |
| `$26:8DA3` | 49 | 2 | — | — |
| `$26:9B7E` | 298 | 2 | — | — |

**Status: candidates.**
* Several link to each other as main area and alternate area, the way real levels do:
  `$24:8ED4` ↔ `$24:A147`, `$24:BC3B` ↔ `$25:BE39`, `$24:BF99` ↔ `$24:BFF8`,
  `$24:F890` → `$24:F9EB`.
* `$24:8CB7` and `$25:B8E6` name alternate areas that *are* used by other levels.
* A tileset that parses is not proof of the tileset used; where a partner header names
  one, that is given.
* `$25:9382` was left out: its only reference is from `$25:E33F`, an empty
  (header plus `$FF`) layout that nothing points to either.
* Still to do: load each in an emulator by pointing a level-table entry at it.

## Unreferenced level data (Super Mario Bros. / Lost Levels)

Both games pick an area from split low/high pointer tables in a fixed bank: SMB1 at
`$04:C14C`/`$04:C16E` (enemies) and `$04:C194`/`$04:C1B6` (objects), 34 areas; Lost Levels
at `$0E:C4F0`/`$0E:C537` and `$0E:C582`/`$0E:C5C9`, 71 areas. All of them parse. Area
objects are a 2-byte header, then 2-byte objects (3 bytes when the first byte's low nibble
is `$F`), then `$FD`. Enemy lists are 2-byte records (3 bytes when the low nibble is `$E`),
then `$FF`.

The only gap in either area bank that holds a stream is at `$0E:E4EC` (116 bytes, same in
USA and EUR). It parses as a complete Lost Levels area and fills the space between the area
at `$0E:E4DB` and the next block exactly. No table entry points to it and no 16-bit
immediate in traced code names it.

**Status: candidate.** Still to do: load it in an emulator.

## Oddities

### SMB2 animation DMA reads past the end of bank `$1A`

The DMA at `$13:8C9D` (Super Mario Bros. 2 module) copies `$800` bytes to VRAM `$2000`.
Its source is `$1A:xxxx`, where `xxxx` comes from the 8-entry table `PTRS_138BED`
(`$D000`, `$D600`, `$DC00`, `$E200`, `$E800`, `$EE00`, `$F400`, `$FA00`), selected by
`$021A & 7` at `$13:8C30`. That makes eight overlapping `$800`-byte windows, `$600` apart.

The last window starts at `$1A:FA00`, so only `$600` bytes of it are in the bank. The
SNES DMA source address wraps within its bank: the bank byte never changes during a
transfer. The remaining `$200` bytes are therefore read from `$1A:0000–$01FF`, which in
banks `$00–$3F` is the low-RAM mirror. That frame's last 512 bytes of VRAM receive
whatever is in RAM `$0000–$01FF` at the time.

Not yet checked in an emulator: whether that VRAM area is ever shown on screen (if not, the
overrun is harmless).

### SMB2 enemy-list copy reads past the end of bank `$11` (USA)

`SMB2_LoadAreaEnemies` (`$14:E3DE`) always copies 256 bytes to RAM `$1B00` with
`LDA [$00],y`, whatever the list's real size. In the USA ROM, 12 lists start above
`$11:FF00`, the last at `$11:FFDA`, so the copy runs past the end of the bank. With
`[dp],y` the index carry goes into the bank byte
([SnesLab: DP Indirect Long Indexed, Y](https://sneslab.net/wiki/DP_Indirect_Long_Indexed,_Y_Addressing)).
The tail of the copy therefore comes from `$12:0000` onward, which in LoROM is the low-RAM
mirror, not ROM. The page walker only reads the pages that exist, so the extra bytes should
never be used. The lists affected belong to the last two levels (`$0533` = `$13`, `$14`).
The EUR ROM keeps these lists in bank `$15`, well away from the bank end, so nothing crosses
there. Not yet checked in an emulator.

### SMW sprite `$36` has no main routine

The sprite main-routine table (`$31:85CC`, 201 entries indexed by the
sprite number in `$9E,x`, run from `SMW_RunSpriteMain` at `$31:85C3`) holds
`$E41F` for sprite `$36`. That address is not code: it is a 2-byte table
that the routine at `$31:E4CA` reads with `LDA $E41F,y`, indexed by the
sprite's direction `$157C,x`. Decoded as code it begins `PHP / SED / COP`.
Sprite `$36`'s init pointer is `$85C2`, the shared one used by many plain
sprites. Same bytes in USA and EUR.

So sprite `$36` is a placeholder number: no level data loaded by the game
has been found to spawn it, and a sprite of that number would run data as
code once its main routine is called. *Not checked in an emulator.*
Config: `config/*/32_smw_names.cfg`.

## Region differences

See [generated/region_diff.md](generated/region_diff.md). 39 of 80 banks are identical between
USA and EUR; the differing ones include all five game modules' code banks.
