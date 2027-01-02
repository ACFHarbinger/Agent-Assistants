"""Whiteboard protocol over the native Cozo store client.

Control stays standard-library only. This adapter calls ``src.knowledge.store``;
pycozo stays in the knowledge worker. Note-to-note ``concerns``, ``related`` and
``might_unblock`` use native edges. Opaque targets that are not note ids, plus
``paper_path``, stay in a ``whiteboard_meta`` frontmatter block. Ordinary
Markdown ``---`` bodies are left intact. Layout sidecars and exports stay as
files under ``<CA_HOME>/knowledge/``.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any
from uuid import UUID

from src.agents.whiteboard.knowledge import (
    EXPORT_DIR,
    MAX_LAYOUT_BYTES,
    _atomic_write,
    _atomic_write_bytes,
    _check_id,
    _file_stem,
    _unique_export,
    empty_note,
    knowledge_root,
    summary_of,
)
from src.knowledge import store
from src.shared.errors import JobError

WORKER_UNAVAILABLE = frozenset({503})
META_MARK = "whiteboard_meta:"
EDGE_TYPES = {
    "concerns": "CONCERNS",
    "related": "related",
    "might_unblock": "MIGHT_UNBLOCK",
}
EXTRA_KEYS = ("concerns", "related", "might_unblock", "paper_path", "anchors")
ALLOWED_UPDATES = {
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


def knowledge_worker_available(*, db: str | Path | None = None) -> bool:
    """True when the knowledge worker answers ``status``. False when it cannot run."""
    try:
        store.status(db=db)
    except JobError as exc:
        if exc.status in WORKER_UNAVAILABLE:
            return False
        raise
    except OSError:
        return False
    return True


def _as_str_list(value: object) -> list[str]:
    if not isinstance(value, list):
        return []
    return [str(item) for item in value]


def _as_anchors(value: object) -> list[dict[str, Any]]:
    if not isinstance(value, list):
        return []
    return [dict(item) for item in value if isinstance(item, dict)]


def _is_uuid(value: str) -> bool:
    try:
        UUID(value)
    except ValueError:
        return False
    return True


def _meta_needed(meta: dict[str, Any]) -> bool:
    if _as_str_list(meta.get("concerns")):
        return True
    if _as_str_list(meta.get("related")):
        return True
    if _as_str_list(meta.get("might_unblock")):
        return True
    return bool(str(meta.get("paper_path") or ""))


def _encode_body(body: str, meta: dict[str, Any]) -> str:
    text = body or ""
    if not _meta_needed(meta):
        return text
    payload = {
        "concerns": _as_str_list(meta.get("concerns")),
        "related": _as_str_list(meta.get("related")),
        "might_unblock": _as_str_list(meta.get("might_unblock")),
        "paper_path": str(meta.get("paper_path") or ""),
    }
    blob = json.dumps(payload, sort_keys=True, separators=(",", ":"))
    return f"---\n{META_MARK} {blob}\n---\n{text}"


def _decode_body(raw: str) -> tuple[dict[str, Any], str]:
    text = raw or ""
    if not text.startswith("---\n"):
        return {}, text
    end = text.find("\n---\n", 4)
    if end < 0:
        return {}, text
    header = text[4:end]
    lines = header.splitlines()
    if len(lines) != 1 or not lines[0].startswith(META_MARK):
        return {}, text
    blob = lines[0][len(META_MARK) :].strip()
    try:
        loaded = json.loads(blob)
    except ValueError:
        return {}, text
    if not _is_envelope(loaded):
        return {}, text
    return loaded, text[end + 5 :]


def _is_envelope(value: object) -> bool:
    if not isinstance(value, dict):
        return False
    if set(value) != {"concerns", "related", "might_unblock", "paper_path"}:
        return False
    if not all(isinstance(value[key], list) for key in ("concerns", "related", "might_unblock")):
        return False
    return isinstance(value.get("paper_path"), str)


class CozoKnowledgeStore:
    """Whiteboard ``KnowledgeStore`` backed by ``src.knowledge.store``."""

    def __init__(self, *, db: str | Path | None = None, root: Path | None = None) -> None:
        self.db = db
        self.root = Path(root) if root is not None else knowledge_root()
        self.layouts_dir = self.root / "layouts"
        self.exports_dir = self.root / EXPORT_DIR

    def _raw(self, note_id: str) -> dict[str, Any]:
        checked = _check_id(note_id)
        if not _is_uuid(checked):
            raise JobError(f"not found: {note_id}", 404)
        try:
            return store.get_note(checked, db=self.db)
        except JobError as exc:
            if exc.status == 404:
                raise JobError(f"not found: {note_id}", 404) from exc
            raise

    def _vault_anchors(self, note_id: str) -> list[dict[str, Any]]:
        try:
            rows = store.vault("anchors_get", {"id": note_id}, db=self.db)
        except JobError as exc:
            if exc.status == 404:
                return []
            raise
        return _as_anchors(rows)

    def _outgoing(self, note_id: str, edge_type: str) -> list[str]:
        links = store.list_links(note_id, db=self.db)
        return [
            str(row.get("to_id") or "")
            for row in links.get("outgoing") or []
            if str(row.get("edge_type") or "") == edge_type and row.get("to_id")
        ]

    def _merge_targets(self, native: list[str], leftover: list[str]) -> list[str]:
        seen: set[str] = set()
        out: list[str] = []
        for item in [*native, *leftover]:
            if item and item not in seen:
                seen.add(item)
                out.append(item)
        return out

    def _sync_relation(self, note_id: str, field: str, wanted: list[str]) -> list[str]:
        edge_type = EDGE_TYPES[field]
        native: list[str] = []
        leftover: list[str] = []
        for target in wanted:
            if not _is_uuid(target):
                leftover.append(target)
                continue
            try:
                store.get_note(target, db=self.db)
            except JobError as exc:
                if exc.status == 404:
                    leftover.append(target)
                    continue
                raise
            native.append(target)
        current = set(self._outgoing(note_id, edge_type))
        want_native = set(native)
        for target in current - want_native:
            store.delete_link(note_id, target, edge_type, db=self.db)
        for target in want_native - current:
            store.create_link(note_id, target, edge_type, db=self.db)
        return leftover

    def _view(self, raw: dict[str, Any]) -> dict[str, Any]:
        meta, body = _decode_body(str(raw.get("body") or ""))
        note_id = str(raw["id"])
        note = empty_note(
            note_id,
            str(raw.get("title") or ""),
            path=str(raw.get("path") or ""),
            body=body,
            node_type=str(raw.get("node_type") or "note"),
            supertags=_as_str_list(raw.get("supertags")),
            links=_as_str_list(raw.get("links")),
            concerns=self._merge_targets(
                self._outgoing(note_id, "CONCERNS"), _as_str_list(meta.get("concerns"))
            ),
            might_unblock=self._merge_targets(
                self._outgoing(note_id, "MIGHT_UNBLOCK"),
                _as_str_list(meta.get("might_unblock")),
            ),
            related=self._merge_targets(
                self._outgoing(note_id, "related"), _as_str_list(meta.get("related"))
            ),
            created_at=raw.get("created_at") or 0,
            updated_at=raw.get("updated_at") or 0,
            paper_path=str(meta.get("paper_path") or ""),
            anchors=self._vault_anchors(note_id),
        )
        return note

    def list_notes(self) -> list[dict]:
        notes = [
            summary_of(self._view(row)) for row in store.list_notes(node_type="note", db=self.db)
        ]
        notes.sort(key=lambda note: str(note.get("title") or "").lower())
        return notes

    def get_note(self, note_id: str) -> dict:
        return self._view(self._raw(note_id))

    def create_note(self, title: str, body: str, folder: str, supertags: list[str]) -> dict:
        trimmed = title.strip()
        if not trimmed:
            raise JobError("title must be a string")
        folder_name = (folder or "Notes").strip() or "Notes"
        created = store.create_note(
            trimmed,
            body or "",
            path=f"{folder_name}/{trimmed}.md",
            supertags=list(supertags),
            db=self.db,
        )
        return self.get_note(str(created["id"]))

    def update_note(self, note_id: str, fields: dict) -> dict:
        raw = self._raw(note_id)
        note = self._view(raw)
        for key, value in fields.items():
            if key not in ALLOWED_UPDATES:
                raise JobError(f"{key} cannot be updated")
            note[key] = value
        leftover = {
            field: self._sync_relation(note_id, field, _as_str_list(note.get(field)))
            for field in EDGE_TYPES
        }
        if "anchors" in fields:
            store.vault(
                "anchors_put",
                {"id": note_id, "anchors": _as_anchors(note.get("anchors"))},
                db=self.db,
            )
        meta = {
            "concerns": leftover["concerns"],
            "related": leftover["related"],
            "might_unblock": leftover["might_unblock"],
            "paper_path": str(note.get("paper_path") or ""),
        }
        store.update_note(
            note_id,
            title=str(note.get("title") or ""),
            body=_encode_body(str(note.get("body") or ""), meta),
            path=str(note.get("path") or ""),
            supertags=_as_str_list(note.get("supertags")),
            db=self.db,
        )
        return self.get_note(note_id)

    def _substring_search(self, query: str) -> list[dict]:
        needle = query.strip().lower()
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

    def search_notes(self, query: str) -> list[dict]:
        needle = query.strip()
        if not needle:
            return []
        try:
            rows = store.search(needle, db=self.db)
        except JobError as exc:
            message = str(exc).lower()
            if exc.status in {502, 503, 504} or (
                "fts" not in message and "expected eoi" not in message
            ):
                raise
            return self._substring_search(needle)
        hits = []
        for row in rows:
            hits.append(
                {
                    "id": str(row.get("id") or ""),
                    "title": str(row.get("title") or ""),
                    "path": str(row.get("path") or ""),
                    "score": float(row.get("score") or 0),
                }
            )
        return hits

    def note_anchors(self, note_id: str) -> list[dict]:
        note = self.get_note(note_id)
        return [dict(anchor) for anchor in note.get("anchors") or [] if isinstance(anchor, dict)]

    def paper_path(self, paper_id: str) -> str:
        try:
            note = self.get_note(paper_id)
        except JobError:
            return ""
        value = note.get("paper_path") or ""
        return value if isinstance(value, str) else ""

    def read_layout(self, board_id: str) -> str | None:
        self.get_note(board_id)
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
