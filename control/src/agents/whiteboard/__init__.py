"""Second-Mind whiteboard, ported to control.

Logic lives here so the Qt screen and the HTTP routes share one implementation.
Persistence goes through :mod:`src.agents.whiteboard.knowledge` (a small
knowledge-store interface; a file-backed stub until the Cozo store lane lands).
"""

from __future__ import annotations

from src.agents.whiteboard.board import (
    DEFAULT_RELATION,
    board_id_from_label,
    board_window_name,
    card_preview,
)
from src.agents.whiteboard.card_open import (
    PAPER_SUPERTAG,
    card_open_target,
    card_supertag,
    is_block_slug,
    resolve_open_target,
)
from src.agents.whiteboard.canvas import BoardCanvas
from src.agents.whiteboard.knowledge import FileKnowledgeStore, KnowledgeStore, open_knowledge
from src.agents.whiteboard.layout import LayoutSaver, create_layout_saver
from src.agents.whiteboard.note_card import (
    NOTE_CARD_HEIGHT,
    NOTE_CARD_WIDTH,
    is_note_card,
    note_card_create,
    resize_note_card,
)
from src.agents.whiteboard.relations import (
    RELATION_KINDS,
    add_relation,
    arrow_style_for,
    board_relations,
    is_board_note,
    is_relation_kind,
    notes_on_board,
    relation_diff,
    relation_field,
    relation_label,
    remove_relation,
)

__all__ = [
    "DEFAULT_RELATION",
    "BoardCanvas",
    "FileKnowledgeStore",
    "KnowledgeStore",
    "LayoutSaver",
    "NOTE_CARD_HEIGHT",
    "NOTE_CARD_WIDTH",
    "PAPER_SUPERTAG",
    "RELATION_KINDS",
    "add_relation",
    "arrow_style_for",
    "board_id_from_label",
    "board_relations",
    "board_window_name",
    "card_open_target",
    "card_preview",
    "card_supertag",
    "create_layout_saver",
    "is_block_slug",
    "is_board_note",
    "is_note_card",
    "is_relation_kind",
    "note_card_create",
    "notes_on_board",
    "open_knowledge",
    "relation_diff",
    "relation_field",
    "relation_label",
    "remove_relation",
    "resize_note_card",
    "resolve_open_target",
]
