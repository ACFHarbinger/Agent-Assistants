"""Knowledge-store interface the whiteboard persists through.

When the knowledge worker answers, notes go through ``src.knowledge.store``.
``FileKnowledgeStore`` stays as the JSON test double and as the fallback when
that worker cannot run. Layout sidecars and exports stay as files under
``<CA_HOME>/knowledge/``. Control never imports pycozo.

Layout sidecars stay next to the board note in Second-Mind (``.whiteboard.json``).
Here they live at ``knowledge/layouts/<id>.json``.
"""

from __future__ import annotations

import json
import os
import re
from pathlib import Path
from typing import Protocol
from uuid import uuid4

from src.agents import paths
from src.shared.errors import JobError

MAX_LAYOUT_BYTES = 5 * 1024 * 1024
SIDECAR_SUFFIX = ".whiteboard.json"
EXPORT_DIR = "exports"
_ID_RE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9_.:-]{0,127}$")


class KnowledgeStore(Protocol):
    def list_notes(self) -> list[dict]: ...
    def get_note(self, note_id: str) -> dict: ...
    def create_note(self, title: str, body: str, folder: str, supertags: list[str]) -> dict: ...
    def update_note(self, note_id: str, fields: dict) -> dict: ...
    def search_notes(self, query: str) -> list[dict]: ...
    def note_anchors(self, note_id: str) -> list[dict]: ...
    def paper_path(self, paper_id: str) -> str: ...
    def read_layout(self, board_id: str) -> str | None: ...
    def write_layout(self, board_id: str, layout: str) -> None: ...
    def write_export(self, board_id: str, fmt: str, data: bytes) -> str: ...


def knowledge_root() -> Path:
    return paths.data_root() / "knowledge"


def _check_id(note_id: str) -> str:
    if not note_id or not _ID_RE.fullmatch(note_id):
        raise JobError("id must be a note id")
    return note_id


def _now() -> float:
    import time

    return time.time()


def _atomic_write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(f".{path.name}.tmp")
    tmp.write_text(text, encoding="utf-8")
    os.replace(tmp, path)


