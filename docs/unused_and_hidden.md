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
WITH KINGDOM SAVED", ...). Which of those entries are reachable is not
worked out yet.

## Debug mode (SRAM `$70:0007`)

The shell clears SRAM byte `$70:0007` when it initialises SRAM
(`Shell_CheckSRAM`, store at `$00:8C70`) and nothing in the ROM ever sets
it. Four of the five games test it every frame:

| Game | Reads of `$70:0007` |
|---|---|
| Super Mario Bros. | `$03:81DF` (frame loop), `$03:B035` (player) |
| Lost Levels | `$0D:8097`, `$0D:AE5F` |
| Super Mario Bros. 2 | `$11:82D2`, `$11:83FD`, `$12:8075` |
| Super Mario Bros. 3 | `$20:8D90` (EUR `$20:8D91`), `$23:C340`, `$23:C4FA`; EUR also `$23:8AAD` (map code, also in the European original; not tested) |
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
* From the code only (not tried): on controller 2, B+Y+R and B+Y+Down jump to
  `$20:CB93` and `$20:C614`.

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
  The skipped code would only move the player when `$1E01` is 2.
* **EUR** skips the mode switch as well. Its version presses L to flip `$1E01`
  between 0 and 2 (setting the power-up to 1), and in mode 2 it lets A cycle
  the power-up in addition to free movement. The separate Select + Up
  power-up block is not in the EUR ROM at all.

*Not checked in an emulator.*

## Dead code and possible bugs (found while naming)

Everything here was read from the code; none of it has been checked in an
emulator. "Possible bug" means the code does something its surroundings
suggest it should not.

### Shell
* `$00:C000`-`$00:E5C3` is a byte-identical copy of Super Mario Bros. code
  from `$04:D800`-`$04:FDC3` (castle and rescue scenes). Only Lost Levels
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
  text at `$0F:F58D`). Its guard flag `$0F07` is only ever incremented. In
  the emulator it ran at the start of an ordinary World 1-1 game without the
  text appearing on screen. Not understood yet.
* `$0D:9024` and `$0D:9025` are bare `RTS` stubs (one called after the BG2
  column upload, one every frame); area object `$33` (`$0D:A4C4`) is only
  `SEP #$10 / RTS`, as in Super Mario Bros.
* At the title, holding B+A+L+R clears the top score.

**Super Mario Bros. 2**
* `$11:819D`-`$11:81A7` (11 bytes after a `BRA`, never reached) would clear
  `$0217`, set music `$80` and call `$11:88BA`. That routine
  (`$11:88BA`-`$11:8920`, 103 bytes, also never reached) fades out, loads
  graphics through `$13:8936`, sets palettes and builds a title card. The
  loader `$13:8936`-`$13:89A2` (109 bytes, never reached) DMAs five 2 KB blocks
  from banks `$18`, `$19`, `$1B` and `$1C` to VRAM. An unused alternative
  level-start path.
* `$11:91C6`-`$11:91DA`: an unreached decimal-to-tiles routine like the one
  used for the score, but with tile base `$D0` and blank tile `$FB`.
* The jump table at `$14:F534` (indexed by bits 6-7 of a stream-2 header) has
  one entry; values 1 and 2 would jump through the data after it. All 210
  headers in the ROM use only 0 and 3, so this never happens.
* Every eighth defeated object (`$04AD`) that falls off screen comes back as
  object type `$00`, `$60` pixels higher (`$12:A073`).

**Super Mario Bros. 3**
* Possible bug: `$20:F58A` calls `$20:F60D` with a near `JSR`, but
  `$20:F60D` returns with `RTL` (it is correctly called with `JSL` from
  `$28:CE0C`). `$20:F58A` is the touch handler for object IDs `$21`-`$23`
  (via `$28:9494`), so either those objects never touch the player or doing
  so would return to the wrong address.
* Possible bug: the battle-mode screen transition (`$25:F965`, `$25:F9AE`)
  writes its shape index with `STA $3002` while the data bank is `$25`, an
  address with no RAM behind it. The routine that uses the index
  (`$25:F9C2`) reads `$7F:3002`, which nothing writes, so the shape never
  changes.
* Object `$49`'s main routine (`$28:D75F`) is a bare `RTL`. The 165 bytes
  after it (`$28:D760`-`$28:D804`), which nothing references, look like its
  original handler.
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
  (`$32:8BB9`-`$32:8C0E`, spawns a pair of minor extended sprites `$0B`) never
  runs.
* Possible bug: `$32:86D6` (spawning a quake sprite below Mario) stores
  Mario's X high byte into the sprite's Y high byte; it is overwritten a few
  instructions later, so the X high byte keeps the block's value.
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

## Leftover development text (bank `$25`)

`$25:FF27`-`$25:FF6F` (73 bytes, after the last Super Mario Bros. 3 level
data in the bank and before the `$FF` padding) hold the ASCII string
`NAK1989 S-CG-CADVer1.23 9b0` followed by 46 binary bytes. No code or
pointer refers to it; it looks like a header left behind by a graphics
tool. Identical in USA and EUR.

## Region differences

See [generated/region_diff.md](generated/region_diff.md). 39 of 80 banks are identical between
USA and EUR; the differing ones include all five game modules' code banks.
