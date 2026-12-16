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

## Region differences

See [generated/region_diff.md](generated/region_diff.md). 39 of 80 banks are identical between
USA and EUR; the differing ones include all five game modules' code banks.
