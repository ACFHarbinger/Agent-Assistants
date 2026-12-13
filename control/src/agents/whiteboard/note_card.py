"""Note cards on the canvas. Port of ``frontend/src/whiteboard/noteCard.tsx``."""

from __future__ import annotations

from typing import Mapping
from uuid import uuid4

NOTE_CARD_WIDTH = 264
NOTE_CARD_HEIGHT = 116
NOTE_CARD_MIN_WIDTH = 140
NOTE_CARD_MIN_HEIGHT = 72
NOTE_CARD_TYPE = "note-card"


def note_card_create(
    card: Mapping[str, object],
    at: Mapping[str, float],
    *,
    shape_id: str | None = None,
) -> dict:
    """The card payload the palette drops onto the canvas."""
    return {
        "id": shape_id or f"shape:{uuid4()}",
        "type": NOTE_CARD_TYPE,
        "x": float(at.get("x", 0)),
        "y": float(at.get("y", 0)),
        "props": {
            "noteId": str(card.get("noteId") or ""),
            "title": str(card.get("title") or "Untitled"),
            "supertag": str(card.get("supertag") or ""),
            "preview": str(card.get("preview") or ""),
            "anchor": str(card.get("anchor") or ""),
            "w": NOTE_CARD_WIDTH,
            "h": NOTE_CARD_HEIGHT,
        },
    }


def is_note_card(shape: Mapping[str, object]) -> bool:
    return shape.get("type") == NOTE_CARD_TYPE


def resize_note_card(width: float, height: float, scale_x: float, scale_y: float) -> tuple[int, int]:
    """Locked cards are not resized; callers skip this. Minimum 140×72 as in tldraw."""
    return (
        max(NOTE_CARD_MIN_WIDTH, round(width * scale_x)),
        max(NOTE_CARD_MIN_HEIGHT, round(height * scale_y)),
    )


def open_title(supertag: str) -> str:
    from src.agents.whiteboard.card_open import PAPER_SUPERTAG

    return "Open PDF" if supertag == PAPER_SUPERTAG else "Open note"
