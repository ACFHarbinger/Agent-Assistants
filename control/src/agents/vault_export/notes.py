"""Notes as they are read for export, plus vault/project scope (no Cozo)."""

from __future__ import annotations

import uuid
from dataclasses import dataclass, field
from pathlib import Path

from src.agents.store.errors import invalid
from src.agents.vault_export.syntax import split_frontmatter


@dataclass
class ExportNote:
    id: str
    title: str
    path: str  # vault-relative, `/` separators
    raw: str

    def body(self) -> str:
        return split_frontmatter(self.raw)[1]

    def folder(self) -> str:
        if "/" not in self.path:
            return ""
        return self.path.rsplit("/", 1)[0]


@dataclass(frozen=True)
class Dropped:
    note: str
    detail: str


@dataclass
class ExportReport:
    path: str
    notes: int
    assets: int
    dropped: list[Dropped] = field(default_factory=list)

    def as_dict(self) -> dict:
        return {
            "path": self.path,
            "notes": self.notes,
            "assets": self.assets,
            "dropped": [{"note": d.note, "detail": d.detail} for d in self.dropped],
        }


class ExportFormat:
    MARKDOWN = "markdown"
    LATEX = "latex"


@dataclass(frozen=True)
class ExportScope:
    kind: str  # "vault" or "project"
    id: str | None = None
    note_ids: tuple[str, ...] = ()


class Resolver:
    def __init__(self, notes: list[ExportNote]) -> None:
        self.keys: dict[str, int] = {}
        for index, note in enumerate(notes):
            path = note.path.removesuffix(".md")
            stem = path.rsplit("/", 1)[-1]
            for key in (note.title, path, stem):
                self.keys.setdefault(key.lower(), index)

    def find(self, target: str) -> int | None:
        target = target.strip().removesuffix(".md").lower()
        return self.keys.get(target)


def _title_from_raw(raw: str, stem: str) -> str:
    head, body = split_frontmatter(raw)
    for line in head.splitlines():
        if line.lower().startswith("title:"):
            value = line.split(":", 1)[1].strip().strip("\"'")
            if value:
                return value
    for line in body.splitlines():
        stripped = line.strip()
        if stripped.startswith("# "):
            return stripped[2:].strip()
    return stem


def _id_from_raw(raw: str, rel: str) -> str:
    head, _ = split_frontmatter(raw)
    for line in head.splitlines():
        if line.lower().startswith("id:"):
            value = line.split(":", 1)[1].strip()
            try:
                return str(uuid.UUID(value))
            except ValueError:
                break
    return str(uuid.uuid5(uuid.NAMESPACE_URL, rel))


def load_vault_notes(root: Path) -> list[ExportNote]:
    """Every ``.md`` file under ``root``, hidden folders skipped. Ordered by title then path."""
    notes: list[ExportNote] = []
    stack = [root]
    while stack:
        directory = stack.pop()
        try:
            entries = sorted(directory.iterdir(), key=lambda p: str(p))
        except OSError:
            continue
        for path in entries:
            if path.name.startswith("."):
                continue
            if path.is_dir():
                stack.append(path)
            elif path.name.endswith(".md"):
                rel = path.relative_to(root).as_posix()
                raw = path.read_text(encoding="utf-8")
                notes.append(
                    ExportNote(
                        id=_id_from_raw(raw, rel),
                        title=_title_from_raw(raw, path.stem),
                        path=rel.replace("\\", "/"),
                        raw=raw,
                    )
                )
    notes.sort(key=lambda n: (n.title, n.path))
    return notes


def project_note_ids(
    item_ids: set[str],
    note_ids: set[str],
    edges: list[tuple[str, str]],
) -> list[str]:
    """Notes with a CONCERNS edge, either way, to the item or its subtree.

    ``edges`` is the planner-lane interface: ``(from_id, to_id)`` pairs. Until that
    lane lands, callers pass ``note_ids`` they already resolved.
    """
    found: set[str] = set()
    for frm, to in edges:
        if frm in item_ids and to in note_ids:
            found.add(to)
        if to in item_ids and frm in note_ids:
            found.add(frm)
    return sorted(found)


def scope_notes(
    notes: list[ExportNote],
    scope: ExportScope,
) -> list[ExportNote]:
    if scope.kind == "vault":
        selected = list(notes)
    elif scope.kind == "project":
        wanted = set(scope.note_ids)
        selected = [n for n in notes if n.id in wanted]
    else:
        raise invalid(f"unknown export scope `{scope.kind}`")
    selected.sort(key=lambda n: (n.title, n.path))
    return selected


def scope_title(scope: ExportScope, project_title: str | None = None) -> str:
    if scope.kind == "vault":
        return "Second Mind vault"
    return project_title or "Project"
