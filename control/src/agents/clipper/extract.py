"""HTML → markdown for a web clip. Port of Second-Mind ``vault/clip.rs``."""

from __future__ import annotations

from dataclasses import dataclass

from src.shared.errors import JobError

TAG = "WebClip"
DIRECTORY = "clips"
MAX_HTML_BYTES = 1_500_000
MIN_REGION_CHARS = 40
MAX_TITLE_CHARS = 300


@dataclass
class ClipRequest:
    url: str
    title: str
    html: str
    truncated: bool = False
    captured_at: str = ""


@dataclass
class ClipOutcome:
    title: str
    markdown: str
    warnings: list[str]
    path: str | None = None
    id: str | None = None

    def to_json(self) -> dict:
        return {
            "title": self.title,
            "markdown": self.markdown,
            "warnings": list(self.warnings),
            "path": self.path,
            "id": self.id,
        }


@dataclass
class Prepared:
    title: str
    url: str
    markdown: str
    warnings: list[str]
    captured_at: str


@dataclass
class Tag:
    closing: bool
    name: str
    end: int


def preview_clip(request: ClipRequest) -> ClipOutcome:
    prepared = prepare(request)
    return outcome_from(prepared, None, None)


def prepare(request: ClipRequest) -> Prepared:
    url = request.url.strip()
    if not valid_url(url):
        raise JobError("url must be an http or https address")
    if not valid_date(request.captured_at):
        raise JobError("capture date must be YYYY-MM-DD")
    if len(request.html) > MAX_HTML_BYTES:
        raise JobError("page is too large to clip")
    markdown, warnings = readable(request.html)
    if request.truncated:
        warnings.insert(0, "the page was shortened before it was sent")
    given = one_line(request.title)
    if given:
        title = given
    else:
        from_page = page_title(request.html)
        if not from_page:
            warnings.append("the page had no title")
            title = "Web clip"
        else:
            title = from_page
    return Prepared(
        title=title,
        url=url,
        markdown=markdown,
        warnings=warnings,
        captured_at=request.captured_at,
    )


def outcome_from(prepared: Prepared, path: str | None, note_id: str | None) -> ClipOutcome:
    return ClipOutcome(
        title=prepared.title,
        markdown=note_body(prepared.markdown, prepared.warnings),
        warnings=list(prepared.warnings),
        path=path,
        id=note_id,
    )


def note_body(markdown: str, warnings: list[str]) -> str:
    body = "".join(f"> Clip quality: {warning}\n" for warning in warnings)
    if warnings and markdown:
        body += "\n"
    if not markdown:
        return body if body else "\n"
    body += markdown
    if not markdown.endswith("\n"):
        body += "\n"
    return body


def readable(html: str) -> tuple[str, list[str]]:
    warnings: list[str] = []
    if "<" not in html:
        text = one_line_block(html)
        if not text:
            warnings.append("no readable text could be extracted")
        return text, warnings
    stripped = strip_hidden(html)
    region = choose_region(stripped)
    images = count_images(region)
    if images:
        noun = "image" if images == 1 else "images"
        warnings.append(f"{images} {noun} could not be captured")
    markdown = blocks_to_markdown(region)
    if not markdown:
        warnings.append("no readable text could be extracted")
    return markdown, warnings


def choose_region(html: str) -> str:
    for name in ("article", "main"):
        inner = element_inner(html, name)
        if inner is not None and len(blocks_to_markdown(inner)) >= MIN_REGION_CHARS:
            return inner
    return html


def valid_url(url: str) -> bool:
    if len(url) > 2000 or any(ch.isspace() for ch in url):
        return False
    lower = url.lower()
    rest = None
    if lower.startswith("https://"):
        rest = lower[8:]
    elif lower.startswith("http://"):
        rest = lower[7:]
    else:
        return False
    return bool(rest) and not rest.startswith("/")


def valid_date(value: str) -> bool:
    if len(value) != 10 or value[4] != "-" or value[7] != "-":
        return False
    return all(value[i].isdigit() for i in range(10) if i not in (4, 7))


def parse_tag(html: str, start: int) -> Tag | None:
    if start >= len(html) or html[start] != "<":
        return None
    if html.startswith("<!--", start):
        close = html.find("-->", start + 4)
        if close < 0:
            return None
        return Tag(closing=False, name="", end=close + 3)
    index = start + 1
    if index < len(html) and html[index] == "!":
        gt = html.find(">", index)
        if gt < 0:
            return None
        return Tag(closing=False, name="", end=gt + 1)
    closing = index < len(html) and html[index] == "/"
    if closing:
        index += 1
    name_at = index
    while index < len(html) and html[index].isalnum():
        index += 1
    if index == name_at:
        return None
    name = html[name_at:index].lower()
    quote = None
    while index < len(html):
        byte = html[index]
        if quote is not None:
            if byte == quote:
                quote = None
        elif byte in "\"'":
            quote = byte
        elif byte == ">":
            return Tag(closing=closing, name=name, end=index + 1)
        index += 1
    return None


def find_close(html: str, from_index: int, name: str) -> tuple[int, int] | None:
    index = from_index
    depth = 1
    while index < len(html):
        if html[index] == "<":
            tag = parse_tag(html, index)
            if tag is not None:
                if tag.name == name:
                    if tag.closing:
                        depth -= 1
                        if depth == 0:
                            return index, tag.end
                    else:
                        depth += 1
                index = max(tag.end, index + 1)
                continue
        index += 1
    return None


HIDDEN = {"script", "style", "noscript", "template", "svg", "head", "iframe"}


