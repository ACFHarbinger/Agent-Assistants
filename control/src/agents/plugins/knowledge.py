"""Knowledge-store interface used by plugins and the web clipper.

Production writes go through the native Cozo store when the knowledge worker
can run. ``FileVault`` stays as the file-backed test double and as the fallback
when that worker cannot start.
"""

from __future__ import annotations

import hashlib
import json
import re
import uuid
from pathlib import Path
from typing import Protocol

from src.agents.paths import data_root
from src.agents.plugins.paper import PaperDraft, paper_body, validate_draft
from src.shared.errors import JobError

VAULT_SUBDIR = "vault"
WEB_CLIP_INDEX = "web_clips.json"
WEBCLIP_TAG = "WebClip"
PAPER_TAG = "Paper"
MAX_SLUG = 80


class KnowledgeStore(Protocol):
    def get_node(self, note_id: str) -> dict: ...
    def search_nodes(self, query: str) -> list[dict]: ...
    def create_edge(self, from_id: str, to_id: str, edge_type: str) -> dict: ...
    def query_datalog(self, script: str, params: dict) -> dict: ...
    def read_data_file(self, note_id: str, stored: str) -> str: ...
    def create_paper_note(self, draft: PaperDraft) -> dict: ...
    def file_web_clip(self, clip: dict) -> dict: ...
    def attach_data_file(self, note_id: str, name: str, text: str, kind: str) -> dict: ...


_store: KnowledgeStore | None = None
_default_backend: str | None = None


def set_store(store: KnowledgeStore | None) -> None:
    global _store, _default_backend
    _store = store
    if store is None:
        _default_backend = None


def current_store() -> KnowledgeStore:
    if _store is not None:
        return _store
    global _default_backend
    if _default_backend is None:
        from src.agents.plugins.cozo_store import knowledge_worker_available

        _default_backend = "cozo" if knowledge_worker_available() else "file"
    if _default_backend == "cozo":
        from src.agents.plugins.cozo_store import CozoKnowledgeStore

        return CozoKnowledgeStore()
    return FileVault()


def vault_root() -> Path:
    return data_root() / VAULT_SUBDIR


def confined_vault_path(root: Path, rel: object) -> Path:
    """Resolve ``rel`` under ``root``; refuse ``..``, absolute segments, and symlink escape."""
    path = _plain_rel(rel)
    resolved_root = Path(root).resolve()
    dest = (resolved_root / path).resolve()
    try:
        dest.relative_to(resolved_root)
    except ValueError as exc:
        raise JobError(f"vault path `{rel}` resolves outside the vault") from exc
    if dest == resolved_root:
        raise JobError(f"vault path `{rel}` is not allowed")
    return dest


def _yaml_string(text: str) -> str:
    escaped = text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")
    return f'"{escaped}"'


def _yaml_list(values: list[str]) -> str:
    inner = ", ".join(_yaml_string(v) for v in values)
    return f"[{inner}]"


def _slug(title: str) -> str:
    words = re.sub(r"[^A-Za-z0-9]+", "-", title).strip("-")
    return (words or "note")[:MAX_SLUG]


