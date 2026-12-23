# Sound

The console has a separate sound CPU (SPC700) with 64 KB of its own memory. The main CPU
uploads programs, songs and samples to it and then sends one-byte requests. All of that is
disassembled in [`src/spc/`](../src/spc/) and is byte for byte the same in the USA and the
European ROM. The build assembles it and puts it in both.

There are **two sound programs**, close relatives of each other: one for the menu and the four
*All-Stars* games, and one for *Super Mario World*. Everything uploaded for the four games is
also byte for byte the same as in the original *Super Mario All-Stars* (USA), at the same
addresses.

## What is uploaded

| Source | In the ROM | Bytes | Contents | Loaded for |
|---|---|---:|---|---|
| [`smas_boot.asm`](../src/spc/smas_boot.asm) | `$07:FC00`, `$3B:8000` | 30,157 | program, sound effects, 2 songs, 4 samples | power-on |
| [`smas_menu.asm`](../src/spc/smas_menu.asm) | `$0B:8000` | 31,900 | 22 samples | title and game select |
| [`smb1.asm`](../src/spc/smb1.asm) | `$1F:8000` | 14,185 | 18 songs | *Super Mario Bros.*, *The Lost Levels* |
| [`smb2.asm`](../src/spc/smb2.asm) | `$1F:C000` | 11,478 | 16 songs | *Super Mario Bros. 2* |
| [`smb3_level.asm`](../src/spc/smb3_level.asm) | `$0C:8000` | 13,429 | 24 songs | *Super Mario Bros. 3*: levels, battle mode, title |
| [`smb3_map.asm`](../src/spc/smb3_map.asm) | `$07:C000` | 7,422 | 16 songs | *Super Mario Bros. 3*: world map, ending |
| [`smw.asm`](../src/spc/smw.asm) | `$4E:8000` | 12,046 | program, sound effects, 9 songs | *Super Mario World*, title and map |
| [`smw_samples.asm`](../src/spc/smw_samples.asm) | `$4F:8000` | 28,540 | 20 samples | *Super Mario World* |
| [`smw_level.asm`](../src/spc/smw_level.asm) | `$4E:AF0E` | 16,901 | 27 songs | *Super Mario World* levels |
| [`smw_ending.asm`](../src/spc/smw_ending.asm) | `$33:E400` | 6,606 | 4 songs | *Super Mario World* cutscenes, ending |

Two uploads are the last part of a bigger one: `$3B:A251` (menu samples again) and
`$4E:98E9` (the songs of `smw.asm`). Song counts leave out numbers that share a song.

The samples are included straight from your ROM; the repository holds none of them.

An upload is a list of blocks, `[length][address][bytes]`. Length 0 ends it, and the address
after that is where the sound CPU starts (`$0500`).

## Requests

The main CPU writes a number to one of four ports. The program sends the number back when it
has seen it.

| Port | All-Stars games | *Super Mario World* |
|---|---|---|
| 0 (`$2140`) | effect, on voice 4 | effect, on voice 4 |
| 1 (`$2141`) | jump and skid (voice 7), wind (voice 5) | jump and grinder (voice 7), Yoshi drums |
| 2 (`$2142`) | song | song |
| 3 (`$2143`) | effect, on voice 6 | effect, on voice 6 |

Some numbers are commands:

* **Song port:** `$80` and up fades the song out. The All-Stars program also has `$F0` stop,
  `$F1` pause and `$F2` resume.
* **Port 1:** `$FF` makes the program take a new upload, and `$F0` makes it return to the
  console's boot program.
* **Effect `$FF` on port 0:** "hurry up", which makes the song faster.

The tables at the top of each source file say what asks for each effect and song, for example
`$02 overworld` in `smb1.asm`. For effects, the names are routines of the main program that
request that number.

## Songs

A song is a list of phrases, and a phrase is eight tracks, one for each voice:

