#!/usr/bin/env python3
"""Build PROGRESS.md (and the README summary) from progress/<region>.json.

The JSON files are written by ``python3 -m tools.disasm <region>``.

Percentages
-----------
classified  share of ROM bytes whose role is known (code, pointer table,
            declared data, or end-of-bank padding).
named       share of routines whose label is a real name rather than an
            auto-generated CODE_xxxxxx.
overall     the mean of the two.  This is the headline number.
"""

import glob
import json
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REGIONS = ["usa", "eur"]
BAR = 30


def bar(pct):
    filled = int(round(pct / 100 * BAR))
    return "`" + "█" * filled + "░" * (BAR - filled) + "`"


def module_of_banks(region):
    mods = {}
    for path in sorted(glob.glob(os.path.join(ROOT, "config", region, "*.cfg"))):
        for line in open(path, encoding="utf-8"):
            m = re.match(r"\s*region\s+([0-9A-Fa-f]{2}):8000\s+\S+\s+(.*?)\s+-\s+bank", line)
            if m:
                mods[int(m.group(1), 16)] = m.group(2)
    return mods


def module_table(stats, mods):
    groups = {}
    for b in stats["banks"]:
        bank = int(b["bank"], 16)
        name = mods.get(bank, "Shell (bank $00)" if bank == 0 else "Data banks (unassigned)")
        g = groups.setdefault(name, {"banks": [], "total": 0, "unknown": 0, "code": 0,
                                     "routines": 0, "named": 0})
        g["routines"] += b.get("routines", 0)
        g["named"] += b.get("named", 0)
        g["banks"].append(bank)
        g["total"] += sum(b[k] for k in ("unknown", "code", "table", "data", "padding", "probable"))
        g["unknown"] += b["unknown"] + b["probable"]
        g["code"] += b["code"]
    rows = ["| Part | Banks | Code bytes | Classified | Named routines |", "|---|---|---:|---:|---:|"]
    for name, g in groups.items():
        pct = 100.0 * (g["total"] - g["unknown"]) / g["total"]
        banks = g["banks"]
        span = ", ".join(f"${b:02X}" for b in banks) if len(banks) <= 4 else \
            f"{len(banks)} banks"
        npct = 100.0 * g["named"] / g["routines"] if g["routines"] else 0.0
        named = f"{g['named']}/{g['routines']} ({npct:.1f}%)" if g["routines"] else "-"
        rows.append(f"| {name} | {span} | {g['code']:,} | {pct:5.1f}% {bar(pct)} | {named} |")
    return "\n".join(rows)


def bank_table(stats):
    rows = ["| Bank | Code | Tables | Data | Padding | Probable data | Unknown | Classified |",
            "|---|---:|---:|---:|---:|---:|---:|---:|"]
    for b in stats["banks"]:
        total = sum(b[k] for k in ("unknown", "code", "table", "data", "padding", "probable"))
        pct = 100.0 * (total - b["unknown"] - b["probable"]) / total
        rows.append(f"| ${b['bank']} | {b['code']} | {b['table']} | {b['data']} | "
                    f"{b['padding']} | {b['probable']} | {b['unknown']} | {pct:5.1f}% |")
    return "\n".join(rows)


KIND_NAMES = {"gfx": "Graphics (DMA'd to VRAM)", "spc": "SPC700 upload streams (sound engine / music)",
              "bin": "Copied to WRAM", "palette": "Palettes (DMA'd to CGRAM)",
              "ptrtable": "Pointer tables", "oam": "OAM data", "data": "Other data"}


def kinds_table(stats):
    rows = ["| Kind | Bytes |", "|---|---:|"]
    for k, v in sorted(stats.get("data_kinds", {}).items(), key=lambda kv: -kv[1]):
        rows.append(f"| {KIND_NAMES.get(k, k)} | {v:,} |")
    return "\n".join(rows)


def sound_section():
    """The sound CPU's programs and music (tools/disasm/spc.py), shared by both regions."""
    path = os.path.join(ROOT, "progress", "sound.json")
    if not os.path.exists(path):
        return []
    d = json.load(open(path))
    t = {k: sum(x[k] for x in d.values()) for k in next(iter(d.values())) if k != "about"}
    rows = ["| Source | Bytes | Code | Samples | Songs | Effects | Not decoded |", "|---|---:|---:|---:|---:|---:|---:|"]
    for n, x in d.items():
        rows.append(f"| [`{n}.asm`](src/spc/{n}.asm) | {x['bytes']:,} | {x['code']:,} | {x['samples']} | "
                    f"{x['songs']} | {x['effects']} | {x['unknown']} |")
    return ["## Sound programs (both versions)", "",
            f"{100 * (t['bytes'] - t['unknown']) / t['bytes']:.2f}% decoded: {t['bytes']:,} bytes sent to the sound CPU, "
            f"of which {t['code']:,} are SPC700 code and {t['sample_bytes']:,} samples. "
            f"{t['names']:,} names from `config/spc/`, {t['names_by_rule']:,} by rule. "
            "See [docs/sound.md](docs/sound.md).", "", *rows, ""]


