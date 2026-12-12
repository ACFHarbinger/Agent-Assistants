"""Port of Second-Mind ``frontend/src/whiteboard/WhiteboardSurface.test.tsx``.

The tldraw editor is replaced by ``BoardCanvas``; IPC is the file knowledge stub.
"""

from __future__ import annotations

import unittest

from src.agents.whiteboard.canvas import BoardCanvas, queue_relation_write
from src.agents.whiteboard.knowledge import FileKnowledgeStore, empty_note
from src.agents.whiteboard.relations import is_board_note

BOARD_ID = "11111111-1111-1111-1111-111111111111"
NOTE_A = "22222222-2222-2222-2222-222222222222"
NOTE_B = "33333333-3333-3333-3333-333333333333"


def record(note_id: str, **over: object) -> dict:
    tags = ["Whiteboard"] if note_id == BOARD_ID else []
    title = over.pop("title", f"Note {note_id[:4]}")
    if "supertags" not in over:
        over["supertags"] = tags
    return empty_note(
        note_id,
        str(title),
        path="Note.md",
        body="",
        created_at=1,
        updated_at=1,
        sha256="hash",
        **over,
    )


class WhiteboardSurfaceTest(unittest.TestCase):
    def setUp(self) -> None:
        self.notes: dict[str, dict] = {}
        self.writes: list[tuple[str, dict]] = []
        self.canvas = BoardCanvas()

    def _get(self, note_id: str) -> dict:
        if note_id in self.notes:
            return dict(self.notes[note_id])
        return record(note_id)

    def _update(self, note_id: str, fields: dict) -> dict:
        self.writes.append((note_id, dict(fields)))
        current = self._get(note_id)
        current.update(fields)
        self.notes[note_id] = current
        return current

    def _write(self, note_id: str, relation: str, target: str, add: bool) -> None:
        queue_relation_write(self.notes, self._get, self._update, note_id, relation, target, add)

    def test_lists_boards_and_creates_a_new_one_as_a_whiteboard_note(self) -> None:
        store = FileKnowledgeStore(root=self._tmp())
        store.create_note("Morning Board", "", "Boards", ["Whiteboard"])
        store.create_note("Plain note", "", "Notes", ["Concept"])
        boards = [note for note in store.list_notes() if is_board_note(note)]
        titles = [note["title"] for note in boards]
        self.assertIn("Morning Board", titles)
        self.assertNotIn("Plain note", titles)
        created = store.create_note("Reading Board", "", "Boards", ["Whiteboard"])
        self.assertEqual(created["supertags"], ["Whiteboard"])
        self.assertTrue(created["path"].startswith("Boards/"))

    def test_loads_the_saved_layout_for_a_routed_board(self) -> None:
        store = FileKnowledgeStore(root=self._tmp())
        board = store.create_note("Morning Board", "", "Boards", ["Whiteboard"])
        store.write_layout(board["id"], '{"version":1,"cards":[],"arrows":[]}')
        saved = store.read_layout(board["id"])
        self.assertIsNotNone(saved)
        self.canvas.load_snapshot(saved)
        self.assertEqual(self.canvas.snapshot()["cards"], [])

    def test_renders_existing_relations_as_arrows_on_load(self) -> None:
        self.notes[NOTE_A] = record(NOTE_A, related=[NOTE_B])
        self.notes[NOTE_B] = record(NOTE_B)
        self.canvas.add_card(self.notes[NOTE_A], {"x": 0, "y": 0}, shape_id="shape:a")
        self.canvas.add_card(self.notes[NOTE_B], {"x": 100, "y": 0}, shape_id="shape:b")
        created = self.canvas.render_graph_arrows(self.notes)
        self.assertEqual(self.canvas.shape_count(), 3)
        self.assertEqual(created, [{"from": NOTE_A, "to": NOTE_B, "kind": "related"}])
        arrows = self.canvas.arrows()
        self.assertEqual(len(arrows), 1)
        arrow = next(iter(arrows.values()))
        self.assertEqual(arrow["kind"], "related")

    def test_writes_the_selected_relation_when_an_arrow_is_drawn_between_cards(self) -> None:
        self.canvas.add_card(record(NOTE_A), {"x": 0, "y": 0}, shape_id="shape:a")
        self.canvas.add_card(record(NOTE_B), {"x": 100, "y": 0}, shape_id="shape:b")
        previous = self.canvas.arrows()
        self.canvas.kind = "concerns"
        self.canvas.draw_arrow("shape:arrow", "shape:a", "shape:b")
        self.canvas.apply_user_change(previous, write_relation=self._write)
        self.assertEqual(self.writes[-1][0], NOTE_A)
        self.assertEqual(self.writes[-1][1].get("concerns"), [NOTE_B])

    def test_removes_the_relation_when_only_the_arrow_is_deleted_not_the_card(self) -> None:
        self.canvas.add_card(record(NOTE_A), {"x": 0, "y": 0}, shape_id="shape:a")
        self.canvas.add_card(record(NOTE_B), {"x": 100, "y": 0}, shape_id="shape:b")
        previous = self.canvas.arrows()
        self.canvas.draw_arrow("shape:arrow", "shape:a", "shape:b")
        self.canvas.apply_user_change(previous, write_relation=self._write)
        self.assertTrue(self.writes)
        self.writes.clear()
        previous = self.canvas.arrows()
        self.canvas.delete_shapes(["shape:arrow"])
        self.canvas.apply_user_change(previous, write_relation=self._write)
        self.assertEqual(self.writes[-1][1].get("related"), [])
        self.writes.clear()
        previous = self.canvas.arrows()
        self.canvas.draw_arrow("shape:arrow2", "shape:a", "shape:b")
        self.canvas.apply_user_change(previous, write_relation=self._write)
        self.writes.clear()
        previous = self.canvas.arrows()
        self.canvas.delete_shapes(["shape:b"])
        self.canvas.apply_user_change(previous, write_relation=self._write)
        self.assertEqual(self.writes, [])

    def test_adds_a_paper_note_as_a_pdf_card_even_when_paper_is_not_first_supertag(self) -> None:
        note = record(NOTE_A, title="Attention", supertags=["Research", "Paper"])
        shape = self.canvas.add_card(note, {"x": 0, "y": 0}, shape_id="shape:a")
        self.assertEqual(self.canvas.shape_count(), 1)
        self.assertEqual(shape["props"]["supertag"], "Paper")

    def _tmp(self):
        import tempfile
        from pathlib import Path

        tmp = tempfile.TemporaryDirectory(prefix="ca-wb-")
        self.addCleanup(tmp.cleanup)
        return Path(tmp.name)


