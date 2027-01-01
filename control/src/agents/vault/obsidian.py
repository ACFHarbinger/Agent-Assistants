"""Adopt an Obsidian folder as the live vault. Files stay where they are.

Port of Second-Mind ``frontend/src-tauri/src/vault/obsidian.rs``. The index
learns paths, tags, and wikilinks. Bytes are not rewritten.
"""

from __future__ import annotations

import uuid
from dataclasses import dataclass, field
from pathlib import Path

from src.agents.knowledge.store import KnowledgeStore
from src.agents.vault import frontmatter, notes
from src.agents.vault.errors import invalid
from src.agents.vault.markdown import hashtags
from src.agents.vault.paths import markdown_files, sha256_hex


@dataclass
class Unresolved:
    path: str
    construct: str
    detail: str

    def to_dict(self) -> dict:
        return {"path": self.path, "construct": self.construct, "detail": self.detail}


@dataclass
class AdoptionReport:
    indexed: int = 0
    unresolved: list[Unresolved] = field(default_factory=list)

    def to_dict(self) -> dict:
        return {
            "indexed": self.indexed,
            "unresolved": [row.to_dict() for row in self.unresolved],
        }


@dataclass
class Described:
    title: str | None = None
    id: str | None = None
    tags: list[str] = field(default_factory=list)
    links: list[str] = field(default_factory=list)
    keys: list[str] = field(default_factory=list)
    constructs: list[tuple[str, str]] = field(default_factory=list)


def adopt(root: Path, ks: KnowledgeStore | None = None) -> AdoptionReport:
    """Point the vault at ``root`` and index the Markdown already in it."""
    ks = ks or notes.store()
    if not root.is_dir():
        raise invalid(f"Obsidian vault `{root}` is not a directory")
    notes.set_vault_root(root, ks)
    root = notes.vault_root(ks)
    for note in list(ks.list_notes()):
        ks.retract_note(note.id)
        ks.forget_digest(note.id)
    for conflict in list(ks.list_conflicts()):
        ks.clear_conflict(conflict.id)
    files: list[tuple[str, bytes | None, str | None, Described | None]] = []
    names: set[str] = set()
    for relative in markdown_files(root):
        absolute = root / relative
        original = absolute.read_bytes()
        try:
            raw = original.decode("utf-8")
        except UnicodeDecodeError:
            files.append((relative, original, None, None))
            continue
        described = describe(raw)
        names.add(Path(relative).stem)
        names.add(relative.removesuffix(".md"))
        if described.title:
            names.add(described.title)
        files.append((relative, original, raw, described))

    report = AdoptionReport()
    for relative, original, raw, described in files:
        if raw is None or described is None or original is None:
            report.unresolved.append(
                Unresolved(relative, "encoding", "file is not UTF-8 and was left unchanged")
            )
            continue
        for construct, detail in described.constructs:
            report.unresolved.append(Unresolved(relative, construct, detail))
        for key in described.keys:
            report.unresolved.append(
                Unresolved(
                    relative, "frontmatter", f"`{key}` was left in the file and not imported"
                )
            )
        for link in described.links:
            if link not in names:
                report.unresolved.append(
                    Unresolved(relative, "wikilink", f"no note is named `{link}`")
                )
        if frontmatter.try_parse(raw) is not None:
            notes.adopt_disk(relative, raw, ks)
        else:
            refresh(relative, raw, described, ks)
        report.indexed += 1
        if (root / relative).read_bytes() != original:
            raise invalid(f"adoption rewrote `{relative}`")
    return report


def refresh(
    relative: str,
    raw: str,
    described: Described,
    ks: KnowledgeStore | None = None,
) -> None:
    """Reindex one adopted file from its current bytes. Does not write the file."""
    ks = ks or notes.store()
    found = ks.note_at_path(relative)
    if found is not None:
        note_id = found.id
        created = found.created_at
    else:
        note_id = described.id or str(uuid.uuid4())
        created = notes.now()
    title = described.title or Path(relative).stem or "note"
    note = notes.Note(
        id=note_id,
        title=title,
        path=relative,
        body=raw,
        supertags=list(described.tags),
        links=list(described.links),
        created_at=created,
        updated_at=notes.now(),
        sha256=sha256_hex(raw.encode("utf-8")),
    )
    notes._codec()._index_note(ks, note)
    ks.put_digest(note.id, note.sha256)


