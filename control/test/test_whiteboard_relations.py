"""Port of Second-Mind ``frontend/src/whiteboard/relations.test.ts``."""

from __future__ import annotations

import unittest

from src.agents.whiteboard.knowledge import empty_note
from src.agents.whiteboard.relations import (
    add_relation,
    arrow_style_for,
    board_relations,
    is_board_note,
    is_relation_kind,
    relation_diff,
    relation_field,
    relation_label,
    remove_relation,
)


def note(**over: object) -> dict:
    return empty_note("n1", "Note", created_at=1, updated_at=1, sha256="hash", **over)


class RelationsTest(unittest.TestCase):
    def test_maps_each_kind_to_its_note_field_and_a_label(self) -> None:
        self.assertEqual(relation_field("related"), "related")
        self.assertEqual(relation_field("concerns"), "concerns")
        self.assertEqual(relation_field("might_unblock"), "might_unblock")
        self.assertEqual(relation_label("might_unblock"), "Might unblock")
        self.assertTrue(is_relation_kind("concerns"))
        self.assertFalse(is_relation_kind("PURSUES"))

    def test_styles_related_quietly(self) -> None:
        self.assertEqual(arrow_style_for("related"), {"color": "grey", "size": "s", "dash": "dotted"})
        self.assertEqual(arrow_style_for("concerns")["dash"], "solid")
        self.assertEqual(arrow_style_for("might_unblock")["size"], "m")

    def test_adds_without_duplicating_and_removes(self) -> None:
        self.assertEqual(add_relation(["a"], "b"), ["a", "b"])
        self.assertEqual(add_relation(["a"], "a"), ["a"])
        self.assertEqual(remove_relation(["a", "b"], "a"), ["b"])

    def test_diffs_arrows_into_added_and_removed(self) -> None:
        before = {"s1": {"from": "a", "to": "b", "kind": "related"}}
        after = {"s2": {"from": "a", "to": "c", "kind": "concerns"}}
        diff = relation_diff(before, after)
        self.assertEqual(diff["added"], [{"from": "a", "to": "c", "kind": "concerns"}])
        self.assertEqual(diff["removed"], [{"from": "a", "to": "b", "kind": "related"}])

    def test_renders_only_relations_whose_both_ends_are_on_the_board(self) -> None:
        cards = [
            {"noteId": "a", "anchor": None, "shapeId": "s:a"},
            {"noteId": "b", "anchor": None, "shapeId": "s:b"},
            {"noteId": "a", "anchor": "eq", "shapeId": "s:a2"},
        ]
        notes = {
            "a": note(id="a", related=["b", "gone"], concerns=[]),
            "b": note(id="b", might_unblock=["a"]),
        }
        records = board_relations(cards, notes)
        self.assertIn({"from": "a", "to": "b", "kind": "related"}, records)
        self.assertIn({"from": "b", "to": "a", "kind": "might_unblock"}, records)
        self.assertNotIn({"from": "a", "to": "gone", "kind": "related"}, records)

    def test_recognizes_board_notes_by_supertag(self) -> None:
        def summary(supertags: list[str]) -> dict:
            return {
                "id": "x",
                "title": "T",
                "path": "T.md",
                "node_type": "note",
                "supertags": supertags,
                "links": [],
                "created_at": 1,
                "updated_at": 1,
            }

        self.assertTrue(is_board_note(summary(["Whiteboard", "Project"])))
        self.assertFalse(is_board_note(summary(["Project"])))


if __name__ == "__main__":
    unittest.main()
