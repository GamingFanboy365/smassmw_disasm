"""Parser for the annotation files in ``config/<region>/*.cfg``.

The annotation files are the *source of truth* for the disassembly: the
assembly in ``src/`` is regenerated from the ROM plus these files, so all
naming, commenting and classification work goes here.

Syntax (one directive per line, ``#`` starts a whole-line comment and
``;`` starts a trailing comment that is copied into the assembly):

    code     ADDR [NAME] [m=8|16] [x=8|16]   entry point of code
    name     ADDR NAME                       name a code or data address
    data     ADDR LEN [NAME] [kind=...]      mark LEN bytes as data
    ptrs     ADDR COUNT [NAME] [size=2|3] [m=..] [x=..]
                                             table of code pointers
    split    LO HI BANK COUNT [NAME] [m=..] [x=..]
                                             code pointers stored as separate
                                             low / high / bank byte tables
                                             (BANK may be "-" for same-bank)
    inline   ADDR [size=2|3] [m=..] [x=..]  calls to ADDR are followed by
                                             an inline table of code pointers
    noreturn ADDR                            calls to ADDR never return
    notinline ADDR                           ADDR is not a jump engine: calls to it
                                             return normally (overrides learning)
    datacall ADDR src=DP [len=DP|N] [kind=K] [NAME]
                                             ADDR takes a 24-bit data pointer in
                                             direct page DP..DP+2 (and a 16-bit
                                             length in DP / constant N); kind is
                                             gfx, palette, spc, bin, ...
    dataptrs ADDR COUNT [size=2|3] [bank=BB] [kind=K] [hdr=N rec=N term=XX] [names=PATTERN] [NAME]
                                             a table of COUNT data pointers (2-byte
                                             with a fixed bank, or 3-byte); with
                                             rec=, each target is a stream of hdr
                                             header bytes then rec-byte records,
                                             ended by a record starting with term;
                                             format=NAME uses a built-in sizer
                                             (smw_layer1)
    flags    ADDR [m=..] [x=..]              force M/X flags at ADDR
    comment  ADDR TEXT...                    comment placed above ADDR
    unused   ADDR LEN TEXT...                document unused content
    region   START END NAME                  name a range (game / module)

ADDR is a 24-bit SNES address written as ``BB:AAAA`` or ``BBAAAA`` (hex).
"""

import re
from dataclasses import dataclass, field


def parse_addr(tok):
    tok = tok.replace("$", "").replace(":", "")
    return int(tok, 16)


def parse_int(tok):
    tok = tok.strip()
    if tok.startswith("$"):
        return int(tok[1:], 16)
    return int(tok, 0)


@dataclass
class Config:
    entries: dict = field(default_factory=dict)    # addr -> (m, x)
    names: dict = field(default_factory=dict)      # addr -> name
    splitnames: list = field(default_factory=list)  # (lo, hi, bank, count, pattern)
    tablenames: list = field(default_factory=list)  # (table addr, prefix): derived names for its targets
    data: dict = field(default_factory=dict)       # addr -> (len, kind)
    ptrs: dict = field(default_factory=dict)       # addr -> (count, size, m, x)
    inline: dict = field(default_factory=dict)     # addr -> (size, m, x)
    split: dict = field(default_factory=dict)      # lo addr -> (hi, bank|None, count, m, x)
    noreturn: set = field(default_factory=set)
    notinline: set = field(default_factory=set)
    datacalls: dict = field(default_factory=dict)  # addr -> (src dp, len dp|("n",N)|None, kind)
    dataptrs: dict = field(default_factory=dict)   # addr -> dict (see dataptrs directive)
    smb3levels: list = field(default_factory=list)  # dicts, see tools/disasm/smb3.py
    smb1levels: list = field(default_factory=list)  # dicts, see tools/disasm/smb1.py
    smb2levels: list = field(default_factory=list)  # dicts, see tools/disasm/smb2.py
    smb2enemies: list = field(default_factory=list)
    smb3playergfx: list = field(default_factory=list)
    flags: dict = field(default_factory=dict)      # addr -> (m, x)
    comments: dict = field(default_factory=dict)   # addr -> [lines]
    unused: list = field(default_factory=list)     # (addr, len, text)
    regions: list = field(default_factory=list)    # (start, end, name)
    eol: dict = field(default_factory=dict)        # addr -> trailing comment


def _kv(tokens):
    kv, rest = {}, []
    for t in tokens:
        if "=" in t:
            k, v = t.split("=", 1)
            kv[k] = v
        else:
            rest.append(t)
    return kv, rest


