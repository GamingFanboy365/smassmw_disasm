# Super Mario Bros., The Lost Levels and Super Mario Bros. 2: original vs. SMAS + SMW

[← Comparison overview](README.md)

Banks `$03`-`$05` (Super Mario Bros.), `$0D`-`$0F` (The Lost Levels) and
`$11`-`$15` (Super Mario Bros. 2).

## In short

* **The USA cartridge uses the European revision of these three games.**
  About a dozen small logic changes separate USA SMAS + SMW from the original
  USA *Super Mario All-Stars*, and every one of them is already in the
  original **European** *Super Mario All-Stars*, byte for byte apart from
  addresses. The European PAL speed and timing changes were *not* taken.
* **The EUR cartridge** matches the European original in these banks except
  for 21 addresses that point into the rewritten shell.
* **Everything else is relocation**: about 1,450 address operands and table
  entries changed because code moved, absorbed by `$FF` padding. No routine of
  the original was removed.
* **One new data block**: 4 KB of title-screen graphics at `$05:F000`, in what
  used to be padding (same in USA and EUR).

## Super Mario Bros.

| Our address | Original | What changed | Kind |
|---|---|---|---|
| `$03:DCD8` | `$03:DCD8` | When a fireball touches an enemy, the sound is now `$01` (bump) instead of `$03` (kick). Fireballs bouncing off a Buzzy Beetle, or hitting Bowser before the last hit, now "bump" as on the NES; the defeat sound still plays when an enemy dies. One byte. Also in The Lost Levels (`$0D:DBEF`). | behaviour |
| `$03:BA95` | `$03:BA91` | `SMB1_VineObjectHandler`: 8 bytes added so a normal vine (`$0236` = 0) does not write its climbable tile when the target map offset is `$80` or more. The original USA *Lost Levels* already had this exact check (`$0D:B851`). | bug fix |
| `$03:898B`, `$04:8640` | new; `$04:8640` | A new ending step fades the screen out over about 15 frames after the World 8 ending music stops, before the continue screen or second quest. One byte at `$04:8640` (`$0C` → `$0F`) routes the ending into it. | behaviour |
| `$03:A1BF` | `$03:A1BF` | `SMB1_GameOverMenu`: the score area at `$07CE` is cleared for 24 bytes instead of 18; the original left the last 6 uncleared. (The Lost Levels still clears 18.) | bug fix |
| `$04:86BC` | `$04:86BC` | `SMB1_GameOverContinueMenu`: a two-player "continue" now resets 6 score digits instead of 7, so it no longer also wipes the first digit of the other player's score. | bug fix |
| `$05:DB49`-`$05:DD3B` | `$05:DB49`-`$05:DCE9` | The 4-piece sparkle after a jumping coin is drawn by a new helper (`$05:DBF5`). X offsets are added as signed 16-bit values, so pieces near the screen edge no longer wrap to the other side, and pieces with Y in `$B0`-`$F7` are hidden. | bug fix |
| `$05:F000`-`$05:FFFF` | padding | 4 KB of graphics for the new shell title screen (uploaded to VRAM `$6000`). | new data |

## The Lost Levels

| Our address | Original | What changed | Kind |
|---|---|---|---|
| `$0D:DBEF` | `$0D:DBEF` | Fireball "bump" sound, as in Super Mario Bros. | behaviour |
| `$0F:E995`-`$0F:EB87` | `$0F:E995`-`$0F:EB35` | Same sparkle fix as Super Mario Bros. **USA and EUR differ here**: the European version also hides the first sparkle frame when Y ≥ `$B0` (6 extra bytes at EUR `$0F:E9AD`); USA does not. | bug fix |
| `$0F:C93F` | `$0F:C93F` | One background scenery object moves from position `$42` to `$44` in one area (which area is not decoded yet). | level data |

## Super Mario Bros. 2

| Our address | Original | What changed | Kind |
|---|---|---|---|
| `$11:82EE`, `$11:8419` | `$11:82EE`, `$11:8407` | You cannot pause again within 16 frames of unpausing (counter `$07A3`, flag `$07A2`). | behaviour |
| `$11:8515`-`$11:8574` | `$11:84EB`-`$11:8522` | `SMB2_PauseLoop`: the pause menu cannot be closed within about half a second of opening it. The counters are reset at `$11:84DC` and `$11:85E8`. | behaviour |
| `$11:8701` | `$11:86A9` | Coming out of a jar now reloads the area's enemies (`SMB2_LoadAreaEnemies`) after clearing objects; the original only cleared them. | bug fix |
| `$12:9BE5` | `$12:9BE5` | When the key is carried into a new area and the Phanto (`$17`) is spawned, its X speed is now forced positive. (Object IDs inferred from the code.) | bug fix |
| `$12:A761` | `$12:A75A` | `SMB2_DespawnIfOffscreen`: the original compared the object type with the RAM byte at `$0041` (`CPY $0041`) where the number `$41` was meant (`CPY #$41`). Fixed. | bug fix |
| `$12:F4E9` | `$12:F4E9` | `SMB2_FadeOutAndLoadLevel` now blanks the screen and stops HDMA before loading the next level. | bug fix |

## Relocation only

About 1,450 operand and table changes, mostly from code inserted in the same
bank. Examples: the entry jumps at `$03:8010`, `$0D:8008` and `$11:8037`,
calls into the shell such as `$03:A1CF` (`Save_SMB1`), and tables with the
same entries at new addresses (`$03:8C2D`, `$03:BF64`, `$05:DEAE`,
`$12:A943`). Banks `$0E`, `$13`, `$14` and `$15` contain nothing else.

## Open questions

* **Vine guard**: the logic is certain; its visible effect in game is not
  verified.
* **Super Mario Bros. 2 pause delay**: the effect is certain, the reason is
  not (possibly to keep the pause/resume music commands from piling up).
* **Lost Levels scenery move**: which area, and whether horizontal or
  vertical, is not decoded.
* **European fixes not taken**: the European original also differs from the
  USA one in many PAL timing and physics tables (for example near EUR
  `$03:B511`). Those were not reviewed one by one, so a non-PAL European fix
  that USA SMAS + SMW lacks could have been missed.