def summary_line(region, s):
    p = s["percent"]
    return (f"| {region.upper()} | **{p['overall']:.2f}%** {bar(p['overall'])} | "
            f"{p['classified']:.2f}% | {p['named']:.2f}% "
            f"({s['routines']['named']}/{s['routines']['total']}; "
            f"{s['routines'].get('derived', 0)} derived) |")


def main():
    stats = {}
    for r in REGIONS:
        path = os.path.join(ROOT, "progress", f"{r}.json")
        if os.path.exists(path):
            stats[r] = json.load(open(path))
    if not stats:
        raise SystemExit("no progress/*.json yet; run `make disasm`")

    summary = ["| ROM | Overall | Classified bytes | Named routines |", "|---|---|---:|---:|"]
    summary += [summary_line(r, s) for r, s in stats.items()]
    summary = "\n".join(summary)

    out = ["# Progress", "",
           "Generated by `tools/progress.py` (run `make disasm` or `make progress`).", "",
           summary, "",
           "* **Classified**: ROM bytes whose role is known - traced code, pointer tables, "
           "data whose start *and* size are known from the code (DMA setups, loader calls, "
           "SPC upload streams) or declared in `config/`, and padding (end-of-bank `$FF` runs, and any run of 256+ identical `$00`/`$FF` bytes that no code or data reference covers). "
           "Data whose start is referenced but whose size is not yet known is reported as "
           "*probable data* and not counted.",
           "* **Named**: routines (call / jump / table targets) with a real name instead of "
           "`CODE_xxxxxx`. *Derived* names follow mechanically from another name: entry "
           "`NN` of a named jump table (`tablenames`), or a thin wrapper around a named "
           "routine (`_Long` / `_Near`). They are counted, and shown separately.",
           "* **Labels**: every other label (a branch target inside a routine, a data table) is named too, "
           "mostly by the rules in [docs/naming.md](docs/naming.md#names-by-rule) rather than by hand. "
           "The totals below keep the two apart; these names do not count toward the percentages.",
           "* **Overall** = (classified + named) / 2.", ""]
    out += sound_section()
    for r, s in stats.items():
        mods = module_of_banks(r)
        b = s["bytes"]
        out += [f"## {r.upper()}", "",
                f"{s['total']:,} bytes: {b['code']:,} code, {b['table']:,} pointer tables, "
                f"{b['data']:,} data, {b['padding']:,} padding, "
                f"{b['probable']:,} probable data (start known, size not), "
                f"{b['unknown']:,} not yet classified.  "
                f"{s['labels']['named']:,} of {s['labels']['total']:,} labels named "
                f"({s['labels']['named'] - s['labels']['by_rule']:,} from the config files and tables, "
                f"{s['labels']['by_rule']:,} by rule); "
                f"{s['unused_entries']} unused-content entries documented.", "",
                "Least certain parts of that total: "
                f"{s['weak']['tail']:,} bytes lie right after a table the game reads, with no reader of their own found "
                f"(`kind=tail`), and {s['weak']['unreferenced']:,} bytes are listed as unused because nothing was found that refers to them. "
                "The evidence for each piece is in `config/`.", "",
                "### Located data by kind", "", kinds_table(s), "",
                "### By module", "", module_table(s, mods), "",
                "<details><summary>By bank</summary>", "", bank_table(s), "", "</details>", ""]
    with open(os.path.join(ROOT, "PROGRESS.md"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(out))

    readme = os.path.join(ROOT, "README.md")
    if os.path.exists(readme):
        text = open(readme, encoding="utf-8").read()
        new = re.sub(r"(<!-- progress:start -->\n).*?(\n<!-- progress:end -->)",
                     lambda m: m.group(1) + summary + m.group(2), text, flags=re.S)
        if new != text:
            open(readme, "w", encoding="utf-8").write(new)
    for r, s in stats.items():
        print(f"{r}: overall {s['percent']['overall']:.2f}%")


if __name__ == "__main__":
    main()