def _atomic_write_bytes(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(f".{path.name}.tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


def empty_note(note_id: str, title: str, **over: object) -> dict:
    now = _now()
    note: dict = {
        "id": note_id,
        "title": title,
        "path": f"{title}.md",
        "body": "",
        "node_type": "note",
        "supertags": [],
        "links": [],
        "concerns": [],
        "might_unblock": [],
        "related": [],
        "created_at": now,
        "updated_at": now,
        "sha256": "",
        "paper_path": "",
        "anchors": [],
    }
    note.update(over)
    return note


def summary_of(note: dict) -> dict:
    return {
        "id": note["id"],
        "title": note["title"],
        "path": note.get("path") or "",
        "node_type": note.get("node_type") or "note",
        "supertags": list(note.get("supertags") or []),
        "links": list(note.get("links") or []),
        "created_at": note.get("created_at") or 0,
        "updated_at": note.get("updated_at") or 0,
    }


class FileKnowledgeStore:
    """JSON files under ``CA_HOME/knowledge``. Test double and worker-down fallback."""

    def __init__(self, root: Path | None = None) -> None:
        self.root = Path(root) if root is not None else knowledge_root()
        self.notes_dir = self.root / "notes"
        self.layouts_dir = self.root / "layouts"
        self.exports_dir = self.root / EXPORT_DIR

    def _note_path(self, note_id: str) -> Path:
        return self.notes_dir / f"{_check_id(note_id)}.json"

    def list_notes(self) -> list[dict]:
        if not self.notes_dir.is_dir():
            return []
        notes = []
        for path in sorted(self.notes_dir.glob("*.json")):
            try:
                notes.append(summary_of(json.loads(path.read_text(encoding="utf-8"))))
            except (OSError, json.JSONDecodeError, KeyError):
                continue
        notes.sort(key=lambda note: str(note.get("title") or "").lower())
        return notes

    def get_note(self, note_id: str) -> dict:
        path = self._note_path(note_id)
        try:
            return json.loads(path.read_text(encoding="utf-8"))
        except FileNotFoundError:
            raise JobError(f"not found: {note_id}", 404) from None
        except json.JSONDecodeError as err:
            raise JobError(f"note {note_id} is not JSON") from err

    def create_note(self, title: str, body: str, folder: str, supertags: list[str]) -> dict:
        trimmed = title.strip()
        if not trimmed:
            raise JobError("title must be a string")
        note_id = str(uuid4())
        folder_name = (folder or "Notes").strip() or "Notes"
        note = empty_note(
            note_id,
            trimmed,
            body=body or "",
            path=f"{folder_name}/{trimmed}.md",
            supertags=list(supertags),
        )
        _atomic_write(self._note_path(note_id), json.dumps(note, ensure_ascii=False, indent=2))
        return note

    def update_note(self, note_id: str, fields: dict) -> dict:
        note = self.get_note(note_id)
        allowed = {
            "title",
            "body",
            "path",
            "supertags",
            "links",
            "concerns",
            "might_unblock",
            "related",
            "paper_path",
            "anchors",
        }
        for key, value in fields.items():
            if key not in allowed:
                raise JobError(f"{key} cannot be updated")
            note[key] = value
        note["updated_at"] = _now()
        _atomic_write(self._note_path(note_id), json.dumps(note, ensure_ascii=False, indent=2))
        return note

    def search_notes(self, query: str) -> list[dict]:
        needle = query.strip().lower()
        if not needle:
            return []
        hits = []
        for summary in self.list_notes():
            note = self.get_note(summary["id"])
            blob = " ".join(
                [
                    str(note.get("title") or ""),
                    str(note.get("body") or ""),
                    str(note.get("path") or ""),
                    " ".join(str(tag) for tag in note.get("supertags") or []),
                ]
            ).lower()
            if needle in blob:
                hits.append(
                    {
                        "id": note["id"],
                        "title": note["title"],
                        "path": note.get("path") or "",
                        "score": 1.0,
                    }
                )
        return hits

    def note_anchors(self, note_id: str) -> list[dict]:
        note = self.get_note(note_id)
        anchors = note.get("anchors") or []
        return [dict(anchor) for anchor in anchors if isinstance(anchor, dict)]

    def paper_path(self, paper_id: str) -> str:
        try:
            note = self.get_note(paper_id)
        except JobError:
            return ""
        value = note.get("paper_path") or ""
        return value if isinstance(value, str) else ""

    def read_layout(self, board_id: str) -> str | None:
        self.get_note(board_id)  # 404 if the board is gone
        path = self.layouts_dir / f"{_check_id(board_id)}.json"
        try:
            return path.read_text(encoding="utf-8")
        except FileNotFoundError:
            return None

    def write_layout(self, board_id: str, layout: str) -> None:
        self.get_note(board_id)
        if len(layout.encode("utf-8")) > MAX_LAYOUT_BYTES:
            raise JobError("whiteboard layout is larger than 5 MiB")
        try:
            json.loads(layout)
        except json.JSONDecodeError as err:
            raise JobError("whiteboard layout is not JSON") from err
        _atomic_write(self.layouts_dir / f"{_check_id(board_id)}.json", layout)

    def write_export(self, board_id: str, fmt: str, data: bytes) -> str:
        note = self.get_note(board_id)
        if fmt not in ("png", "svg"):
            raise JobError(f"export format `{fmt}` is not png or svg")
        if not data:
            raise JobError("export data is empty")
        stem = _file_stem(str(note.get("title") or "board"))
        self.exports_dir.mkdir(parents=True, exist_ok=True)
        path = _unique_export(self.exports_dir, f"{stem}.{fmt}")
        _atomic_write_bytes(path, data)
        try:
            relative = path.relative_to(self.root).as_posix()
        except ValueError:
            relative = path.as_posix()
        return relative


def _file_stem(title: str) -> str:
    cleaned = re.sub(r"[^\w\- ]+", "", title, flags=re.ASCII).strip() or "board"
    return cleaned.replace(" ", "-")[:80]


def _unique_export(folder: Path, filename: str) -> Path:
    stem, ext = filename.rsplit(".", 1) if "." in filename else (filename, "")
    for n in range(1000):
        candidate = filename if n == 0 else f"{stem}-{n}.{ext}"
        path = folder / candidate
        if not path.exists():
            return path
    raise JobError(f"no free filename for `{filename}`")


def open_knowledge() -> KnowledgeStore:
    """Native Cozo store when the knowledge worker answers; else the file stub."""
    from src.agents.whiteboard.cozo_store import CozoKnowledgeStore, knowledge_worker_available

    if knowledge_worker_available():
        return CozoKnowledgeStore()
    return FileKnowledgeStore()
