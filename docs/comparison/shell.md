# Shell (bank `$00`): original vs. SMAS + SMW

[← Comparison overview](README.md)

Bank `$00` holds the "shell": reset, the title screen, the game-select ring,
the file windows, saving and the demo loop. Addresses are USA unless marked;
"original" means the original *Super Mario All-Stars* of the same region.

## In short

* **It was rewritten for five games, not patched.** Every "game number AND 3"
  became AND 7 or an explicit wrap at 5, the scrolling ring of game panels got
  five positions and new scroll speeds, and the menu graphics moved to new
  banks (`$48`/`$49`). Many instructions changed from 3-byte to 2-byte forms
  with the same effect (`STA $0063` → `STA $63`), which suggests the shell was
  reassembled from source.
* **Super Mario World has its own file window and rules**: it shows each
  file's exit count (with a special icon at 96 exits), has no world select
  and no button-layout option, and can only erase a file that exists.
* **The title screen has new art**: a new background tint, a hand-placed
  sprite layer, new tile animations and an extra palette animation.
* **Two leftovers of the original are gone**: a block of unreachable code
  that wrote fixed progress values into the fourth save slot, and an unused
  "erase mode" input path.
* **USA and EUR changed differently** in a few places, the most visible
  being a new copier-warning text in EUR only.
