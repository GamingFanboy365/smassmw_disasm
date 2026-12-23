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
repeats the same test. The EUR text is quoted in `docs/comparison/shell.md` (it is new in
SMAS + SMW); the USA text is not decoded yet.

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
comes from the parser at `$35:85FF` (EUR `$35:8624`): a 5-byte header, 3-byte objects, a 4-byte object for
extended object 0, and `$FF` to end.

17 further streams sit in the gaps between the referenced ones. Each parses as a complete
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

**Status: loaded in the emulator (USA).** `tools/checks/smw_unused_levels.py`
enters Yoshi's House, swaps in a used "donor" level whose layer 1, layer 2 and
sprite table entries are patched in memory to point at the stream, and draws
the whole level from RAM. Every stream loads and runs. The donor supplies the
entrance, so some start positions are wrong (in `$36:8063` Mario drops into
the bottom of the screen); that comes from the test, not the data.

| Stream | Screens | What it is |
|---|---:|---|
| `$36:8063` | 8 | Sky room: a small starting ledge, rows of coins, two rows of cloud blocks, columns of yellow blocks, and a ledge with an upright green pipe at the end. Looks like a complete bonus room. |
| `$36:80BD` | 8 | Mushroom-top platforms on trellis stalks, bare thin poles, pipes of different heights, an upside-down hanging pipe and a row of question blocks. |
| `$36:8138` | 11 | Castle: a flat stone floor with nine doors. Above each door is a label made of coins: "B", then the Roman numerals I to VIII. A door hub. |
| `$36:8264` + `$36:82EB` | 11 | One cave room: layer 1 is orange hills and staircases; layer 2 is the rock ceiling, lava, a pipe and a sideways exit pipe at the right end. |
| `$36:839C` | 2 | Castle: a stone floor with two stone blocks. |
| `$36:83AB` + `$36:8501` | 12 | Castle: a variant of the used level `$1A` with the same header and many of the same objects (corridor, lava pit, spiked crusher pillars). It ends in pits with crushers instead of the exit section. |
| `$36:853D` | 8 | No timer: a flat grass floor across every screen and a tall yellow pipe hanging from the top at the left. Looks like a test room. |
| `$36:8675` | 2 | A house front with a doorway and two goal posts; the same objects as the room of used level `$C4`. |
| `$36:E9FB` | 7 | Side-pipe room (entered from a pipe in the left wall): dirt hills, pits, pipes, a large coin, exit pipe on the right. |
| `$36:EAB0` | 7 | Side-pipe room: diagonal dirt ridges, exit pipe on the right. |
| `$36:EB72` | 4 | Side-pipe room: rolling hills, exit pipe on the right. |
| `$36:EBBE` | 4 | Side-pipe room: blue pipes, piles of blue blocks, dotted-outline blocks, a gap and a staircase. |
| `$36:EC7E` | 4 | Side-pipe room: a pit, a stepped mound, an arrow sign and goal posts on screen 2, where used level `$CD` has its goal. |
| `$37:8060` + `$37:8081` | 2 | A house front and goal posts on layer 1; bushes and clouds on layer 2. |

The five side-pipe rooms have nearly the same headers as the used levels
`$CF`, `$CE` and `$CD` but different layouts, so they look like earlier
versions of those rooms. The three pairs with identical headers are the two
layers of one room each.

### Unreferenced sprite lists (Super Mario World)

Seven sprite lists in `$37:C300`-`$37:C406` are not pointed to by any entry
of the sprite-list table at `$35:EC00`. Each parses as a complete list in the
game's format (one header byte, 3-byte sprite entries, `$FF` to end), and
together they fill the space between `$FF` filler and the referenced lists
exactly. Same bytes in USA and EUR.

| Start | Bytes | Sprites | Header |
|---|---:|---:|---|
| `$37:C300` | 14 | 4 | `$03` |
| `$37:C30E` | 50 | 16 | `$00` |
| `$37:C375` | 38 | 12 | `$80` |
| `$37:C39B` | 14 | 4 | `$00` |
| `$37:C3A9` | 50 | 16 | `$00` |
| `$37:C3FD` | 5 | 1 | `$00` |
| `$37:C402` | 5 | 1 | `$00` |

Loaded with the unused levels in the emulator (USA,
`tools/checks/smw_unused_levels.py`):

* `$37:C30E` fits `$36:80BD`: 14 of its 16 sprites sit on solid ground, and
  the `$8F` sprites appear as small checkered caps on top of the bare poles.
* `$37:C39B` fits `$36:839C`: all four sprites stand on the two stone blocks
  and appear as fire sparks circling them.
* `$37:C3A9` fits the `$36:83AB` pair: almost the same list as used level
  `$1A`'s own.
* `$37:C3FD` puts the goal tape between the posts of the two goal rooms.
* `$37:C402` puts a goal tape on screen 1, which fits none of the unused
  rooms.
* `$37:C375` fits the `$36:8264` cave pair best by position, but its
  sprites (`$11`, `$97`, `$92`) appear and then vanish, so it is not
  confirmed.
* `$37:C300`: no match found.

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

## Unused graphics and data (data classification round)

Found while sizing the data banks. "Unused" here means that no traced code
or pointer reaches the bytes and that emulator read and DMA watches never saw
them read. The longest run (about 560,000 frames per region,
`tools/checks/unused_gfx_reads.py`) covered the shell, the title demos, SMB1 and
Lost Levels worlds 1-8, all 20 SMB2 levels with all four characters plus the
ending, SMB3 worlds 1-8, and all 512 SMW level numbers; the SMB1 / Lost Levels
endings and SMB3 battle mode were not reached. Each item has an `unused` line in
`config/*/7x_*.cfg`. Images can be made with `tools/gfx_render.py`. "Also in the
original" means the same bytes are in the original *Super Mario All-Stars*.

**Shell**
* `$02:A000`-`$02:B3FF` and `$02:B600`-`$02:FFFF` (about 24 KB): 4bpp sprite
  graphics, mostly 16×16 pieces of large Mario sprites (heads from many angles,
  body halves, cap and cloth shapes, charred faces), plus Toad-like spotted caps
  and a plaid block. Only the palette between them (`$02:B400`, the game-start
  palette) is read; it does not fit them. **New in this cartridge**: only 30 of
  the 709 non-blank tiles occur anywhere in the original *Super Mario
  All-Stars* (USA or EUR). Same bytes in our USA and EUR.
* `$00:B8C9` (49 bytes; EUR `$00:B8D9`): a title-screen tile animation that
  nothing calls. Patched into the title loop
  (`tools/checks/shell_unused_title_anim.py`), it makes the Goomba in front of
  Bowser open and close its mouth. Its counter `$0207` is the high byte of the
  word another title animation reads at `$0206`, so the two cannot run
  together without garbling the title. Also in the original (USA `$00:B7F4`,
  EUR `$00:B802`), also never called.
* `$00:C5C3` (106 bytes): an unreferenced copy of the Lost Levels
  ending-graphics routine `$00:C555`, identical except for its three tables and
  a missing `CMP #$0A` bound. Its chunks come from `$07:8100`-`$07:B800`, the
  normal sprite tiles, so it would put those back where the used routine loads
  the ending graphics (`tools/checks/shell_unused_ending_gfx.py`; compared, not
  run). Also in the original.

