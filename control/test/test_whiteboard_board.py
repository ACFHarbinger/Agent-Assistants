"""Port of Second-Mind ``frontend/src/whiteboard/board.test.ts``."""

from __future__ import annotations

import unittest

from src.agents.whiteboard.board import (
    DEFAULT_RELATION,
    board_id_from_label,
    board_window_name,
    card_preview,
)


class BoardHelpersTest(unittest.TestCase):
    def test_previews_two_lines_at_most(self) -> None:
        self.assertEqual(
            card_preview("one two three four five six seven eight nine ten"),
            "one two three four five six seven eight nine ten",
        )
        long = "word " * 80
        preview = card_preview(long)
        self.assertEqual(len(preview.split("\n")), 2)
        self.assertNotRegex(preview, r"\s{2,}")

    def test_returns_an_empty_preview_for_an_empty_body(self) -> None:
        self.assertEqual(card_preview("  \n  "), "")

    def test_defaults_new_arrows_to_the_quiet_relation(self) -> None:
        self.assertEqual(DEFAULT_RELATION, "related")

    def test_names_a_board_window_within_the_48_character_limit(self) -> None:
        board_id = "01234567-89ab-cdef-0123-456789abcdef"
        self.assertEqual(board_window_name(board_id), f"whiteboard-{board_id}")
        self.assertLessEqual(len(board_window_name(board_id)), 48)

    def test_reads_the_board_id_from_a_detached_window_label(self) -> None:
        self.assertEqual(board_id_from_label("detached-whiteboard-abc"), "abc")
        self.assertIsNone(board_id_from_label("detached-whiteboard-"))
        self.assertIsNone(board_id_from_label("detached-whiteboard"))
        self.assertIsNone(board_id_from_label(None))
        self.assertIsNone(board_id_from_label("detached-calendar"))


if __name__ == "__main__":
    unittest.main()
