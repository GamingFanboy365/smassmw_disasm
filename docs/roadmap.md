# Roadmap

## Phase 1 — complete code coverage

* Resolve the remaining entries in `build/<region>/trace_issues.txt` (indirect jumps through RAM,
  the few paths that run into data).
* ~~Confirm module identities 4 and 5 in an emulator~~ (done). Decode the region-lockout
  screen text and the USA copier-warning text (the EUR copier text is quoted in
  `docs/comparison/shell.md`).
* Review `docs/generated/unused_candidates_*.md`; confirm or reject each.

## Phase 2 — data

* Classify the data banks: graphics (export to PNG with a round-trip back to binary), music and
  sound (SPC700 code and sequence data; done, see [sound.md](sound.md)), level / object / enemy data, text.
* Replace `incbin` ranges of the base ROM with named, extracted asset files built at build time.

## Phase 3 — naming and documentation

* Name routines and RAM, module by module; the "named" percentage in PROGRESS.md tracks this.
* Share one naming scheme between USA and EUR, then merge the two source trees into one with
  region conditionals.
* Keep documenting unused content in [unused_and_hidden.md](unused_and_hidden.md).

## Phase 4 — MediaWiki-style articles

Once the disassembly is complete, write articles in MediaWiki markup (one page per topic, with
infoboxes and source addresses): the shell, each game module, the RAM map, data formats,
unused content, and USA/EUR differences. The `docs/` Markdown pages are the drafts; a converter
to MediaWiki markup can be added under `tools/` when that work starts.

## Phase 5 — ports (playable on Linux with sound)

Generate C from the trace, run it on a small hardware layer, check it against the original
frame by frame, then replace it by hand-written C piece by piece. Linux first, Game Boy Advance
next: all five games have picture and sound, three of them at or close to full speed. Stages, measurements and open risks are in [ports.md](ports.md). Ports must still
require the player's own ROM for assets.
