# Super Mario All-Stars + Super Mario World vs. the original Super Mario All-Stars

*Super Mario All-Stars + Super Mario World* is often described as the
original *Super Mario All-Stars* with Super Mario World added on. This
section compares the two cartridges, bank by bank and routine by routine, to
show what actually changed.

The original ROMs are **not** part of this repository and nothing from them is
copied here. The comparison was made from dumps the maintainers own, using
the same tools that build this disassembly. Only addresses and descriptions
are given.

| Page | Covers |
|---|---|
| [README.md](README.md) (this page) | Cartridge layout: where every bank came from |
| [shell.md](shell.md) | Bank `$00`: reset, game select, file select, saves, title screen |
| [smb1_ll_smb2.md](smb1_ll_smb2.md) | Super Mario Bros., The Lost Levels, Super Mario Bros. 2 |
| [smb3.md](smb3.md) | Super Mario Bros. 3 |

## Summary

* **The cartridge grew from 2 MB (64 banks) to 2.5 MB (80 banks).** Super
  Mario World takes 16 banks: `$2B`, `$2C`, `$30`-`$37` and `$4A`-`$4F`.
* **The four NES remakes keep their code banks** (`$03`-`$05`, `$0D`-`$0F`,
  `$11`-`$15`, `$20`-`$2A`) at the same bank numbers. Most of their graphics
  and level data are byte-identical.
* **Eight banks of Super Mario Bros. 3 data moved**, unchanged, from `$30`-`$37`
  to `$40`-`$47` to make room for Super Mario World's code. Every Super Mario
  Bros. 3 routine that names one of those banks was updated to match.
* **The shell (bank `$00`) is largely rewritten**, about half of its bytes
  differ. It handles a fifth game, a Super Mario World file window and save
  format, and a new game-select screen whose graphics live in the new banks
  `$48`/`$49`. The original's game-select graphics (`$2B`/`$2C`) are gone.
* **The USA cartridge uses the European revision of the NES games.** In the
  European cartridge, Super Mario Bros., The Lost Levels and Super Mario
  Bros. 2 are routine-for-routine identical to the European original. The
  USA cartridge changes about a dozen routines in those games (a fireball
  sound, score clearing, a vine guard, sprite clipping, an ending fade, SMB2
  pause timing and several SMB2 bug fixes), and **every one of those changes
  is already in the original European *Super Mario All-Stars***, without its
  PAL timing changes. See [smb1_ll_smb2.md](smb1_ll_smb2.md).
* **Super Mario Bros. 3 follows the same pattern**: five of its six USA
  changes (including a status-bar split timing fix) are in the European
  original. One fix is **new in SMAS + SMW** and in neither original: the
  door-entry sprite-tile upload now sets all six tile rows instead of four.
  In the emulator neither fix changes what is on screen: the two extra tile
  rows are not used by any sprite during the door animation, and snes9x
  cannot show the status-bar timing. See [smb3.md](smb3.md).
* **The European cartridge has a few changes of its own**: a new
  copier-warning text, a guard on the button-layout setting, a different
  title copyright row, and more Super Mario Bros. 3 level types that reload
  their graphics and sound on entry.

## Routine counts

Routines were matched by their instructions with ROM addresses masked out
(the same method `make disasm` uses to carry names from USA to EUR). A routine
is **identical** when only addresses differ, **modified** when at least 30%
of it still lines up with the original, and **new** otherwise.

| Part | USA: identical | USA: modified | USA: new | EUR: identical | EUR: modified | EUR: new |
|---|---:|---:|---:|---:|---:|---:|
| Shell (bank `$00`) | 170 | 47 | 14 | 165 | 51 | 14 |
| Super Mario Bros. | 811 | 8 | 2 | 822 | 0 | 0 |
| The Lost Levels | 762 | 3 | 1 | 767 | 0 | 0 |
| Super Mario Bros. 2 | 904 | 20 | 1 | 928 | 0 | 0 |
| Super Mario Bros. 3 | 2594 | 23 | 0 | 2609 | 14 | 0 |
| Super Mario World | - | - | 2074 | - | - | 1811 |

"Modified" counts are upper bounds: the per-game pages go through each one
and separate real changes from routines that only moved.

## Bank map

Percentages are the share of bytes that are equal at the same offset in the
same bank. "Moved" means the whole bank is byte-identical to a different bank
of the original.

| Banks | Contents | USA | EUR |
|---|---|---|---|
| `$00` | Shell code | rewritten, 54% equal | rewritten, 53% equal |
| `$01` | Shell graphics | 90% equal | 90% equal |
| `$02` | Graphics | **new** (part of the original `$02` now sits in `$05`/`$07`; includes ~24 KB of new, unused sprite graphics) | **new** |
| `$03`-`$05` | Super Mario Bros. | `$03` 77%, `$04` 99.9%, `$05` 73% | `$03` 99.99%, `$04` same, `$05` 88% |
| `$06`-`$0B` | Graphics and data | same (`$07` 85%) | same (`$07` 85%) |
| `$0C` | Graphics and data | 88% equal | 88% equal |
| `$0D`-`$0F` | The Lost Levels | `$0D`/`$0E` 99.9%, `$0F` 86% | same |
| `$10` | Graphics | same | same |
| `$11`-`$15` | Super Mario Bros. 2 | `$11` 84%, `$12` 62%, `$13`-`$15` 99.9%+ | same |
| `$16`-`$1F` | Graphics and data | same | same |
| `$20`-`$2A` | Super Mario Bros. 3 | `$20` 35% (code shifted), `$27` 70%, others 99%+ | `$20` 76%, `$27` 97%, others 99.9%+ |
| `$2B`, `$2C` | Original: game-select graphics. Now: Super Mario World | **new** | **new** |
| `$2D`-`$2F` | Graphics and data | same | same |
| `$30`-`$37` | Original: Super Mario Bros. 3 data. Now: Super Mario World code and levels | **new** | **new** |
| `$38`-`$3F` | Graphics and data | same (`$3C` 97%, `$3D` 80%) | same (`$3C` 98%, `$3D` 80%) |
| `$40`-`$47` | Super Mario Bros. 3 data | **moved** from `$30`-`$37`, unchanged | **moved** from `$30`-`$37`, unchanged |
| `$48`, `$49` | New game-select screen graphics | **new** | **new** |
| `$4A`-`$4D` | Super Mario World compressed graphics | **new** | **new** |
| `$4E`, `$4F` | Super Mario World [music and sound data](../sound.md) | **new** | **new** |

## Method

1. **Banks:** every 256-byte block of our ROM was looked up in the original;
   this finds blocks that moved anywhere in the cartridge.
2. **Routines:** the original was disassembled with this repository's tracer.
   Each of our routines was then matched to it by masked instruction pattern,
   and by aligning each code bank byte-for-byte.
3. **Changes:** each changed routine was read side by side with its original
   counterpart to decide whether only addresses moved or the logic changed.

The comparison itself is from the code. Some of the differences were then
checked in the emulator; those are marked in the per-game pages. Nothing has
been checked on real hardware.
