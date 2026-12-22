# Workflow and annotation syntax

All knowledge goes into `config/<region>/*.cfg`. Files are read in name order. After editing:

```bash
make disasm   # regenerate src/, progress/, docs/generated/, PROGRESS.md
make          # both ROMs must still say OK
```

Then commit the config change together with the regenerated output.

## Directives

One per line. `#` starts a comment line; text after `;` on a directive line is copied into the
generated source as an end-of-line comment. Addresses are SNES addresses, `BB:AAAA` or `BBAAAA`.
`m=8|16` and `x=8|16` give register widths (default 8).

| Directive | Meaning |
|---|---|
| `code ADDR [NAME] [m=] [x=]` | entry point the tracer cannot find on its own |
| `name ADDR NAME` | name a routine or data label |
| `data ADDR LEN [NAME] [kind=…]` | declare LEN bytes as data (counts as classified) |
| `ptrs ADDR COUNT [NAME] [size=2\|3] [m=] [x=]` | table of code pointers |
| `split LO HI BANK COUNT [NAME]` | pointers stored as separate low/high/bank byte arrays (`-` for no bank array) |
| `inline ADDR [size=2\|3] [m=] [x=]` | calls to ADDR are followed by an inline pointer table |
| `noreturn ADDR` | calls to ADDR never return |
| `datacall ADDR src=DP [len=DP\|#N] [kind=K] [NAME]` | ADDR loads data from a 24-bit pointer its callers put in direct page `DP..DP+2` (length in `DP`/`DP+1`, or the constant N). Kinds: `gfx`, `palette`, `spc` (size parsed from the upload stream), `bin`. The data finder applies it to every call site |
| `flags ADDR [m=] [x=]` | force register widths at ADDR |
| `comment ADDR TEXT` | comment line placed above ADDR |
| `unused ADDR LEN TEXT` | confirmed unused content (counted in PROGRESS.md) |
| `region START END NAME` | heading in the generated source |

## Reading the reports

* `build/<region>/trace_issues.txt` — places the tracer stopped: indirect jumps it could not
  resolve, paths that ran into data, width conflicts. Each one is a lead for a `code`, `ptrs`,
  `flags` or `data` directive.
* `docs/generated/data_map_<region>.md` — every data region whose start and size are known,
  with the instructions that prove it. Data whose size is still unknown shows up in the
  generated source with an "extent guessed" comment.
* `docs/generated/unused_candidates_<region>.md` — gaps that decode as unreferenced routines.
  Check each by hand; confirmed ones become `unused` directives and an entry in
  [unused_and_hidden.md](unused_and_hidden.md).

## Naming conventions

* Module prefixes: `SMB1_`, `SMBLL_`, `SMB2_`, `SMB3_`, `SMW_`; the shell in bank $00 has none.
* `CODE_BBAAAA` means a routine that is not named yet (none at present). Branch targets and
  data tables without a config name are named by rule from the code: see [naming.md](naming.md#names-by-rule).
* Keep USA and EUR names identical for the same routine, so the two trees can later be merged
  into one source with region conditionals.
