"""Port of Second-Mind ``frontend/src/whiteboard/noteCard.test.tsx``."""

from __future__ import annotations

import unittest

from src.agents.whiteboard.card_open import open_whiteboard_card
from src.agents.whiteboard.note_card import (
    NOTE_CARD_HEIGHT,
    NOTE_CARD_TYPE,
    NOTE_CARD_WIDTH,
    is_note_card,
    note_card_create,
    open_title,
    resize_note_card,
)


class NoteCardTest(unittest.TestCase):
    def test_opens_what_the_card_shows_when_its_title_is_clicked(self) -> None:
        shape = note_card_create(
            {
                "noteId": "77777777-7777-7777-7777-777777777777",
                "title": "Attention",
                "supertag": "Paper",
                "preview": "",
                "anchor": "hl-1",
            },
            {"x": 0, "y": 0},
            shape_id="shape:card",
        )
        self.assertEqual(open_title(shape["props"]["supertag"]), "Open PDF")
        opened: list[dict] = []
        open_whiteboard_card(
            shape["props"],
            has_stored_pdf=lambda _pid: True,
            open_reader=lambda paper_id, title, block: opened.append(
                {"kind": "reader", "paperId": paper_id, "title": title, "block": block}),
            open_editor=lambda *_args: self.fail("editor should not open"),
        )
        self.assertEqual(opened[0]["paperId"], shape["props"]["noteId"])
        self.assertEqual(opened[0]["block"], "hl-1")

    def test_labels_a_note_card_as_opening_the_note(self) -> None:
        self.assertEqual(open_title("Concept"), "Open note")

    def test_create_payload_and_resize_floor(self) -> None:
        card = note_card_create(
            {"noteId": "n", "title": "T", "supertag": "", "preview": "hi"},
            {"x": 10, "y": 20},
            shape_id="shape:test",
        )
        self.assertTrue(is_note_card(card))
        self.assertEqual(card["type"], NOTE_CARD_TYPE)
        self.assertEqual((card["x"], card["y"]), (10, 20))
        self.assertEqual((card["props"]["w"], card["props"]["h"]), (NOTE_CARD_WIDTH, NOTE_CARD_HEIGHT))
        self.assertEqual(resize_note_card(264, 116, 0.1, 0.1), (140, 72))
        self.assertEqual(resize_note_card(200, 100, 2, 2), (400, 200))


if __name__ == "__main__":
    unittest.main()