def describe(raw: str) -> Described:
    head, body = _split_frontmatter(raw)
    described = Described(links=_note_wikilinks(body))
    if head is not None:
        _read_yaml(described, head)
    elif raw.startswith(("---\n", "---\r\n")):
        described.constructs.append(("frontmatter", "opening fence has no closing fence"))
    described.tags.extend(hashtags(body))
    described.tags = sorted(set(described.tags))
    described.constructs.extend(_constructs(body))
    return described


def _split_frontmatter(raw: str) -> tuple[str | None, str]:
    rest = None
    if raw.startswith("---\n"):
        rest = raw[4:]
    elif raw.startswith("---\r\n"):
        rest = raw[5:]
    if rest is None:
        return None, raw
    for sep in ("\n---\n", "\n---\r\n"):
        if sep in rest:
            head, body = rest.split(sep, 1)
            return head, body
    return None, raw


def _read_yaml(described: Described, head: str) -> None:
    lines = head.splitlines()
    index = 0
    while index < len(lines):
        trimmed = lines[index].strip()
        index += 1
        if not trimmed or trimmed.startswith("#"):
            continue
        if ":" not in trimmed:
            described.constructs.append(("frontmatter", f"unparsed line `{trimmed}`"))
            continue
        key, value = trimmed.split(":", 1)
        key = key.strip()
        value = value.strip().strip('"').strip("'")
        if key == "title" and value:
            described.title = value
        elif key == "id":
            try:
                described.id = str(uuid.UUID(value))
            except ValueError:
                if value:
                    described.constructs.append(("frontmatter", f"id `{value}` is not a uuid"))
        elif key in {"tags", "tag"}:
            if not value:
                while index < len(lines) and lines[index].lstrip().startswith("- "):
                    item = lines[index].strip()[2:].strip().strip('"').strip("'")
                    index += 1
                    if item:
                        described.tags.append(item)
            else:
                described.tags.extend(_list_values(value))
        else:
            described.keys.append(key)


def _note_wikilinks(body: str) -> list[str]:
    """Wikilinks whose target is a note. ``![[embed]]`` stays an embed, not a link."""
    links: list[str] = []
    i = 0
    while i + 1 < len(body):
        if body[i] == "[" and body[i + 1] == "[":
            embed = i > 0 and body[i - 1] == "!"
            end = body.find("]]", i + 2)
            if end >= 0:
                if not embed:
                    inner = body[i + 2 : end]
                    target = inner.split("|", 1)[0].split("#", 1)[0].strip()
                    if target:
                        links.append(target)
                i = end + 2
                continue
        i += 1
    return links


def _list_values(value: str) -> list[str]:
    value = value.strip().lstrip("[").rstrip("]")
    return [item.strip().strip('"').strip("'") for item in value.split(",") if item.strip()]


def _constructs(body: str) -> list[tuple[str, str]]:
    found: list[tuple[str, str]] = []
    fence: str | None = None
    for line in body.splitlines():
        trimmed = line.strip()
        if trimmed.startswith("```"):
            if fence is not None:
                fence = None
            else:
                lang = trimmed.lstrip("`").strip().lower()
                if lang in {"dataview", "dataviewjs"}:
                    found.append(("dataview", lang))
                fence = lang
            continue
        if fence is not None:
            continue
        start = line.find("![[")
        if start >= 0:
            end = line.find("]]", start + 3)
            if end >= 0:
                target = line[start + 3 : end].strip()
                if target:
                    found.append(("embed", target))
        if trimmed.startswith("> [!"):
            found.append(("callout", trimmed[2:]))
    return found
