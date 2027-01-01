"""Plugin and web-clipper protocol over the native Cozo store client.

Control stays standard-library only. This adapter calls ``src.knowledge.store``;
pycozo stays in the knowledge worker. Extra plugin fields that the ``node``
relation does not hold (citation, web-clip metadata, attached data files) live
in a frontmatter block on the note body.
"""

from __future__ import annotations

import json
import uuid
from pathlib import Path
from typing import Any

from src.agents.plugins.knowledge import (
    PAPER_TAG,
    WEBCLIP_TAG,
    _slug,
    confined_vault_path,
    vault_root,
)
from src.agents.plugins.paper import PaperDraft, paper_body, validate_draft
from src.agents.plugins.permissions import PLUGIN_EDGE_TYPES
from src.knowledge import store
from src.shared.errors import JobError

WORKER_UNAVAILABLE = frozenset({502, 503, 504})
META_MARK = "plugin_meta:"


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


def _encode_body(body: str, meta: dict[str, Any]) -> str:
    payload = json.dumps(meta, sort_keys=True, separators=(",", ":"))
    text = body or ""
    if text and not text.endswith("\n"):
        text += "\n"
    return f"---\n{META_MARK} {payload}\n---\n{text}"


def _decode_body(raw: str) -> tuple[dict[str, Any], str]:
    text = raw or ""
    if not text.startswith("---\n"):
        return {}, text
    end = text.find("\n---\n", 4)
    if end < 0:
        return {}, text
    header = text[4:end]
    body = text[end + 5 :]
    meta: dict[str, Any] = {}
    for line in header.splitlines():
        if line.startswith(META_MARK):
            blob = line[len(META_MARK) :].strip()
            try:
                loaded = json.loads(blob)
            except ValueError:
                loaded = {}
            if isinstance(loaded, dict):
                meta = loaded
            break
    return meta, body


def _as_list(value: object) -> list:
    return list(value) if isinstance(value, list) else []