def strip_hidden(html: str) -> str:
    out: list[str] = []
    index = 0
    while index < len(html):
        if html[index] == "<":
            tag = parse_tag(html, index)
            if tag is not None:
                if not tag.closing and tag.name in HIDDEN:
                    closed = find_close(html, tag.end, tag.name)
                    index = closed[1] if closed else len(html)
                    continue
                out.append(html[index:tag.end])
                index = max(tag.end, index + 1)
                continue
        start = index
        index += 1
        while index < len(html) and html[index] != "<":
            index += 1
        out.append(html[start:index])
    return "".join(out)


def element_inner(html: str, name: str) -> str | None:
    index = 0
    while index < len(html):
        if html[index] == "<":
            tag = parse_tag(html, index)
            if tag is not None:
                if not tag.closing and tag.name == name:
                    closed = find_close(html, tag.end, name)
                    if closed is None:
                        return None
                    return html[tag.end:closed[0]]
                index = max(tag.end, index + 1)
                continue
        index += 1
    return None


def blocks_to_markdown(html: str) -> str:
    out: list[str] = []
    index = 0
    while index < len(html):
        if html[index] == "<":
            tag = parse_tag(html, index)
            if tag is not None:
                if not tag.closing and tag.name in HIDDEN:
                    closed = find_close(html, tag.end, tag.name)
                    index = closed[1] if closed else len(html)
                    continue
                apply_tag(out, tag)
                index = max(tag.end, index + 1)
                continue
        start = index
        index += 1
        while index < len(html) and html[index] != "<":
            index += 1
        push_text(out, html[start:index])
    return tidy("".join(out))


def apply_tag(out: list[str], tag: Tag) -> None:
    if not tag.name:
        return
    if tag.closing:
        if tag.name in {"h1", "h2", "h3", "h4", "h5", "h6", "p", "li", "pre", "blockquote", "tr"}:
            newline(out)
        return
    if tag.name == "h1":
        newline(out)
        out.append("# ")
    elif tag.name == "h2":
        newline(out)
        out.append("## ")
    elif tag.name == "h3":
        newline(out)
        out.append("### ")
    elif tag.name == "h4":
        newline(out)
        out.append("#### ")
    elif tag.name == "h5":
        newline(out)
        out.append("##### ")
    elif tag.name == "h6":
        newline(out)
        out.append("###### ")
    elif tag.name == "li":
        newline(out)
        out.append("- ")
    elif tag.name in {"br", "hr"}:
        newline(out)
    elif tag.name in {
        "p", "div", "blockquote", "pre", "tr", "section", "header", "footer",
        "ul", "ol", "table", "article", "main",
    }:
        newline(out)


def newline(out: list[str]) -> None:
    text = "".join(out)
    if text and not text.endswith("\n"):
        out.append("\n")


def push_text(out: list[str], raw: str) -> None:
    decoded = decode_entities(raw)
    for ch in decoded:
        if ch.isspace():
            current = "".join(out)
            if not current or current[-1].isspace():
                continue
            out.append(" ")
            continue
        out.append(ch)


def tidy(text: str) -> str:
    out: list[str] = []
    newlines = 0
    for ch in text:
        if ch == "\n":
            if newlines < 2:
                out.append("\n")
            newlines = min(newlines + 1, 3)
        else:
            newlines = 0
            out.append(ch)
    return "".join(out).strip()


def one_line_block(raw: str) -> str:
    return tidy(decode_entities(raw).replace("\r", " ").replace("\t", " "))


def one_line(raw: str) -> str:
    return push_limited(decode_entities(raw))


def page_title(html: str) -> str:
    lower = html
    index = 0
    while index + 6 <= len(lower):
        if lower[index:index + 6].lower() == "<title":
            tag = parse_tag(html, index)
            if tag is not None and tag.name == "title":
                closed = find_close(html, tag.end, "title")
                if closed is not None:
                    return one_line(html[tag.end:closed[0]])
        index += 1
    return ""


def push_limited(text: str) -> str:
    out: list[str] = []
    count = 0
    for ch in text:
        if count >= MAX_TITLE_CHARS:
            break
        if ch.isspace():
            if out and out[-1] != " ":
                out.append(" ")
                count += 1
        else:
            out.append(ch)
            count += 1
    return "".join(out).strip()


def count_images(html: str) -> int:
    count = 0
    index = 0
    while index + 4 <= len(html):
        if html[index:index + 4].lower() == "<img":
            count += 1
            index += 4
            continue
        index += 1
    return count


def decode_entities(raw: str) -> str:
    out: list[str] = []
    rest = raw
    while True:
        at = rest.find("&")
        if at < 0:
            out.append(rest)
            break
        out.append(rest[:at])
        rest = rest[at:]
        semi = rest.find(";")
        if 0 <= semi <= 12:
            token = rest[: semi + 1]
            ch = named_entity(token)
            if ch is not None:
                out.append(ch)
                rest = rest[semi + 1 :]
                continue
        out.append("&")
        rest = rest[1:]
    return "".join(out)


def named_entity(token: str) -> str | None:
    named = {
        "&amp;": "&",
        "&lt;": "<",
        "&gt;": ">",
        "&quot;": '"',
        "&apos;": "'",
        "&nbsp;": " ",
    }
    if token in named:
        return named[token]
    if len(token) > 3 and token[:3].lower() == "&#x":
        hex_part = token[3:-1]
        try:
            value = int(hex_part, 16)
        except ValueError:
            return None
        return _chr(value)
    if token.startswith("&#") and token.endswith(";"):
        number = token[2:-1]
        try:
            value = int(number)
        except ValueError:
            return None
        return _chr(value)
    return None


def _chr(value: int) -> str | None:
    if 0 <= value <= 0x10FFFF and not (0xD800 <= value <= 0xDFFF):
        return chr(value)
    return None