class FileKnowledgeStoreTest(unittest.TestCase):
    def setUp(self) -> None:
        import tempfile
        from pathlib import Path

        tmp = tempfile.TemporaryDirectory(prefix="ca-wb-ks-")
        self.addCleanup(tmp.cleanup)
        self.store = FileKnowledgeStore(root=Path(tmp.name))

    def test_layout_rejects_non_json_and_oversize(self) -> None:
        board = self.store.create_note("Board", "", "Boards", ["Whiteboard"])
        from src.shared.errors import JobError

        with self.assertRaisesRegex(JobError, "not JSON"):
            self.store.write_layout(board["id"], "not json")
        with self.assertRaisesRegex(JobError, "5 MiB"):
            self.store.write_layout(board["id"], "{" + ("x" * (5 * 1024 * 1024 + 10)) + "}")
        self.assertIsNone(self.store.read_layout(board["id"]))
        self.store.write_layout(board["id"], "{}")
        self.assertEqual(self.store.read_layout(board["id"]), "{}")

    def test_export_png_svg_and_unique_names(self) -> None:
        board = self.store.create_note("Morning Board", "", "Boards", ["Whiteboard"])
        first = self.store.write_export(board["id"], "svg", b"<svg/>")
        second = self.store.write_export(board["id"], "svg", b"<svg/>")
        self.assertTrue(first.endswith(".svg"))
        self.assertNotEqual(first, second)
        from src.shared.errors import JobError

        with self.assertRaisesRegex(JobError, "jpg"):
            self.store.write_export(board["id"], "jpg", b"x")
        with self.assertRaisesRegex(JobError, "empty"):
            self.store.write_export(board["id"], "png", b"")


if __name__ == "__main__":
    unittest.main()