| Level | Format |
|---|---|
| Song table | one address per song number |
| Song | addresses of phrases; `n, address` with n = `$0001`-`$007F` jumps back n times; `$00FF, address` for ever; `0` ends the song |
| Phrase | eight track addresses; `0` = this voice is silent |
| Track | the bytes below; `0` ends the track (and with it the phrase, or the part being repeated) |

| Byte in a track | All-Stars | *Super Mario World* |
|---|---|---|
| length of the next notes, in ticks | `$01`-`$7F` | `$01`-`$7F` |
| directly after a length: how long the note is held (high digit) and its volume (low digit) | `$00`-`$7F` | `$00`-`$7F` |
| note | `$80`-`$C7` | `$80`-`$C5` |
| hold the last note | `$C8` | `$C6` |
| rest | `$C9` | `$C7` |
| drum | `$CA`-`$DF` | `$D0`-`$D8` |
| command | `$E0`-`$FA` | `$DA`-`$F2` |

| Command: parameters | All-Stars | *Super Mario World* |
|---|---|---|
| instrument | `$E0` | `$DA` |
| pan | `$E1` | `$DB` |
| pan fade: length, target | `$E2` | `$DC` |
| vibrato: delay, speed, depth | `$E3` | `$DE` |
| vibrato off | `$E4` | `$DF` * |
| song volume | `$E5` | `$E0` |
| song volume fade: length, target | `$E6` | `$E1` |
| tempo | `$E7` | `$E2` |
| tempo fade: length, target | `$E8` | `$E3` |
| transpose song | `$E9` | `$E4` |
| transpose voice | `$EA` | - |
| tremolo: delay, speed, depth | `$EB` * | `$E5` * |
| tremolo off | `$EC` * | `$E6` * |
| volume | `$ED` | `$E7` |
| volume fade: length, target | `$EE` | `$E8` |
| play part, times | `$EF` | `$E9` |
| vibrato fade-in: length | `$F0` * | `$EA` * |
| pitch envelope to note: delay, length, amount | `$F1` * | `$EB` * |
| pitch envelope from note: delay, length, amount | `$F2` * | `$EC` |
| pitch envelope off | `$F3` * | - |
| tune | `$F4` | `$EE` * |
| echo: voices, left, right | `$F5` | `$EF` |
| echo off | `$F6` * | `$F0` |
| echo: delay, feedback, filter | `$F7` | `$F1` |
| echo volume fade: length, left, right | `$F8` | `$F2` |
| slide: delay, length, note | `$F9` | `$DD` |
| first drum instrument | `$FA` | - |

"Slide" after a note bends that note. In *Super Mario World* it is only handled there.
Neither program needs every command: the ones marked * are in no song or effect here.

## Sound effects

An effect is one list of bytes: a length, then optionally the left and right volume, then a
note. All-Stars commands are `$E0` instrument, `$F9` note with slide and `$F1` slide; *Super
Mario World* uses `$DA`, `$DD` and `$EB`. `$FF` starts the list again and `0` ends it. While an
effect plays, it takes its voice away from the song.

## How it was checked

* **Build:** all ten uploads assemble to the bytes in the ROM, with no byte left undecoded.
* **Instructions:** all 256 SPC700 instructions go through the assembler unchanged.
* **Lengths:** the program's own table of command lengths matches the one the decoder uses.
* **Running it:** the port's sound CPU (which matches snes9x on every sample, see
  [ports.md](ports.md#stage-4-results)) logged about a million frames of all five games in
  both versions. Nothing ran outside the decoded code. 1,824 of 2,006 All-Stars instructions
  ran, and 1,343 of 1,633 in *Super Mario World*. The rest were read, not run: mostly fades,
  tremolo, pitch envelopes and "hurry up".

Every item that this page calls *unused* is one for which no request or pointer was found.
Those are listed in [unused_and_hidden.md](unused_and_hidden.md#unused-sound-content).

## Changing it

Names and descriptions are in [`config/spc/`](../config/spc/); the line types are explained at
the top of `tools/disasm/spc.py`. After a change:

```bash
python3 -m tools.disasm.spc
```
