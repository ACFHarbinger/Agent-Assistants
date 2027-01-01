"""In-memory knowledge store for isolated tests. Production uses CozoDB."""

from __future__ import annotations

import threading

from src.agents.knowledge.types import CardSource, IndexedAnchor, NoteHit, NoteIndex, VaultConflict


class InMemoryKnowledgeStore:
    """Thread-safe maps. Nothing is written to disk; the vault files are the archive."""

    def __init__(self) -> None:
        self._lock = threading.RLock()
        self._settings: dict[str, str] = {}
        self._notes: dict[str, NoteIndex] = {}
        self._digests: dict[str, str] = {}
        self._conflicts: dict[str, VaultConflict] = {}
        self._anchors: dict[str, list[IndexedAnchor]] = {}
        self._cards: dict[str, CardSource] = {}

    def get_setting(self, key: str) -> str | None:
        with self._lock:
            return self._settings.get(key)

    def set_setting(self, key: str, value: str) -> None:
        with self._lock:
            self._settings[key] = value

    def put_note(self, record: NoteIndex) -> None:
        with self._lock:
            self._notes[record.id] = NoteIndex(
                id=record.id,
                title=record.title,
                path=record.path,
                node_type=record.node_type,
                supertags=list(record.supertags),
                links=list(record.links),
                created_at=record.created_at,
                updated_at=record.updated_at,
                search_text=record.search_text,
            )

    def get_note(self, note_id: str) -> NoteIndex | None:
        with self._lock:
            found = self._notes.get(note_id)
            return None if found is None else _copy_note(found)

    def note_at_path(self, path: str) -> NoteIndex | None:
        with self._lock:
            for note in self._notes.values():
                if note.path == path and note.node_type == "note":
                    return _copy_note(note)
            return None

    def notes_with_title(self, title: str) -> list[NoteIndex]:
        with self._lock:
            return [
                _copy_note(n)
                for n in self._notes.values()
                if n.title == title and n.node_type == "note"
            ]

    def list_notes(self) -> list[NoteIndex]:
        with self._lock:
            notes = [_copy_note(n) for n in self._notes.values() if n.node_type == "note"]
        notes.sort(key=lambda n: (n.title.lower(), n.path.lower()))
        return notes

    def retract_note(self, note_id: str) -> None:
        with self._lock:
            self._notes.pop(note_id, None)
            self._digests.pop(note_id, None)
            self._conflicts.pop(note_id, None)
            self._anchors.pop(note_id, None)
            for card_id in [cid for cid, card in self._cards.items() if card.note_id == note_id]:
                self._cards.pop(card_id, None)

    def search_notes(self, query: str, limit: int = 50) -> list[NoteHit]:
        query = query.strip().lower()
        if not query:
            return []
        hits: list[NoteHit] = []
        with self._lock:
            for note in self._notes.values():
                if note.node_type != "note":
                    continue
                blob = f"{note.title}\n{note.search_text}".lower()
                if query not in blob:
                    continue
                score = 2.0 if query in note.title.lower() else 1.0
                score += blob.count(query) * 0.1
                hits.append(NoteHit(id=note.id, title=note.title, path=note.path, score=score))
        hits.sort(key=lambda h: (-h.score, h.title.lower()))
        return hits[:limit]

    def put_digest(self, note_id: str, sha256: str) -> None:
        with self._lock:
            self._digests[note_id] = sha256

    def get_digest(self, note_id: str) -> str | None:
        with self._lock:
            return self._digests.get(note_id)

    def forget_digest(self, note_id: str) -> None:
        with self._lock:
            self._digests.pop(note_id, None)

    def put_conflict(self, conflict: VaultConflict) -> None:
        with self._lock:
            self._conflicts[conflict.id] = VaultConflict(
                id=conflict.id, path=conflict.path, mine=conflict.mine, theirs=conflict.theirs
            )

    def get_conflict(self, note_id: str) -> VaultConflict | None:
        with self._lock:
            found = self._conflicts.get(note_id)
            return (
                None
                if found is None
                else VaultConflict(
                    id=found.id, path=found.path, mine=found.mine, theirs=found.theirs
                )
            )

    def list_conflicts(self) -> list[VaultConflict]:
        with self._lock:
            return [
                VaultConflict(id=c.id, path=c.path, mine=c.mine, theirs=c.theirs)
                for c in self._conflicts.values()
            ]

    def clear_conflict(self, note_id: str) -> None:
        with self._lock:
            self._conflicts.pop(note_id, None)

    def put_anchors(self, note_id: str, anchors: list[IndexedAnchor]) -> None:
        with self._lock:
            self._anchors[note_id] = [
                IndexedAnchor(
                    slug=a.slug,
                    kind=a.kind,
                    excerpt=a.excerpt,
                    starred=a.starred,
                    offset=a.offset,
                    text=a.text,
                )
                for a in anchors
            ]

    def get_anchors(self, note_id: str) -> list[IndexedAnchor]:
        with self._lock:
            return [
                IndexedAnchor(
                    slug=a.slug,
                    kind=a.kind,
                    excerpt=a.excerpt,
                    starred=a.starred,
                    offset=a.offset,
                    text=a.text,
                )
                for a in self._anchors.get(note_id, [])
            ]

    def clear_anchors(self, note_id: str) -> None:
        with self._lock:
            self._anchors.pop(note_id, None)

    def put_card_source(self, source: CardSource) -> None:
        with self._lock:
            self._cards[source.id] = _copy_card(source)

    def get_card_source(self, card_id: str) -> CardSource | None:
        with self._lock:
            found = self._cards.get(card_id)
            return None if found is None else _copy_card(found)

    def card_sources_for_note(self, note_id: str) -> list[CardSource]:
        with self._lock:
            return [_copy_card(c) for c in self._cards.values() if c.note_id == note_id]

    def delete_card_source(self, card_id: str) -> None:
        with self._lock:
            self._cards.pop(card_id, None)

    def delete_card_sources_for_note(self, note_id: str) -> None:
        with self._lock:
            for card_id in [cid for cid, card in self._cards.items() if card.note_id == note_id]:
                self._cards.pop(card_id, None)


def _copy_note(note: NoteIndex) -> NoteIndex:
    return NoteIndex(
        id=note.id,
        title=note.title,
        path=note.path,
        node_type=note.node_type,
        supertags=list(note.supertags),
        links=list(note.links),
        created_at=note.created_at,
        updated_at=note.updated_at,
        search_text=note.search_text,
    )


def _copy_card(card: CardSource) -> CardSource:
    return CardSource(
        id=card.id,
        note_id=card.note_id,
        slug=card.slug,
        title=card.title,
        text=card.text,
        status=card.status,
        starred=card.starred,
        renamed=card.renamed,
        edited=card.edited,
        previous_slug=card.previous_slug,
        previous_title=card.previous_title,
        previous_text=card.previous_text,
    )
