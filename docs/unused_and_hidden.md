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

## Region differences

See [generated/region_diff.md](generated/region_diff.md). 39 of 80 banks are identical between
USA and EUR; the differing ones include all five game modules' code banks.
