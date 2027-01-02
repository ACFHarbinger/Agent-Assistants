"""Whiteboard knowledge protocol: native Cozo store, file fallback, no pycozo in control."""

from __future__ import annotations

import os
import subprocess
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

from src.agents.whiteboard.cozo_store import CozoKnowledgeStore, knowledge_worker_available
from src.agents.whiteboard.knowledge import FileKnowledgeStore, open_knowledge
from src.knowledge import store
from src.shared.errors import JobError

from support import TempHome


def _prefer_worker_python() -> None:
    if os.environ.get("CA_WORKER_PYTHON", "").strip():
        return
    here = Path(__file__).resolve()
    candidates = [here.parents[2] / ".venv" / "bin" / "python"]
    for parent in here.parents:
        candidates.append(
            parent
            / "Project-Rogue-Play"
            / "submodules"
            / "agent-assistants"
            / ".venv"
            / "bin"
            / "python"
        )
        candidates.append(parent / "submodules" / "agent-assistants" / ".venv" / "bin" / "python")
    for candidate in candidates:
        if candidate.is_file():
            os.environ["CA_WORKER_PYTHON"] = str(candidate)
            return


def _worker_ready() -> bool:
    _prefer_worker_python()
    try:
        return knowledge_worker_available(db=":memory:")
    except JobError:
        return False


WORKER_READY = _worker_ready()


class FileFallbackTest(TempHome):
    def test_file_store_round_trip_without_the_worker(self) -> None:
        root = self.home / "knowledge"
        file_store = FileKnowledgeStore(root=root)
        created = file_store.create_note("File Board", "offline body", "Boards", ["Whiteboard"])
        loaded = file_store.get_note(created["id"])
        self.assertEqual(loaded["title"], "File Board")
        self.assertEqual(loaded["body"], "offline body")
        self.assertEqual(loaded["supertags"], ["Whiteboard"])
        self.assertTrue((root / "notes" / f"{created['id']}.json").is_file())

    def test_open_knowledge_falls_back_when_the_worker_cannot_run(self) -> None:
        with patch(
            "src.agents.whiteboard.cozo_store.knowledge_worker_available", return_value=False
        ):
            chosen = open_knowledge()
        self.assertIsInstance(chosen, FileKnowledgeStore)
        created = chosen.create_note("Fallback Board", "", "Boards", ["Whiteboard"])
        self.assertEqual(chosen.get_note(created["id"])["title"], "Fallback Board")
        self.assertTrue((self.home / "knowledge" / "notes" / f"{created['id']}.json").is_file())

    def test_unavailable_status_is_treated_as_worker_down(self) -> None:
        with patch(
            "src.knowledge.store.status", side_effect=JobError("worker knowledge exited", 503)
        ):
            self.assertFalse(knowledge_worker_available())

    def test_a_real_store_error_is_not_swallowed(self) -> None:
        with (
            patch("src.knowledge.store.status", side_effect=JobError("bad db", 400)),
            self.assertRaises(JobError) as caught,
        ):
            knowledge_worker_available()
        self.assertEqual(caught.exception.status, 400)

    def test_a_worker_timeout_is_not_treated_as_down(self) -> None:
        with (
            patch("src.knowledge.store.status", side_effect=JobError("worker timeout", 504)),
            self.assertRaises(JobError) as caught,
        ):
            knowledge_worker_available()
        self.assertEqual(caught.exception.status, 504)

    def test_control_does_not_import_pycozo(self) -> None:
        # Worker tests can already have loaded pycozo during test collection.
        probe = """
import sys
from src.agents.whiteboard import cozo_store, knowledge
if 'pycozo' in sys.modules or any(hasattr(m, 'pycozo') for m in (cozo_store, knowledge)):
    sys.exit('whiteboard loaded pycozo in the control process')
"""
        subprocess.run(
            [sys.executable, "-c", probe],
            cwd=Path(__file__).resolve().parents[1],
            check=True,
            timeout=30,
        )


