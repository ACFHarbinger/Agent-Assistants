"""Wiki links, hashtags, and ``$...$`` / ``$$...$$`` math spans.

Mirrors Second-Mind ``frontend/src/editor/markdown.ts`` and the KaTeX dollar
rules in ``frontend/src/editor/latex.ts`` so the control service and the Qt
editor agree on ranges.
"""

from __future__ import annotations

from dataclasses import dataclass

DOLLAR = 36
BACKSLASH = 92


@dataclass(frozen=True)
class WikiRange:
    start: int
    end: int
    target: str
    anchor: str | None = None


@dataclass(frozen=True)
class TagRange:
    start: int
    end: int
    tag: str


@dataclass(frozen=True)
class MathSpan:
    start: int
    end: int
    kind: str  # inline | display
    tex: str


def wikilink_ranges(body: str) -> list[WikiRange]:
    """``[[WikiLink]]``, ``[[Note#^slug]]``, ``[[Note|alias]]``. Headings are not anchors."""
    found: list[WikiRange] = []
    i = 0
    length = len(body)
    while i + 1 < length:
        if body[i] == "[" and body[i + 1] == "[":
            end = body.find("]]", i + 2)
            if end < 0:
                i += 1
                continue
            inner = body[i + 2 : end]
            target = inner.split("|", 1)[0]
            anchor = None
            if "#^" in target:
                title, slug = target.split("#^", 1)
                target = title.strip()
                slug = slug.strip()
                if slug:
                    anchor = slug
            else:
                target = target.split("#", 1)[0].strip()
            if target:
                found.append(WikiRange(i, end + 2, target, anchor))
            i = end + 2
            continue
        i += 1
    return found


def wikilink_targets(body: str) -> list[str]:
    return [span.target for span in wikilink_ranges(body)]


def hashtag_ranges(body: str) -> list[TagRange]:
    """``#Tag`` tokens outside wikilinks. ``#task`` is included; promotion is another lane."""
    masked = _blank_double_brackets(body)
    found: list[TagRange] = []
    i = 0
    length = len(masked)
    while i < length:
        if masked[i] == "#" and (i == 0 or not _word_char(masked[i - 1])):
            j = i + 1
            if j < length and masked[j].isalpha():
                j += 1
                while j < length and (masked[j].isalnum() or masked[j] in "_-"):
                    j += 1
                if j > i + 1:
                    found.append(TagRange(i, j, body[i + 1 : j]))
                    i = j
                    continue
        i += 1
    return found


def hashtags(body: str) -> list[str]:
    return [span.tag for span in hashtag_ranges(body)]


def math_spans(body: str) -> list[MathSpan]:
    """Closed ``$...$`` (one line, not currency) and ``$$...$$`` display math."""
    found: list[MathSpan] = []
    i = 0
    length = len(body)
    while i < length:
        if body[i] != "$":
            i += 1
            continue
        if i > 0 and ord(body[i - 1]) == BACKSLASH:
            i += 1
            continue
        display = i + 1 < length and body[i + 1] == "$"
        if display:
            close = _find_closer(body, i + 2, display=True)
            if close < 0:
                i += 1
                continue
            tex = body[i + 2 : close]
            if tex.strip():
                found.append(MathSpan(i, close + 2, "display", tex))
                i = close + 2
                continue
            i += 1
            continue
        if i + 1 >= length:
            break
        after = body[i + 1]
        if after in " \t\n":
            i += 1
            continue
        close = _find_closer(body, i + 1, display=False)
        if close < 0:
            i += 1
            continue
        if close > 0 and body[close - 1] in " \t":
            i += 1
            continue
        tex = body[i + 1 : close]
        found.append(MathSpan(i, close + 1, "inline", tex))
        i = close + 1
    return found


def _find_closer(body: str, start: int, *, display: bool) -> int:
    i = start
    length = len(body)
    while i < length:
        ch = body[i]
        if ch == "\n" and not display:
            return -1
        if ord(ch) == BACKSLASH:
            i += 2
            continue
        if ch == "$":
            if display:
                if i + 1 < length and body[i + 1] == "$":
                    return i
                i += 1
                continue
            return i
        i += 1
    return -1


def _blank_double_brackets(body: str) -> str:
    """Blank every ``[[...]]`` span, even when the target is empty (``[[#not a tag]]``)."""
    chars = list(body)
    i = 0
    while i + 1 < len(body):
        if body[i] == "[" and body[i + 1] == "[":
            end = body.find("]]", i + 2)
            if end < 0:
                break
            for j in range(i, end + 2):
                chars[j] = " "
            i = end + 2
            continue
        i += 1
    return "".join(chars)


def _word_char(ch: str) -> bool:
    return ch.isalnum() or ch == "_"