def _flag(kv, key, default):
    if key not in kv:
        return default
    return kv[key] == "8"


def load(paths):
    cfg = Config()
    for path in paths:
        with open(path, encoding="utf-8") as fh:
            for lineno, raw in enumerate(fh, 1):
                line = raw.rstrip("\n")
                if not line.strip() or line.lstrip().startswith("#"):
                    continue
                trailing = None
                if ";" in line:
                    line, trailing = line.split(";", 1)
                    trailing = trailing.strip()
                toks = line.split()
                if not toks:
                    continue
                d = toks[0]
                try:
                    _directive(cfg, d, toks[1:], trailing, raw)
                except Exception as exc:  # pragma: no cover - user error path
                    raise SystemExit(f"{path}:{lineno}: {exc}: {raw.strip()}")
    return cfg


_NAME_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")


def _setname(cfg, addr, name):
    if not _NAME_RE.match(name):
        raise ValueError(f"bad label name {name!r}")
    cfg.names[addr] = name


def _directive(cfg, d, toks, trailing, raw):
    if d in ("comment", "unused"):
        # free text directives: keep the raw text after the arguments
        parts = raw.split(None, 3 if d == "unused" else 2)
        addr = parse_addr(parts[1])
        if d == "comment":
            cfg.comments.setdefault(addr, []).append(parts[2].strip() if len(parts) > 2 else "")
        else:
            cfg.unused.append((addr, parse_int(parts[2]), parts[3].strip() if len(parts) > 3 else ""))
        return
    if d == "region":
        cfg.regions.append((parse_addr(toks[0]), parse_addr(toks[1]), " ".join(toks[2:])))
        return
    kv, rest = _kv(toks)
    addr = parse_addr(rest[0])
    if trailing:
        cfg.eol[addr] = trailing
    m = _flag(kv, "m", True)
    x = _flag(kv, "x", True)
    if d == "code":
        cfg.entries[addr] = (m, x)
        if len(rest) > 1:
            _setname(cfg, addr, rest[1])
    elif d == "name":
        _setname(cfg, addr, rest[1])
    elif d == "tablenames":
        if not _NAME_RE.match(rest[1]):
            raise ValueError(f"bad prefix {rest[1]!r}")
        cfg.tablenames.append((addr, rest[1], parse_int(kv.get("first", "0"))))
    elif d == "data":
        cfg.data[addr] = (parse_int(rest[1]), kv.get("kind", "bin"))
        if len(rest) > 2:
            _setname(cfg, addr, rest[2])
    elif d == "ptrs":
        cfg.ptrs[addr] = (parse_int(rest[1]), int(kv.get("size", "2")), m, x)
        if len(rest) > 2:
            _setname(cfg, addr, rest[2])
    elif d == "split":
        bank = None if rest[2] == "-" else parse_addr(rest[2])
        cfg.split[addr] = (parse_addr(rest[1]), bank, parse_int(rest[3]), m, x)
        if len(rest) > 4:
            _setname(cfg, addr, rest[4])
    elif d == "inline":
        cfg.inline[addr] = (int(kv.get("size", "2")), m, x)
        if len(rest) > 1:
            _setname(cfg, addr, rest[1])
    elif d == "notinline":
        cfg.notinline.add(addr)
    elif d == "noreturn":
        cfg.noreturn.add(addr)
        if len(rest) > 1:
            _setname(cfg, addr, rest[1])
    elif d == "datacall":
        ln = kv.get("len")
        if ln is None:
            ln = None
        elif ln.startswith("#"):
            ln = ("n", parse_int(ln[1:]))
        else:
            ln = int(ln.replace("$", ""), 16)
        cfg.datacalls[addr] = (int(kv["src"].replace("$", ""), 16), ln, kv.get("kind", "bin"))
        if len(rest) > 1:
            _setname(cfg, addr, rest[1])
    elif d == "dataptrs":
        cfg.dataptrs[addr] = {
            "count": parse_int(rest[1]),
            "size": int(kv.get("size", "2")),
            "bank": int(kv["bank"].replace("$", ""), 16) if "bank" in kv else None,
            "kind": kv.get("kind", "bin"),
            "hdr": int(kv.get("hdr", "0")),
            "rec": int(kv["rec"]) if "rec" in kv else None,
            "term": int(kv.get("term", "FF").replace("$", ""), 16),
            "format": kv.get("format"),
            "names": kv.get("names"),
        }
        if len(rest) > 2:
            _setname(cfg, addr, rest[2])
    elif d == "splitnames":
        # splitnames LO hi=.. bank=.. count=N PATTERN   names the targets of a
        # split pointer table (low / high / bank bytes): PATTERN % entry
        cfg.splitnames.append((addr, parse_addr(kv["hi"]), parse_addr(kv["bank"]),
                               parse_int(kv["count"]), rest[1]))
    elif d == "smb3levels":
        # smb3levels SCREENS rows=.. cols=.. enemies=.. layouts=.. worlds=N
        #            vhandlers=.. fhandlers=.. engine=.. layout_banks=24,25 enemy_banks=27
        cfg.smb3levels.append({
            "screens": addr, "rows": parse_addr(kv["rows"]), "cols": parse_addr(kv["cols"]),
            "enemies": parse_addr(kv["enemies"]), "layouts": parse_addr(kv["layouts"]),
            "worlds": parse_int(kv["worlds"]), "vhandlers": parse_addr(kv["vhandlers"]),
            "fhandlers": parse_addr(kv["fhandlers"]), "engine": parse_addr(kv["engine"]),
            "layout_banks": {int(b, 16) for b in kv["layout_banks"].split(",")},
            "enemy_banks": {int(b, 16) for b in kv["enemy_banks"].split(",")},
        })
    elif d == "smb1levels":
        # smb1levels AREA_LO area_hi=.. enemy_lo=.. enemy_hi=.. count=N bank=BB NAME
        cfg.smb1levels.append({
            "area_lo": addr, "area_hi": parse_addr(kv["area_hi"]),
            "enemy_lo": parse_addr(kv["enemy_lo"]), "enemy_hi": parse_addr(kv["enemy_hi"]),
            "count": parse_int(kv["count"]), "bank": int(kv["bank"].replace("$", ""), 16),
            "name": rest[1] if len(rest) > 1 else "SMB1",
        })
    elif d == "smb2levels":
        # smb2levels BASE lo=.. hi=.. levels=N count=N (bank=BB|bankbyte=ADDR) format=area|second NAME
        cfg.smb2levels.append({
            "base": addr, "lo": parse_addr(kv["lo"]), "hi": parse_addr(kv["hi"]),
            "levels": parse_int(kv["levels"]), "count": parse_int(kv["count"]),
            "bank": int(kv["bank"].replace("$", ""), 16) if "bank" in kv else None,
            "bankbyte": parse_addr(kv["bankbyte"]) if "bankbyte" in kv else None,
            "format": kv["format"], "name": rest[1] if len(rest) > 1 else "SMB2",
        })
    elif d == "smb2enemies":
        # smb2enemies HI_LO hi_hi=.. lo_lo=.. lo_hi=.. levels=N areas=N bank=BB NAME
        cfg.smb2enemies.append({
            "hi_lo": addr, "hi_hi": parse_addr(kv["hi_hi"]), "lo_lo": parse_addr(kv["lo_lo"]),
            "lo_hi": parse_addr(kv["lo_hi"]), "levels": parse_int(kv["levels"]),
            "areas": parse_int(kv["areas"]), "bank": int(kv["bank"].replace("$", ""), 16),
            "name": rest[1] if len(rest) > 1 else "SMB2_Enemies",
        })
    elif d == "smb3playergfx":
        # smb3playergfx FIDX slots=.. pages=.. offsets=.. frames=N forms=N sets=PB/BK,PB/BK
        cfg.smb3playergfx.append({
            "fidx": addr, "slots": parse_addr(kv["slots"]), "pages": parse_addr(kv["pages"]),
            "offsets": parse_addr(kv["offsets"]), "frames": parse_int(kv["frames"]),
            "forms": parse_int(kv["forms"]),
            "sets": [tuple(parse_addr(x) for x in s.split("/")) for s in kv["sets"].split(",")],
        })
    elif d == "smb3special":
        # smb3special LAYOUTS COUNT ts=N|tstab=ADDR [enemies=ADDR estride=2|3]
        cfg.smb3levels[-1].setdefault("special", []).append({
            "layouts": addr, "count": parse_int(rest[1]),
            "ts": parse_int(kv["ts"]) if "ts" in kv else None,
            "tstab": parse_addr(kv["tstab"]) if "tstab" in kv else None,
            "enemies": parse_addr(kv["enemies"]) if "enemies" in kv else None,
            "estride": parse_int(kv.get("estride", "3")),
        })
    elif d == "flags":
        cfg.flags[addr] = (_flag(kv, "m", None), _flag(kv, "x", None))
    else:
        raise ValueError(f"unknown directive {d!r}")
