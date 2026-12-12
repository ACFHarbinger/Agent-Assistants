"""Canvas model: note cards, relation arrows, layout snapshots.

Replaces tldraw's document store. The Qt ``QGraphicsView`` and the HTTP routes
both speak this JSON. Port of the non-tldraw logic in ``WhiteboardSurface.tsx``.
"""

from __future__ import annotations

from collections.abc import Mapping, Sequence
from copy import deepcopy
from typing import Callable
from uuid import uuid4

from src.agents.whiteboard.board import DEFAULT_RELATION, card_preview
from src.agents.whiteboard.card_open import card_supertag
from src.agents.whiteboard.note_card import is_note_card, note_card_create
from src.agents.whiteboard.relations import (
    board_relations,
    is_relation_kind,
    notes_on_board,
    relation_diff,
    relation_field,
)

LAYOUT_VERSION = 1


def empty_layout() -> dict:
    return {"version": LAYOUT_VERSION, "cards": [], "arrows": []}


def parse_layout(raw: object) -> dict:
    """Accept our snapshot, or a JSON string of it. Unknown extra keys are kept."""
    if raw is None:
        return empty_layout()
    if isinstance(raw, str):
        import json

        try:
            raw = json.loads(raw)
        except json.JSONDecodeError as err:
            raise ValueError("whiteboard layout is not JSON") from err
    if not isinstance(raw, dict):
        raise ValueError("whiteboard layout is not JSON")
    cards = raw.get("cards") or []
    arrows = raw.get("arrows") or []
    if not isinstance(cards, list) or not isinstance(arrows, list):
        raise ValueError("whiteboard layout is not JSON")
    return {
        "version": raw.get("version", LAYOUT_VERSION),
        "cards": [dict(card) for card in cards if isinstance(card, dict)],
        "arrows": [dict(arrow) for arrow in arrows if isinstance(arrow, dict)],
    }


def layout_to_json(layout: Mapping[str, object]) -> dict:
    return {
        "version": int(layout.get("version") or LAYOUT_VERSION),
        "cards": list(layout.get("cards") or []),
        "arrows": list(layout.get("arrows") or []),
    }