class CozoKnowledgeStore:
    """``KnowledgeStore`` backed by ``src.knowledge.store``."""

    def __init__(self, *, db: str | Path | None = None, vault: Path | None = None) -> None:
        self.db = db
        self.vault = Path(vault) if vault is not None else vault_root()
        self.vault.mkdir(parents=True, exist_ok=True)

    def _note_or_404(self, note_id: str) -> dict[str, Any]:
        try:
            return store.get_note(note_id, db=self.db)
        except JobError as exc:
            if exc.status == 404:
                raise JobError(f"note `{note_id}` is not in the vault", 404) from exc
            raise

    def _paths(self) -> set[str]:
        return {str(row.get("path") or "") for row in store.list_notes(node_type=None, db=self.db)}

    def _unique_path(self, rel: str) -> str:
        taken = self._paths()
        if rel not in taken:
            return rel
        stem = rel.removesuffix(".md")
        n = 2
        while f"{stem}-{n}.md" in taken:
            n += 1
        return f"{stem}-{n}.md"

    def _edges(self, note_id: str) -> tuple[list[str], list[str]]:
        links = store.list_links(note_id, db=self.db)
        related: list[str] = []
        might: list[str] = []
        for edge in links.get("outgoing") or []:
            target = str(edge.get("to_id") or "")
            kind = str(edge.get("edge_type") or "")
            if not target:
                continue
            if kind == "related" and target not in related:
                related.append(target)
            elif kind == "MIGHT_UNBLOCK" and target not in might:
                might.append(target)
        return related, might

    def _view(self, raw: dict[str, Any]) -> dict[str, Any]:
        meta, body = _decode_body(str(raw.get("body") or ""))
        related, might = self._edges(str(raw["id"]))
        note = {
            "id": str(raw["id"]),
            "title": str(raw.get("title") or ""),
            "path": str(raw.get("path") or ""),
            "body": body,
            "supertags": [str(tag) for tag in raw.get("supertags") or []],
            "related": related,
            "might_unblock": might,
            "data_files": _as_list(meta.get("data_files")),
        }
        if "citation" in meta or "paper_path" in meta or PAPER_TAG in note["supertags"]:
            note["citation"] = str(meta.get("citation") or "")
            note["paper_path"] = str(meta.get("paper_path") or "")
        clip = meta.get("web_clip")
        if isinstance(clip, dict):
            note["web_clip"] = {
                "title": str(clip.get("title") or note["title"]),
                "source_url": str(clip.get("source_url") or ""),
                "captured_at": str(clip.get("captured_at") or ""),
                "warnings": [str(item) for item in _as_list(clip.get("warnings"))],
            }
        return note

    def _write(
        self,
        *,
        title: str,
        body: str,
        path: str,
        supertags: list[str],
        meta: dict[str, Any],
        note_id: str | None = None,
    ) -> dict[str, Any]:
        created = store.create_note(
            title,
            _encode_body(body, meta),
            path=path,
            supertags=supertags,
            note_id=note_id,
            db=self.db,
        )
        return self._view(created)

    def _save_meta(self, note: dict[str, Any], meta: dict[str, Any]) -> dict[str, Any]:
        updated = store.update_note(
            note["id"],
            body=_encode_body(str(note.get("body") or ""), meta),
            db=self.db,
        )
        return self._view(updated)

    def get_node(self, note_id: str) -> dict:
        return self._view(self._note_or_404(note_id))

    def search_nodes(self, query: str) -> list[dict]:
        hits = store.search(query, db=self.db)
        return [
            {
                "id": str(row.get("id") or ""),
                "title": str(row.get("title") or ""),
                "path": str(row.get("path") or ""),
            }
            for row in hits
        ]

    def create_edge(self, from_id: str, to_id: str, edge_type: str) -> dict:
        if edge_type not in PLUGIN_EDGE_TYPES:
            raise JobError(
                f"plugins may create {' or '.join(PLUGIN_EDGE_TYPES)} edges, not `{edge_type}`"
            )
        if from_id == to_id:
            raise JobError("an edge needs two different notes")
        self.get_node(from_id)
        self.get_node(to_id)
        store.create_link(from_id, to_id, edge_type, db=self.db)
        return self.get_node(from_id)

    def query_datalog(self, script: str, params: dict) -> dict:
        return store.query(script, params, db=self.db)

    def read_data_file(self, note_id: str, stored: str) -> str:
        note = self.get_node(note_id)
        files = note.get("data_files") or []
        match = next((item for item in files if item.get("stored") == stored), None)
        if match is None:
            raise JobError("that file is not attached to this note", 404)
        path = confined_vault_path(self.vault, stored)
        try:
            return path.read_text(encoding="utf-8")
        except OSError as exc:
            raise JobError(f"cannot read data file: {exc}") from exc

    def attach_data_file(self, note_id: str, name: str, text: str, kind: str) -> dict:
        raw = self._note_or_404(note_id)
        note = self._view(raw)
        stored = f"data/{note_id}/{name}"
        dest = confined_vault_path(self.vault, stored)
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(text, encoding="utf-8")
        meta, body = _decode_body(str(raw.get("body") or ""))
        files = _as_list(meta.get("data_files"))
        files.append({"name": name, "stored": stored, "kind": kind})
        meta["data_files"] = files
        note["body"] = body
        return self._save_meta(note, meta)

    def create_paper_note(self, draft: PaperDraft) -> dict:
        draft = validate_draft(draft)
        rel = self._unique_path(f"{_slug(draft.title)}.md")
        return self._write(
            title=draft.title,
            body=paper_body(draft),
            path=rel,
            supertags=[PAPER_TAG],
            meta={
                "citation": draft.citation or "",
                "paper_path": "",
                "data_files": [],
            },
            note_id=str(uuid.uuid4()),
        )

    def file_web_clip(self, clip: dict) -> dict:
        rel = self._unique_path(f"clips/{_slug(clip['title'])}.md")
        return self._write(
            title=clip["title"],
            body=clip["markdown"],
            path=rel,
            supertags=[WEBCLIP_TAG],
            meta={
                "data_files": [],
                "web_clip": {
                    "title": clip["title"],
                    "source_url": clip["source_url"],
                    "captured_at": clip["captured_at"],
                    "warnings": list(clip.get("warnings") or []),
                },
            },
            note_id=str(uuid.uuid4()),
        )
