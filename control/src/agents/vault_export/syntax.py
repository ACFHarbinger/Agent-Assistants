"""Vault Markdown syntax other tools do not know: wikilinks, embeds, anchors, callouts.

Port of Second-Mind ``frontend/src-tauri/src/export/syntax.rs``. Fenced code and
inline code are left alone. ``valid_slug`` / ``split_star`` are copied from
``vault/anchors.rs`` so this lane does not import the vault module.
"""

from __future__ import annotations

from collections.abc import Callable, Iterator
from dataclasses import dataclass

STAR = "\u2605"


def valid_slug(slug: str) -> bool:
    if not slug:
        return False
    first, rest = slug[0], slug[1:]
    return first.isalnum() and first.isascii() and all(ch.isalnum() or ch == "-" for ch in rest) and all(
        ch.isascii() for ch in rest
    )


def split_star(text: str) -> tuple[str, bool]:
    trimmed = text.rstrip()
    if trimmed.endswith(STAR):
        rest = trimmed[: -len(STAR)]
        if not rest or rest[-1].isspace():
            return rest.rstrip(), True
    return text, False


@dataclass(frozen=True)
class WikiLink:
    embed: bool
    target: str
    heading: str | None
    block: str | None
    alias: str | None
    source: str

    def label(self) -> str:
        if self.alias is not None:
            return self.alias
        label = self.target
        if self.heading:
            if label:
                label += " > "
            label += self.heading
        if not label and self.block:
            label = f"^{self.block}"
        return label


@dataclass(frozen=True)
class Image:
    alt: str
    url: str
    source: str


@dataclass(frozen=True)
class Inline:
    wiki: WikiLink | None = None
    image: Image | None = None


class Fence:
    """Tracks fenced code blocks line by line."""

    def __init__(self) -> None:
        self.open: tuple[str, int] | None = None

    def code_line(self, line: str) -> bool:
        indent = len(line) - len(line.lstrip(" "))
        rest = line[indent:]
        marker = rest[0] if rest else ""
        run = 0
        if marker in ("`", "~") and indent <= 3:
            run = len(rest) - len(rest.lstrip(marker))
        if self.open is not None:
            ch, length = self.open
            if marker == ch and run >= length and rest[run:].strip() == "":
                self.open = None
            return True
        if run >= 3:
            self.open = (marker, run)
            return True
        return False

    def is_open(self) -> bool:
        return self.open is not None

    def closer(self) -> str | None:
        if self.open is None:
            return None
        ch, length = self.open
        return ch * length


def lines_keep_ends(text: str) -> Iterator[str]:
    if not text:
        return
    start = 0
    while start < len(text):
        end = text.find("\n", start)
        if end == -1:
            yield text[start:]
            return
        yield text[start : end + 1]
        start = end + 1


def rewrite_inlines(body: str, render: Callable[[Inline], str]) -> str:
    out: list[str] = []
    fence = Fence()
    for line in lines_keep_ends(body):
        if fence.code_line(line.rstrip("\r\n")):
            out.append(line)
            continue
        out.append(_rewrite_line(line, render))
    return "".join(out)


def _rewrite_line(line: str, render: Callable[[Inline], str]) -> str:
    index = 0
    copied = 0
    pieces: list[str] = []
    while index < len(line):
        ch = line[index]
        if ch == "\\":
            index += 2
            continue
        if ch == "`":
            run = 0
            while index + run < len(line) and line[index + run] == "`":
                run += 1
            fence = line[index : index + run]
            end = line.find(fence, index + run)
            index = index + run + (end - (index + run)) + run if end != -1 else index + run
            continue
        if ch in ("[", "!"):
            found = _inline_at(line, index)
            if found is not None:
                inline, length = found
                pieces.append(line[copied:index])
                pieces.append(render(inline))
                index += length
                copied = index
                continue
        index += 1
    pieces.append(line[copied:])
    return "".join(pieces)


def _inline_at(line: str, index: int) -> tuple[Inline, int] | None:
    rest = line[index:]
    if rest.startswith("![["):
        embed, open_ = True, 3
    elif rest.startswith("[["):
        embed, open_ = False, 2
    elif rest.startswith("!["):
        return _image_at(rest)
    else:
        return None
    end = rest[open_:].find("]]")
    if end == -1:
        return None
    inner = rest[open_ : open_ + end]
    if "\n" in inner or "[" in inner:
        return None
    length = open_ + end + 2
    return Inline(wiki=_parse_wikilink(inner, embed, rest[:length])), length


def _parse_wikilink(inner: str, embed: bool, source: str) -> WikiLink:
    if "|" in inner:
        reference, alias_raw = inner.split("|", 1)
        alias = alias_raw.strip()
    else:
        reference, alias = inner, None
    if "#" in reference:
        target, fragment_raw = reference.split("#", 1)
        fragment = fragment_raw.strip()
    else:
        target, fragment = reference, None
    heading = block = None
    if fragment is not None:
        if fragment.startswith("^"):
            block = fragment[1:]
        else:
            heading = fragment
    return WikiLink(
        embed=embed,
        target=target.strip(),
        heading=heading or None,
        block=block or None,
        alias=alias if alias else None,
        source=source,
    )


def _image_at(rest: str) -> tuple[Inline, int] | None:
    close = rest.find("]", 2)
    if close == -1:
        return None
    alt = rest[2:close]
    if "[" in alt or not rest[close + 1 :].startswith("("):
        return None
    start = close + 2
    if rest[start:].startswith("<"):
        end = rest.find(">", start + 1)
        if end == -1 or not rest[end + 1 :].startswith(")"):
            return None
        url = rest[start + 1 : end]
        length = end + 2
    else:
        end = rest.find(")", start)
        if end == -1:
            return None
        target = rest[start:end].split()[0] if rest[start:end].split() else ""
        url = target
        length = end + 1
    return Inline(image=Image(alt=alt, url=url, source=rest[:length])), length


def split_frontmatter(raw: str) -> tuple[str, str]:
    prefix = None
    if raw.startswith("---\n"):
        prefix = "---\n"
    elif raw.startswith("---\r\n"):
        prefix = "---\r\n"
    if prefix is None:
        return "", raw
    rest = raw[len(prefix) :]
    offset = len(raw) - len(rest)
    for line in lines_keep_ends(rest):
        offset += len(line)
        trimmed = line.rstrip("\r\n")
        if trimmed in ("---", "..."):
            return raw[:offset], raw[offset:]
    return "", raw


def block_anchor(line: str) -> tuple[str, str] | None:
    trimmed = line.rstrip()
    caret = trimmed.rfind("^")
    if caret == -1:
        return None
    slug = trimmed[caret + 1 :]
    if not valid_slug(slug):
        return None
    before = trimmed[:caret]
    if not before or before.endswith(" ") or before.endswith("\t"):
        return split_star(before)[0].rstrip(), slug
    return None


def callout(line: str) -> tuple[str, str, str] | None:
    quote_end = line.find(">")
    if quote_end == -1:
        return None
    if line[:quote_end].strip():
        return None
    prefix = line[: quote_end + 1]
    rest = line[quote_end + 1 :].lstrip()
    if not rest.startswith("[!"):
        return None
    rest = rest[2:]
    close = rest.find("]")
    if close == -1:
        return None
    kind = rest[:close]
    if not kind or not all(c.isalnum() or c == "-" for c in kind):
        return None
    title = rest[close + 1 :].lstrip("+-").strip()
    return prefix, kind, title