* **Unchanged**: the region lockout and copier checks, the SRAM signatures,
  the save routines for the four NES games, and the copy of Super Mario Bros.
  code at `$00:C000`-`$00:E5C3` used by The Lost Levels (byte-identical to
  each region's original).

## Super Mario World integration

| Our address | Name | Original | What changed |
|---|---|---|---|
| `$00:FFC0` | ROM header | same | Title `ALL_STARS + WORLD`; size byte 2 MB → 4 MB (the ROM is 2.5 MB); new vectors. Only EUR has an extended header. |
| `$00:8194` | `GameEntryPtrs` | `$00:8194` | Fifth entry: SMW at bank `$30`. |
| `$00:8302`, `$00:839D` | `NMIGameDispatch`, `IRQGameDispatch` | `$00:82CE`, `$00:8362` | Extra entry each, plus small stubs that call SMW's NMI/IRQ at `$30:8003`/`$30:8006`. |
| `$00:8A2D`, `$00:8B85` | `GameSPCUploadPtrs`, `Shell_UploadSPC_SMW` | `$00:89F1` | Fifth sound-program pointer; the new routine uploads SMW's sound program from `$4E:8000`. |
| `$00:8C6C` | `Shell_CheckSRAM` | `$00:8C1B` | After the usual checks, calls SMW's own save verifier (`$30:9DF0`) and erases bad SMW files. See *Possible bug* below. |
| `$00:8643` | `Shell_UploadGameSelectGFX` | `$00:85FF` | Game-select graphics from `$48`/`$49` instead of `$2B`/`$2C`. |
| `$00:8907` | `Shell_NMI_VRAMUploads` | `$00:88C3` | The file-window graphics swap reads its source from a pointer (`$0228`), so SMW's window can use another page. |
| `$00:84DE` | `Shell_SetupScreen` | `$00:849C` | Five starting scroll positions instead of four. |
| `$00:A19B` | `ShellState_GameSelect` | `$00:A39B` | Five ring positions with explicit wrap-around; new frames-per-move table. |
| `$00:A275`-`$00:A527` | game-select buttons | `$00:A476`-`$00:A7D5` | For SMW, Select (button layout) and Left/Right (world select) give the error sound; A opens the erase window only if the file exists. |
| `$00:AC80`, `$00:AD3F` | `Shell_FileWindow_SMW`, `Shell_BuildSMWFileCounts` | new | SMW file window: two-digit exit count per file, special icon at 96 (`$60`) or more, blank for an empty file. |
| `$00:A867`, `$00:A8C3` | `Shell_QueueTileAnimFrame_7EDC` / `_7EFB` | new | Small tile animations on the SMW panel (Start pressed, window open, after an erase). |
| `$00:B51F`, `$00:B6A8` | `ShellState_EraseConfirm`, `Save_EraseSMWFile` | `$00:B440` | Erasing an SMW file also clears its backup copy (+`$23C`). |
| `$00:822E` | `ShellState_LaunchDemo` | `$00:822B` | The demo cycles through five games, blanks the screen and stops interrupts first, and uploads SMW's sound for the SMW demo. SMW's demo still gets Super Mario Bros.'s default save (the copy uses game AND 3). |

## Layout and graphics changes

| Our address | Name | Original | What changed |
|---|---|---|---|
| `$00:85BE` | `Shell_UploadTitleGFX` | `$00:857A` | Same uploads from moved sources (`$02` → `$07`/`$05`); one block grew from `$1400` to `$2000` bytes. |
| `$00:99C0`-`$00:9D6E` | title-screen steps | `$00:9BC0`-`$00:9F6A` | Background tint changed from blue to orange. The logo fade loads its graphics from `$02:8000`. |
| `$00:9EE1`, `$00:A087` | `Shell_DrawTitleSprites`, `Shell_DrawSpriteRowY54` | `$00:A0E3` | Sprite layer rewritten: hard-coded loops instead of two sprite lists. |
| `$00:B717`-`$00:BA59` | title tile animations | `$00:B62B`-`$00:B9AA` | Same animator, retargeted to the new layout, with a new animated element at tilemap `$03EE`. |
| `$00:BED2` | `Shell_StepTitlePaletteWipe` | `$00:BD8D` | Extra step that copies 5 colours per frame into a title palette. |
| `$00:A99A`-`$00:AC7F` | file windows for the four NES games | `$00:AA05`-`$00:ACEF` | New positions and shapes; the SMB2 and SMB3 window styles swapped (partial vs. full rows). |
| `$00:ADCB`-`$00:B248` | file-window digits, icons, cursor | `$00:ACF0`-`$00:B1CD` | Tables extended to five entries; new tile numbers. |
| `$00:B2AB`, `$00:B37E` | erase window open/close | `$00:B1CE`, `$00:B2A5` | Hard-coded tests for games 0 and 2 replaced by a five-entry table. |

## Removed from the original

| Original address | What it was |
|---|---|
| `$00:8CC4`-`$00:8D7F` | Unreachable code (jumped over, never referenced). It wrote fixed, progress-like values into the fourth save slot of the four NES games and adjusted nearby words so the checksums still matched. It looks like a developer "unlock" patch left in the original. Its space now holds the SMW save check. |
| `$00:A709`, `$00:A7D6` | An "erase mode" flag (`$D2`) and its input path. Ours still reads and clears `$D2` but never sets it. |

## USA and EUR differences

| Our address | What differs |
|---|---|
| `$00:9632` (EUR) | **Copier-warning text.** The European original said "TO RESUME GAME PLAY, TURN OFF YOUR CONTROL DECK AND DISCONNECT ANY ATTACHMENT…". EUR SMAS + SMW says "WARNING - IT IS A SERIOUS CRIME TO COPY VIDEO GAMES ACCORDING TO COPYRIGHT LAW…", with rows one tile wider. The USA text is unchanged. |
| `$00:A31C` (EUR) | The button-layout toggle masks `$70:0006` to 0/1 (`AND #$01`). USA and both originals do not. |
| `$00:9EE1` | The copyright row under the logo: EUR draws 10 sprites from a tile list, USA 7 consecutive tiles. |
| `$00:99C0`-`$00:9D6E` | One title step's tint is magenta in USA and orange in EUR. |
| `$00:822E` | The demo launcher writes an end marker to `$7F:8002` only for the SMW demo in USA, and only for the other demos in EUR. SMW rebuilds that area on reset, so this probably has no visible effect. |
| `$00:A108` | EUR waits for vblank before showing the game-select screen. This was already in the European original. |

## Unchanged (only addresses moved)

About 170 routines differ only in addresses and data pointers, for example
`RunShellState` (`$00:80C7`), `UploadToSPC700` (`$00:8BFD`), the save routines
`Save_SMB1`-`Save_SMB3` (`$00:8EC1`-`$00:91EB`) and `RegionLockoutScreen`
(`$00:9385`). Palettes and graphics that were in bank `$02` were moved to
`$07`, `$05` and `$0C`.

The new bank `$02` also holds about 24 KB of sprite graphics that nothing in
this cartridge reads (`$02:A000`-`$02:B3FF`, `$02:B600`-`$02:FFFF`): mostly
16×16 pieces of large Mario sprites, plus Toad-like caps. Only 30 of their 709
non-blank tiles occur anywhere in the original, so they are new to this
cartridge, not leftovers from it (see
[unused_and_hidden.md](../unused_and_hidden.md#unused-graphics-and-data-data-classification-round)).

## Bug: the fourth SMW file is not checked at power-on — Confirmed (USA, EUR)

`Shell_CheckSRAM` loops over three SMW files, but the offset table
`SMWSaveFileOffsets` (`$00:B70C`) lists four (`$000`, `$08F`, `$11E`,
`$1AD`). Same in USA and EUR.

Checked in the emulator (`tools/checks/smw_save_files.py`): four real saves
were made with SMW's own save prompt, then damaged in SRAM before power-on.

| Damage | At power-on | When the file is opened |
|---|---|---|
| File A, main and backup copy | Verified, found bad, erased; shows NEW | — |
| File D, main and backup copy | **Not checked**; the window still shows its old exit count | Both copies fail SMW's check, nothing is loaded, and SMW starts a new game (intro) |
| File A or D, main copy only | Not erased (the check falls back to the backup) | SMW loads the backup copy |

So a damaged fourth file keeps showing its progress on the game-select
screen but opens as a new game. With only the main copy damaged, USA never
repairs it; **EUR's load routine (around `$30:9D58`) copies the good copy over
the bad one** (143 bytes), so both copies are valid afterwards. USA has no
such repair.

## Open questions

* The original's game-select fade-in wrote `$32`/`$C0`/`0`/`0`/`$40` to
  `$14`/`$16`/`$19`/`$1A`/`$20`; ours does not. They look like leftover
  settings with no effect, but this was not checked at runtime.
* The starting scroll for the Super Mario Bros. 3 panel is `$1120` rather
  than `$0120` (table at `$00:859B`). The extra bit is ignored by the
  hardware, so it probably displays correctly; likely a typo.
* The pictures drawn by the new tile animations were not decoded.
