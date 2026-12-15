"""``str::to_lowercase`` with static tables, so every interpreter lowercases as Rust does.

Generated from rustc's core::char (``rustc 1.100.1 (20ddd0171 2026-11-25)``, Unicode 18.0.0) via
tools/unicode/generate.py; tables live in ``lowercase_tables.py``. ``str.lower()`` follows the
interpreter's Unicode version (15.0 on 3.12, 16.0 on 3.14), so it disagrees with Rust and between
interpreters. Capital sigma becomes final ``ς`` when, as in Rust's ``map_uppercase_sigma``, it
follows a cased letter (skipping case-ignorable characters) and no cased letter follows it.
"""

from __future__ import annotations

from bisect import bisect_right

from src.agents.memory.lowercase_tables import _CASED, _IGNORABLE, _LOWER

UNICODE_VERSION = "18.0.0"


def _in(table: tuple[int, ...], c: str) -> bool:
    index = bisect_right(table[0::2], ord(c)) - 1
    return index >= 0 and ord(c) <= table[1::2][index]


def _cased_after_ignorable(chars) -> bool:
    for c in chars:
        if not _in(_IGNORABLE, c):
            return _in(_CASED, c)
    return False


def to_lowercase(text: str) -> str:
    """``str::to_lowercase``."""
    out = []
    for index, c in enumerate(text):
        if c == "\u03a3":
            final = (_cased_after_ignorable(reversed(text[:index]))
                     and not _cased_after_ignorable(text[index + 1:]))
            out.append("\u03c2" if final else "\u03c3")
        else:
            out.append(_LOWER.get(ord(c), c))
    return "".join(out)