**Super Mario Bros. / The Lost Levels**
* `$0A:E000`-`$0A:FFFF` (8 KB): a sheet of 25 large (16×32) Mario frames,
  stored as a picture rather than in the tile order the player loader uses:
  running, jumping, skidding, crouching, and front-facing waving, pointing and
  V-sign poses. The bodies mostly match the used frames; the heads differ. The
  player-tile loader's row index stops at `$0A:DF00`. Also in the original.
* The last 512 bytes of each of the eight animated-tile frames
  (`$06:C600` + n×`$800` for SMB1, `$10:C600` + n×`$800` for Lost Levels): the
  transfer length is fixed at `$600`. SMB1's tails are 16 copies of a filler
  tile; Lost Levels' are six copies of a used flame-like tile group plus filler.
  Also in the original.
* World-number screen layouts that the offset tables skip
  (`tools/checks/smb1_unused_world_screens.py`, shown by pointing a table entry
  at each):
  * SMB1 `$04:A7F9` (EUR `$04:A824`): mushroom platforms on teal stems, the
    used `$04:A6CB` scene without the red stalks.
  * SMB1 `$04:AA73` (EUR `$04:AA9E`): a bare treetop platform, the used
    `$04:AB05` without its trees and fence.
  * SMB1 `$04:AC4B` (EUR `$04:AC76`): snowy ground with a round tree between two
    fence posts and a cloud; the used `$04:ACED` has a tall oval tree.
  * Lost Levels `$0E:A5AF`, `$0E:A8D7`, `$0E:AAAF`, `$0E:AB51` (EUR `$0E:A600`,
    `$0E:A928`, `$0E:AB00`, `$0E:ABA2`): byte copies of SMB1's lists `$04:A6CB`
    (used), `$04:AA73`, `$04:AC4B` (both unused) and `$04:ACED` (used).

  All seven are unreferenced in the original as well.
* Lost Levels background-layer object lists that no offset-table entry
  reaches: `$0F:B9FB` (equal to the used `$0F:C49B`), `$0F:C187` and `$0F:CAE5`
  (equal to the used `$0F:BD09`), and 16 empty lists at `$0F:CB75` (EUR
  `$0F:BAB1`, `$0F:C23D`, `$0F:CB9B`, `$0F:CC2B`). Swapped in, they draw exactly
  the same picture as the lists they copy
  (`tools/checks/lostlevels_unused_bg2_lists.py`). The same bytes are also
  SMB1's own lists in bank `$05`. Also in the original.

**Super Mario Bros. 2**
* `$16:8000`-`$16:BFFF` (16 KB): player-character sprite tiles, the same
  characters as the sheet the game uses (`$2F:8000`) but packed differently and
  partly redrawn: 60 of 512 tiles are identical at the same offset, 165 of the
  429 non-blank ones occur somewhere in `$2F`, and none of the Princess frames
  (`$16:A000`-`$16:AFFF`) do. Also in the original.
* `$17:C800`-`$17:CFFF` (2 KB): front-facing heads and bodies of Mario, Toad
  and the Princess (two variants each), continuing the ending sheet at
  `$17:C000`, of which only the first 2 KB is sent. Also in the original.

**Super Mario Bros. 3**
* `$2A:841D` (90 bytes) and its 256-byte wave table `$2A:BC0A`: a window-wave
  effect. It follows a lone `RTL` at `$2A:841C`, which the level loop calls only
  while `$034D` is non-zero (never seen; EUR has no call at all). Run by
  removing the `RTL` (`tools/checks/smb3_unused_window_wave.py`), it fills the
  HDMA buffer of channel 6 but enables channel 7 and no window, so nothing
  changes on screen; with further patches it gives a waving window edge. Also in
  the original.
* `$40:F800`, `$43:D800`, `$45:D800` (2 KB each): second halves of sprite
  blocks whose loader entries send only `$800` bytes. Filler, diagonal stripes,
  and 22 tiles (16 equal to `$42:D800`'s). Also in the original (at `$30:F800`,
  `$33:D800`, `$35:D800`).

