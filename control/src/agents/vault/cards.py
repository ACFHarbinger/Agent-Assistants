"""Card sources: a starred anchor in the Markdown becomes a recall-card snapshot.

Port of Second-Mind ``frontend/src-tauri/src/review/starred.rs`` without FSRS.
The star lives in the file; this module only tracks source text against the
knowledge store so the editor can prompt when a card's source moved.
"""

from __future__ import annotations

import uuid

from src.agents.knowledge.store import KnowledgeStore
from src.agents.knowledge.types import CardSource, IndexedAnchor
from src.agents.vault import anchors as anchor_mod
from src.agents.vault.errors import not_found


def sync_note_cards(store: KnowledgeStore, note_id: str, title: str, body: str) -> list[CardSource]:
    hits = [hit for hit in anchor_mod.parse(body) if hit.starred]
    existing = store.card_sources_for_note(note_id)
    remaining = list(existing)

    for hit in hits:
        matched = _match(remaining, hit)
        if matched is None:
            card = CardSource(
                id=str(uuid.uuid4()),
                note_id=note_id,
                slug=hit.slug,
                title=title,
                text=hit.text,
                status="in_sync",
                starred=True,
                previous_slug=hit.slug,
                previous_title=title,
                previous_text=hit.text,
            )
            store.put_card_source(card)
            continue
        remaining = [row for row in remaining if row.id != matched.id]
        renamed = matched.slug != hit.slug or matched.title != title
        edited = matched.text != hit.text
        card = CardSource(
            id=matched.id,
            note_id=note_id,
            slug=hit.slug,
            title=title,
            text=hit.text,
            status="changed" if (renamed or edited) and matched.status != "unresolved" else matched.status,
            starred=True,
            renamed=renamed,
            edited=edited,
            previous_slug=matched.slug if renamed else matched.previous_slug or matched.slug,
            previous_title=matched.title if renamed else matched.previous_title or matched.title,
            previous_text=matched.text if edited else matched.previous_text or matched.text,
        )
        if not renamed and not edited and matched.status == "in_sync":
            card.status = "in_sync"
            card.previous_slug = hit.slug
            card.previous_title = title
            card.previous_text = hit.text
        store.put_card_source(card)

    current_slugs = {hit.slug for hit in anchor_mod.parse(body)}
    starred_slugs = {hit.slug for hit in hits}
    for row in remaining:
        if row.slug in current_slugs and row.slug not in starred_slugs:
            row.starred = False
            store.put_card_source(row)
        elif row.slug not in current_slugs:
            row.starred = False
            row.status = "unresolved"
            store.put_card_source(row)
    return store.card_sources_for_note(note_id)


def accept_card_source(store: KnowledgeStore, card_id: str, body: str, title: str) -> CardSource:
    card = store.get_card_source(card_id)
    if card is None:
        raise not_found(f"no card source `{card_id}`")
    hits = {hit.slug: hit for hit in anchor_mod.parse(body)}
    hit = hits.get(card.slug)
    if hit is None:
        for candidate in hits.values():
            if candidate.text == card.text or candidate.text == card.previous_text:
                hit = candidate
                break
    if hit is None:
        card.status = "unresolved"
        store.put_card_source(card)
        return card
    updated = CardSource(
        id=card.id,
        note_id=card.note_id,
        slug=hit.slug,
        title=title,
        text=hit.text,
        status="in_sync",
        starred=hit.starred,
        renamed=False,
        edited=False,
        previous_slug=hit.slug,
        previous_title=title,
        previous_text=hit.text,
    )
    store.put_card_source(updated)
    return updated


def _match(existing: list[CardSource], hit: IndexedAnchor) -> CardSource | None:
    for row in existing:
        if row.slug == hit.slug:
            return row
    for row in existing:
        if row.text == hit.text:
            return row
    return None