def _sha256(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def _plain_rel(rel: object) -> Path:
    """A vault-relative path with no empty, current, parent, or absolute segments."""
    if not isinstance(rel, str) or not rel or "\0" in rel:
        raise JobError("vault path is not allowed")
    raw = rel.replace("\\", "/")
    if raw.startswith("/") or Path(rel).is_absolute():
        raise JobError(f"vault path `{rel}` is not allowed")
    parts = raw.split("/")
    if any(part in ("", ".", "..") or Path(part).is_absolute() for part in parts):
        raise JobError(f"vault path `{rel}` is not allowed")
    return Path(*parts)


class FileVault:
    """Markdown notes under ``<CA_HOME>/vault``. No Cozo; 029 lives as a schema file."""

    def __init__(self, root: Path | None = None) -> None:
        self.root = Path(root) if root is not None else vault_root()
        self.root.mkdir(parents=True, exist_ok=True)
        self._notes: dict[str, dict] = {}
        self._load()

    def _index_path(self) -> Path:
        return self.root / ".index.json"

    def _clip_index_path(self) -> Path:
        return self.root / WEB_CLIP_INDEX

    def _confined(self, rel: object) -> Path:
        """Resolve ``rel`` under the vault root; refuse ``..``, absolute segments, and symlink escape."""
        return confined_vault_path(self.root, rel)

    def _load(self) -> None:
        path = self._index_path()
        if not path.is_file():
            return
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return
        if isinstance(data, dict):
            self._notes = {k: v for k, v in data.items() if isinstance(v, dict)}

    def _save(self) -> None:
        self._index_path().write_text(
            json.dumps(self._notes, indent=2, sort_keys=True) + "\n", encoding="utf-8"
        )

    def _write_note(self, note: dict) -> dict:
        rel = note["path"]
        dest = self._confined(rel)
        dest.parent.mkdir(parents=True, exist_ok=True)
        fm = [
            "---",
            f"title: {_yaml_string(note['title'])}",
            f"id: {_yaml_string(note['id'])}",
            f"supertags: {_yaml_list(note.get('supertags') or [])}",
        ]
        if note.get("citation"):
            fm.append(f"citation: {_yaml_string(note['citation'])}")
        if note.get("paper_path") is not None:
            fm.append(f"paper_path: {_yaml_string(note.get('paper_path') or '')}")
        if note.get("related"):
            fm.append(f"related: {_yaml_list(note['related'])}")
        if note.get("might_unblock"):
            fm.append(f"might_unblock: {_yaml_list(note['might_unblock'])}")
        clip = note.get("web_clip")
        if isinstance(clip, dict):
            fm.append(f"source_url: {_yaml_string(clip.get('source_url') or '')}")
            fm.append(f"captured_at: {_yaml_string(clip.get('captured_at') or '')}")
            fm.append(f"clip_warnings: {_yaml_list(list(clip.get('warnings') or []))}")
        fm.append("---")
        body = note.get("body") or ""
        if body and not body.endswith("\n"):
            body += "\n"
        text = "\n".join(fm) + "\n" + body
        dest.write_text(text, encoding="utf-8")
        note["sha256"] = _sha256(text)
        self._notes[note["id"]] = note
        self._save()
        return note

    def get_node(self, note_id: str) -> dict:
        note = self._notes.get(note_id)
        if note is None:
            raise JobError(f"note `{note_id}` is not in the vault", 404)
        return dict(note)

    def search_nodes(self, query: str) -> list[dict]:
        needle = query.lower()
        hits = []
        for note in self._notes.values():
            blob = f"{note.get('title', '')}\n{note.get('body', '')}".lower()
            if needle in blob:
                hits.append({"id": note["id"], "title": note["title"], "path": note["path"]})
        return hits

    def create_edge(self, from_id: str, to_id: str, edge_type: str) -> dict:
        from src.agents.plugins.permissions import PLUGIN_EDGE_TYPES

        if edge_type not in PLUGIN_EDGE_TYPES:
            raise JobError(
                f"plugins may create {' or '.join(PLUGIN_EDGE_TYPES)} edges, not `{edge_type}`"
            )
        if from_id == to_id:
            raise JobError("an edge needs two different notes")
        note = self.get_node(from_id)
        self.get_node(to_id)
        key = "related" if edge_type == "related" else "might_unblock"
        targets = list(note.get(key) or [])
        if to_id not in targets:
            targets.append(to_id)
            note[key] = targets
            note = self._write_note(note)
        return note

    def query_datalog(self, script: str, params: dict) -> dict:
        del script, params
        raise JobError("knowledge store does not run Datalog yet", 501)

    def read_data_file(self, note_id: str, stored: str) -> str:
        note = self.get_node(note_id)
        files = note.get("data_files") or []
        match = next((item for item in files if item.get("stored") == stored), None)
        if match is None:
            raise JobError("that file is not attached to this note", 404)
        path = self._confined(stored)
        try:
            return path.read_text(encoding="utf-8")
        except OSError as exc:
            raise JobError(f"cannot read data file: {exc}") from exc

    def attach_data_file(self, note_id: str, name: str, text: str, kind: str) -> dict:
        note = self.get_node(note_id)
        stored = f"data/{note_id}/{name}"
        dest = self._confined(stored)
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(text, encoding="utf-8")
        files = list(note.get("data_files") or [])
        files.append({"name": name, "stored": stored, "kind": kind})
        note["data_files"] = files
        return self._write_note(note)

    def create_paper_note(self, draft: PaperDraft) -> dict:
        draft = validate_draft(draft)
        note_id = str(uuid.uuid4())
        rel = f"{_slug(draft.title)}.md"
        n = 1
        while (self.root / rel).exists():
            n += 1
            rel = f"{_slug(draft.title)}-{n}.md"
        note = {
            "id": note_id,
            "title": draft.title,
            "path": rel,
            "body": paper_body(draft),
            "supertags": [PAPER_TAG],
            "citation": draft.citation or "",
            "paper_path": "",
            "related": [],
            "might_unblock": [],
            "data_files": [],
        }
        return self._write_note(note)

    def file_web_clip(self, clip: dict) -> dict:
        note_id = str(uuid.uuid4())
        rel = f"clips/{_slug(clip['title'])}.md"
        n = 1
        while (self.root / rel).exists():
            n += 1
            rel = f"clips/{_slug(clip['title'])}-{n}.md"
        note = {
            "id": note_id,
            "title": clip["title"],
            "path": rel,
            "body": clip["markdown"],
            "supertags": [WEBCLIP_TAG],
            "related": [],
            "might_unblock": [],
            "data_files": [],
            "web_clip": {
                "title": clip["title"],
                "source_url": clip["source_url"],
                "captured_at": clip["captured_at"],
                "warnings": list(clip.get("warnings") or []),
            },
        }
        written = self._write_note(note)
        self._index_web_clip(written)
        return written

    def _index_web_clip(self, note: dict) -> None:
        """Stand-in for schema 029 ``web_clip`` until the knowledge lane wires Cozo."""
        path = self._clip_index_path()
        rows: list[dict] = []
        if path.is_file():
            try:
                loaded = json.loads(path.read_text(encoding="utf-8"))
                if isinstance(loaded, list):
                    rows = loaded
            except (OSError, ValueError):
                rows = []
        clip = note.get("web_clip") or {}
        rows.append(
            {
                "note_id": note["id"],
                "source_url": clip.get("source_url"),
                "captured_at": clip.get("captured_at"),
                "title": clip.get("title") or note["title"],
            }
        )
        path.write_text(json.dumps(rows, indent=2) + "\n", encoding="utf-8")
