"""Stdlib adapters from native protocols to the Cozo knowledge worker."""

from __future__ import annotations

import logging
from dataclasses import asdict
from pathlib import Path
from typing import Any

from src.agents.knowledge.types import CardSource, IndexedAnchor, NoteHit, NoteIndex, VaultConflict
from src.knowledge import store
from src.shared.errors import JobError


def _note(data: dict[str, Any]) -> NoteIndex:
    return NoteIndex(
        id=str(data["id"]),
        title=str(data.get("title") or ""),
        path=str(data.get("path") or ""),
        node_type=str(data.get("node_type") or "note"),
        supertags=[str(x) for x in data.get("supertags") or []],
        links=[str(x) for x in data.get("links") or []],
        created_at=float(data.get("created_at") or 0),
        updated_at=float(data.get("updated_at") or 0),
        search_text=str(data.get("search_text") or ""),
    )


def _card(data: dict[str, Any]) -> CardSource:
    return CardSource(
        id=str(data["id"]),
        note_id=str(data["note_id"]),
        slug=str(data.get("slug") or ""),
        title=str(data.get("title") or ""),
        text=str(data.get("text") or ""),
        status=str(data.get("status") or "in_sync"),
        starred=bool(data.get("starred", True)),
        renamed=bool(data.get("renamed")),
        edited=bool(data.get("edited")),
        previous_slug=str(data.get("previous_slug") or ""),
        previous_title=str(data.get("previous_title") or ""),
        previous_text=str(data.get("previous_text") or ""),
    )


class CozoVaultStore:
    def __init__(self, *, db: str | Path | None = None) -> None:
        self.db = db

    def _call(self, operation: str, data: dict[str, Any] | None = None) -> Any:
        # Adoption and sync can retract the entire Markdown index. Keep it
        # separate from native notes, even when a file reuses a note's UUID.
        db = self.db if self.db is not None else store.db_path().with_name("vault.db")
        return store.vault(operation, data, db=db)

    def get_setting(self, key: str) -> str | None:
        return self._call("setting_get", {"key": key})

    def set_setting(self, key: str, value: str) -> None:
        self._call("setting_set", {"key": key, "value": value})

    def put_note(self, record: NoteIndex) -> None:
        self._call("note_put", {**record.summary(), "search_text": record.search_text})

    def get_note(self, note_id: str) -> NoteIndex | None:
        found = self._call("note_get", {"id": note_id})
        return None if found is None else _note(found)

    def note_at_path(self, path: str) -> NoteIndex | None:
        return next((note for note in self.list_notes() if note.path == path), None)

    def notes_with_title(self, title: str) -> list[NoteIndex]:
        return [note for note in self.list_notes() if note.title == title]

    def list_notes(self) -> list[NoteIndex]:
        return [_note(row) for row in self._call("note_list")]

    def retract_note(self, note_id: str) -> None:
        self._call("note_retract", {"id": note_id})

    def search_notes(self, query: str, limit: int = 50) -> list[NoteHit]:
        rows = self._call("note_search", {"query": query, "limit": limit})
        return [
            NoteHit(
                id=str(row["id"]),
                title=str(row.get("title") or ""),
                path=str(row.get("path") or ""),
                score=float(row.get("score") or 0),
            )
            for row in rows
        ]

    def put_digest(self, note_id: str, sha256: str) -> None:
        self._call("digest_put", {"id": note_id, "sha256": sha256})

    def get_digest(self, note_id: str) -> str | None:
        return self._call("digest_get", {"id": note_id})

    def forget_digest(self, note_id: str) -> None:
        self._call("digest_forget", {"id": note_id})

    def put_conflict(self, conflict: VaultConflict) -> None:
        self._call("conflict_put", conflict.to_dict())

    def get_conflict(self, note_id: str) -> VaultConflict | None:
        found = self._call("conflict_get", {"id": note_id})
        return (
            None
            if found is None
            else VaultConflict(
                id=str(found["id"]),
                path=str(found.get("path") or ""),
                mine=str(found.get("mine") or ""),
                theirs=str(found.get("theirs") or ""),
            )
        )

    def list_conflicts(self) -> list[VaultConflict]:
        return [
            VaultConflict(
                id=str(row["id"]),
                path=str(row.get("path") or ""),
                mine=str(row.get("mine") or ""),
                theirs=str(row.get("theirs") or ""),
            )
            for row in self._call("conflict_list")
        ]

    def clear_conflict(self, note_id: str) -> None:
        self._call("conflict_clear", {"id": note_id})

    def put_anchors(self, note_id: str, anchors: list[IndexedAnchor]) -> None:
        self._call(
            "anchors_put",
            {
                "id": note_id,
                "anchors": [{**anchor.to_dict(), "text": anchor.text} for anchor in anchors],
            },
        )

    def get_anchors(self, note_id: str) -> list[IndexedAnchor]:
        return [IndexedAnchor(**row) for row in self._call("anchors_get", {"id": note_id})]

    def clear_anchors(self, note_id: str) -> None:
        self._call("anchors_clear", {"id": note_id})

    def put_card_source(self, source: CardSource) -> None:
        self._call("card_put", asdict(source))

    def get_card_source(self, card_id: str) -> CardSource | None:
        rows = self._call("card_get", {"id": card_id})
        return None if not rows else _card(rows[0])

    def card_sources_for_note(self, note_id: str) -> list[CardSource]:
        return [_card(row) for row in self._call("card_for_note", {"note_id": note_id})]

    def delete_card_source(self, card_id: str) -> None:
        self._call("card_delete", {"id": card_id})

    def delete_card_sources_for_note(self, note_id: str) -> None:
        self._call("card_delete_note", {"note_id": note_id})


class CozoLabIndex:
    def __init__(self, *, db: str | Path | None = None) -> None:
        self.db = db

    def _upsert(self, kind: str, record: dict) -> None:
        try:
            store.lab_upsert(kind, str(record["id"]), record, db=self.db)
        except JobError as exc:
            # Lab files are authoritative. An absent optional index must not
            # report a failed save after the file has already been written.
            if exc.status != 503 or not str(exc).startswith("CozoDB bindings unavailable:"):
                raise
            logging.getLogger(__name__).warning("Lab index unavailable for %s: %s", kind, exc)

    def upsert_claim(self, report: dict) -> None:
        self._upsert("claim", report)

    def upsert_goal(self, goal: dict) -> None:
        self._upsert("goal", goal)

    def upsert_proposal(self, proposal: dict) -> None:
        self._upsert("proposal", proposal)
