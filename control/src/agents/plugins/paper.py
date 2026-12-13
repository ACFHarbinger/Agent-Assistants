"""``createPaperNote``: a new ``#Paper`` note from a plugin draft.

Plugin text is made inert in the note body so it cannot inject tasks, wikilinks
or HTML. Port of Second-Mind ``plugins.rs`` ``create_paper_note``.
"""

from __future__ import annotations

from dataclasses import dataclass

from src.agents.plugins.permissions import MAX_PAPER_FIELD_CHARS
from src.shared.errors import JobError

PAPER_TEMPLATE = "## Summary\n\n## Key claims\n\n## Limitations\n\n## Notes\n"


@dataclass
class PaperDraft:
    title: str
    citation: str | None = None
    abstract: str | None = None
    source_url: str | None = None


def one_line(text: str) -> str:
    return " ".join(text.split())


def inert_text(text: str) -> str:
    out: list[str] = []
    for ch in one_line(text):
        if ch in "\\[]^#":
            out.append("\\")
            out.append(ch)
        elif ch == "<":
            out.append("&lt;")
        else:
            out.append(ch)
    return "".join(out)


def is_plain_link(url: str) -> bool:
    if not (url.startswith("https://") or url.startswith("http://")):
        return False
    allowed = set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~:/?#&=%+,;@!$'()*")
    return all(c in allowed for c in url)


def paper_body(draft: PaperDraft) -> str:
    body = PAPER_TEMPLATE
    summary = inert_text(draft.abstract) if draft.abstract else ""
    if summary:
        body = body.replace("## Summary\n", f"## Summary\n\n{summary}\n", 1)
    if draft.source_url:
        url = one_line(draft.source_url)
        if url:
            body = body.replace("## Notes\n", f"## Notes\n\nSource: <{url}>\n", 1)
    return body


def parse_draft(fields: object) -> PaperDraft:
    if not isinstance(fields, dict):
        raise JobError("draft must be an object")
    title = fields.get("title")
    if not isinstance(title, str) or not title:
        raise JobError("title must be a non-empty string")

    def optional(key: str) -> str | None:
        value = fields.get(key)
        if value is None or value == "":
            return None
        if not isinstance(value, str):
            raise JobError(f"{key} must be a string")
        return value

    return PaperDraft(
        title=title,
        citation=optional("citation"),
        abstract=optional("abstract"),
        source_url=optional("source_url"),
    )


def validate_draft(draft: PaperDraft) -> PaperDraft:
    fields = [draft.title, draft.citation, draft.abstract, draft.source_url]
    if any(text is not None and len(text) > MAX_PAPER_FIELD_CHARS for text in fields):
        raise JobError(f"paper fields may be at most {MAX_PAPER_FIELD_CHARS} characters")
    if draft.source_url is not None and not is_plain_link(draft.source_url):
        raise JobError("the source must be an http(s) link")
    return PaperDraft(
        title=one_line(draft.title),
        citation=one_line(draft.citation) if draft.citation else None,
        abstract=draft.abstract,
        source_url=draft.source_url,
    )
