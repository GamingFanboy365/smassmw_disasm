# Super Mario Bros. 3: original vs. SMAS + SMW

[← Comparison overview](README.md)

Banks `$20`-`$2A`.

## In short

* **Most differences are relocation.** Eight banks of Super Mario Bros. 3
  data moved from `$30`-`$37` to `$40`-`$47`, so 593 bank numbers in the code
  changed from `$3x` to `$4x` (same count in USA and EUR). In USA, a few
  code shifts in banks `$20` and `$27` caused about 1,900 more pointer and
  operand changes. That is why USA bank `$20` is only 35% byte-identical.
* **Six real changes in USA, from the European revision.** Five are byte-for-byte
  in the original European *Super Mario All-Stars*; the sixth matches it in
  part. As with the other NES games, USA took Europe's bug fixes but not its
  50 Hz timing changes.
* **One fix is new in SMAS + SMW** and in neither original: the door-entry
  tile upload (both regions).
* **One change is EUR-only**: more level types reload graphics and the sound
  program on level entry.
* **No Super Mario World integration code** lives in these banks; exits and
  sound uploads go through shell routines that only moved.

## New in SMAS + SMW

### Door-entry tile upload — USA `$27:DD8B`, EUR `$27:DD9C`

During NMI the game uploads six rows of sprite tiles (to VRAM `$6100`) from
the source addresses at `$022C`-`$0236` in the bank at `$0239`. When the
player enters a door, the routine at USA `$27:DD67` points the first four
rows at the door-animation graphics and switches the bank to the door
graphics bank. In both originals it never set rows 5 and 6, so they kept
their old addresses but were read from the new bank: two rows of
wrong tiles. SMAS + SMW also sets those two rows (`STA $0234` /
`STA $0236`). Confirmed in the bytes of all four ROMs. *Visible effect not
yet checked in the emulator.*

## Taken from the European original

| Our address | Original | What changed |
|---|---|---|
| `$20:F4A4` (in `SMB3_IRQ_ModeA0`) | `$20:F4A4` | **Status-bar split.** The IRQ fires on the line where the status bar starts. The original set the BG mode, layers, colour math and window first and wrote BG1's scroll last, after the H-blank had ended, so the scroll changed partway through the first line of the status bar. Ours writes the scroll first, inside the H-blank. Likely removes a torn line at the top of the status bar (not yet checked on screen). |
| `$27:946A` | `$27:946A` | **Combo sound.** When a kicked shell (or similar) kills several enemies, the original built the sound ID by ORing in the *other* object's counter, so the pitch repeated and then jumped. Ours adds the hitting object's own counter, so the pitch rises one step per hit. |
| `$27:D15B` | `$27:D15B` | **16-bit index bug.** A draw routine for special object 6 reloaded its index as 16 bits and picked up the "action frozen" flag, so its palette check read the wrong RAM whenever the action was frozen. Ours masks it (`AND #$00FF`). |
| `$29:9029`, `$29:9055` | same | **Upside-down tiles.** Object `$AF` draws two tile pairs flipped vertically but kept the top/bottom order, so the halves came out swapped. Ours swaps them. |
| `$29:CC4F` | `$29:CC4F` | **World 5 map palette.** An off-by-one in the boundary test that picks the "sky" palette (`$E0` → `$E1`). |
| `$20:8CC0` | `$20:8CD3`-`$20:8D0D` | **Removed dead set-up.** The original set up an HDMA effect for BG2 scroll at level start for some level types, but the per-frame routine it enabled (`$2A:841C`) is just `RTL`. Ours removes the 59-byte set-up and keeps the empty per-frame call; the European original removes both. |

## Relocation only

| What | Where | Count |
|---|---|---|
| Graphics bank bytes `$3x` → `$4x` | bank `$20` (574), `$21` (14), `$25` (3), `$27` (1), `$2A` (1) | 593, USA and EUR |
| Pointers, jump tables and branches after code shifts | banks `$20` and `$27` (USA) | about 1,900 bytes |
| Calls into the rewritten shell | for example `$25:F069`, `$25:F1F9`, the table at `$2A:FAA3` | 16 |
| `LDA #$6000 / JSR` replaced by a `JSR` to an entry point that does the same | `$20:AFC3` (USA only) | 1 |

Many routines in the automatic candidate list, including `SMB3_IRQ_Mode55`
(`$20:F4C7`) and `$25:F0A6`, turned out to be relocation only.

## EUR only

| Our address (EUR) | What changed |
|---|---|
| `$20:8629`-`$20:8647` | On level entry, the European original reloads the `$47:F000` graphics and re-uploads the Super Mario Bros. 3 sound program for level type 3. EUR SMAS + SMW also does this for types 2, 4, 5, 6 and `$B`. USA (both versions) does it only for type 3. The reason is not clear from the code. |

## Open questions

* Which in-game objects object `$AF` and special object 6 are.
* What the World 5 palette boundary looks like on screen.
* Whether the status-bar and door-entry fixes are visible; to be checked in
  the emulator.
* The European original also has many 50 Hz timing changes (banks `$20`,
  `$23`, `$26`). USA SMAS + SMW contains none of them; they were not
  reviewed one by one.