**Earlier candidates, now settled**
* SMB3's text-like bytes at `$21:BE62` are used data: two more Toad House messages
  ("One toot on this whistle will send you to a far away land!" and "Hello, You found
  my shop of strange and wonderful things!"), chosen by the start offsets at `$21:BEEE`.
* SMB3's `$21:8616` (149 bytes) is the rest of the table at `$21:85B4`, read at
  `$27:8244`; the emulator read 98 of the bytes.
* SMB3's 64 palette-like bytes at `$21:F069` follow a table the game reads but still have
  no reader of their own that we can prove.

(SMB2's `$14:B9DC` and `$14:D50D`, earlier candidates, are now shown unused: see
the final data pass.)

(`$37:F9DB`-`$37:FBF2`, earlier a candidate, is SMW's line-guide path table:
read through RAM pointers by `SMW_LineGuideGetSegment`.)

## Unused content found in the final data pass

The last pass classified the remaining small gaps. "Never ran" and "never read" mean
the emulator's execute and read flags stayed clear over scripted play of every game
(for SMB3 this time including both endings, the battle game, two-player battles,
every bonus-room type and the king's rooms; for SMB1 and Lost Levels both endings;
for SMW all 512 level numbers, cutscenes 1-8, the ending and a sprite-spawn run). The
emulator runs were made on the USA ROM; EUR entries were found by content. Each item
has a `code ..._Unref_...` and/or `unused` line in `config/*/70`-`74_*.cfg`, where the
full list is.

**Shell and Super Mario Bros. / The Lost Levels**
* `$05:D1F6` (124 bytes, same in EUR; Lost Levels copy `$0F:DFF1`): a world/level
  select that nothing calls. It returns at once while `$07B2` is 0; otherwise, every
  8th frame, bit 6 of the joypad byte `$0FF4` steps the world (wrapping at 8) and
  bit 7 the level (wrapping at 4), each press reloading `$07B2` with `$17`. It writes
  both numbers into an 11-byte stripe (`$05:D2A6`) and sets the area number from
  `$05:D272`. Read from the code; not run.
* `$05:C9A5` (46 bytes): start from a saved level; unreferenced.
* Small unreferenced helpers in bank `$03` with Lost Levels copies in `$0D`: draw
  an enemy shifted in X (`$03:BE29`), place an enemy from a slot (`$03:C9FE`), and
  OAM/scroll helpers (`$03:F326`, `$03:FF07`).
* Endings: an ending sprite frame that is never selected (`$04:E957`, copy
  `$00:D157`), an unreferenced graphics-queue routine (`$04:DDC3`) and a flipped
  2×2 draw routine (`$04:F6A4`, copy `$00:DEA4`).
* Lost Levels `$0D:B218` (3 bytes, USA): friction for Luigi (`$B4`, `$68`, `$A0`; Mario has
  `$E4`, `$98`, `$D0`). It follows Luigi's jump tables, but the USA version gives both brothers Mario's
  friction. The European version has its own copy at `$0D:B248`, with other values, and uses it.
* Lost Levels `$0D:9A77` (607 bytes): an old continue/game-over screen and a
  routine that swaps NES-style player physics, with their tables; `$0E:C610` (20
  bytes): a halfway-page patch, next to a halfway table (`$0D:9F64`) whose entries
  for worlds 9-13 are zero; `$0F:F301`: an unused row of wind speeds.
* Shell: an alternate save-checksum entry (`$00:91B7`), state-table slots past the
  11 that are indexed (`$00:888C`), and 72 bytes of screen-setup data never read
  (`$00:88BB`).

**Super Mario Bros. 2**
* `$13:8D74` (199 bytes): a level select that nothing calls. Button bits `$10`/`$20`
  of `$FC` step the level (`$0533`, within the world's range from `$11:C9B4`) and the
  world (`$0635`, wrapping at 7), then redraw the digits.
* 23 more unreferenced routines, among them save/restore routines for the three
  background layers (`$14:EA75`, `$13:F572`, `$15:8572`) and an upload of a world
  tilemap (`$14:D97C`). `$13:904E` copies 256 bytes from `$14:C563` to RAM `$14BB`.
* Data nothing reads: spare palette rows (`$14:B9DC`, 260 bytes), the cosine lead-in
  before the sine table (`$14:D50D`, 128 bytes; its only reader indexes upward from
  `$D58D`), stream-2 area data no pointer reaches (`$13:A16D`), and three bank-`$11`
  blocks (`$11:BBF6`, `$11:C9BC`, `$11:CEC0` with an orphaned 4-word pointer list).

**Super Mario Bros. 3**
* 53 unreferenced routines (about 4.6 KB), the largest a 780-byte set of world-map
  spiral routines (`$29:E2F2`-`$29:E5FD`), plus seven small tables only they read.
* An unreferenced level layout, `$25:9382` (326 bytes), which links to the alternate
  area `$25:E33F`, and eleven empty 14-byte layouts in banks `$24`-`$26`.
* 55 enemy lists in bank `$27` that no level uses; the only pointer to any of them
  (`$27:F705`) is in the dead layout `$25:9382`.
* In-level player tiles (`$2E`, `$3E`, `$3F`): 52 runs that no frame of Mario or
  Luigi, in any form, reaches; most are copies of an "X" placeholder tile. One frame
  (`$BC` = `$30`) has the slot byte `$A8`, which indexes past the offset table at
  `$21:8A8F`; by the tables, its transfer takes the first 10 bytes of ten of these runs.
* `$3C`: unused palette blocks at `$8C40` (448 bytes) and `$A200` (416 bytes).
* EUR only: a 448-byte stripe body at `$22:F44F` (header at `$22:F44A`), read in
  the EUR game; USA has `$FF` there.

**Super Mario World**
* Unreferenced routines: clear all sprite slots (`$30:FA10`), Yoshi walking in from
  the left (`$30:FC23`), an init for a raised goal tape (`$31:C062`), set a Map16
  tile at a sprite (`$32:B9A4`), aim at a sprite's Y (`$32:D2C7`), test an overworld
  event bit (`$35:B363`), two scroll routines in no scroll table (`$35:BD7B`,
  `$35:C1AE`), and a cluster-sprite offscreen check (`$32:FECD`).
* Code an existing `BRA` always skips: `$32:B9FE`, `$32:D0EA`, and `$32:E429` with
  the alternate entry it calls at `$32:C0CF`.
* Five sprite lists in bank `$37` (`$37:D7EA`-`$37:D8A1`, 169 bytes) that no level's
  sprite pointer selects.
* A second status-bar stripe template (`$35:B7D4`) whose copy routine is only ever
  called with X = 0; 40 tile words at `$30:8C3D` and a copy at `$35:DBD2`.

**Shared graphics**
* `$49:F800` (2 KB): two solid tiles repeated; the shell sends only `$49:8000`-`$D7FF`.

## The last 11 KB

The last 11,268 bytes (USA) and 11,606 (EUR) were about 1,000 small gaps per region.
Every piece now has a line in `config/*/75_last_gaps.cfg` that says what the claim rests
on, and `PROGRESS.md` counts the least certain ones separately. None of these bytes ever
ran in the emulator, and none marked unused was ever read. Most gaps were simply the ends
of tables the game reads. The unused pieces, all also in the original
*Super Mario All-Stars* unless noted:

* **SMB3 object tables, old copies** (648 unused bytes in `$21:BB0C`, `$21:BFF7`, `$21:C33B`,
  `$21:C494`): the game reads per-object attributes from five merged 180-entry tables
  (`$21:B047`, `$21:B0FB`, `$21:B1AF`, `$21:B263`, `$21:B317`). These four blocks are
  copies split by object group (IDs `$24`-`$47`, `$48`-`$6B`, `$6C`-`$8F`, `$90`-`$B3`),
  each with five 36-byte tables. Two of the 20 tables are still used: `$21:BB30` by
  `$28:B7A3`/`$28:BA4F` and `$21:C383` by `$22:C4B2`. The copies of the widths, tile
  detection, draw and death-style tables match the merged ones except for object `$2B`
  (width `$12`, live `$22`), object `$7D` (draw `$35`, live `$25`) and the last group's
  widths (28 of 36 differ). The fourth table of each block does not match the live
  palettes at all.
* **SMB3 battle-mode leftovers** (`$26:CDB3`, 128 bytes): a 17-byte tile upload, a timer
  that is the twin of the unreferenced `$23:E307`, and an object launcher close to
  `SMB3_2P_LaunchObjects` (`$23:E31B`). Nothing calls or points to them.
* **SMB3 backdrop flash, two old versions** (`$27:B228`, 113 bytes) in front of the live
  `SMB3_UpdatePaletteFlash1CFB`. The first starts mid-routine and has 8-bit immediates
  where it shifts a 16-bit colour, so it would not have worked as written.
* **SMB3 word table** (USA `$21:F84A`, EUR `$21:F84C`): 16 rows of 12 words rising by
  `$80` from `$8000` to `$DF80` (they look like graphics addresses), 19 pointers to the
  rows, the numbers 0-8, and nine 4-colour sets that differ in one colour.
* **Unreachable instructions**: about 80 scraps of 1 to 15 bytes after an `RTS`, `RTL`,
  `JMP` or `BRA`, in every game except the shared data banks. The decoded instructions are
  in the config. Two exist only in EUR's SMW: the start of a sound upload from `$4E:8000`
  (`$30:814E`) and `STZ $0DDE / LDX #$00 / JMP $9D9B` (`$30:9D48`).
* **SMW bit masks**: six copies of the usual bit-mask table with no reader found
  (`$30:C067`, `$30:C0AE`, `$32:8000`, `$32:D4F2`, `$34:9907`, `$34:DCAE`).

"No reader found" is weaker than "unused": an address worked out at run time could still
reach such bytes in a situation the emulator runs did not cover.

## Unused sound content

From the [sound programs](sound.md), the same in USA and EUR. For all of it no request or
pointer was found, and none of it was used in about a million logged frames. "Played" means
that the song or effect was started on the port's sound CPU to see that it works.

**Songs nobody asks for that have music of their own** (all played):

| Game | Song | Length |
|---|---|---|
| *Super Mario Bros.* / *The Lost Levels* | `$0F` | loops, or longer than a minute |
| *Super Mario Bros. 2* | `$07` | loops, or longer than a minute |
| *Super Mario Bros. 2* | `$12` | 2.6 s |
| *Super Mario Bros. 3*, level set | `$18` | 9.2 s |

Other song numbers without a request only repeat a song that is used: *Super Mario Bros.*
`$07` and `$12`, *Super Mario Bros. 2* `$02` and `$03`, *Super Mario World* `$04` and `$0F`
in the level set and `$01`-`$08` in the ending set.

**Parts of songs** (*Super Mario World*, level set): three phrases that are in no song
(sound RAM `$1430`, `$1450`, `$1470`) and two tracks that are in no phrase (`$3790`, `$439F`).

**Sound effects.** In the shared table of the four *All-Stars* games, 27 numbers on port 3
and 23 on port 0 have no request that we found; in *Super Mario World* 13 and 13. All 76 were
played. They are candidates only: some requests are computed at run time. Three make no sound
at all (port 0 `$22` and `$24`, *Super Mario World* port 0 `$24`). Four more effects in the
All-Stars program are in no table (`$1BFB`, `$1D18`, `$1D5E`, `$1D66`), so no number can
start them.

| Table | Numbers without a request found |
|---|---|
| All-Stars, port 3 | `$0A`-`$0E`, `$11`, `$19`-`$1B`, `$1D`-`$1F`, `$21`, `$25`, `$26`, `$2C`, `$2E`-`$34`, `$37`, `$39`, `$3D`, `$44` |
| All-Stars, port 0 | `$0D`, `$13`-`$18`, `$1A`, `$1B`, `$1D`-`$1F`, `$21`, `$22`, `$24`, `$26`-`$28`, `$2A`, `$32`, `$3D`, `$3F`, `$44` |
| *Super Mario World*, port 3 | `$0D`, `$14`, `$1D`, `$2B`-`$34` |
| *Super Mario World*, port 0 | `$15`-`$1B`, `$1D`, `$24`, `$26`-`$29` |

**Code and text in the programs:**

* All-Stars: the version text `*Ver S1.20*` at `$0FC7`; a routine that sets the voice 5
  effect (`$1352`); three `ret` instructions that cannot be reached (`$1102`, `$125A`,
  `$156A`).
* *Super Mario World*: the "pitch envelope off" routine (`$0EA1`). Its command, `$ED`, has an
  empty entry in the command table, so no song could call it.
* The skid sound reads its note table one byte too far: it counts 4 to 1, so it takes the
  byte behind the table and never entry 0.

## Oddities

### SMB2 animation DMA reads past the end of bank `$1A`

The DMA at `$13:8C9D` (Super Mario Bros. 2 module) copies `$800` bytes to VRAM `$2000`.
Its source is `$1A:xxxx`, where `xxxx` comes from the 8-entry table `SMB2_NMI_UploadAnimatedTiles_Ptrs_3`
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

## Unused text

### Super Mario Bros.: the NES ending messages

SMB1 prints its castle messages through a 19-entry table of VRAM string
lists (`$03:82DE` low bytes / `$03:82F1` high bytes, indexed by `$0773`).
Entries 12-18 point at text in `$03:99C6`-`$03:9B14` (EUR `$03:99D7`):

| Entry | Text |
|---|---|
| 12 | THANK YOU MARIO! |
| 13 | THANK YOU LUIGI! |
| 14 | BUT OUR PRINCESS IS IN / ANOTHER CASTLE! |
| 15 | YOUR QUEST IS OVER. |
| 16 | WE PRESENT YOU A NEW QUEST. |
| 17 | PUSH BUTTON Y |
| 18 | TO START A URA-WORLD |

The message routine at `$03:8A78` stores `12 + Y`. Outside World 8, `Y`
never exceeds 2. Only World 8 could go higher, and World 8 never reaches
the routine: the castle-clear handler at `$03:88D0` sends `$075F == 7`
to its own two-entry table at `$03:88FA` (the All-Stars ending). So
entries 15-18 are never selected. The text was edited for this release
("BUTTON Y", "START A URA-WORLD") but stayed unused.

The same routine keeps a `CPY #$03 / BNE` whose target is the next
instruction (`$03:8AB5`), so it has no effect.

Lost Levels has its own 34-entry table at `$0F:F391`/`$0F:F3B3`, which
also points at its FDS ending and World 9 texts in `$0F:F3D5`-`$0F:F6E9`
("WE PRESENT FANTASY WORLD", "YOU'RE A SUPER PLAYER!", "PEACE IS PAVED
WITH KINGDOM SAVED", ...). Which of the ending texts are reachable is not
worked out yet; the World 9 message (list `$1D`) is covered below under
"Second naming round" / The Lost Levels: queued, but never visible.

## Debug mode (SRAM `$70:0007`)

The shell clears SRAM byte `$70:0007` when it initialises SRAM
(`Shell_CheckSRAM`, store at `$00:8C70`) and nothing in the ROM ever sets
it. Four of the five games test it every frame:

| Game | Reads of `$70:0007` |
|---|---|
| Super Mario Bros. | `$03:81DF` (frame loop), `$03:B035` (player) |
| Lost Levels | `$0D:8097`, `$0D:AE5F` |
| Super Mario Bros. 2 | `$11:82D2`, `$11:83FD`, `$12:8075` |
| Super Mario Bros. 3 | `$20:8D90` (EUR `$20:8D91`), `$23:C340`, `$23:C4FA`; EUR also `$23:8AAD` (map: lets the player walk past uncleared levels; also in the European original) |
| Super Mario World | none |

In Super Mario Bros. (read from the code at those addresses; the joypad
copies are `$0FF6`/`$0FF8` held and `$0FFA` newly pressed, per player
`$0EC3`):

* **L** toggles a pause flag (`$15E5`); while it is set the frame's game
  logic is skipped, and **R** lets one frame run.
* **A** sets the power-up state `$0756` to 1 (big), **X** to 2 (fire).
* **Select** toggles free movement (`$0E73`, also copied to `$0716`). While
  it is on, the star timer `$07AF` is held at `$10` (invincible) and the
  d-pad moves the player directly (`$03:B0CD`).
* During free movement, with **R** held, every 8 frames: Right sets the
  timer to 999 (`$03:B0A6`), Left clears the timer and ends free movement
  (`$03:B0B4`), Up gives an extra life (`$03:B0C3`). Down reaches a branch
  that does nothing (`$03:B0CA`).

**Checked in the emulator (USA):** with `$70:0007` written to 1 during
play, A and X changed `$0756` to 1 and 2 (Mario turned big, then fiery),
L stopped the frame counter `$09` and R advanced it by exactly one frame,
Select set `$0E73` and `$07AF`, R+Right set the timer digits to 9-9-9,
R+Left cleared them and ended free movement, R+Up ran `$03:B0C3` and
R+Down ran `$03:B0CA`. With the byte at 0, A did nothing. The byte is
cleared on every boot (`$00:8C70`), so it has to be written while the game
is running. See [emulator.md](emulator.md).

**Lost Levels** works like Super Mario Bros., with two differences (checked
in the emulator, USA and EUR, `tools/checks/lostlevels_debug_mode.py`):

* A and X read the newly-pressed copy (`$0FFA`) instead of the held one.
* In free movement, B toggles big/small only when pressed on a frame where
  the frame counter's low three bits are 0, so about one press in eight
  works; holding B does nothing. Super Mario Bros. toggles every 8 frames
  while B is held.
* The R-held commands are the same: R+Up runs `$0F:DF81` (extra life), R+Down
  `$0F:DF88` (does nothing). The on-screen timer is not redrawn at once after
  R+Right or R+Left changes it.

**Super Mario Bros. 2** (checked in the emulator, USA and EUR,
`tools/checks/smb2_debug_mode.py`):

* **L** toggles a freeze bit (`$021D`, tested at `$11:82D2` and `$11:83FD`);
  while frozen, **R** runs exactly one frame.
* In player state 0 (`$12:8075`), **A** toggles free movement (`$0214`,
  `SMB2_DebugFreeRoamMove` `$12:80A5`): the d-pad moves the player with no
  gravity, and the player falls again once it is off.
* **X** gives a star (`$04E1` = `$30`), refills health to four hearts
  (`$04C3` = `$3F`, `$04C4` = 2) and plays sound `$0D`.

**Super Mario Bros. 3** (checked in the emulator, USA and EUR,
`tools/checks/smb3_debug_mode.py`):

* **L** toggles a freeze counter (`$EC`); while it is odd no game logic runs,
  and **R** runs exactly one frame.
* **A** toggles free movement (`$023D`): the d-pad sets the speeds directly,
  with no gravity.
* **X** steps the power-up form (`$BB`) through all seven forms (0-6) with no
  transformation animation.
* **Select** gives a star (`$0553` = `$E0`), without the star music.

Setting the byte to `$01` in SRAM is the only way to reach any of this.

### Super Mario Bros. 3: hidden title-screen menu — Confirmed (USA, EUR)

The SMB3 title screen's state table (`$20:B3AD`, index `$AC`) has an eighth
entry, `$20:B940`, that no code selects. Forced in the emulator by writing
`$AC` = 7 on the title screen (`tools/checks/smb3_hidden_title_menu.py`):

* **Up/Down** change the starting world (`$03FE`, 0-7, wrapping).
* **Select** switches between one and two players (`$072B`); only the small
  player cursor is drawn, no other text.
* **B** adds five lives (`$0736`, up to 99).
* **Start** turns on the `$0160` debug switch below and starts the game on
  the chosen world's map.
* On controller 2, B+Y+Right and B+Y+Down (test `$F3 & $C1` / `$C4`) jump
  into the ending (`tools/checks/smb3_hidden_menu_p2.py`): B+Y+Right to its
  second part at `$20:CB93` (curtain, then the tour of the worlds), B+Y+Down
  to its start at `$20:C614` (Mario and the Princess appear, but the castle
  background is garbled and the message box nearly empty; it then carries on
  into the second part). EUR `$20:CBA6` / `$20:C627`. Same in the original.

This menu is the only code that sets `$0160` to `$80`.

### Super Mario Bros. 3: power-up and Goomba shoe switch (`$0160` = `$80`) — Confirmed (USA, EUR)

A second debug switch in SMB3 is the RAM byte `$7E:0160` (code at
`$23:CCB0` and `$23:C2F0`). Outside the hidden menu above, the game never
sets it to `$80` (it reads `$55` in World 1-1). Set by hand during play (checked in the emulator,
`tools/checks/smb3_debug_flag_0160.py`):

* **Select** starts the normal transformation into the next power-up form
  (`$0578`), cycling through all seven.
* **Select with B or Y held** puts Mario in a Goomba shoe, or takes it off
  (`$0577`). With the "type A" button layout, A and X count as B and Y.
* When the timer runs out, the player is not killed.

### Super Mario World: debug code behind `BRA` — Confirmed in code (USA, EUR)

Super Mario World does not use `$70:0007`. Instead, several blocks of
controller-driven debug code sit directly behind a `BRA` (branch always), so
they can never run. Disassembled from our ROMs:

| USA | EUR | Skipped code |
|---|---|---|
| `$30:CC84` → skips `$30:CC86`-`$30:CCBA` (53 B) | `$30:CC4B` → skips `$30:CC4D`-`$30:CCA7` (91 B) | Free movement: the d-pad adds a speed from the table at `$30:CC5C` (USA) to the player position `$94`/`$96`, faster while Y is held |
| `$30:C576` → skips `$30:C578`-`$30:C584` (13 B) | *not present* | Select + Up cycles the power-up `$19` through 0-3 |
| `$30:A25A` → skips `$30:A25C`-`$30:A26D` (18 B) | `$30:A2CB` → same bytes | Test of `$0DA7`/`$0DA3` (raw controller bytes) and the frame counter `$13` |
| `$34:824B` → skips `$34:824D`-`$34:8260` (20 B) | same address | Overworld: cycles `$0DBA,x` through 4, 6, 8, `$0A` (Yoshi colour) |
| `$34:9142` → skips `$34:9144`-`$34:914C` (9 B) | same address | Overworld: test of the current tile `$13C1` |

The two regions differ in the first block:

* **USA** still runs the mode switch in front of the `BRA`
  (`SMW_DebugModeCounter`, `$30:CC68`): holding L and pressing A steps `$1E01`
  through 0, 1, 2. The `BRA` follows immediately, so the value is never used.
  Restoring the skipped code in memory (`tools/checks/smw_debug_bra.py`)
  shows two modes: in mode 1 the run meter `$13E4` and the cape take-off
  timer `$149F` are held full and top running speed rises; in mode 2 the
  player moves freely (2 pixels a frame, 6 with Y held, no gravity) and is
  invulnerable. Restored, the Select + Up block steps the power-up through
  1, 2, 3, 0, and the overworld block steps the Yoshi colour Mario rides on
  the map.
* **EUR** skips the mode switch as well. Its version presses L to flip `$1E01`
  between 0 and 2 (setting the power-up to 1), and in mode 2 it lets A cycle
  the power-up in addition to free movement (also checked in the emulator).
  The separate Select + Up
  power-up block is not in the EUR ROM at all.

*Not checked in an emulator.*

## Dead code and possible bugs (found while naming)

Everything here was read from the code; none of it has been checked in an
emulator. "Possible bug" means the code does something its surroundings
suggest it should not.

### Shell
* `$00:C000`-`$00:E5C3` is a copy of Super Mario Bros. code from
  `$04:D800`-`$04:FDC3`, identical except for 255 bytes of addresses adjusted
  for its new location (castle and rescue scenes). Only Lost Levels
  calls it. `$00:E5C4`-`$00:FFAF` is `$FF` filler.

### Super Mario Bros.
* Area objects `$10`-`$15` in the table at `$03:A7C9` point to an `RTS` stub
  (`$03:A827`); they cannot be reached because row-`$0F` objects are sent to
  bank `$04` first. Most of the 48 entries of that bank-`$04` table
  (`$04:8E43`) point to a `PLB`/`RTL` stub (`$04:8EA3`).
* The retainer-scene tables at `$04:EE45` and `$04:FBE4` have 13 entries
  indexed by world, which fits Lost Levels' 13 worlds; entries 9-13 repeat
  earlier scenes, and entry 8 is never used because World 8 shows the
  princess instead (`$03:EF2B`).
* `$03:935F`, called every frame by the game engine, is a bare `RTS`.
* `$03:CBAE`: `LDA #$09` is immediately overwritten by `LDA #$0C`.
* Branches to the next instruction at `$03:8AB5` and `$05:CC3C`.
* Area background indexes `$19` and `$1A` (selected by `$DB`, set at
  `$04:C07A`) have byte-identical background data and palette rows.

### Super Mario Bros. 2
* Unreferenced code in bank `$11`: `$11:819D` (starts the music and calls the
  also-unreferenced `$11:88BA`-`$11:8920`, an alternate title-card / restart
  sequence), `$11:87FD`, `$11:9106` (53-byte fade and title-card fragment),
  `$11:91C6` (a second number-to-tile converter) and `$11:9066`.
* The number-to-tile converter exists four times (`$11:91B1`, `$12:9820`,
  `$14:DAA4`, `$15:A395`); object physics is duplicated at `$12:9880`.
* On the pause screen, holding exactly L+R and pressing Select calls
  `SMB2_KillPlayer` (`$11:851D`). This is reachable in normal play.

### Super Mario Bros. 3
* Title-screen menu state 7 (`$20:B940`) exists, but nothing sets `$AC` to 7.
  It is a hidden start menu; see "Super Mario Bros. 3: hidden title-screen
  menu" under the debug mode section.
* `$1019` is only ever written as 0 (`$23:9977`), so the branch that tests it
  at `$23:9B77` always goes the same way.
* Object IDs `$0F`-`$16`, `$1D`, `$20`, `$4D`, `$4E`, `$9B` and `$9C` have
  init and main handlers that do nothing; `$0F`-`$15` and `$20` also have
  all-zero attributes. Candidate unused object slots.
* Tileset 0's handler entries point into `$FF` padding at `$29:C1EC`;
  `$29:BE08` ends with `RTS` although it is reached with `JSL`.
* `$2A:841C` is an `RTL` stub, and the 90 bytes after it are unreferenced.
* `$2A:9779` is a duplicate of `$2A:974B`.
* `NOP` runs at `$20:B7A3`, `$20:D0D9` and `$27:C527` (seven `NOP`s before a
  `JMP`) look like patched-out code.
* Possible bug, `$27:A7F0`: loads `$0671` without `,x`, then indexes a table
  with X, so the two index registers appear swapped.
* Possible bug, `$27:A64C`-`$27:A661`: a 16-bit sign extension runs with an
  8-bit accumulator, so the high byte written to `$027E` is stale.

### Super Mario World
* Possible bug, `$32:8648` (`SMW_SpawnThrowBlockInHands`): `LDA $95,x` runs
  with X holding the new sprite's slot, not Mario's.
* File-erase menu (`SMW_GM_EraseFileMenu`, USA `$30:9AF8`, EUR `$30:9B42`),
  game mode 9: it loops over three files and clears backups at
  `$70:11AD,x`, which is the fourth file's main copy in this four-file
  layout. **Unreachable, confirmed in the emulator**
  (`tools/checks/smw_save_files.py`): the only code that writes 9 to the
  game mode is the first of two `INC`s in mode 8 (USA `$30:9CF4`), so mode 9
  is never dispatched, and the routine never ran. The shell's own erase
  window replaced it.
* Sprite `$12`: its main routine (`$31:F87B`) is a bare `RTS`.
* Cluster sprite type 2 has a null pointer in the table at `$32:F825`.
* The third shooter entry points at the `RTS` that ends `SMW_RunShooters`
  (`$32:B3AA`).
* Level objects `$22` and up point to `SMW_ObjFillTopAndBody`, which indexes
  a 4-entry tile table with `object - $18`, so they would read past it.
* The 15th entry of the rectangle tile table (`$2C:A8C2`, tile `$165`) is
  never used.

### Second naming round

Also read from the code (USA addresses); not checked in the emulator unless
stated.

**Super Mario Bros.: The Lost Levels**
* Screen task 7 (`$0D:9A4C`, new in Lost Levels) queues the World 9 message
  "WE PRESENT FANTASY WORLD / LET'S TRY 9 WORLD / WITH ONE GAME" (list `$1D`,
  text at `$0F:F58D`). Its guard flag `$0F07` is only cleared at power-on
  or reset, so the message is queued once per session, at the first
  intermediate (world-number) screen. It never shows: the list writes into
  the right half of BG1's 64×32 map, while BG1 is scrolled to 0, and the
  tilemaps are cleared at the end of the fade-out, before BG1 ever scrolls.
  Scrolling BG1 by 256 pixels in memory during that screen shows all three
  lines (`tools/checks/lostlevels_fantasy_world_text.py`). Same in the
  original *Super Mario All-Stars*.
* `$0D:9024` and `$0D:9025` are bare `RTS` stubs (one called after the BG2
  column upload, one every frame); area object `$33` (`$0D:A4C4`) is only
  `SEP #$10 / RTS`, as in Super Mario Bros.
* At the title, holding exactly B+A+L+R clears the top score in RAM and in
  save RAM (`$70:1FE8`); confirmed in the emulator
  (`tools/checks/lostlevels_clear_top_score.py`). Adding X or Y leaves for
  the game select instead, losing only the RAM copy.

**Super Mario Bros. 2**
* `$11:819D`-`$11:81A7` (11 bytes after a `BRA`, never reached) would clear
  `$0217`, set music `$80` and call `$11:88BA`. That routine
  (`$11:88BA`-`$11:8920`, 103 bytes, also never reached) fades out, loads
  graphics through `$13:8936`, sets palettes and builds a title card. The
  loader `$13:8936`-`$13:89A2` (109 bytes, never reached) DMAs five 2 KB blocks
  from banks `$18`, `$19`, `$1B` and `$1C` to VRAM. An unused alternative
  level-start path. Enabled in memory (`tools/checks/smb2_unused_title_card.py`,
  the `BRA` at `$11:8190` pointed at `$11:819D`), it shows the WORLD 1-1
  title card with an extra line "EXTRA LIFE··· N" giving the current lives,
  then the level starts normally. Same in the original.
* `$11:91C6`-`$11:91DA`: an unreached decimal-to-tiles routine like the one
  used for the score, but with tile base `$D0` and blank tile `$FB`.
* The jump table at `$14:F534` (indexed by bits 6-7 of a stream-2 header) has
  one entry; values 1 and 2 would jump through the data after it. All 210
  headers in the ROM use only 0 and 3, so this never happens.
* Every eighth defeated object (`$04AD`) that falls off screen comes back as
  object type `$00`, `$60` pixels higher (`$12:A073`).

**Super Mario Bros. 3**
* **Bug, confirmed in the emulator (crash):** `$20:F58A` calls `$20:F60D`
  with a near `JSR`, but `$20:F60D` returns with `RTL` (it is correctly
  called with `JSL` from `$28:CE0C`). `$20:F58A` runs when the player touches
  object `$21`, `$22` or `$23`: walking goal-card items (Super Mushroom, Fire
  Flower, Starman) that move with gravity and turn at walls. Spawned next to
  Mario in World 1-1 (`tools/checks/smb3_touch_21_23.py`), touching one adds
  the card, then the `RTL` returns to `$97:F58D`, hits a `BRK` whose vector
  is `$FFFF`, and the game hangs. None of the reachable enemy lists contains
  these objects and no code spawns them, so normal play never triggers it.
  Same bug in the original *Super Mario All-Stars* (USA and EUR).
* **Bug, confirmed in the emulator (harmless):** the battle-mode screen
  transition (`$25:F965`, `$25:F9AE`) writes its shape index with
  `STA $3002` while the data bank is `$21`, an address with nothing mapped.
  The routine that uses the index (`$25:F9C2`) reads `$7F:3002`, which only
  the RAM clears at boot and at SMB3 start write, so the shape is always 0
  (`tools/checks/smb3_battle_transition.py`). Redirecting the stores to
  `$7F:3002` in memory shows the other shape, but then the score screen never
  appears and the arena is drawn half a screen off, so shape 0 is the one
  that works. The battle game is the third title-menu option and needs a
  controller in port 2. Same in the original.
* Object `$49`'s main routine (`$28:D75F`) is a bare `RTL`, followed by 165
  bytes (`$28:D760`-`$28:D804`) of draw-only code that nothing references.
  Checked in the emulator (`tools/checks/smb3_object_49.py`): a level
  spawner (`$29:9F24`, list `$B8`) creates two `$49` objects in the coin ship
  level (map object `$0B`, its enemy list used in all eight worlds); they are invisible, never move,
  and hold 2 of the 5 object slots for the rest of the level. With the `RTL`
  removed in memory, they appear as small white clouds behind the coins. Same
  stub in the original.
* `$26:CD2F`-`$26:CD8D` (95 bytes) and `$29:C095`-`$29:C0C6` (50 bytes):
  unreferenced code. The first matches a two-player set-up variant at
  `$23:E24C`.
* The stand-alone battle mode (`$25:F05A`, `$26:CBB0`) runs a second copy of
  the two-player engine in bank `$23` (about two thirds of the instructions
  line up).
* Empty stubs: `$23:8000` and `$23:8DD7` (bare `RTL`, called from several
  places), `$20:9E42` and `$20:95D4` (bare `RTS`), level-object generators
  `$23:B369` and `$23:BBAE` (bare `RTL`); generator `$23:B233` places no
  tiles. `$23:833D`-`$23:83D0` (148 bytes) is unreferenced data.
* `$28:9EDC`-`$28:AFFF`, `$28:EEB2`-`$28:FFFF` and `$2A:FE8B`-`$2A:FFFF` are
  free space (`$FF`).

**Super Mario World**
* `$32:8BB8`, called from Yoshi code, is a lone `RTS`; the code after it
  (`$32:8BB9`-`$32:8C0E`) never runs. It is called exactly when Mario mounts
  Yoshi; restored in memory (`tools/checks/smw_disabled_yoshi_effect.py`), it
  sends two small white dust puffs sliding left and right from Yoshi's feet,
  gone after about 22 frames. Nothing else spawns this effect.
* **Bug, confirmed in the emulator:** `$32:86D6` (spawning the quake below
  Mario when Yoshi stomps) stores Mario's X high byte into the wrong field
  and keeps another value as the quake's X high byte. When Mario's X low byte
  is `$F8`-`$FF` the quake lands one screen (256 pixels) to the right, and a
  shell beside Yoshi is not knocked away (`tools/checks/smw_quake_position.py`).
* Two `STZ $0F / BRA` pairs skip the vertical-level paths of two berry checks
  (`$32:B9FE`-`$32:BA46`, 73 bytes; `$32:D0EA`-`$32:D147`, 94 bytes).
* Sprite `$4C`'s main routine skips a `JSL $32:C0CF` with a `BRA`
  (`$32:E425`).
* Several routines read code bytes as data tables: `$33:DFCE` (random flash
  timers), `$34:F873` (a mask table starting on an `RTS`), `$32:8810`,
  `$32:966C`, and the stomp-combo sounds at `$33:8000` (the first bytes of
  the bank, read as `$7FFF,y`).
* `$2B:D373` clears `$0B34` twice in a row; the second store was probably
  meant for another byte.

### Third naming round

Read from the code (USA addresses). "Also in the original" means the same
bytes are in the original *Super Mario All-Stars* (USA and EUR).

**Super Mario Bros.**
* `$03:935E`, `$03:935F` and `$03:A294` are lone `RTS` stubs called from the
  area parser, the game core and the secondary game set-up.
* A `BRA` in the player graphics handler skips `$03:F725`-`$03:F72E` (a
  facing-direction check before the player "puff" effect).
* Background object handlers `$05:8818` and `$05:8824` (types `$0C`/`$0D`)
  never ran in any emulator session so far.
* Princess-scene script steps 0-2, 5 and 6 (`$04:DC91`) point at a bare `RTL`.

**Super Mario Bros. 2**
* `$06C4` is a counter written every frame by `$14:E44F` (and at `$13:E812`,
  `$13:E885`) but never read: it looks like a leftover of the NES version's
  graphics-bank animation.
* Three empty delay loops (`$14:EC3D`, `$13:F76C`, `$15:875E`), a ground
  command that is only `RTL` (`$F5`, `$12:F712`), and three duplicated
  routines (`$12:8B56`, `$12:953D`, `$12:99C0`).
* Level-specific code: tile-column patches for levels `$12`, 1, 2 and `$0D`
  (`$15:9FC3`-`$15:A03F`), a tile swap in level 6 area 1 (`$15:9A4E`) and
  ground-tile substitution in level `$0B` area 1 (`$12:FF2F`).

**Super Mario Bros. 3**
* `$20:B842`-`$20:B84C`, skipped by a `JMP` on the title screen: with
  A or X newly pressed on controller 1 (`$F8` & `$C0`) it set `$078E`, which sends the
  game to the ending (`SMB3_Ending_Init`). A removed shortcut to the ending.
  Also in the original.
* `$20:8EA2`-`$20:8EB9`, skipped by a `JMP`: a second copy of the debug
  frame-step check. Also in the original.
* Five `NOP`s at `$20:B7A3` after a button check on the title screen;
  seven at `$27:C52C` and six at `$29:9576` (rotating plank pushing the
  player): code removed by overwriting. The last two are also in the
  original.
* `$23:8001`-`$23:8035` (53 bytes after the `RTL` stub at `$23:8000`) and
  `$26:D76B`-`$26:D7BF` (85 bytes, an older version of the battle-mode block
  stripe writer): unreferenced code.
* Entry 0 (the world map) of the level-object tables at `$20:9C0C` and
  `$20:9C4C` points at `$FF` filler.
* Free space: `$23:FA17`-`$23:FFFF`.

**Super Mario World**
* The Koopa Kid wall-crawler state table (`$31:D11D`) has a third entry that
  points into the middle of Yoshi's swallow code (`$31:F060`); the state byte
  only ever takes the values 0 and 1.
* `$2B:D373` clears `$0B34` twice (noted above), and `$31:DC04` repeats the
  tail of `$31:B37E`.

### Fourth naming round

Read from the code (USA addresses) unless marked otherwise.

**Super Mario Bros. / The Lost Levels (background-layer object handlers)**
* Handlers that no object list selects, found by parsing every list through
  its own table (not tried in the emulator): SMB1 `$05:8430`, `$05:8643`,
  `$05:8724`, `$05:875E`, `$05:8A68` and the slots pointing at
  `SMB1_BGSpecialObj_08` (`$05:9004`); Lost Levels `$0F:8450`-`$0F:84BA` (12
  handlers, reachable only through a table whose list uses a single other
  type), `$0F:86B8`, `$0F:8799`, `$0F:87D3`, `$0F:8899`, `$0F:8B00` and
  `$0F:90A0`.
* The 6×6 block handler writes six cells in a row in SMB1 (`$05:8995`), with no
  wrap to the next 16-column page; the Lost Levels version (`$0F:8A0A`) steps
  one column at a time through `SMBLL_BGMapNextColumnWrapPage` (`$0F:8A66`),
  which adds `$F0` at a page edge. Lost Levels lists place this block at
  column `$C`, where it crosses a page; SMB1's only use columns 4 and 6. Also in
  the original *Super Mario All-Stars*.

**Super Mario Bros. 3**
* `$27:D0C0` (and `$27:D52C`): `LDA $15 / AND #$00 / BNE` can never branch, so
  an "every Nth frame" test always passes.
* `$28:E9AF`: `CMP #$58 / BNE` branches to the next instruction.
* `$28:9139`: a load immediately overwritten; `$27:8C79` reloads 0 into X when
  X is already 0.

**Super Mario World**
* `$2B:CFAC`: in a cutscene sprite routine, `LDY #$21` is followed by
  `STA $0203,x`, so the sprite's attribute byte gets the tile number
  (`$60`-`$66`) instead of `$21`: the four frames get different palettes, X-flip
  and priority. Probably meant as `STY`.
* Cutscene 2 runs its own small particle system (slots at `$0B8C`,
  `$2B:D3A6`/`$2B:D3F4`).

## Leftover development text (banks `$25` and `$3C`)

`$25:FF27`-`$25:FF6F` (73 bytes, after the last Super Mario Bros. 3 level
data in the bank and before the `$FF` padding) hold the ASCII string
`NAK1989 S-CG-CADVer1.23 9b0` followed by 46 binary bytes. No code or
pointer refers to it; it looks like a header left behind by a graphics
tool. Identical in USA and EUR.

The same string, `NAK1989 S-CG-CADVer1.23`, also appears inside each of
the eight Super Mario Bros. 3 compressed background streams in bank `$3C`
(`$3C:CF13`, `$D726`, `$E0A3`, `$E572`, `$E95A`, `$EBE2`, `$EE42`,
`$F978`), 28 to 64 bytes before each stream's end, stored as literal bytes
in the stream: it looks as if the tool's file trailer was compressed along
with the graphics.

## Region differences

See [generated/region_diff.md](generated/region_diff.md). 39 of 80 banks are identical between
USA and EUR; the differing ones include all five game modules' code banks.

### EUR changes found while naming the last EUR routines

Read from the code of both regions; not run in the emulator. Most are 50 Hz
adjustments. The overscan, status-bar, Bowser-fireball, SMB3 speed-cap and SMW gravity
and graphics-upload items were checked against both disassemblies by hand; the others
are from the naming pass's reading of the code.

* **Screen overscan:** the EUR shell, SMB1, Lost Levels and SMW init routines write `$04`
  to `$2133` (overscan on); USA writes 0.
* **Luigi's friction (Lost Levels):** the EUR version reads his own values (`$0D:B248`); the USA version
  reads Mario's for both and leaves its Luigi values unused.
* **SMB1 / Lost Levels status bar:** EUR builds the status bar in a 35-byte stripe template
  at `$1620`, patches the digits into it (`SMB1_CopyDigitsToStatusStripe`, EUR `$03:9CF3`)
  and uploads it by DMA (`SMB1_UploadStatusStripe`, EUR `$03:9D6A`); USA writes each
  number into the VRAM buffer separately. Lost Levels has the same change (EUR `$0D:987F`,
  `$0D:98E3`).
* **Bowser and fireballs (SMB1 and Lost Levels):** a fireball hit that does not defeat
  Bowser jumps to the exit in USA (`$03:DD11`/`$03:DD1C`) but in EUR to the entry that writes
  `$03` to the sound byte `$1600` (`$03:DD61`/`$03:DD6C`), so EUR plays a sound on each hit.
  On defeat, EUR no longer calls `SMB1_SpawnHitEffect`.
* **Flying Cheep-Cheep (enemy `$14`, SMB1 and Lost Levels):** rewritten in EUR (`$03:D40D`,
  `$0D:D2AF`); the vertical bobbing from a wave table is gone, replaced by fixed speed
  values and the shared X-move and gravity routines.
* **SMB2 sprites:** EUR checks whether a sprite is off screen vertically in 16 bits before
  writing its Y (new routines at EUR `$15:CDDF`-`$15:CDF2`, RAM `$07A4`-`$07A9`), which
  avoids the 8-bit wraparound USA has; it also has its own free-OAM search (EUR `$15:CE17`)
  that scans `$0920`-`$09D7`.
* **SMB2 title screen:** moved from `$12:8F48` to EUR `$15:CFF3`, with 50 Hz timings.
* **SMB3 two-player and battle modes:** acceleration goes through new helpers (EUR
  `$23:FAF3`/`$23:FB01` and `$26:FBCC`/`$26:FBDA`) that add or subtract 1 per frame plus 1
  more every 4th frame, and the speed caps are raised (run `$18` → `$1C`, walk `$0C` →
  `$0E`). Battle-mode timers are shortened to about 0.8×, and the two-player enemy spawner
  waits `$13` frames instead of `$10`.
* **SMB3 special objects:** EUR adds an entry into the gravity part of `SMB3_SpecObjMove`
  (EUR `$27:CC29`) that its caller runs again on even frames, giving extra gravity.
* **SMW player:** gravity is a 16-bit add with a fraction byte in EUR (`SMW_AddPlayerGravityY`,
  EUR `$30:D964`), an 8-bit add in USA. The player-graphics upload is a stub in EUR
  (`$30:A384`) calling a merged routine at `$36:F600`; the old location of the second
  upload routine (`$33:E05E`) is `$FF` filler in EUR.
