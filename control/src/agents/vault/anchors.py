"""Obsidian block ids (``^slug``) and the Markdown star that marks a recall card.

Port of Second-Mind ``frontend/src-tauri/src/vault/anchors.rs``. The file is the
identity; the knowledge store only indexes the current slugs.
"""

from __future__ import annotations

from dataclasses import dataclass

from src.agents.knowledge.types import IndexedAnchor
from src.agents.vault.markdown import wikilink_ranges

STAR = "\u2605"


@dataclass(frozen=True)
class AnchorRef:
    target: str
    slug: str


def valid_slug(slug: str) -> bool:
    if not slug:
        return False
    first, rest = slug[0], slug[1:]
    return first.isalnum() and first.isascii() and all(ch.isalnum() or ch == "-" for ch in rest)


def split_star(text: str) -> tuple[str, bool]:
    trimmed = text.rstrip()
    if trimmed.endswith(STAR):
        rest = trimmed[: -len(STAR)]
        if not rest or rest[-1].isspace():
            return rest.rstrip(), True
    return text, False


def parse(body: str) -> list[IndexedAnchor]:
    return [block.hit for block in blocks(body)]


def block_links(body: str) -> list[tuple[str, str]]:
    return [(ref.target, ref.slug) for ref in references(body)]


def references(body: str) -> list[AnchorRef]:
    refs: list[AnchorRef] = []
    for span in wikilink_ranges(body):
        if span.start > 0 and body[span.start - 1] == "!":
            continue
        if span.anchor and valid_slug(span.anchor):
            refs.append(AnchorRef(span.target, span.anchor))
    return refs


@dataclass
class AnchoredBlock:
    hit: IndexedAnchor
    text: str


def blocks(body: str) -> list[AnchoredBlock]:
    start = _content_start(body)
    lines = _line_spans(body[start:], start)
    groups: list[list[tuple[int, str]]] = []
    current: list[tuple[int, str]] = []
    for offset, line in lines:
        if not line.strip():
            if current:
                groups.append(current)
                current = []
            continue
        if _lone_slug(line) is not None:
            if current and _caret_of(current) is None:
                current.append((offset, line))
            continue
        current.append((offset, line))
    if current:
        groups.append(current)

    seen: list[str] = []
    anchors: list[AnchoredBlock] = []
    for group in groups:
        found = _caret_of(group)
        if found is None:
            continue
        slug, byte, starred = found
        if slug in seen:
            continue
        seen.append(slug)
        text = _text_of(group, slug)
        anchors.append(
            AnchoredBlock(
                hit=IndexedAnchor(
                    slug=slug,
                    kind=_block_kind(group),
                    excerpt=text[:80],
                    starred=starred,
                    offset=_utf16_offset(body, byte),
                    text=text,
                ),
                text=text,
            )
        )
    return anchors


def collapse_whitespace(text: str) -> str:
    return " ".join(text.split())


def _content_start(body: str) -> int:
    if body.startswith("---\n"):
        mark, rest = 4, body[4:]
    elif body.startswith("---\r\n"):
        mark, rest = 5, body[5:]
    else:
        return 0
    index = rest.find("\n---\n")
    if index >= 0:
        return mark + index + len("\n---\n")
    index = rest.find("\n---\r\n")
    if index >= 0:
        return mark + index + len("\n---\r\n")
    return 0


def _line_spans(text: str, base: int) -> list[tuple[int, str]]:
    lines: list[tuple[int, str]] = []
    start = 0
    for index, ch in enumerate(text):
        if ch == "\n":
            raw = text[start:index]
            line = raw[:-1] if raw.endswith("\r") else raw
            lines.append((base + start, line))
            start = index + 1
    if start <= len(text):
        if start < len(text) or (text and not text.endswith("\n")):
            raw = text[start:]
            line = raw[:-1] if raw.endswith("\r") else raw
            lines.append((base + start, line))
    return lines


def _lone_slug(line: str) -> str | None:
    found = _lone_slug_starred(line)
    return None if found is None else found[0]


def _lone_slug_starred(line: str) -> tuple[str, bool] | None:
    trimmed = line.strip()
    if trimmed != line.lstrip():
        return None
    starred = False
    rest = trimmed
    if rest.startswith(STAR) and len(rest) > 1 and rest[1].isspace():
        rest = rest[1:].lstrip()
        starred = True
    if not rest.startswith("^"):
        return None
    slug = rest[1:]
    return (slug, starred) if valid_slug(slug) else None


def _caret_of(lines: list[tuple[int, str]]) -> tuple[str, int, bool] | None:
    if not lines:
        return None
    offset, line = lines[-1]
    lone = _lone_slug_starred(line)
    if lone is not None:
        slug, starred = lone
        caret = line.find("^")
        if caret < 0:
            return None
        return slug, caret + offset, starred
    trimmed = line.rstrip()
    split = trimmed.rsplit(" ^", 1)
    if len(split) != 2 or not valid_slug(split[1]):
        return None
    caret = line.rfind("^")
    if caret < 0:
        return None
    return split[1], offset + caret, split_star(split[0])[1]


def _block_kind(lines: list[tuple[int, str]]) -> str:
    text = "\n".join(line for _, line in lines if _lone_slug(line) is None)
    first = text.lstrip().split("\n", 1)[0] if text.strip() else ""
    first = first.lstrip()
    if first.startswith("```") or first.startswith("~~~"):
        return "code"
    if "$$" in text:
        return "equation"
    flat = text.strip()
    if flat.startswith("$") and flat.endswith("$") and len(flat) > 1:
        return "equation"
    return "paragraph"


def _text_of(lines: list[tuple[int, str]], slug: str) -> str:
    parts: list[str] = []
    marker = f" ^{slug}"
    for _, line in lines:
        if _lone_slug(line) is not None:
            continue
        trimmed = line.rstrip()
        if trimmed.endswith(marker):
            visible = split_star(trimmed[: -len(marker)])[0]
        else:
            visible = line
        if visible.strip():
            parts.append(visible.strip())
    return collapse_whitespace(" ".join(parts))


def _utf16_offset(text: str, byte: int) -> int:
    """Rust stored UTF-16 offsets for the editor; Python indexes by Unicode code points."""
    return len(text[:byte])
