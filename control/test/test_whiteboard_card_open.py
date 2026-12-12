"""Port of Second-Mind ``frontend/src/whiteboard/cardOpen.test.ts``."""

from __future__ import annotations

import unittest

from src.agents.whiteboard.card_open import (
    card_open_target,
    card_supertag,
    open_whiteboard_card,
)

PAPER = "55555555-5555-5555-5555-555555555555"
NOTE = "66666666-6666-6666-6666-666666666666"


class CardSupertagTest(unittest.TestCase):
    def test_prefers_paper_wherever_it_sits(self) -> None:
        self.assertEqual(card_supertag(["Research", "Paper"]), "Paper")
        self.assertEqual(card_supertag(["Concept", "Research"]), "Concept")
        self.assertEqual(card_supertag([]), "")


class CardOpenTargetTest(unittest.TestCase):
    def test_sends_a_paper_card_to_the_reader_and_any_other_card_to_the_editor(self) -> None:
        self.assertEqual(
            card_open_target({"noteId": PAPER, "title": "Attention", "supertag": "Paper", "anchor": ""}),
            {"kind": "reader", "paperId": PAPER, "title": "Attention"},
        )
        self.assertEqual(
            card_open_target({"noteId": NOTE, "title": "Idea", "supertag": "Concept", "anchor": ""}),
            {"kind": "editor", "noteId": NOTE, "title": "Idea"},
        )

    def test_opens_an_anchor_card_at_its_anchor_and_drops_an_unusable_anchor(self) -> None:
        self.assertEqual(
            card_open_target({"noteId": PAPER, "title": "Attention", "supertag": "Paper", "anchor": "hl-3"}),
            {"kind": "reader", "paperId": PAPER, "title": "Attention", "block": "hl-3"},
        )
        self.assertEqual(
            card_open_target({"noteId": NOTE, "title": "Idea", "supertag": "", "anchor": "claim"}),
            {"kind": "editor", "noteId": NOTE, "title": "Idea", "block": "claim"},
        )
        self.assertEqual(
            card_open_target({"noteId": NOTE, "title": "Idea", "supertag": "", "anchor": "not a slug"}),
            {"kind": "editor", "noteId": NOTE, "title": "Idea"},
        )


class OpenWhiteboardCardTest(unittest.TestCase):
    def setUp(self) -> None:
        self.reader: list[tuple] = []
        self.editor: list[tuple] = []
        self.pdf_path = "papers/attention.pdf"

    def _open(self, card: dict) -> dict:
        return open_whiteboard_card(
            card,
            has_stored_pdf=lambda _paper_id: bool(self.pdf_path),
            open_reader=lambda paper_id, title, block: self.reader.append((paper_id, title, block)),
            open_editor=lambda note_id, title, block: self.editor.append((note_id, title, block)),
        )

    def test_opens_the_papers_own_reader_window_at_the_highlight(self) -> None:
        self._open({"noteId": PAPER, "title": "Attention", "supertag": "Paper", "anchor": "hl-3"})
        self.assertEqual(self.reader, [(PAPER, "Attention", "hl-3")])
        self.assertEqual(self.editor, [])

    def test_opens_a_note_card_in_the_editor_at_its_anchor(self) -> None:
        self._open({"noteId": NOTE, "title": "Idea", "supertag": "Concept", "anchor": "claim"})
        self.assertEqual(self.editor, [(NOTE, "Idea", "claim")])
        self.assertEqual(self.reader, [])

    def test_opens_a_paper_with_no_stored_pdf_in_the_editor(self) -> None:
        self.pdf_path = ""
        self._open({"noteId": PAPER, "title": "Metadata only", "supertag": "Paper", "anchor": ""})
        self.assertEqual(self.editor, [(PAPER, "Metadata only", None)])
        self.assertEqual(self.reader, [])


if __name__ == "__main__":
    unittest.main()