class BoardCanvas:
    """In-memory board: cards, arrows, and the relation writes they imply."""

    def __init__(self, default_kind: str = DEFAULT_RELATION) -> None:
        self.kind = default_kind if is_relation_kind(default_kind) else DEFAULT_RELATION
        self._cards: dict[str, dict] = {}
        self._arrows: dict[str, dict] = {}
        self._bindings: dict[str, list[dict]] = {}
        self.applying = False

    def snapshot(self) -> dict:
        arrows = []
        for arrow_id, shape in self._arrows.items():
            record = self._arrows_on_canvas().get(arrow_id)
            arrows.append({
                "id": arrow_id,
                "from": record["from"] if record else "",
                "to": record["to"] if record else "",
                "kind": (shape.get("meta") or {}).get("relation") or self.kind,
                "fromShape": _binding(self._bindings.get(arrow_id, []), "start"),
                "toShape": _binding(self._bindings.get(arrow_id, []), "end"),
            })
        cards = []
        for shape_id, shape in self._cards.items():
            props = shape.get("props") or {}
            cards.append({
                "id": shape_id,
                "noteId": props.get("noteId", ""),
                "title": props.get("title", ""),
                "supertag": props.get("supertag", ""),
                "preview": props.get("preview", ""),
                "anchor": props.get("anchor", ""),
                "x": shape.get("x", 0),
                "y": shape.get("y", 0),
                "w": props.get("w", 0),
                "h": props.get("h", 0),
            })
        return {"version": LAYOUT_VERSION, "cards": cards, "arrows": arrows}

    def load_snapshot(self, layout: object) -> None:
        parsed = parse_layout(layout)
        self._cards.clear()
        self._arrows.clear()
        self._bindings.clear()
        for card in parsed["cards"]:
            shape_id = str(card.get("id") or f"shape:{uuid4()}")
            self._cards[shape_id] = {
                "id": shape_id,
                "type": "note-card",
                "x": float(card.get("x") or 0),
                "y": float(card.get("y") or 0),
                "props": {
                    "noteId": str(card.get("noteId") or ""),
                    "title": str(card.get("title") or ""),
                    "supertag": str(card.get("supertag") or ""),
                    "preview": str(card.get("preview") or ""),
                    "anchor": str(card.get("anchor") or ""),
                    "w": float(card.get("w") or 264),
                    "h": float(card.get("h") or 116),
                },
                "meta": {},
            }
        for arrow in parsed["arrows"]:
            arrow_id = str(arrow.get("id") or f"shape:{uuid4()}")
            kind = arrow.get("kind") or self.kind
            if not is_relation_kind(str(kind)):
                kind = self.kind
            self._arrows[arrow_id] = {
                "id": arrow_id,
                "type": "arrow",
                "x": 0,
                "y": 0,
                "props": {},
                "meta": {"relation": kind},
            }
            bindings = []
            from_shape = arrow.get("fromShape")
            to_shape = arrow.get("toShape")
            if from_shape:
                bindings.append({"toId": str(from_shape), "props": {"terminal": "start"}})
            if to_shape:
                bindings.append({"toId": str(to_shape), "props": {"terminal": "end"}})
            self._bindings[arrow_id] = bindings

    def cards_on_canvas(self) -> list[dict]:
        cards = []
        for shape_id, shape in self._cards.items():
            if is_note_card(shape) and (shape.get("props") or {}).get("noteId"):
                props = shape["props"]
                cards.append({
                    "noteId": props["noteId"],
                    "anchor": props.get("anchor") or None,
                    "shapeId": shape_id,
                })
        return cards

    def _arrows_on_canvas(self) -> dict[str, dict]:
        records: dict[str, dict] = {}
        by_shape = {card["shapeId"]: card for card in self.cards_on_canvas()}
        for arrow_id, shape in self._arrows.items():
            start = end = None
            for binding in self._bindings.get(arrow_id, []):
                card = by_shape.get(binding.get("toId"))
                if not card:
                    continue
                terminal = (binding.get("props") or {}).get("terminal")
                if terminal == "start":
                    start = card
                if terminal == "end":
                    end = card
            if not start or not end or start["noteId"] == end["noteId"]:
                continue
            meta = shape.get("meta") or {}
            relation = meta.get("relation")
            kind = relation if isinstance(relation, str) and is_relation_kind(relation) else self.kind
            records[arrow_id] = {"from": start["noteId"], "to": end["noteId"], "kind": kind}
        return records

    def add_card(
        self,
        note: Mapping[str, object],
        at: Mapping[str, float],
        *,
        anchor: str | None = None,
        excerpt: str = "",
        shape_id: str | None = None,
    ) -> dict:
        preview = excerpt if anchor else card_preview(str(note.get("body") or ""))
        tags = note.get("supertags") or []
        supertags = [str(tag) for tag in tags] if isinstance(tags, list) else []
        shape = note_card_create(
            {
                "noteId": str(note.get("id") or ""),
                "title": str(note.get("title") or "Untitled"),
                "supertag": card_supertag(supertags),
                "preview": preview,
                "anchor": anchor or "",
            },
            at,
            shape_id=shape_id,
        )
        self._cards[shape["id"]] = shape
        return shape

    def draw_arrow(self, arrow_id: str, from_shape_id: str, to_shape_id: str,
                   kind: str | None = None) -> dict:
        relation = kind if kind and is_relation_kind(kind) else self.kind
        self._arrows[arrow_id] = {
            "id": arrow_id,
            "type": "arrow",
            "x": 0,
            "y": 0,
            "props": {},
            "meta": {"relation": relation},
        }
        self._bindings[arrow_id] = [
            {"toId": from_shape_id, "props": {"terminal": "start"}},
            {"toId": to_shape_id, "props": {"terminal": "end"}},
        ]
        return self._arrows[arrow_id]

    def delete_shapes(self, ids: Sequence[str]) -> None:
        dropping = set(ids)
        for shape_id in dropping:
            self._cards.pop(shape_id, None)
            self._arrows.pop(shape_id, None)
            self._bindings.pop(shape_id, None)
        for arrow_id, bindings in list(self._bindings.items()):
            kept = [binding for binding in bindings if binding.get("toId") not in dropping]
            if len(kept) != len(bindings):
                self._bindings[arrow_id] = kept

    def apply_user_change(
        self,
        previous: Mapping[str, dict],
        *,
        write_relation: Callable[[str, str, str, bool], None],
    ) -> dict:
        """Diff arrows, adopt the selected relation on new ones, write the graph.

        Removing a card takes its arrows with it, but the notes stay related.
        """
        if self.applying:
            return {"added": [], "removed": []}
        current = self._arrows_on_canvas()
        diff = relation_diff(previous, current)
        for record in diff["added"]:
            for arrow_id, candidate in current.items():
                if (candidate["from"] == record["from"] and candidate["to"] == record["to"]
                        and candidate["kind"] == record["kind"]):
                    shape = self._arrows.get(arrow_id)
                    if shape is not None:
                        shape["meta"] = {"relation": record["kind"]}
                    break
            write_relation(record["from"], record["kind"], record["to"], True)
        cards = self.cards_on_canvas()
        on_board = {card["noteId"] for card in cards}
        for record in diff["removed"]:
            if record["from"] in on_board and record["to"] in on_board:
                write_relation(record["from"], record["kind"], record["to"], False)
        return diff

    def render_graph_arrows(self, notes: Mapping[str, Mapping[str, object]]) -> list[dict]:
        """Draw arrows for the three relations already in the graph."""
        existing = self._arrows_on_canvas()

        def has_pair(record: Mapping[str, str]) -> bool:
            return any(
                candidate["from"] == record["from"]
                and candidate["to"] == record["to"]
                and candidate["kind"] == record["kind"]
                for candidate in existing.values()
            )

        cards = self.cards_on_canvas()
        wanted = [record for record in board_relations(cards, notes) if not has_pair(record)]
        created = []
        self.applying = True
        try:
            for record in wanted:
                from_card = next((card for card in cards if card["noteId"] == record["from"]), None)
                to_card = next((card for card in cards if card["noteId"] == record["to"]), None)
                if not from_card or not to_card:
                    continue
                arrow_id = f"shape:{uuid4()}"
                self.draw_arrow(arrow_id, from_card["shapeId"], to_card["shapeId"], record["kind"])
                created.append(record)
        finally:
            self.applying = False
        return created

    def shape_count(self) -> int:
        return len(self._cards) + len(self._arrows)

    def arrows(self) -> dict[str, dict]:
        return deepcopy(self._arrows_on_canvas())

    def card_shape(self, shape_id: str) -> dict | None:
        return self._cards.get(shape_id) or self._arrows.get(shape_id)


def queue_relation_write(
    notes: dict[str, dict],
    get_note: Callable[[str], dict],
    update_note: Callable[[str, dict], dict],
    note_id: str,
    relation: str,
    target: str,
    add: bool,
) -> dict:
    """Serialized relation write: two quick arrows from the same note cannot drop each other."""
    from src.agents.whiteboard.relations import add_relation, remove_relation

    note = notes.get(note_id) or get_note(note_id)
    notes[note_id] = note
    field = relation_field(relation)
    current = list(note.get(field) or [])
    nxt = add_relation(current, target) if add else remove_relation(current, target)
    updated = update_note(note_id, {field: nxt})
    notes[updated["id"]] = updated
    return updated


def _binding(bindings: Sequence[Mapping[str, object]], terminal: str) -> str:
    for binding in bindings:
        if (binding.get("props") or {}).get("terminal") == terminal:  # type: ignore[union-attr]
            return str(binding.get("toId") or "")
    return ""
