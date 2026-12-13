"""Small YAML subset for Second-Mind note frontmatter.

Keys match ``frontend/src-tauri/src/vault/frontmatter.rs``. Extra Second-Mind
fields are preserved on rewrite so a native port does not strip research,
clip, or relation lists another lane still owns.
"""

from __future__ import annotations

import json
import uuid
from dataclasses import dataclass, field

from src.agents.vault.markdown import wikilink_targets


@dataclass
class Frontmatter:
    id: str
    supertags: list[str] = field(default_factory=list)
    concerns: list[str] = field(default_factory=list)
    might_unblock: list[str] = field(default_factory=list)
    related: list[str] = field(default_factory=list)
    might_unblock_anchors: list[str] = field(default_factory=list)
    outcome: str | None = None
    paper_path: str | None = None
    citation: str | None = None
    data_files: list[str] = field(default_factory=list)
    clip_title: str | None = None
    source_url: str | None = None
    captured_at: str | None = None
    clip_warnings: list[str] | None = None


def wikilinks(body: str) -> list[str]:
    """Targets of ``[[WikiLink]]`` without a heading or alias, as the Rust index stored them."""
    return wikilink_targets(body)


def render(matter: Frontmatter, body: str) -> str:
    extra = ""
    if matter.might_unblock_anchors:
        items = ", ".join(quote_scalar(item) for item in matter.might_unblock_anchors)
        extra += f"might_unblock_anchors: [{items}]\n"
    for key, value in (
        ("outcome", matter.outcome),
        ("paper_path", matter.paper_path),
        ("citation", matter.citation),
    ):
        if value is not None:
            extra += f"{key}: {quote_scalar(value)}\n"
    if matter.data_files:
        items = ", ".join(quote_scalar(item) for item in matter.data_files)
        extra += f"data_files: [{items}]\n"
    if any(v is not None for v in (matter.clip_title, matter.source_url, matter.captured_at, matter.clip_warnings)):
        extra += f"title: {quote_scalar(matter.clip_title or '')}\n"
        extra += f"source_url: {quote_scalar(matter.source_url or '')}\n"
        extra += f"captured_at: {quote_scalar(matter.captured_at or '')}\n"
        if matter.clip_warnings:
            items = ", ".join(quote_scalar(item) for item in matter.clip_warnings)
            extra += f"clip_warnings: [{items}]\n"
    tags = ", ".join(quote_scalar(tag) for tag in matter.supertags)
    return (
        f"---\nid: {matter.id}\n"
        f"supertags: [{tags}]\n"
        f"concerns: [{_join_ids(matter.concerns)}]\n"
        f"might_unblock: [{_join_ids(matter.might_unblock)}]\n"
        f"related: [{_join_ids(matter.related)}]\n"
        f"{extra}---\n{body}"
    )


def parse(raw: str) -> tuple[Frontmatter, str]:
    rest = _strip_open(raw)
    if rest is None:
        raise ValueError("missing frontmatter")
    split = rest.split("\n---\n", 1)
    if len(split) != 2:
        split = rest.split("\n---\r\n", 1)
    if len(split) != 2:
        raise ValueError("frontmatter is not closed")
    head, body = split
    note_id = None
    matter = Frontmatter(id="")
    for line in head.splitlines():
        line = line.strip()
        if not line:
            continue
        if ":" not in line:
            raise ValueError(f"bad frontmatter line `{line}`")
        key, value = line.split(":", 1)
        key = key.strip()
        items = lambda: list_items(value.strip())  # noqa: E731
        if key == "id":
            try:
                note_id = str(uuid.UUID(value.strip()))
            except ValueError as exc:
                raise ValueError(f"frontmatter id `{value}` is not a uuid") from exc
        elif key == "supertags":
            matter.supertags = items()
        elif key == "concerns":
            matter.concerns = _uuids(items())
        elif key == "might_unblock":
            matter.might_unblock = _uuids(items())
        elif key == "related":
            matter.related = _uuids(items())
        elif key == "might_unblock_anchors":
            matter.might_unblock_anchors = items()
        elif key == "outcome":
            matter.outcome = scalar(value)
        elif key == "paper_path":
            matter.paper_path = scalar(value)
        elif key == "citation":
            matter.citation = scalar(value)
        elif key == "data_files":
            matter.data_files = items()
        elif key == "title":
            matter.clip_title = scalar(value)
        elif key == "source_url":
            matter.source_url = scalar(value)
        elif key == "captured_at":
            matter.captured_at = scalar(value)
        elif key == "clip_warnings":
            matter.clip_warnings = items()
        else:
            raise ValueError(f"unknown frontmatter key `{key}`")
    if note_id is None:
        raise ValueError("frontmatter has no id")
    matter.id = note_id
    return matter, body


def try_parse(raw: str) -> tuple[Frontmatter, str] | None:
    try:
        return parse(raw)
    except ValueError:
        return None


def scalar(value: str) -> str:
    value = value.strip()
    if value.startswith('"'):
        try:
            parsed = json.loads(value)
        except json.JSONDecodeError as exc:
            raise ValueError("invalid quoted frontmatter value") from exc
        if not isinstance(parsed, str):
            raise ValueError("invalid quoted frontmatter value")
        return parsed
    return value


def list_items(value: str) -> list[str]:
    value = value.strip()
    if not value:
        return []
    inner = value[1:-1] if value.startswith("[") and value.endswith("]") else value
    items: list[str] = []
    start = 0
    quoted = False
    escaped = False
    for index, ch in enumerate(inner):
        if quoted:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                quoted = False
        elif ch == '"':
            quoted = True
        elif ch == ",":
            _push_scalar(inner[start:index], items)
            start = index + 1
    if quoted or escaped:
        raise ValueError("unterminated quoted frontmatter item")
    _push_scalar(inner[start:], items)
    return items


def quote_scalar(value: str) -> str:
    quoted = ['"']
    for ch in value:
        if ch == '"':
            quoted.append('\\"')
        elif ch == "\\":
            quoted.append("\\\\")
        elif ch == "\n":
            quoted.append("\\n")
        elif ch == "\r":
            quoted.append("\\r")
        elif ch == "\t":
            quoted.append("\\t")
        elif ord(ch) < 32:
            quoted.append(f"\\u{ord(ch):04X}")
        else:
            quoted.append(ch)
    quoted.append('"')
    return "".join(quoted)


def _strip_open(raw: str) -> str | None:
    if raw.startswith("---\n"):
        return raw[4:]
    if raw.startswith("---\r\n"):
        return raw[5:]
    return None


def _push_scalar(value: str, items: list[str]) -> None:
    value = value.strip()
    if not value:
        return
    items.append(scalar(value))


def _join_ids(ids: list[str]) -> str:
    return ", ".join(ids)


def _uuids(items: list[str]) -> list[str]:
    out = []
    for item in items:
        try:
            out.append(str(uuid.UUID(item)))
        except ValueError as exc:
            raise ValueError(f"`{item}` is not a uuid") from exc
    return out
