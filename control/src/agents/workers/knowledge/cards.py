"""Review cards (Cozo ``review_card`` / ``review_card_state``). FSRS scheduling is another lane."""

from __future__ import annotations

import uuid
from typing import Any

from src.agents.workers.knowledge.engine import KnowledgeEngine, as_float, as_uuid
from src.agents.workers.knowledge.notes import require_node
from src.shared.errors import JobError

CARD_GET = """?[id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at] :=
     *review_card{id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at},
     id = to_uuid($id)"""

CARD_LIST = """?[id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at] :=
     *review_card{id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at}"""


def _card(row: dict[str, Any]) -> dict[str, Any]:
    return {
        "id": as_uuid(row.get("id")),
        "note_id": as_uuid(row.get("note_id")),
        "anchor_slug": str(row.get("anchor_slug") or ""),
        "lane": str(row.get("lane") or "recall"),
        "starred": bool(row.get("starred", True)),
        "front": str(row.get("front") or ""),
        "back": str(row.get("back") or ""),
        "created_at": as_float(row.get("created_at")),
        "updated_at": as_float(row.get("updated_at")),
    }


def get_card(engine: KnowledgeEngine, card_id: str) -> dict[str, Any]:
    row = engine.one(CARD_GET, {"id": card_id})
    if row is None:
        raise JobError(f"not found: {card_id}", 404)
    return _card(row)


def list_cards(engine: KnowledgeEngine, note_id: str | None = None) -> list[dict[str, Any]]:
    rows = engine.rows(CARD_LIST)
    out = [_card(row) for row in rows]
    if note_id is not None:
        out = [card for card in out if card["note_id"] == note_id]
    out.sort(key=lambda c: (c["note_id"], c["anchor_slug"], c["id"]))
    return out


def create_card(engine: KnowledgeEngine, note_id: str, front: str, back: str = "", *,
                anchor_slug: str = "", lane: str = "recall",
                card_id: str | None = None) -> dict[str, Any]:
    if not front.strip():
        raise JobError("front must be a non-empty string", 400)
    require_node(engine, note_id)
    card_id = card_id or str(uuid.uuid4())
    now = engine.now()
    with engine.write_lock():
        engine.run(
            "?[id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at] := "
            "id = to_uuid($id), note_id = to_uuid($note), anchor_slug = $slug, lane = $lane, "
            "starred = true, front = $front, back = $back, created_at = $now, updated_at = $now "
            ":put review_card { id => note_id, anchor_slug, lane, starred, front, back, created_at, updated_at }",
            {
                "id": card_id,
                "note": note_id,
                "slug": anchor_slug,
                "lane": lane or "recall",
                "front": front,
                "back": back,
                "now": now,
            },
        )
        engine.run(
            "?[card_id, state, due] := card_id = to_uuid($id), state = 'new', due = $now "
            ":put review_card_state { card_id => state, due }",
            {"id": card_id, "now": now},
        )
    return get_card(engine, card_id)


def update_card(engine: KnowledgeEngine, card_id: str, *, front: str | None = None,
                back: str | None = None, starred: bool | None = None,
                lane: str | None = None) -> dict[str, Any]:
    current = get_card(engine, card_id)
    new_front = current["front"] if front is None else front
    if not str(new_front).strip():
        raise JobError("front must be a non-empty string", 400)
    now = engine.now()
    with engine.write_lock():
        engine.run(
            "?[id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at] := "
            "id = to_uuid($id), note_id = to_uuid($note), anchor_slug = $slug, lane = $lane, "
            "starred = $starred, front = $front, back = $back, created_at = $created, updated_at = $updated "
            ":put review_card { id => note_id, anchor_slug, lane, starred, front, back, created_at, updated_at }",
            {
                "id": card_id,
                "note": current["note_id"],
                "slug": current["anchor_slug"],
                "lane": current["lane"] if lane is None else lane,
                "starred": current["starred"] if starred is None else bool(starred),
                "front": new_front,
                "back": current["back"] if back is None else back,
                "created": current["created_at"],
                "updated": now,
            },
        )
    return get_card(engine, card_id)


def delete_card(engine: KnowledgeEngine, card_id: str) -> None:
    get_card(engine, card_id)
    with engine.write_lock():
        engine.run("?[id] := id = to_uuid($id) :rm review_card { id }", {"id": card_id})
        engine.run("?[card_id] := card_id = to_uuid($id) :rm review_card_state { card_id }", {"id": card_id})
