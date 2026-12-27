#!/usr/bin/env python3
"""Count the style values written as literals in the dashboard's C++ sources.

A screen should take its colours, type sizes, spacing and radii from the theme
(src/core/theme.hpp, src/ui/theme/). This tool lists the places that write them
out instead, so a lane's count can be driven to zero and watched afterwards.

    python3 tools/style_literals.py                  # counts by lane and code
    python3 tools/style_literals.py --files --lane atlas
    python3 tools/style_literals.py --json           # one object per finding

Codes: color-hex ("#rrggbb" in a string), color-rgb (QColor(1, 2, 3), qRgb,
rgb() in a string), color-named (Qt::red), font-size, spacing (margins, spacing
and padding other than 0) and radius. Comments are skipped, and so is a value
that is computed. The theme's own files are not scanned, nor a table of colours that
carry data (OWNERS). --json prints objects
with "code", "filename" and "location", the shape a lint ratchet reads.
It reports and always exits 0; 2 means it could not run.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections import Counter
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path

CODES = ("color-hex", "color-rgb", "color-named", "font-size", "spacing", "radius")
# The files that define the theme: the one place these values belong. And the tables of
# colours that carry data and so are the same in every theme: an agent's, the Atlas's.
OWNERS = ("src/core/theme", "src/core/agent_colors", "src/core/design_tokens", "src/ui/theme/",
          "src/screens/atlas/common/atlas_data_colors")
SUFFIXES = (".cpp", ".hpp", ".h", ".cc", ".hh")

PX = r"(\d+(?:\.\d+)?)px"
HEX = re.compile(r"(?<![0-9A-Za-z_])#(?:[0-9a-fA-F]{8}|[0-9a-fA-F]{6}|[0-9a-fA-F]{3})(?![0-9A-Za-z_])")
PROPERTY = re.compile(r"\b(?:color|background|border|outline|gradient|stop|fill|stroke)[\w-]*\s*:")
IN_STRING = (
    ("color-rgb", re.compile(r"\brgba?\(\s*\d")),
    ("font-size", re.compile(r"\bfont-size\s*:\s*\d+(?:\.\d+)?\s*(?:px|pt)\b")),
    ("spacing", re.compile(r"\b(?:padding|margin)(?:-(?:left|right|top|bottom))?\s*:\s*([^;}]*)")),
    ("radius", re.compile(r"\bborder(?:-(?:top|bottom)-(?:left|right))?-radius\s*:\s*([^;}]*)")),
)
NUMBER = r"\d+(?:\.\d+)?"
IN_CODE = (
    ("color-rgb", re.compile(r"\bQColor\s*(?:\w+\s*)?[({]\s*(?:0[xX][0-9a-fA-F]+|\d+\s*,\s*\d+\s*,\s*\d+)")),
    ("color-rgb", re.compile(r"\bqRgba?\s*\(\s*\d")),
    ("color-rgb", re.compile(r"\bQColor::from(?:Rgba?|Hsv|Hsl|Cmyk)F?\s*\(\s*[\d.]")),
    ("color-named", re.compile(r"\bQt::(?:white|black|red|green|blue|cyan|magenta|yellow|gray|lightGray|"
                               r"dark(?:Red|Green|Blue|Cyan|Magenta|Yellow|Gray))\b")),
    ("font-size", re.compile(rf"\bset(?:PointSizeF?|PixelSize)\s*\(\s*{NUMBER}\s*\)")),
    ("spacing", re.compile(rf"\bsetContentsMargins\s*\(\s*({NUMBER}\s*(?:,\s*{NUMBER}\s*){{3}})\)")),
    ("spacing", re.compile(rf"\bset(?:Spacing|HorizontalSpacing|VerticalSpacing|Margin)\s*\(\s*({NUMBER})\s*\)")),
)


@dataclass(frozen=True)
class Finding:
    code: str
    row: int
    column: int
    text: str
    filename: str = ""


def split(text: str) -> tuple[str, list[tuple[int, str]]]:
    """The code with comments and string contents blanked, and each string as (offset, contents)."""
    code, strings, at, size = list(text), [], 0, len(text)

    def blank(start: int, end: int) -> None:
        for k in range(start, min(end, size)):
            if code[k] != "\n":
                code[k] = " "

    while at < size:
        ch, two = text[at], text[at:at + 2]
        if two == "//":
            end = text.find("\n", at)
            end = size if end < 0 else end
            blank(at, end)
            at = end
        elif two == "/*":
            end = text.find("*/", at + 2)
            end = size if end < 0 else end + 2
            blank(at, end)
            at = end
        elif ch == '"':
            raw = re.search(r'R$', text[max(0, at - 1):at]) and re.match(r'"([^()\\\s]{0,16})\(', text[at:])
            if raw:
                start = at + len(raw.group(0))
                end = text.find(")" + raw.group(1) + '"', start)
                end = size if end < 0 else end
                close = end + len(raw.group(1)) + 2
            else:
                start = end = at + 1
                while end < size and text[end] not in '"\n':
                    end += 2 if text[end] == "\\" else 1
                close = end + 1
            strings.append((start, text[start:end]))
            blank(start, end)
            at = close
        elif ch == "'":
            end = at + 1
            while end < size and text[end] not in "'\n":
                end += 2 if text[end] == "\\" else 1
            blank(at + 1, end)
            at = end + 1
        else:
            at += 1
    return "".join(code), strings


def nonzero(value: str, unit: str = "") -> bool:
    return any(float(n) > 0 for n in re.findall(rf"({NUMBER}){unit}", value))


def scan_text(text: str) -> list[Finding]:
    code, strings = split(text)
    hits: list[tuple[int, str, str]] = []
    for offset, body in strings:
        for match in HEX.finditer(body):
            before = body[:match.start()].rstrip()
            # "#544" in a sentence is an issue number; "#fff" alone or in a colour property is a colour.
            if len(match.group(0)) > 4 or not before or before[-1] in ":='\"(," or PROPERTY.search(
                    re.split(r"[;{]", before)[-1]):
                hits.append((offset + match.start(), "color-hex", match.group(0)))
        for name, pattern in IN_STRING:
            for match in pattern.finditer(body):
                if name in ("spacing", "radius") and not nonzero(match.group(1), "px"):
                    continue
                hits.append((offset + match.start(), name, match.group(0).strip()))
    for name, pattern in IN_CODE:
        for match in pattern.finditer(code):
            if name == "spacing" and not nonzero(match.group(1)):
                continue
            hits.append((match.start(), name, match.group(0)))
    out = []
    for offset, name, what in sorted(hits):
        row = text.count("\n", 0, offset) + 1
        out.append(Finding(name, row, offset - (text.rfind("\n", 0, offset) + 1) + 1, what))
    return out


def lane_of(filename: str) -> str:
    parts = filename.split("/")
    return parts[2] if len(parts) > 3 and parts[1] == "screens" else parts[1]


def scan_tree(root: Path) -> Iterator[Finding]:
    for path in sorted((root / "src").rglob("*")):
        name = path.relative_to(root).as_posix()
        if path.suffix not in SUFFIXES or not path.is_file() or name.startswith(OWNERS):
            continue
        for hit in scan_text(path.read_text(encoding="utf-8", errors="replace")):
            yield Finding(hit.code, hit.row, hit.column, hit.text, name)


def table(rows: dict[str, Counter[str]], label: str) -> str:
    width = max([len(label), 5, *map(len, rows)])
    lines = [f"{label:<{width}}  " + "  ".join(f"{c:>11}" for c in (*CODES, "total"))]
    total: Counter[str] = Counter()
    for name, counts in sorted(rows.items(), key=lambda kv: (-sum(kv[1].values()), kv[0])):
        total.update(counts)
        lines.append(f"{name:<{width}}  " + "  ".join(f"{n:>11}" for n in (*[counts[c] for c in CODES],
                                                                             sum(counts.values()))))
    lines.append(f"{'total':<{width}}  " + "  ".join(f"{n:>11}" for n in (*[total[c] for c in CODES],
                                                                           sum(total.values()))))
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1],
                        help="the dashboard folder (holds src/)")
    parser.add_argument("--json", action="store_true", help="one object per finding")
    parser.add_argument("--files", action="store_true", help="count by file instead of by lane")
    parser.add_argument("--lane", action="append", default=[], help="only this lane (repeatable)")
    parser.add_argument("--code", action="append", default=[], choices=CODES, help="only this code (repeatable)")
    args = parser.parse_args(argv)
    if not (args.root / "src").is_dir():
        print(f"style-literals: no src folder in {args.root}", file=sys.stderr)
        return 2
    hits = [f for f in scan_tree(args.root)
            if (not args.lane or lane_of(f.filename) in args.lane) and (not args.code or f.code in args.code)]
    if args.json:
        print(json.dumps([{"code": f.code, "filename": f.filename, "message": f.text,
                           "location": {"row": f.row, "column": f.column}} for f in hits], indent=1))
        return 0
    rows: dict[str, Counter[str]] = {}
    for f in hits:
        rows.setdefault(f.filename if args.files else lane_of(f.filename), Counter())[f.code] += 1
    print(table(rows, "file" if args.files else "lane"))
    print(f"{len(hits)} literals in {len({f.filename for f in hits})} files")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