@unittest.skipUnless(WORKER_READY, "knowledge worker cannot run (pycozo missing)")
class NativeStoreTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        self.db = str(self.home / "knowledge" / "throwaway.db")
        self.store = CozoKnowledgeStore(db=self.db, root=self.home / "knowledge")

    def test_native_note_is_visible_to_whiteboard(self) -> None:
        native = store.create_note(
            "Native Note",
            "created through the native store",
            path="Notes/Native Note.md",
            supertags=["Idea"],
            db=self.db,
        )
        seen = self.store.get_note(native["id"])
        self.assertEqual(seen["id"], native["id"])
        self.assertEqual(seen["title"], "Native Note")
        self.assertEqual(seen["body"], "created through the native store")
        self.assertEqual(seen["supertags"], ["Idea"])
        listed = {row["id"] for row in self.store.list_notes()}
        self.assertIn(native["id"], listed)

    def test_whiteboard_note_lands_in_the_native_store(self) -> None:
        created = self.store.create_note("Morning Board", "", "Boards", ["Whiteboard"])
        native = store.get_note(created["id"], db=self.db)
        self.assertEqual(native["title"], "Morning Board")
        self.assertEqual(native["path"], "Boards/Morning Board.md")
        self.assertIn("Whiteboard", native["supertags"])
        self.assertFalse((self.home / "knowledge" / "notes" / f"{created['id']}.json").exists())

    def test_route_fields_round_trip_on_the_native_store(self) -> None:
        board = self.store.create_note("Morning Board", "", "Boards", ["Whiteboard"])
        patched = self.store.update_note(
            board["id"],
            {"concerns": ["proj-1"], "related": ["other"], "body": "hello world"},
        )
        self.assertEqual(patched["concerns"], ["proj-1"])
        self.assertEqual(patched["related"], ["other"])
        self.assertEqual(patched["body"], "hello world")
        loaded = self.store.get_note(board["id"])
        self.assertEqual(loaded["body"], "hello world")
        hits = self.store.search_notes("morning")
        self.assertTrue(any(row["id"] == board["id"] for row in hits))

    def test_layout_sidecar_stays_a_file(self) -> None:
        board = self.store.create_note("Layout Board", "", "Boards", ["Whiteboard"])
        self.store.write_layout(board["id"], '{"version": 1, "cards": [], "arrows": []}')
        sidecar = self.home / "knowledge" / "layouts" / f"{board['id']}.json"
        self.assertTrue(sidecar.is_file())
        self.assertEqual(
            self.store.read_layout(board["id"]),
            '{"version": 1, "cards": [], "arrows": []}',
        )

    def test_open_knowledge_uses_cozo_when_the_worker_is_available(self) -> None:
        chosen = open_knowledge()
        self.assertIsInstance(chosen, CozoKnowledgeStore)
        created = chosen.create_note("Default path board", "", "Boards", ["Whiteboard"])
        loaded = store.get_note(created["id"])
        self.assertEqual(loaded["title"], "Default path board")
        self.assertIn("Whiteboard", loaded["supertags"])

    def test_missing_note_is_404(self) -> None:
        with self.assertRaises(JobError) as caught:
            self.store.get_note("missing-id")
        self.assertEqual(caught.exception.status, 404)
        self.store.create_note("Populated Board", "body", "Boards", ["Whiteboard"])
        with self.assertRaises(JobError) as caught:
            self.store.get_note("missing-id")
        self.assertEqual(caught.exception.status, 404)
        with self.assertRaises(JobError) as caught:
            self.store.update_note("missing-id", {"title": "Nope"})
        self.assertEqual(caught.exception.status, 404)

    def test_native_yaml_body_is_not_stripped(self) -> None:
        body = "---\ntitle: Native YAML\n---\nvisible paragraph"
        native = store.create_note(
            "YAML Note",
            body,
            path="Notes/YAML Note.md",
            db=self.db,
        )
        seen = self.store.get_note(native["id"])
        self.assertEqual(seen["body"], body)
        patched = self.store.update_note(native["id"], {"title": "YAML Note renamed"})
        self.assertEqual(patched["body"], body)
        self.assertEqual(store.get_note(native["id"], db=self.db)["body"], body)
        collision = "---\ntitle: Collision\nwhiteboard_meta: not-json\n---\nvisible paragraph"
        marked = store.create_note(
            "YAML Collision",
            collision,
            path="Notes/YAML Collision.md",
            db=self.db,
        )
        self.assertEqual(self.store.get_note(marked["id"])["body"], collision)
        renamed = self.store.update_note(marked["id"], {"title": "YAML Collision renamed"})
        self.assertEqual(renamed["body"], collision)
        self.assertEqual(store.get_note(marked["id"], db=self.db)["body"], collision)
        for index, payload in enumerate(('{"foo": 1}', '{"concerns":[]}')):
            native_json = f"---\nwhiteboard_meta: {payload}\n---\nvisible paragraph"
            created = store.create_note(
                f"YAML JSON {index}",
                native_json,
                path=f"Notes/YAML JSON {index}.md",
                db=self.db,
            )
            self.assertEqual(self.store.get_note(created["id"])["body"], native_json)
            patched_json = self.store.update_note(
                created["id"], {"title": f"YAML JSON {index} renamed"}
            )
            self.assertEqual(patched_json["body"], native_json)
            self.assertEqual(store.get_note(created["id"], db=self.db)["body"], native_json)

    def test_hyphenated_search_does_not_error(self) -> None:
        board = self.store.create_note(
            "Project Board", "see proj-1 later", "Boards", ["Whiteboard"]
        )
        hits = self.store.search_notes("proj-1")
        self.assertTrue(any(row["id"] == board["id"] for row in hits))

    def test_uuid_concerns_use_native_edges(self) -> None:
        board = self.store.create_note("Edge Board", "board body", "Boards", ["Whiteboard"])
        target = store.create_note(
            "Project Note", "project body", path="Notes/Project.md", db=self.db
        )
        patched = self.store.update_note(board["id"], {"concerns": [target["id"]]})
        self.assertEqual(patched["concerns"], [target["id"]])
        links = store.list_links(board["id"], db=self.db)
        outgoing = [
            row["to_id"]
            for row in links.get("outgoing") or []
            if row.get("edge_type") == "CONCERNS"
        ]
        self.assertEqual(outgoing, [target["id"]])
        native_body = store.get_note(board["id"], db=self.db)["body"]
        self.assertEqual(native_body, "board body")
        self.assertNotIn("whiteboard_meta", native_body)

    def test_native_concerns_are_visible_to_whiteboard(self) -> None:
        board = store.create_note(
            "Native Board", "native board", path="Boards/Native.md", db=self.db
        )
        target = store.create_note("Native Target", "target", path="Notes/Target.md", db=self.db)
        store.create_link(board["id"], target["id"], "CONCERNS", db=self.db)
        seen = self.store.get_note(board["id"])
        self.assertEqual(seen["concerns"], [target["id"]])
        self.assertEqual(seen["body"], "native board")

    def test_opaque_concerns_still_round_trip(self) -> None:
        board = self.store.create_note("Opaque Board", "", "Boards", ["Whiteboard"])
        patched = self.store.update_note(
            board["id"], {"concerns": ["proj-1"], "related": ["other"]}
        )
        self.assertEqual(patched["concerns"], ["proj-1"])
        self.assertEqual(patched["related"], ["other"])
        self.assertEqual(store.list_links(board["id"], db=self.db).get("outgoing"), [])

    def test_vault_anchor_errors_are_not_swallowed(self) -> None:
        board = self.store.create_note("Anchor Board", "", "Boards", ["Whiteboard"])
        with (
            patch("src.knowledge.store.vault", side_effect=JobError("vault failed", 500)),
            self.assertRaises(JobError) as caught,
        ):
            self.store.note_anchors(board["id"])
        self.assertEqual(caught.exception.status, 500)


if __name__ == "__main__":
    unittest.main()
